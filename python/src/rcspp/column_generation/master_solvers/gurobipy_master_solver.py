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

from ..master_solver import MasterSolver
from ..master_solver_support import check_columns
from ..types import (
    ColumnType,
    FloatArray,
    IntArray,
    IntegerParams,
    SolverStatus,
)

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
    continuous, or of the integer solve's type when that solve came last. During a run the
    model is the master solver's: what it holds between two solves must not be relied on.
    Needs gurobipy (``pip install rcspp[gurobipy]``).

    - **Sense:** a maximizing model works too: the master solver negates the costs it adds,
      the objective and the duals, so that the master is seen as a minimization.
    - **An LP:** the model has no integer, semi-continuous or semi-integer variable, SOS or
      general constraint. The integer solve gives the generated columns the requested type;
      the next LP solve makes them continuous again.
    - **Solver options:** an LP solve sets ``TimeLimit`` only, and uses primal simplex while
      ``Method`` is automatic; the integer solve also sets ``Threads``, ``OutputFlag`` and
      ``MIPGap`` from its parameters. Each puts the user's values back after it.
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

        if model.IsMIP:
            raise ValueError(
                "GurobipyMasterSolver: the model must be an LP, without integer, semi-continuous "
                "or semi-integer variables, SOS or general constraints"
            )

        self._model = model

        # The generated columns, in the order they were added.
        self._columns: list[gp.Var] = []

        # The last integer solve gave the generated columns its type.
        self._generated_integer = False

    @property
    def model(self) -> gp.Model:
        """The user's model."""
        return self._model

    # MARK: The columns

    def add_columns(
        self, costs: FloatArray, starts: IntArray, row_indices: IntArray, values: FloatArray
    ) -> int:
        import gurobipy as gp
        from gurobipy import GRB

        # Variables the user added are pending until an update; the new ones come after them.
        self._model.update()
        first: int = self._model.NumVars
        rows = self._model.getConstrs()
        check_columns(costs, row_indices, values, len(rows))

        # Gurobi has no batch call for columns: one variable each.
        cost_list = (self._sense_sign() * costs).tolist()
        start_list = starts.tolist()
        row_list: list[int] = row_indices.tolist()
        value_list = values.tolist()

        for position, cost in enumerate(cost_list):
            begin, end = start_list[position], start_list[position + 1]
            entries = gp.Column(value_list[begin:end], [rows[row] for row in row_list[begin:end]])
            self._columns.append(
                self._model.addVar(
                    lb=0.0, ub=GRB.INFINITY, obj=cost, vtype=GRB.CONTINUOUS, column=entries
                )
            )

        self._model.update()
        return first

    # MARK: The solves

    def solve(self, timeout_s: float = math.inf) -> SolverStatus:
        from gurobipy import GRB

        self._make_generated_continuous()

        with self._solve_options(timeout_s):
            # After columns are added the last basis stays primal feasible, so primal simplex
            # resumes from it; a method the user chose is kept.
            if self._model.Params.Method == GRB.METHOD_AUTO:
                with _temporary_parameters(self._model, Method=GRB.METHOD_PRIMAL):
                    return self._optimize()

            return self._optimize()

    def solve_integer(self, params: IntegerParams = IntegerParams()) -> SolverStatus:
        from gurobipy import GRB

        kind = GRB.BINARY if params.column_type == ColumnType.Binary else GRB.INTEGER

        if self._columns:
            self._model.setAttr(GRB.Attr.VType, self._columns, [kind] * len(self._columns))
            self._generated_integer = True

        with (
            self._solve_options(params.timeout_s, params.threads, params.verbose),
            _temporary_parameters(self._model, MIPGap=params.relative_gap),
        ):
            return self._optimize()

    def objective(self) -> float:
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

    @contextmanager
    def _solve_options(
        self, timeout_s: float, threads: int | None = None, verbose: bool | None = None
    ) -> Generator[None, None, None]:
        """The options a solve sets, for the duration of the solve: the user's values
        come back after it.

        Threads and the log stay the user's when not given.
        """
        parameters: dict[str, Any] = {"TimeLimit": max(0.0, timeout_s)}

        if threads is not None:
            parameters["Threads"] = threads

        if verbose is not None:
            parameters["OutputFlag"] = verbose

        with _temporary_parameters(self._model, **parameters):
            yield

    def _make_generated_continuous(self) -> None:
        """Makes the generated columns continuous again, after an integer solve."""
        from gurobipy import GRB

        if not self._generated_integer:
            return

        self._model.setAttr(GRB.Attr.VType, self._columns, [GRB.CONTINUOUS] * len(self._columns))
        self._generated_integer = False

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
