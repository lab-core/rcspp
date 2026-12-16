#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The master solver over the user's gurobipy model, called by the loop from Python."""

from __future__ import annotations

import math
from collections.abc import Generator
from contextlib import contextmanager
from typing import TYPE_CHECKING, Any

import numpy as np

from ..master_solver import MasterSolver, SolverStatus
from ..master_solver_support import check_columns
from ..types import FloatArray, IntArray

# gurobipy is imported where it is used, so that importing rcspp does not load it.
if TYPE_CHECKING:
    import gurobipy as gp


def _status(gurobi_status: int) -> SolverStatus:
    """Our status for a Gurobi status."""
    from gurobipy import GRB

    statuses = {
        GRB.OPTIMAL: SolverStatus.Optimal,
        GRB.INFEASIBLE: SolverStatus.Infeasible,
        GRB.UNBOUNDED: SolverStatus.Unbounded,
        GRB.TIME_LIMIT: SolverStatus.TimeLimit,
    }
    return statuses.get(gurobi_status, SolverStatus.Other)


@contextmanager
def _temporary_parameters(model: gp.Model, **values: Any) -> Generator[None, None, None]:
    """Sets parameters for the duration of the block, then puts the old values back."""
    old_values = {name: model.getParamInfo(name)[2] for name in values}

    try:
        for name, value in values.items():
            model.setParam(name, value)

        yield
    finally:
        for name, value in old_values.items():
            model.setParam(name, value)


class GurobipyMasterSolver(MasterSolver):
    """A master solver over the user's ``gurobipy.Model``.

    The user builds the master in Gurobi (its rows, and any variables of their own, such as
    slacks or starting columns). The master solver adds the generated columns to that model
    and reads its duals: when the run ends, the model holds the generated columns,
    continuous, or integer when the integer solve came last. Needs gurobipy
    (``pip install rcspp[gurobipy]``).

    - **Sense:** a maximizing model works too: the master solver negates the costs it adds,
      the objective and the duals, so that the master is seen as a minimization.
    - **An LP:** the model has no integer, semi-continuous or semi-integer variable, SOS,
      general constraint or quadratic constraint, and not several objectives or scenarios
      (Gurobi gives no duals for those), and must stay an LP during a run: mark variables
      integer after the last ``run()``, and back to continuous before running again. The
      columns an integer solve left integer count too: this master solver makes them
      continuous at its next LP solve, but a new one refuses the model. A quadratic
      objective is accepted, since Gurobi gives its duals; the generated columns' costs stay
      linear.
    - **The solves:** what an LP solve and the integer solve do to the model (the generated
      columns' types, the parameters), :meth:`solve` and :meth:`solve_integer` say.
    - **Ctrl-C:** Gurobi catches it during a solve and stops with the status ``INTERRUPTED``;
      the solve then raises ``KeyboardInterrupt``, so that a run ends as it does under any
      other solver.

    Args:
        model: The user's master, an LP; its rows are its linear constraints.

    Raises:
        ValueError: When the model is not an LP.
    """

    def __init__(self, model: gp.Model) -> None:
        try:
            import gurobipy  # noqa: F401  # pyright: ignore[reportUnusedImport]
        except ImportError as error:
            raise ImportError(
                "GurobipyMasterSolver needs gurobipy: pip install rcspp[gurobipy]"
            ) from error

        super().__init__()

        # What the user created just before is pending until an update.
        model.update()

        # IsMIP also covers several objectives and scenarios; IsQCP, which gives no duals
        # without QCPDual, is not in it.
        if model.IsMIP or model.IsQCP:
            raise ValueError(
                "GurobipyMasterSolver: the model must be an LP, without integer, semi-continuous "
                "or semi-integer variables, SOS, general or quadratic constraints, or several "
                "objectives or scenarios"
            )

        self._model = model

        # The generated columns, in the order they were added.
        self._generated_columns: list[gp.Var] = []

        # The last integer solve left the generated columns integer.
        self._generated_columns_integer = False

    @property
    def model(self) -> gp.Model:
        """The user's model."""
        return self._model

    # MARK: The columns

    def add_columns(
        self,
        column_costs: FloatArray,
        column_starts: IntArray,
        row_indices: IntArray,
        row_coefficients: FloatArray,
    ) -> int:
        import gurobipy as gp
        from gurobipy import GRB

        # Variables the user added are pending until an update; the new ones come after them.
        self._model.update()
        first: int = self._model.NumVars
        rows = self._model.getConstrs()
        check_columns(column_costs, column_starts, row_indices, row_coefficients, len(rows))

        # One variable each: gurobipy has no batch call for columns with their coefficients
        # (addVars refuses column=, addMVar takes no coefficients), and addMVar followed by
        # one chgCoeff per entry is slower than this loop.
        cost_list = (self._sense_sign() * column_costs).tolist()
        start_list = column_starts.tolist()
        row_list: list[int] = row_indices.tolist()
        coefficient_list = row_coefficients.tolist()

        for position, cost in enumerate(cost_list):
            begin, end = start_list[position], start_list[position + 1]
            entries = gp.Column(
                coefficient_list[begin:end], [rows[row] for row in row_list[begin:end]]
            )
            self._generated_columns.append(
                self._model.addVar(
                    lb=0.0, ub=GRB.INFINITY, obj=cost, vtype=GRB.CONTINUOUS, column=entries
                )
            )

        self._model.update()
        return first

    # MARK: The solves

    def solve(self, timeout_s: float = math.inf) -> SolverStatus:
        """Solves the master LP.

        The columns this master solver added become continuous again, after an integer
        solve; the user's own variables are left untouched. The solve sets ``TimeLimit``,
        and uses primal simplex while ``Method`` is automatic. An "infeasible or unbounded"
        answer is solved again with ``DualReductions`` at 0, to tell the two apart, within
        what is left of the time limit. The user's values are put back after the solve.

        Args:
            timeout_s: The time limit of the solve, in seconds.

        Returns:
            The solver's status.

        Raises:
            ValueError: When the model stopped being an LP since the master solver was built
                (a variable marked integer, say): it must stay one during a run.
        """
        from gurobipy import GRB

        self._make_generated_columns_continuous()

        # A variable marked integer since would make the solve a MIP, which gives no duals.
        # IsMIP sees the changes not yet updated only after an update.
        self._model.update()

        if self._model.IsMIP or self._model.IsQCP:
            raise ValueError(
                "GurobipyMasterSolver.solve: the model is no longer an LP (an integer, "
                "semi-continuous or semi-integer variable, an SOS, a general or quadratic "
                "constraint, or several objectives or scenarios). It must stay one during a run: "
                "mark variables integer after the last run(), and back to continuous before "
                "running again"
            )

        # With the model's log on, Gurobi logs a "Set parameter" line for each of these
        # parameters, set and put back: up to four lines per solve, among its own.
        with _temporary_parameters(self._model, TimeLimit=max(0.0, timeout_s)):
            # After columns are added the last basis stays primal feasible, so primal simplex
            # resumes from it; a method the user chose is kept.
            if self._model.Params.Method == GRB.METHOD_AUTO:
                with _temporary_parameters(self._model, Method=GRB.METHOD_PRIMAL):
                    return self._optimize()

            return self._optimize()

    def solve_integer(self) -> SolverStatus:
        """Solves the master with the generated columns integer.

        Every column this master solver added becomes integer, those added since the last
        integer solve too, until the next LP solve; the user's own variables are left as
        they are. The solve runs under the user's parameters, so set a time limit on the
        model first. An "infeasible or unbounded" answer is solved again with
        ``DualReductions`` at 0, within what is left of ``TimeLimit``; the user's values of
        both are put back after it.

        Returns:
            The solver's status.
        """
        from gurobipy import GRB

        if self._generated_columns:
            self._model.setAttr(
                GRB.Attr.VType,
                self._generated_columns,
                [GRB.INTEGER] * len(self._generated_columns),
            )
            self._generated_columns_integer = True

        return self._optimize()

    def objective(self) -> float:
        """The value of the last solve; after an integer solve, that of the best
        solution found, or ``math.inf`` when Gurobi has none (``SolCount`` is 0)."""
        if self._model.SolCount == 0:
            return math.inf

        objective: float = self._model.ObjVal
        return self._sense_sign() * objective

    def duals(self) -> FloatArray:
        from gurobipy import GRB

        rows = self._model.getConstrs()

        if not rows:
            return np.zeros(0)

        duals = np.array(self._model.getAttr(GRB.Attr.Pi, rows), dtype=np.float64)
        return self._sense_sign() * duals

    # MARK: The rest of the interface

    def dual_tolerance(self) -> float:
        """Gurobi's ``OptimalityTol``, read from the model."""
        tolerance: float = self._model.Params.OptimalityTol
        return tolerance

    # MARK: Inside

    def _sense_sign(self) -> float:
        """+1 for a minimizing model, -1 for a maximizing one: turns its values into
        ours."""
        from gurobipy import GRB

        return -1.0 if self._model.ModelSense == GRB.MAXIMIZE else 1.0

    def _make_generated_columns_continuous(self) -> None:
        """Makes the generated columns continuous again, after an integer solve."""
        from gurobipy import GRB

        if not self._generated_columns_integer:
            return

        self._model.setAttr(
            GRB.Attr.VType,
            self._generated_columns,
            [GRB.CONTINUOUS] * len(self._generated_columns),
        )
        self._generated_columns_integer = False

    def _optimize(self) -> SolverStatus:
        """Optimizes; an "infeasible or unbounded" answer is solved again without dual
        reductions, to tell the two apart, within what is left of the time limit.

        Raises:
            KeyboardInterrupt: When the solve was interrupted: Gurobi handles Ctrl-C itself, so
                Python does not see it.
        """
        from gurobipy import GRB

        self._model.optimize()
        status = self._model.Status

        if status == GRB.INF_OR_UNBD:
            # The second solve gets what is left of the time limit, not a limit of its own.
            time_left = max(0.0, self._model.Params.TimeLimit - self._model.Runtime)

            with _temporary_parameters(self._model, TimeLimit=time_left, DualReductions=0):
                self._model.optimize()

            status = self._model.Status

        # Either solve may have been interrupted.
        if status == GRB.INTERRUPTED:
            raise KeyboardInterrupt

        return _status(status)
