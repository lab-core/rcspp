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
from typing import Any

import numpy as np
import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from column_generation_fakes import (  # noqa: E402
    MALFORMED_BATCHES,
    ScriptedPricer,
    add_columns,
    add_malformed_batch,
    make_columns,
    make_path,
    master_solver_script,
    offering_once,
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
    lp_rows(model)
    solver = layer.GurobipyMasterSolver(model)
    add_columns(solver, LP_COLUMNS)
    return solver


def test_the_rows_are_the_models() -> None:
    # A column entering row 2 enters the model's row 2, and every row has a dual.
    model = new_model()
    rows = lp_rows(model)
    solver = layer.GurobipyMasterSolver(model)
    assert solver.model is model

    assert add_columns(solver, LP_COLUMNS) == 0
    assert model.getCoeff(rows[2], variable(solver, 2)) == 1.0
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.duals().tolist() == pytest.approx([1.5, 1.5, -0.5], abs=TOLERANCE)


def test_a_model_that_is_not_an_lp_is_refused() -> None:
    def integer(model: Any) -> None:
        model.addVar(vtype=GRB.INTEGER)

    def semi_continuous(model: Any) -> None:
        model.addVar(lb=1.0, ub=2.0, vtype=GRB.SEMICONT)

    def special_ordered_set(model: Any) -> None:
        model.addSOS(GRB.SOS_TYPE1, [model.addVar(), model.addVar()])

    def general_constraint(model: Any) -> None:
        model.addGenConstrAbs(model.addVar(), model.addVar(lb=-1.0))

    def quadratic_constraint(model: Any) -> None:
        # Gurobi gives no duals for it without QCPDual.
        x = model.addVar()
        model.addQConstr(x * x <= 4.0)

    def several_objectives(model: Any) -> None:
        x = model.addVar()
        model.setObjectiveN(x, 0)
        model.setObjectiveN(-x, 1)

    def scenarios(model: Any) -> None:
        model.NumScenarios = 2

    builds = [
        integer,
        semi_continuous,
        special_ordered_set,
        general_constraint,
        quadratic_constraint,
        several_objectives,
        scenarios,
    ]

    for build in builds:
        model = new_model()
        build(model)

        with pytest.raises(ValueError, match="must be an LP"):
            layer.GurobipyMasterSolver(model)

    # A continuous variable of the user's is welcome, and so is a quadratic objective, whose
    # duals Gurobi gives.
    model = new_model()
    x = model.addVar(vtype=GRB.CONTINUOUS)
    model.setObjective(x * x)
    layer.GurobipyMasterSolver(model)


def test_a_quadratic_constraint_added_between_runs_is_refused() -> None:
    model = new_model()
    solver = layer.GurobipyMasterSolver(model)
    x = model.addVar()
    model.addQConstr(x * x <= 4.0)

    with pytest.raises(ValueError, match="no longer an LP"):
        solver.solve()


@pytest.mark.parametrize("marked", ["the user's", "a generated one"])
def test_a_variable_marked_integer_between_runs_is_refused_until_continuous(marked: str) -> None:
    # The LP, its three columns the user's, and a column the pricer offers.
    model = new_model()
    rows = lp_rows(model)
    model.addVar(obj=1.0, column=gp.Column([1.0, 1.0], [rows[0], rows[2]]))
    model.addVar(obj=3.0, column=gp.Column([1.0, 1.0], [rows[0], rows[1]]))
    model.addVar(obj=1.0, column=gp.Column([1.0, 1.0], [rows[1], rows[2]]))
    loop = layer.ColumnGeneration(model)
    loop.add_pricer(offering_once(make_columns([make_path(0.5, [(0, 1.0), (1, 1.0)], 0.0)])))
    assert loop.run().status == layer.ColumnGenerationStatus.Optimal

    # Marked integer, without an update, the variable would make the LP solve a MIP, without
    # duals.
    index = 1 if marked == "the user's" else loop.columns[0].column_id
    model.getVars()[index].VType = GRB.INTEGER

    with pytest.raises(ValueError, match="mark variables integer after the last run"):
        loop.run()

    model.getVars()[index].VType = GRB.CONTINUOUS
    assert loop.run().status == layer.ColumnGenerationStatus.Optimal


def test_a_master_with_no_row() -> None:
    solver = layer.GurobipyMasterSolver(new_model())
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.duals().tolist() == []


@pytest.mark.parametrize(("starts", "row_indices", "values", "message"), MALFORMED_BATCHES)
def test_a_batch_whose_arrays_do_not_fit_adds_nothing(
    starts: list[int], row_indices: list[int], values: list[float], message: str
) -> None:
    solver = lp_solver()

    with pytest.raises(ValueError, match=message):
        add_malformed_batch(solver, starts, row_indices, values)

    solver.model.update()
    assert solver.model.NumVars == 3
    assert add_columns(solver, one_entry_columns([1])) == 3


def test_passes_the_master_solver_script() -> None:
    model = new_model()
    lp_rows(model)
    master_solver_script(layer.GurobipyMasterSolver(model))

    maximizing = new_model()
    lp_rows(maximizing)
    maximizing.ModelSense = GRB.MAXIMIZE
    master_solver_script(layer.GurobipyMasterSolver(maximizing))


def test_a_run_over_the_master_solver() -> None:
    # The LP's rows and its columns, then a fleet row "at most 3 routes", empty.
    model = new_model()
    lp_rows(model)
    model.addLConstr(gp.LinExpr(), GRB.LESS_EQUAL, 3.0)
    solver = layer.GurobipyMasterSolver(model)
    add_columns(solver, LP_COLUMNS)

    # x4 covers the first two rows at cost 0.5, listing the first one twice (0.25 + 0.75),
    # next to the fleet row, its pricer's convexity row; the sum is what the model holds.
    x4 = make_path(0.5, [(0, 0.25), (1, 1.0), (0, 0.75)], 0.0)
    loop = layer.ColumnGeneration(solver)
    loop.add_pricer(offering_once(make_columns([x4])), 3)
    result = loop.run()

    assert result.status == layer.ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(1.0, abs=TOLERANCE)
    (column,) = loop.columns
    rows = model.getConstrs()
    assert column.column_id == 3
    assert model.getCoeff(rows[0], variable(solver, 3)) == 1.0
    assert model.getCoeff(rows[3], variable(solver, 3)) == 1.0


def test_the_loop_takes_the_model_as_is() -> None:
    # The LP, built by the user in gurobipy.
    model = new_model()
    rows = lp_rows(model)
    model.addVar(obj=1.0, column=gp.Column([1.0, 1.0], [rows[0], rows[2]]))
    model.addVar(obj=3.0, column=gp.Column([1.0, 1.0], [rows[0], rows[1]]))
    model.addVar(obj=1.0, column=gp.Column([1.0, 1.0], [rows[1], rows[2]]))

    loop = layer.ColumnGeneration(model)
    loop.add_pricer(ScriptedPricer())
    result = loop.run()
    assert result.status == layer.ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(3.75, abs=TOLERANCE)

    # The master solver built over it, with the last LP's duals.
    solver = loop.master_solver
    assert isinstance(solver, layer.GurobipyMasterSolver) and solver.model is model
    assert solver.duals().tolist() == pytest.approx([row.Pi for row in rows], abs=TOLERANCE)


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
    model.addLConstr(gp.LinExpr(), GRB.GREATER_EQUAL, 2.0)
    model.addLConstr(gp.LinExpr(), GRB.LESS_EQUAL, 1.0)
    infeasible = layer.GurobipyMasterSolver(model)
    add_columns(infeasible, [(1.0, [(0, 1.0), (1, 1.0)])])
    assert infeasible.solve() == layer.SolverStatus.Infeasible

    # min -y with y >= 1 only.
    unbounded_model = new_model()
    unbounded_model.addLConstr(gp.LinExpr(), GRB.GREATER_EQUAL, 1.0)
    unbounded = layer.GurobipyMasterSolver(unbounded_model)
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

    # The integer solve sets nothing.
    assert solver.solve_integer() == layer.SolverStatus.Optimal
    assert model.Params.TimeLimit == 50.0
    assert model.Params.MIPGap == 0.2
    assert model.Params.Threads == 3

    # No time limit of the solve is an infinite one, and the user's comes back.
    assert solver.solve() == layer.SolverStatus.Optimal
    assert model.Params.TimeLimit == 50.0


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


def test_the_integer_solve_makes_the_columns_integer_until_the_next_lp_solve() -> None:
    model = new_model()
    solver = lp_solver(model)

    # MIP: the columns are integer; x1 = x2 = 1 costs 4.
    assert solver.solve_integer() == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(4.0, abs=1e-6)
    assert {variable(solver, index).VType for index in range(3)} == {GRB.INTEGER}

    # The next LP solve makes them continuous again.
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.objective() == pytest.approx(3.75, abs=TOLERANCE)
    assert set(model.getAttr(GRB.Attr.VType, model.getVars())) == {GRB.CONTINUOUS}


def test_an_integer_solve_stopped_by_its_time_limit_gives_its_best_solution() -> None:
    # A random cover MIP, its columns generated ones, every row covered at least once:
    # stopped at once, it has no solution, +inf, the minimum over nothing; after 0.2 s, a
    # solution.
    rows, columns, rows_per_column = 300, 6000, 8
    rng = np.random.default_rng(1)
    model = new_model()

    for _ in range(rows):
        model.addLConstr(gp.LinExpr(), GRB.GREATER_EQUAL, 1.0)

    solver = layer.GurobipyMasterSolver(model)
    solver.add_columns(
        1.0 + 100.0 * rng.random(columns),
        np.arange(0, columns * rows_per_column + 1, rows_per_column, dtype=np.int64),
        np.concatenate(
            [rng.choice(rows, rows_per_column, replace=False) for _ in range(columns)]
        ).astype(np.int64),
        np.ones(columns * rows_per_column),
    )

    model.Params.TimeLimit = 0.0
    assert solver.solve_integer() == layer.SolverStatus.TimeLimit
    assert solver.objective() == math.inf

    model.Params.TimeLimit = 0.2
    assert solver.solve_integer() == layer.SolverStatus.TimeLimit
    assert solver.objective() == pytest.approx(model.ObjVal)


def test_the_tolerance_comes_from_the_model() -> None:
    model = new_model()
    model.Params.OptimalityTol = 1e-7
    assert layer.GurobipyMasterSolver(model).dual_tolerance() == 1e-7
    assert layer.GurobipyMasterSolver(new_model()).dual_tolerance() == 1e-6


def test_a_refused_batch_adds_no_column() -> None:
    model = new_model()
    lp_rows(model)
    solver = layer.GurobipyMasterSolver(model)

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
    lp_rows(model)
    model.addVar(obj=7.0)
    solver = layer.GurobipyMasterSolver(model)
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
