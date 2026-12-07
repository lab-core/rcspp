#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The master solver over a gurobipy model: small models built as a user would build them
(the cases of the example's test_cpp_column_generation_gurobipy.py, with batches of columns
instead of a master problem).

Skipped without gurobipy or a Gurobi license.
"""

import math
import os
import subprocess
import sys
import threading
import warnings
from typing import Any

import numpy as np
import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from column_generation_fakes import (  # noqa: E402
    ScriptedPricer,
    add_columns,
    make_path,
    master_solver_script,
)

import rcspp.column_generation as layer  # noqa: E402

gp = pytest.importorskip("gurobipy")
GRB = gp.GRB


def has_license() -> bool:
    """Whether Gurobi can build a model on this machine."""
    try:
        gp.Model().dispose()
    except gp.GurobiError:
        return False

    return True


pytestmark = pytest.mark.skipif(not has_license(), reason="Gurobi has no license on this machine")

TOLERANCE = 1e-9


def new_model() -> Any:
    """An empty, quiet Gurobi model."""
    model = gp.Model()
    model.Params.OutputFlag = 0
    return model


def lp_rows(model: Any) -> list[Any]:
    """The rows of the LP most tests use, empty (the columns fill them):

    min x1 + 3 x2 + x3 subject to x1 + x2 = 2, x2 + x3 >= 1, x1 + x3 <= 1.5, x >= 0. Its
    optimum 3.75 is at (1.25, 0.75, 0.25), every row tight, with the duals (1.5, 1.5,
    -0.5).
    """
    return [
        model.addLConstr(gp.LinExpr(), GRB.EQUAL, 2.0),
        model.addLConstr(gp.LinExpr(), GRB.GREATER_EQUAL, 1.0),
        model.addLConstr(gp.LinExpr(), GRB.LESS_EQUAL, 1.5),
    ]


# X1, x2, x3 of the LP, for add_columns.
LP_COLUMNS = [(1.0, [(0, 1.0), (2, 1.0)]), (3.0, [(0, 1.0), (1, 1.0)]), (1.0, [(1, 1.0), (2, 1.0)])]


def one_entry_columns(rows: list[int]) -> list[tuple[float, list[tuple[int, float]]]]:
    """Columns of cost 1, each with a coefficient 1 in its row, for add_columns."""
    return [(1.0, [(row, 1.0)]) for row in rows]


def variable(solver: Any, index: int) -> Any:
    """The variable at ``index`` in the master solver's model (the master solver updates
    the model after adding columns)."""
    return solver.model.getVars()[index]


def lp_solver(model: Any = None) -> Any:
    """A master solver over the LP's rows, with its columns added."""
    model = model if model is not None else new_model()
    solver = layer.GurobipyMasterSolver(model, lp_rows(model))
    add_columns(solver, LP_COLUMNS)
    return solver


def test_the_rows_of_the_model() -> None:
    # Only the rows given, in their order: x = 2 and x <= 1.5. The user covers the third,
    # x >= 1, with a variable of their own at cost 1.
    model = new_model()
    rows = lp_rows(model)
    model.addVar(obj=1.0, column=gp.Column([1.0], [rows[1]]))
    solver = layer.GurobipyMasterSolver(model, [rows[2], rows[0]])
    assert solver.model is model

    # A column entering master row 1 enters the model's row 0.
    assert add_columns(solver, [(1.0, [(1, 1.0)])]) == 1
    assert model.getCoeff(rows[0], variable(solver, 1)) == 1.0
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(3.0, abs=TOLERANCE)
    assert solver.duals().tolist() == pytest.approx([0.0, 1.0], abs=TOLERANCE)


def test_a_master_with_no_row() -> None:
    solver = layer.GurobipyMasterSolver(new_model())
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.duals().tolist() == []


def test_every_constraint_by_default() -> None:
    model = new_model()
    lp_rows(model)
    solver = layer.GurobipyMasterSolver(model)
    add_columns(solver, LP_COLUMNS)
    assert solver.solve() == layer.SolverStatus.Optimal
    assert len(solver.duals()) == 3


def test_passes_the_master_solver_script() -> None:
    model = new_model()
    lp_rows(model)
    master_solver_script(layer.GurobipyMasterSolver(model))

    maximizing = new_model()
    lp_rows(maximizing)
    maximizing.ModelSense = GRB.MAXIMIZE
    master_solver_script(layer.GurobipyMasterSolver(maximizing))


def test_a_master_problem_over_the_master_solver() -> None:
    # The LP's rows, then a fleet row "at most 3 routes", empty.
    model = new_model()
    lp_rows(model)
    model.addLConstr(gp.LinExpr(), GRB.LESS_EQUAL, 3.0)
    solver = layer.GurobipyMasterSolver(model)
    master = layer.MasterProblem(solver)
    pricer = master.add_pricer(ScriptedPricer())
    master.add_columns(
        pricer,
        [
            make_path(1.0, [(0, 1.0), (2, 1.0)], 0.0),
            make_path(3.0, [(0, 1.0), (1, 1.0)], 0.0),
            make_path(1.0, [(1, 1.0), (2, 1.0)], 0.0),
        ],
    )
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(3.75, abs=TOLERANCE)
    assert solver.duals().tolist() == pytest.approx([1.5, 1.5, -0.5, 0.0], abs=TOLERANCE)

    # x4 covers the first two rows at cost 0.5, listing the first one twice (0.25 + 0.75),
    # next to the fleet row, its pricer's convexity row; the sum is what the model holds.
    convexity = master.add_pricer(ScriptedPricer(), layer.ConvexityRow(existing_row=3))
    assert master.pricers[convexity].convexity_row == 3

    with warnings.catch_warnings():
        warnings.simplefilter("ignore", RuntimeWarning)
        master.add_columns(convexity, [make_path(0.5, [(0, 0.25), (1, 1.0), (0, 0.75)], 0.0)])

    model.update()
    rows = model.getConstrs()
    assert model.getCoeff(rows[0], variable(solver, 3)) == 1.0
    assert model.getCoeff(rows[3], variable(solver, 3)) == 1.0
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(1.0, abs=TOLERANCE)


def test_a_maximizing_model_is_seen_as_a_minimization() -> None:
    model = new_model()
    model.ModelSense = GRB.MAXIMIZE
    solver = lp_solver(model)

    assert solver.solve() == layer.SolverStatus.Optimal

    # Gurobi maximizes the negated costs; the master solver reports the minimization.
    assert variable(solver, 1).Obj == pytest.approx(-3.0, abs=TOLERANCE)
    assert model.ObjVal == pytest.approx(-3.75, abs=TOLERANCE)
    assert solver.objective() == pytest.approx(3.75, abs=TOLERANCE)
    assert solver.duals().tolist() == pytest.approx([1.5, 1.5, -0.5], abs=TOLERANCE)


def test_infeasible_and_unbounded_are_told_apart() -> None:
    # x >= 2 and x <= 1.
    model = new_model()
    rows = [
        model.addLConstr(gp.LinExpr(), GRB.GREATER_EQUAL, 2.0),
        model.addLConstr(gp.LinExpr(), GRB.LESS_EQUAL, 1.0),
    ]
    infeasible = layer.GurobipyMasterSolver(model, rows)
    add_columns(infeasible, [(1.0, [(0, 1.0), (1, 1.0)])])
    assert infeasible.solve() == layer.SolverStatus.Infeasible

    # min -y with y >= 1 only.
    unbounded_model = new_model()
    unbounded = layer.GurobipyMasterSolver(
        unbounded_model, [unbounded_model.addLConstr(gp.LinExpr(), GRB.GREATER_EQUAL, 1.0)]
    )
    add_columns(unbounded, [(-1.0, [(0, 1.0)])])
    assert unbounded.solve() == layer.SolverStatus.Unbounded

    # The re-solve that tells them apart leaves the user's setting as it was.
    assert model.Params.DualReductions == 1
    assert unbounded_model.Params.DualReductions == 1


class ScriptedSolves:
    """A Gurobi model whose solves end with the statuses given, one per solve, and take
    the run times given (the real ones by default); records the time limit of each
    solve."""

    def __init__(
        self, model: Any, statuses: list[int], runtimes: list[float] | None = None
    ) -> None:
        self._model = model
        self._statuses = statuses
        self._runtimes = runtimes
        self.time_limits: list[float] = []

    def __getattr__(self, name: str) -> Any:
        return getattr(self._model, name)

    @property
    def solves(self) -> int:
        return len(self.time_limits)

    def optimize(self) -> None:
        self.time_limits.append(self._model.Params.TimeLimit)
        self._model.optimize()

    @property
    def Status(self) -> int:  # noqa: N802  # Gurobi's name
        return self._statuses[self.solves - 1]

    @property
    def Runtime(self) -> float:  # noqa: N802  # Gurobi's name
        if self._runtimes is None:
            runtime: float = self._model.Runtime
            return runtime

        return self._runtimes[self.solves - 1]


def test_the_second_solve_gets_the_time_the_first_left() -> None:
    # The solve that tells "infeasible or unbounded" apart, after a first one of 4 seconds.
    model = new_model()
    lp_rows(model)
    scripted = ScriptedSolves(model, [GRB.INF_OR_UNBD, GRB.OPTIMAL], runtimes=[4.0, 1.0])
    solver = layer.GurobipyMasterSolver(scripted)  # type: ignore[arg-type]

    assert solver.solve(10.0) == layer.SolverStatus.Optimal
    assert scripted.time_limits == [10.0, 6.0]
    assert model.Params.TimeLimit == math.inf


def test_zero_time_left_is_a_time_limit() -> None:
    solver = lp_solver()
    assert solver.solve(0.0) == layer.SolverStatus.TimeLimit

    # A negative time left is no time either.
    assert solver.solve(-1.0) == layer.SolverStatus.TimeLimit


def test_the_user_options_come_back_after_each_solve() -> None:
    model = new_model()
    model.Params.TimeLimit = 50.0
    model.Params.Threads = 3
    model.Params.MIPGap = 0.2
    solver = lp_solver(model)

    assert solver.solve(100.0) == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(3.75, abs=TOLERANCE)  # outlives the options
    assert model.Params.TimeLimit == 50.0
    assert model.Params.Threads == 3
    assert model.Params.Method == GRB.METHOD_AUTO
    assert model.Params.OutputFlag == 0

    integer = layer.IntegerParams(timeout_s=100.0, threads=1)
    assert solver.solve_integer(integer) == layer.SolverStatus.Optimal
    assert model.Params.MIPGap == 0.2
    assert model.Params.Threads == 3

    # No time limit of the solve is an infinite one, and the user's comes back.
    assert solver.solve() == layer.SolverStatus.Optimal
    assert model.Params.TimeLimit == 50.0


def test_the_user_model_is_restored_after_a_run() -> None:
    model = new_model()
    rows = lp_rows(model)
    integer = model.addVar(0.0, 5.0, 10.0, GRB.INTEGER)
    model.update()
    model.chgCoeff(rows[1], integer, 1.0)
    solver = layer.GurobipyMasterSolver(model, rows)

    # The user's variable is the model's first: x1 comes after it.
    x1 = add_columns(solver, LP_COLUMNS)
    assert x1 == 1
    assert solver.solve() == layer.SolverStatus.Optimal
    assert integer.VType == GRB.CONTINUOUS

    solver.restore_user_model()

    # The last solve's values can still be read; Gurobi applies the types at the next update.
    assert variable(solver, x1).X == pytest.approx(1.25, abs=TOLERANCE)
    model.update()

    # The user's type is back; the generated columns stay, continuous.
    assert integer.VType == GRB.INTEGER
    assert variable(solver, x1).VType == GRB.CONTINUOUS
    model.optimize()  # the user's own solve is a MIP again
    assert model.IsMIP == 1

    # A further LP solve relaxes it again.
    assert solver.solve() == layer.SolverStatus.Optimal
    assert integer.VType == GRB.CONTINUOUS


def test_a_method_the_user_chose_is_kept() -> None:
    model = new_model()
    model.Params.Method = GRB.METHOD_BARRIER
    solver = lp_solver(model)

    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(3.75, abs=1e-6)
    assert model.Params.Method == GRB.METHOD_BARRIER


def test_resolves_from_the_last_basis_after_adding_a_column() -> None:
    model = new_model()
    solver = lp_solver(model)
    assert solver.solve() == layer.SolverStatus.Optimal

    # x4 covers the first two rows at cost 0.5: reduced cost 0.5 - 1.5 - 1.5 < 0.
    add_columns(solver, [(0.5, [(0, 1.0), (1, 1.0)])])
    assert solver.solve() == layer.SolverStatus.Optimal

    assert solver.objective() == pytest.approx(1.0, abs=TOLERANCE)
    assert model.IterCount <= 3.0


def test_integrality_is_relaxed_then_restored() -> None:
    model = new_model()
    rows = lp_rows(model)

    # The user's own variables: an integer one in the `>=` row, a binary one in no row.
    integer = model.addVar(0.0, 5.0, 10.0, GRB.INTEGER)
    binary = model.addVar(0.0, 1.0, 0.0, GRB.BINARY)
    model.update()
    model.chgCoeff(rows[1], integer, 1.0)
    solver = layer.GurobipyMasterSolver(model, rows)
    add_columns(solver, LP_COLUMNS)

    # LP: everything continuous, same optimum (the integer variable costs too much).
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(3.75, abs=TOLERANCE)
    assert integer.VType == GRB.CONTINUOUS
    assert binary.VType == GRB.CONTINUOUS
    assert variable(solver, 0).VType == GRB.CONTINUOUS

    # MIP: the user's types come back, the columns are integer; x1 = x2 = 1 costs 4.
    assert solver.solve_integer() == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(4.0, abs=1e-6)
    assert integer.VType == GRB.INTEGER
    assert binary.VType == GRB.BINARY
    assert variable(solver, 0).VType == GRB.INTEGER

    binary_params = layer.IntegerParams(column_type=layer.ColumnType.Binary)
    assert solver.solve_integer(binary_params) == layer.SolverStatus.Optimal
    assert variable(solver, 2).VType == GRB.BINARY

    # And the next LP solve relaxes everything again.
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(3.75, abs=TOLERANCE)
    assert integer.VType == GRB.CONTINUOUS
    assert variable(solver, 2).VType == GRB.CONTINUOUS


def test_a_relaxed_binary_stays_within_zero_and_one() -> None:
    # A binary of the user's, in no row and worth 1. Gurobi stores an upper bound of 1 when a
    # binary is created, but keeps one set later: once continuous, the variable would make the
    # LP unbounded.
    model = new_model()
    binary = model.addVar(0.0, 1.0, -1.0, GRB.BINARY)
    model.update()
    binary.UB = GRB.INFINITY
    solver = lp_solver(model)

    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(3.75 - 1.0, abs=TOLERANCE)

    # Its own bounds come back with its type.
    solver.restore_user_model()
    model.update()
    assert binary.UB == math.inf  # gurobipy reads Gurobi's infinity as inf
    assert binary.VType == GRB.BINARY


def test_the_tolerance_comes_from_the_model() -> None:
    model = new_model()
    model.Params.OptimalityTol = 1e-7
    assert layer.GurobipyMasterSolver(model, lp_rows(model)).dual_tolerance() == 1e-7
    assert layer.GurobipyMasterSolver(new_model()).dual_tolerance() == 1e-6


def test_a_variable_the_user_adds_during_the_run_is_relaxed_too() -> None:
    model = new_model()
    rows = lp_rows(model)
    solver = layer.GurobipyMasterSolver(model, rows)
    add_columns(solver, LP_COLUMNS)
    assert solver.solve() == layer.SolverStatus.Optimal

    # An integer variable of the user's, added between two LP solves: in the `>=` row, too
    # dear to be used.
    integer = model.addVar(0.0, 5.0, 10.0, GRB.INTEGER, column=gp.Column([1.0], [rows[1]]))

    # Still an LP solve, with duals.
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.duals()[0] == pytest.approx(1.5, abs=TOLERANCE)
    assert integer.VType == GRB.CONTINUOUS

    # The integer solve gives the user's type back.
    assert solver.solve_integer() == layer.SolverStatus.Optimal
    assert integer.VType == GRB.INTEGER


def test_a_refused_batch_adds_no_column() -> None:
    model = new_model()
    solver = layer.GurobipyMasterSolver(model, lp_rows(model))

    # The second column is refused: it enters a row that does not exist, or has a cost that is
    # not finite.
    with pytest.raises(IndexError, match="row that does not exist"):
        add_columns(solver, one_entry_columns([0, 7]))

    with pytest.raises(ValueError, match="not finite"):
        add_columns(solver, [(1.0, [(0, 1.0)]), (math.nan, [(1, 1.0)])])

    model.update()
    assert model.NumVars == 0
    assert add_columns(solver, one_entry_columns([0, 1])) == 0
    assert model.NumVars == 2


def test_the_costs_and_entries_of_the_columns_reach_the_model() -> None:
    # A variable of the user's comes first: the columns follow it.
    model = new_model()
    rows = lp_rows(model)
    model.addVar(obj=7.0)
    solver = layer.GurobipyMasterSolver(model, rows)
    assert add_columns(solver, [(2.5, [(2, 0.5), (0, 2.0)]), (-1.0, [(1, 1.5)])]) == 1
    model.update()

    first, second = variable(solver, 1), variable(solver, 2)
    assert (first.LB, first.UB, first.Obj) == (0.0, math.inf, 2.5)
    assert (second.LB, second.UB, second.Obj) == (0.0, math.inf, -1.0)
    rows = model.getConstrs()
    assert model.getCoeff(rows[2], first) == 0.5 and model.getCoeff(rows[0], first) == 2.0
    assert model.getCoeff(rows[1], second) == 1.5 and model.getCoeff(rows[0], second) == 0.0


# MARK: Importing


def test_importing_the_layer_loads_no_gurobipy() -> None:
    # A new process: this one has loaded it already.
    code = (
        "import sys, rcspp.column_generation as layer;"
        "layer.GurobipyMasterSolver;"
        "print('gurobipy' in sys.modules)"
    )
    loaded = subprocess.run(
        [sys.executable, "-c", code],
        capture_output=True,
        text=True,
        check=True,
        env={**os.environ, "PYTHONPATH": os.pathsep.join(sys.path)},
    )
    assert loaded.stdout.strip() == "False"


def test_a_master_solver_without_gurobipy_names_the_extra(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    monkeypatch.setitem(sys.modules, "gurobipy", None)  # as if it were not installed

    with pytest.raises(ImportError, match=r"pip install rcspp\[gurobipy\]"):
        layer.GurobipyMasterSolver(object())  # type: ignore[arg-type]


def test_an_interrupted_solve_raises_keyboard_interrupt_and_puts_the_options_back() -> None:
    # An assignment LP that primal simplex needs a few seconds for. Gurobi answers an
    # interruption (Ctrl-C, or terminate from another thread) with a status, not an exception.
    size = 600
    model = new_model()
    model.Params.Presolve = 0
    x = model.addMVar((size, size), obj=np.random.default_rng(0).random((size, size)))
    model.addConstr(x.sum(axis=0) == 1)
    model.addConstr(x.sum(axis=1) == 1)
    solver = layer.GurobipyMasterSolver(model)

    # From the start and often, whatever the speed of the machine: a call before the solve
    # starts may be lost, and the solve lasts far longer than the interval.
    done = threading.Event()

    def terminate() -> None:
        while not done.is_set():
            model.terminate()
            done.wait(0.01)

    terminator = threading.Thread(target=terminate)
    terminator.start()

    try:
        with pytest.raises(KeyboardInterrupt):
            solver.solve(60.0)
    finally:
        done.set()
        terminator.join()

    assert model.Status == GRB.INTERRUPTED
    assert model.Params.TimeLimit == math.inf and model.Params.Threads == 0
    assert model.Params.Method == GRB.METHOD_AUTO


def test_an_interrupted_second_solve_raises_keyboard_interrupt() -> None:
    # The solve that tells "infeasible or unbounded" apart is interrupted too.
    model = new_model()
    lp_rows(model)
    scripted = ScriptedSolves(model, [GRB.INF_OR_UNBD, GRB.INTERRUPTED])
    solver = layer.GurobipyMasterSolver(scripted)  # type: ignore[arg-type]

    with pytest.raises(KeyboardInterrupt):
        solver.solve()

    assert scripted.solves == 2
    assert model.Params.DualReductions == 1 and model.Params.TimeLimit == math.inf
