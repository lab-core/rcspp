#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The master solver over the user's highspy model, called by the loop from Python."""

from __future__ import annotations

import math
import signal
import threading
from collections.abc import Generator
from contextlib import contextmanager
from types import FrameType
from typing import TYPE_CHECKING, Any

import numpy as np

from ..master_solver import MasterSolver, SolverStatus
from ..master_solver_support import check_columns
from ..types import FloatArray, IntArray

# highspy is imported where it is used, so that importing rcspp does not load it.
if TYPE_CHECKING:
    import highspy


def _status(highs_status: highspy.HighsModelStatus) -> SolverStatus:
    """Our status for a HiGHS model status."""
    import highspy

    statuses = {
        highspy.HighsModelStatus.kOptimal: SolverStatus.Optimal,
        highspy.HighsModelStatus.kInfeasible: SolverStatus.Infeasible,
        highspy.HighsModelStatus.kUnbounded: SolverStatus.Unbounded,
        highspy.HighsModelStatus.kTimeLimit: SolverStatus.TimeLimit,
    }
    return statuses.get(highs_status, SolverStatus.Other)


def _option(model: highspy.Highs, name: str) -> Any:
    """The value of the HiGHS option ``name``."""
    return model.getOptionValue(name)[1]


@contextmanager
def _ctrl_c_held_back() -> Generator[None, None, None]:
    """Holds Ctrl-C back during the block; the program's own Ctrl-C handler gets it once
    the block has ended.

    Python raises Ctrl-C in the next Python code that runs, which during a HiGHS solve is a
    callback handler, ours or the user's: an exception that leaves a handler breaks the model
    for good (every later run fails). Only the main thread receives Ctrl-C and can change its
    handler: elsewhere, or when the program ignores Ctrl-C, the block runs as is.
    """
    previous = signal.getsignal(signal.SIGINT)

    if threading.current_thread() is not threading.main_thread() or not callable(previous):
        yield
        return

    frames: list[FrameType | None] = []

    def hold(signal_number: int, frame: FrameType | None) -> None:
        frames.append(frame)

    signal.signal(signal.SIGINT, hold)

    try:
        yield
    finally:
        signal.signal(signal.SIGINT, previous)

    if frames:
        previous(signal.SIGINT, frames[0])


@contextmanager
def _temporary_options(model: highspy.Highs, **values: Any) -> Generator[None, None, None]:
    """Sets options for the duration of the block, then puts the old values back."""
    old_values = {name: _option(model, name) for name in values}

    try:
        for name, value in values.items():
            model.setOptionValue(name, value)

        yield
    finally:
        for name, value in old_values.items():
            model.setOptionValue(name, value)


class HighspyMasterSolver(MasterSolver):
    """A master solver over the user's ``highspy.Highs`` model, an LP.

    The user builds the master in HiGHS (its rows, and any columns of their own, such as
    slacks or starting columns), or passes a model with rows only. The master solver adds the
    generated columns to that model, continuous within 0 and infinity, and reads its duals,
    one per row of the model: when the run ends, the model holds the generated columns,
    continuous, or integer when the integer solve came last. Rows must not be deleted from
    the model during the run: that would shift the indices. Needs highspy
    (``pip install rcspp[highspy]``).

    - **Sense:** a maximizing model works too: the master solver negates the costs it adds,
      the objective and the duals, so that the master is seen as a minimization.
    - **An LP:** integer, semi-continuous and semi-integer columns are refused, and the model
      must stay an LP during a run: mark variables integer after the last ``run()``, and back
      to continuous before running again. The columns an integer solve left integer count
      too: this master solver makes them continuous at its next LP solve, but a new one
      refuses the model.
    - **The solves:** what an LP solve and the integer solve do to the model (the generated
      columns' types, the options), :meth:`solve` and :meth:`solve_integer` say.
    - **Retries** (``retry_solves``, on by default): "infeasible or unbounded" is solved
      again once without presolve to tell the two apart, and the model's own ``presolve``
      option is put back after it; to never presolve, set that option on the model. An LP
      solve that ends with an error or an unknown status, or that HiGHS refused to run, is
      solved again once from scratch on a cleared solver, within what is left of its time
      limit (:attr:`number_of_retried_solves` counts them): a warm-started dual simplex can
      fail on large costs where a solve from scratch does not. Without retries, every solve's
      status is HiGHS's own.
    - **Ctrl-C:** HiGHS does not stop on Ctrl-C. The master solver holds it back during a
      solve, so that it never reaches a callback handler (an exception that leaves one breaks
      the model for good), and passes it to the program's handler (``KeyboardInterrupt`` by
      default) once the solve has returned: set a time limit on the model before an integer
      solve. Only in the main thread, which is where Python delivers Ctrl-C.

    Args:
        model: The user's master, an LP.
        retry_solves: Whether a solve that fails as above is solved again.

    Raises:
        ValueError: When the model has an integer, semi-continuous or semi-integer column.
    """

    def __init__(self, model: highspy.Highs, retry_solves: bool = True) -> None:
        try:
            import highspy  # noqa: F401  # pyright: ignore[reportUnusedImport]
        except ImportError as error:
            raise ImportError(
                "HighspyMasterSolver needs highspy: pip install rcspp[highspy]"
            ) from error

        super().__init__()

        self._model = model
        self._retry_solves = retry_solves

        if self._has_integer_columns():
            raise ValueError(
                "HighspyMasterSolver: the model must be an LP, without integer, "
                "semi-continuous or semi-integer columns"
            )

        # The model indices of the generated columns, in the order they were added, and
        # whether the last integer solve left them integer.
        self._generated_column_ids: np.ndarray[Any, np.dtype[np.int32]] = np.zeros(
            0, dtype=np.int32
        )
        self._generated_columns_integer = False
        self._number_of_retried_solves = 0

    @property
    def model(self) -> highspy.Highs:
        """The user's model."""
        return self._model

    @property
    def number_of_retried_solves(self) -> int:
        """How many LP solves failed and were solved again from scratch."""
        return self._number_of_retried_solves

    # MARK: The columns

    def add_columns(
        self,
        column_costs: FloatArray,
        column_starts: IntArray,
        row_indices: IntArray,
        row_coefficients: FloatArray,
    ) -> int:
        """Appends columns to the model.

        Raises:
            ValueError: Also when HiGHS refuses the batch (e.g. a row listed twice in a
                column); the batch then adds nothing.
        """
        import highspy

        first: int = self._model.getNumCol()
        count = len(column_costs)

        if count == 0:
            return first

        check_columns(
            column_costs, column_starts, row_indices, row_coefficients, self._model.getNumRow()
        )

        # HiGHS refuses some batches the shared checks let through; it then adds none of the
        # columns, and none is recorded.
        status = self._model.addCols(
            count,
            self._sense_sign() * column_costs,
            np.zeros(count),
            np.full(count, highspy.kHighsInf),
            len(row_coefficients),
            column_starts[:-1].astype(np.int32),
            row_indices.astype(np.int32),
            row_coefficients,
        )

        if status == highspy.HighsStatus.kError:
            raise ValueError("HighspyMasterSolver.add_columns: HiGHS refused the columns")

        added = np.arange(first, first + count, dtype=np.int32)
        self._generated_column_ids = np.concatenate([self._generated_column_ids, added])
        return first

    # MARK: The solves

    def solve(self, timeout_s: float = math.inf) -> SolverStatus:
        """Solves the master LP.

        The columns this master solver added become continuous again, after an integer
        solve; the user's own columns are left untouched. The solve sets ``time_limit``, and
        ``presolve`` to ``"off"`` when an "infeasible or unbounded" answer is solved again
        (``retry_solves``); it puts the user's values back after it. HiGHS counts the time
        limit over all the model's solves, and highspy cannot zero that clock, so the limit is
        the time already run plus this solve's. The simplex method is left to HiGHS (its
        ``simplex_strategy``): by default it solves again from the last basis with dual
        simplex, without presolve, also after added columns.

        Args:
            timeout_s: The time limit of the solve, in seconds.

        Returns:
            The solver's status.

        Raises:
            ValueError: When a variable was marked integer, semi-continuous or semi-integer
                since the master solver was built: the model must stay an LP during a run.
                Checked only when an optimal solve gave no duals, since reading the column
                types copies the model: the solve first runs as a MIP, within its time limit,
                however long that takes.
        """
        import highspy

        self._make_generated_columns_continuous()

        # HiGHS compares the LP's time limit with a clock that counts all the model's solves.
        time_limit = self._model.getRunTime() + max(0.0, timeout_s)

        with _ctrl_c_held_back(), _temporary_options(self._model, time_limit=time_limit):
            status = self._run(integer=False)

        # A variable marked integer since makes the solve a MIP, which gives no duals. Its
        # types are read only then: getLp copies the whole model.
        feasible = highspy.SolutionStatus.kSolutionStatusFeasible.value

        if (
            status == SolverStatus.Optimal
            and self._model.getInfo().dual_solution_status != feasible
            and self._has_integer_columns()
        ):
            raise ValueError(
                "HighspyMasterSolver.solve: the model is no longer an LP (an integer, "
                "semi-continuous or semi-integer column). It must stay one during a run: mark "
                "variables integer after the last run(), and back to continuous before running "
                "again"
            )

        return status

    def solve_integer(self) -> SolverStatus:
        """Solves the master with the generated columns integer.

        Every column this master solver added becomes integer, those added since the last
        integer solve too, until the next LP solve; the user's own columns are left as they
        are. The solve runs under the user's options, ``time_limit`` included, which HiGHS's
        MIP solver compares with a clock of its own. Set a time limit on the model first:
        Ctrl-C waits for the end of the solve. An "infeasible or unbounded" answer is solved
        again with ``presolve`` set to ``"off"``, the user's value put back after it, and with
        the whole ``time_limit`` again, so the integer solve can take up to twice it;
        ``retry_solves=False`` turns that off.

        Returns:
            The solver's status.
        """
        import highspy

        generated = self._generated_column_ids

        if len(generated) > 0:
            kinds = np.full(len(generated), highspy.HighsVarType.kInteger.value, np.uint8)
            self._model.changeColsIntegrality(len(generated), generated, kinds)
            self._generated_columns_integer = True

        with _ctrl_c_held_back():
            return self._run(integer=True)

    def objective(self) -> float:
        """The value of the last solve; after an integer solve, that of the best
        solution found, or ``math.inf`` when HiGHS has none (its primal solution
        status)."""
        import highspy

        info = self._model.getInfo()

        if info.primal_solution_status != highspy.SolutionStatus.kSolutionStatusFeasible.value:
            return math.inf

        objective: float = info.objective_function_value
        return self._sense_sign() * objective

    def duals(self) -> FloatArray:
        """The duals of the last LP solve.

        Raises:
            RuntimeError: When the last solve gave no duals.
        """
        solution = self._model.getSolution()

        if not solution.dual_valid:
            raise RuntimeError("HighspyMasterSolver.duals: the last solve gave no duals")

        duals: FloatArray = np.asarray(solution.row_dual, dtype=np.float64)
        return self._sense_sign() * duals

    # MARK: The rest of the interface

    def dual_tolerance(self) -> float:
        """HiGHS's ``dual_feasibility_tolerance``, read from the model."""
        tolerance: float = _option(self._model, "dual_feasibility_tolerance")
        return tolerance

    # MARK: Inside

    def _sense_sign(self) -> float:
        """+1 for a minimizing model, -1 for a maximizing one: turns its values into
        ours."""
        import highspy

        sense = self._model.getObjectiveSense()[1]
        return -1.0 if sense == highspy.ObjSense.kMaximize else 1.0

    def _has_integer_columns(self) -> bool:
        """Whether a column of the model is integer, semi-continuous or semi-integer."""
        import highspy

        integrality = self._model.getLp().integrality_
        return any(kind != highspy.HighsVarType.kContinuous for kind in integrality)

    def _make_generated_columns_continuous(self) -> None:
        """Makes the generated columns continuous again, after an integer solve made
        them integer."""
        import highspy

        if not self._generated_columns_integer:
            return

        generated = self._generated_column_ids
        kinds = np.full(len(generated), highspy.HighsVarType.kContinuous.value, np.uint8)
        self._model.changeColsIntegrality(len(generated), generated, kinds)
        self._generated_columns_integer = False

    def _run_once(self) -> highspy.HighsModelStatus | None:
        """Runs HiGHS once; no status for a run HiGHS refused (it keeps the previous
        one)."""
        import highspy

        if self._model.run() == highspy.HighsStatus.kError:
            return None

        status: highspy.HighsModelStatus = self._model.getModelStatus()
        return status

    def _run(self, integer: bool) -> SolverStatus:
        """Runs HiGHS; with retries on, an LP that failed runs again from scratch, and
        an "infeasible or unbounded" answer without presolve."""
        import highspy

        outcome = self._run_once()

        # A run HiGHS refused is a solve error, never the previous solve's status.
        status = outcome if outcome is not None else highspy.HighsModelStatus.kSolveError

        # A warm-started dual simplex can fail on large costs ("excessive dual values") where the
        # same LP solved from scratch, on a cleared solver, does not. An unknown status (HiGHS
        # also gives one when simplex wrongly detects cycling after many rounds of added
        # columns) and a refused run are solved again the same way. The retry has what is left
        # of the solve's time limit.
        if (
            self._retry_solves
            and not integer
            and status
            in (
                highspy.HighsModelStatus.kSolveError,
                highspy.HighsModelStatus.kUnknown,
                highspy.HighsModelStatus.kNotset,
            )
        ):
            self._number_of_retried_solves += 1
            self._model.clearSolver()
            outcome = self._run_once()
            status = outcome if outcome is not None else highspy.HighsModelStatus.kSolveError

        if self._retry_solves and status == highspy.HighsModelStatus.kUnboundedOrInfeasible:
            with _temporary_options(self._model, presolve="off"):
                outcome = self._run_once()

            status = outcome if outcome is not None else highspy.HighsModelStatus.kSolveError

        return _status(status)
