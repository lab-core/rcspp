#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Pure-Python column generation end to end, with the values of the C++ end-to-end tests
(examples/column_generation/tests/cpp/test_column_generation_end_to_end.hpp).

The master is a model the user built for their LP solver; each kind of model is a
UserModel, and every test runs over each of them. A solver missing from this machine is
skipped.
"""

import _thread
import importlib.util
import math
import os
import sys
import threading
from collections.abc import Callable
from typing import Any, Protocol

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from column_generation_fakes import ScriptedPricer, add_columns  # noqa: E402

from rcspp import presets  # noqa: E402
from rcspp._core.graph import AlgorithmParams  # noqa: E402
from rcspp.column_generation import (  # noqa: E402
    ColumnGeneration,
    ColumnGenerationParams,
    ColumnGenerationResult,
    ColumnGenerationStatus,
    GraphPricer,
    GurobipyMasterSolver,
    HighspyMasterSolver,
    IterationInfo,
    MasterSolver,
    Pricer,
    PricingRequest,
    PricingResult,
    PricingStage,
    SolverStatus,
    StabilizationContext,
)
from rcspp.column_generation.types import FloatArray  # noqa: E402
from rcspp.graph import ResourceGraph  # noqa: E402

# Accuracy of the values checked: within what LP solvers return.
TOLERANCE = 1e-6


# MARK: The instances


class Toy:
    """Three customers of demands 4, 5 and 6, each visited exactly once by vehicles of
    capacity 11, so a route serves one or two of them: {1}, {2}, {3}, {1, 2}, {1, 3},
    {2, 3}.

    From the depot to any customer is 10; customers 1 and 2 are 4 apart, 1 and 3 are 5,
    2 and 3 are 6. The LP optimum 37.5 takes half of each two-customer route; its duals
    (11.5, 12.5, 13.5) are unique. The best plan serves {1, 2} and {3}, at 24 + 20 = 44.
    """

    customers = 3
    capacity = 11.0
    demands = [4.0, 5.0, 6.0]
    distances = [
        [0.0, 10.0, 10.0, 10.0],
        [10.0, 0.0, 4.0, 5.0],
        [10.0, 4.0, 0.0, 6.0],
        [10.0, 5.0, 6.0, 0.0],
    ]
    served = [[0], [1], [2], [0, 1], [0, 2], [1, 2]]
    route_costs = [20.0, 20.0, 20.0, 24.0, 25.0, 26.0]
    lp = 37.5
    duals = [11.5, 12.5, 13.5]
    lp_values = [0.0, 0.0, 0.0, 0.5, 0.5, 0.5]
    best_plan = 44.0
    best_plan_values = [0.0, 0.0, 1.0, 1.0, 0.0, 0.0]

    @classmethod
    def routes(cls) -> list[tuple[float, list[tuple[int, float]]]]:
        """Every route, in the order above, for add_columns: they get the indices 0 to
        5."""
        return [
            (cost, [(customer, 1.0) for customer in served])
            for cost, served in zip(cls.route_costs, cls.served, strict=True)
        ]


class FourCustomers:
    """Four customers whose LP optimum, 40, needs routes that visit each customer at most
    once: with capacity 10 and demands of 3, a route could serve a customer twice, and the
    LP drop to 37."""

    capacity = 10.0
    demands = [3.0, 3.0, 5.0, 2.0]
    distances = [
        [0.0, 8.0, 5.0, 6.0, 7.0],
        [8.0, 0.0, 4.0, 10.0, 15.0],
        [5.0, 4.0, 0.0, 6.0, 12.0],
        [6.0, 10.0, 6.0, 0.0, 10.0],
        [7.0, 15.0, 12.0, 10.0, 0.0],
    ]
    lp = 40.0


def routing_graph(
    capacity: float, demands: list[float], distances: list[list[float]]
) -> ResourceGraph:
    """Vehicle routes as a pricing graph.

    The depot is the source 0 and the sink n + 1, the customers are the nodes 1 to n.
    Resources: the cost, the load (at most `capacity`) and the customers visited, so that a
    route visits each one at most once. An arc into customer j covers master row j - 1.
    """
    customers = len(demands)
    sink = customers + 1
    graph = ResourceGraph()
    presets.add_cost_resource(graph)
    presets.add_capacity_resource(graph, "real", capacity)
    presets.add_elementary_resource(graph, "bitset", range(sink + 1))
    graph.add_node(0, source=True)

    for customer in range(1, customers + 1):
        graph.add_node(customer)

    graph.add_node(sink, sink=True)

    for origin in range(customers + 1):
        for destination in range(1, sink + 1):
            place = 0 if destination == sink else destination  # the sink is the depot again

            if place == origin:
                continue  # no loop, and no empty route

            distance = distances[origin][place]
            demand = 0.0 if destination == sink else demands[destination - 1]
            rows = [] if destination == sink else [(destination - 1, 1.0)]

            # The visited set ignores its arc value: it reads the arc's endpoints.
            graph.add_arc((distance, demand, set[int]()), origin, destination, distance, rows)

    return graph


# MARK: The users' models


class UserModel(Protocol):
    """A master the user built in their LP solver: rows first, then its master solver."""

    def add_row(
        self, lower: float, upper: float, name: str, start_cost: float | None = None
    ) -> None:
        """A row the user builds, for the columns to fill; with `start_cost`, a variable
        of the user's covers it at that cost, so that the first LP is feasible."""
        ...

    def solver(self) -> MasterSolver:
        """The master solver over the rows added."""
        ...

    def column_values(self, count: int) -> list[float]:
        """The values of the model's first `count` variables in the last solve: the
        generated columns when the model has no variable of its own."""
        ...


class HighspyModel:
    """The user's rows in a highspy model, which HighspyMasterSolver works on."""

    def __init__(self) -> None:
        import highspy

        self.model = highspy.Highs()  # type: ignore[no-untyped-call]
        self.model.setOptionValue("output_flag", False)
        self._solver: HighspyMasterSolver | None = None

    def add_row(
        self, lower: float, upper: float, name: str, start_cost: float | None = None
    ) -> None:
        assert self._solver is None, "rows come before the master solver"
        self.model.addRow(lower, upper, 0, [], [])
        row = self.model.getNumRow() - 1
        self.model.passRowName(row, name)

        if start_cost is not None:
            self.model.addCol(start_cost, 0.0, math.inf, 1, [row], [1.0])

    def solver(self) -> HighspyMasterSolver:
        if self._solver is None:
            self._solver = HighspyMasterSolver(self.model)

        return self._solver

    def column_values(self, count: int) -> list[float]:
        return list(self.model.getSolution().col_value[:count])


class GurobipyModel:
    """The user's rows in a gurobipy model, which GurobipyMasterSolver works on."""

    def __init__(self) -> None:
        import gurobipy

        self.model = gurobipy.Model()
        self.model.Params.OutputFlag = 0
        self._solver: GurobipyMasterSolver | None = None

    def add_row(
        self, lower: float, upper: float, name: str, start_cost: float | None = None
    ) -> None:
        import gurobipy

        assert self._solver is None, "rows come before the master solver"
        expression = gurobipy.LinExpr()

        if start_cost is not None:
            expression += self.model.addVar(obj=start_cost)

        if lower == upper:
            self.model.addLConstr(expression, gurobipy.GRB.EQUAL, lower, name)
        elif math.isinf(upper):
            self.model.addLConstr(expression, gurobipy.GRB.GREATER_EQUAL, lower, name)
        else:
            self.model.addLConstr(expression, gurobipy.GRB.LESS_EQUAL, upper, name)

    def solver(self) -> GurobipyMasterSolver:
        if self._solver is None:
            self._solver = GurobipyMasterSolver(self.model)

        return self._solver

    def column_values(self, count: int) -> list[float]:
        return [float(variable.X) for variable in self.model.getVars()[:count]]


def has_highspy() -> bool:
    """Whether highspy is installed."""
    return importlib.util.find_spec("highspy") is not None


def has_gurobi_license() -> bool:
    """Whether gurobipy is installed and Gurobi can build a model on this machine."""
    if importlib.util.find_spec("gurobipy") is None:
        return False

    import gurobipy

    try:
        gurobipy.Model().dispose()
    except gurobipy.GurobiError:
        return False

    return True


needs_highspy = pytest.mark.skipif(not has_highspy(), reason="highspy is not installed")
needs_gurobi = pytest.mark.skipif(
    not has_gurobi_license(), reason="gurobipy not installed, or no Gurobi license"
)


@pytest.fixture(
    params=[
        pytest.param(HighspyModel, marks=needs_highspy, id="highspy"),
        pytest.param(GurobipyModel, marks=needs_gurobi, id="gurobipy"),
    ]
)
def make_model(request: pytest.FixtureRequest) -> Callable[[], UserModel]:
    """Makes a new, empty user model of one kind."""
    model_type: Callable[[], UserModel] = request.param
    return model_type


# MARK: Helpers


# The cost of the user's own variable that serves a customer before any route does.
START_COST = 1000.0


def add_customer_rows(model: UserModel, customers: int, start_cost: float | None = None) -> None:
    """The user's rows "customer i is visited once", one per customer; with
    `start_cost`, each served at first by a variable of the user's at that cost."""
    for customer in range(1, customers + 1):
        model.add_row(1.0, 1.0, f"customer {customer}", start_cost)


def loop_from_scratch(
    model: UserModel,
    graph: ResourceGraph,
    customers: int,
    vehicles: float | None = None,
    stages: list[PricingStage] | None = None,
    params: ColumnGenerationParams = ColumnGenerationParams(),
) -> tuple[ColumnGeneration, GraphPricer]:
    """A loop priced over `graph`, with no route at all, and its pricer: the user's
    customer rows, each served at first by a variable of the user's at START_COST, and,
    with `vehicles`, their row "at most that many routes", the pricer's convexity
    row."""
    add_customer_rows(model, customers, START_COST)
    fleet: int | None = None

    if vehicles is not None:
        model.add_row(-math.inf, vehicles, "fleet")
        fleet = customers

    loop = ColumnGeneration(model.solver(), params)
    pricer = GraphPricer(graph, stages)
    loop.add_pricer(pricer, fleet)
    return loop, pricer


def from_scratch(
    model: UserModel,
    graph: ResourceGraph,
    customers: int,
    vehicles: float | None = None,
    stages: list[PricingStage] | None = None,
) -> ColumnGenerationResult:
    """Column generation over `graph` from no route at all (see loop_from_scratch)."""
    loop, _ = loop_from_scratch(model, graph, customers, vehicles, stages)
    return loop.run()


def toy_with_every_route(model: UserModel) -> tuple[ColumnGeneration, ScriptedPricer]:
    """The toy with every route as a column, sent through the master solver as a user's
    own would be: the pricer finds nothing."""
    add_customer_rows(model, Toy.customers)
    solver = model.solver()
    add_columns(solver, Toy.routes())
    loop = ColumnGeneration(solver)
    pricer = ScriptedPricer()
    loop.add_pricer(pricer)
    return loop, pricer


# MARK: The tests


def test_the_toy_lp_and_its_duals(make_model: Callable[[], UserModel]) -> None:
    model = make_model()
    loop, pricer = toy_with_every_route(model)
    result = loop.run()

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(Toy.lp, abs=TOLERANCE)
    assert len(pricer.seen_duals) == 1
    assert pricer.seen_duals[0].tolist() == pytest.approx(Toy.duals, abs=TOLERANCE)
    values = model.column_values(len(Toy.route_costs))
    assert values == pytest.approx(Toy.lp_values, abs=TOLERANCE)


def test_the_restricted_master_mip_finds_the_best_plan(
    make_model: Callable[[], UserModel],
) -> None:
    model = make_model()
    loop, _ = toy_with_every_route(model)
    result = loop.run(solve_integer=True)

    assert result.integer_status == SolverStatus.Optimal
    assert result.integer_objective == pytest.approx(Toy.best_plan, abs=TOLERANCE)
    values = model.column_values(len(Toy.route_costs))
    assert values == pytest.approx(Toy.best_plan_values, abs=TOLERANCE)


def test_the_toy_from_scratch(make_model: Callable[[], UserModel]) -> None:
    graph = routing_graph(Toy.capacity, Toy.demands, Toy.distances)
    result = from_scratch(make_model(), graph, Toy.customers)

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(Toy.lp, abs=TOLERANCE)
    assert result.statistics.generated_columns > 0


def test_a_heuristic_stage_before_the_exact_one_gives_the_same_lp(
    make_model: Callable[[], UserModel],
) -> None:
    graph = routing_graph(Toy.capacity, Toy.demands, Toy.distances)
    tabu = AlgorithmParams()
    tabu.max_iterations = 1000
    stages = [PricingStage("tabu", tabu), PricingStage("simple")]
    # Each iteration's new columns, and the stage the pricing call ended with.
    seen: list[tuple[int, int | None]] = []
    params = ColumnGenerationParams(
        on_iteration=lambda info: seen.append((info.new_columns, pricer.last_stage_index))
    )
    loop, pricer = loop_from_scratch(
        make_model(), graph, Toy.customers, stages=stages, params=params
    )
    result = loop.run()

    # The first pricing call ends with the tabu stage: it found columns on its own.
    new_columns, stage = seen[0]
    assert new_columns > 0 and stage == 0
    assert result.status == ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(Toy.lp, abs=TOLERANCE)


class OwnProof(Pricer):
    """A pricer of the user's over a graph: the engine's search, the user's proof."""

    def __init__(self, graph: ResourceGraph, proves: bool) -> None:
        self.graph = graph
        self.proves = proves

    def price(self, duals: FloatArray, request: PricingRequest = PricingRequest()) -> PricingResult:
        self.graph.update_reduced_costs(duals, 0)
        searched = self.graph.solve("simple", request.reduced_cost_threshold)
        columns = searched.column_arrays(request.reduced_cost_threshold)
        return PricingResult(columns=columns, proved=self.proves)


@pytest.mark.parametrize(
    ("proves", "status"),
    [(True, ColumnGenerationStatus.Optimal), (False, ColumnGenerationStatus.NotProven)],
)
def test_a_pricer_of_the_users_decides_its_proof(
    make_model: Callable[[], UserModel], proves: bool, status: ColumnGenerationStatus
) -> None:
    model = make_model()
    add_customer_rows(model, Toy.customers, START_COST)
    loop = ColumnGeneration(model.solver())
    loop.add_pricer(OwnProof(routing_graph(Toy.capacity, Toy.demands, Toy.distances), proves))
    result = loop.run()

    # The same LP either way; only the proof differs.
    assert result.status == status
    assert result.objective == pytest.approx(Toy.lp, abs=TOLERANCE)


def test_the_toy_with_a_fleet_limit(make_model: Callable[[], UserModel]) -> None:
    graph = routing_graph(Toy.capacity, Toy.demands, Toy.distances)

    # Two vehicles are enough: the LP optimum uses half of three routes, 1.5 vehicles.
    with_two = from_scratch(make_model(), graph, Toy.customers, 2.0)
    assert with_two.status == ColumnGenerationStatus.Optimal
    assert with_two.objective == pytest.approx(Toy.lp, abs=TOLERANCE)

    # One vehicle is not: a route serves at most two customers, so the user's own variables
    # still serve a customer's worth.
    with_one = from_scratch(make_model(), graph, Toy.customers, 1.0)
    assert with_one.status == ColumnGenerationStatus.Optimal
    assert with_one.objective is not None and with_one.objective >= START_COST - TOLERANCE


def test_routes_that_visit_each_customer_once(make_model: Callable[[], UserModel]) -> None:
    graph = routing_graph(FourCustomers.capacity, FourCustomers.demands, FourCustomers.distances)
    result = from_scratch(make_model(), graph, len(FourCustomers.demands))

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(FourCustomers.lp, abs=TOLERANCE)


# MARK: Stabilization


def neame(alpha: float) -> Callable[[StabilizationContext], FloatArray | None]:
    """Neame's smoothing, as the docs write it: price at alpha * the duals priced last +
    (1 - alpha) * the LP's."""

    def stabilization(context: StabilizationContext) -> FloatArray | None:
        # The run's first round, and after a few mispricings: the LP's own duals.
        if context.priced_duals is None or context.mispricings >= 3:
            return None

        return alpha * context.priced_duals + (1.0 - alpha) * context.lp_duals

    return stabilization


def test_neame_smoothing_gives_the_same_lp(make_model: Callable[[], UserModel]) -> None:
    # The docs' run, one column per pricing call so that it takes a few iterations.
    def run(
        stabilization: Callable[[StabilizationContext], FloatArray | None] | None,
    ) -> tuple[ColumnGenerationResult, list[IterationInfo]]:
        graph = routing_graph(Toy.capacity, Toy.demands, Toy.distances)
        one = AlgorithmParams()
        one.max_solutions = 1
        seen: list[IterationInfo] = []
        params = ColumnGenerationParams(on_iteration=seen.append, stabilization=stabilization)
        loop, _ = loop_from_scratch(
            make_model(), graph, Toy.customers, 3.0, [PricingStage("simple", one)], params
        )
        return loop.run(), seen

    plain, _ = run(None)
    smoothed, seen = run(neame(0.5))

    for result in (plain, smoothed):
        assert result.status == ColumnGenerationStatus.Optimal
        assert result.objective == pytest.approx(Toy.lp, abs=TOLERANCE)

    # Not an exact count: it would change with the order the engine finds paths in.
    assert plain.statistics.mispricings == 0
    assert smoothed.statistics.mispricings >= 1
    assert smoothed.statistics.mispricings == sum(info.mispricings for info in seen)


# MARK: Ctrl-C during an LP solve

# An assignment LP that simplex needs a second or more for.
ASSIGNMENT_SIZE = 600


def interrupted_run(solver: MasterSolver, interrupter: Callable[[threading.Event], None]) -> None:
    """Runs the loop over `solver` while a thread runs `interrupter(done)`, `done` being
    set when the run ends, and checks that the run raises KeyboardInterrupt."""
    pricer = ScriptedPricer()
    loop = ColumnGeneration(solver, ColumnGenerationParams(timeout_s=120.0))
    loop.add_pricer(pricer)
    done = threading.Event()
    thread = threading.Thread(target=interrupter, args=(done,))
    thread.start()

    try:
        with pytest.raises(KeyboardInterrupt):
            loop.run()
    finally:
        done.set()
        thread.join()

    # The run stopped in its first LP solve.
    assert pricer.requests == []


@needs_gurobi
def test_ctrl_c_stops_a_run_over_gurobi() -> None:
    import gurobipy

    model = gurobipy.Model()
    model.Params.OutputFlag = 0
    model.Params.Presolve = 0
    cost = np.random.default_rng(0).random((ASSIGNMENT_SIZE, ASSIGNMENT_SIZE))
    x = model.addMVar((ASSIGNMENT_SIZE, ASSIGNMENT_SIZE), obj=cost)
    model.addConstr(x.sum(axis=0) == 1)
    model.addConstr(x.sum(axis=1) == 1)

    def terminate(done: threading.Event) -> None:
        # From the start and often, whatever the speed of the machine: a call before the solve
        # starts may be lost, and the solve lasts far longer than the interval.
        while not done.is_set():
            model.terminate()
            done.wait(0.01)

    # Gurobi stops with the status INTERRUPTED: the master solver turns it into the exception.
    interrupted_run(GurobipyMasterSolver(model), terminate)

    assert model.Status == gurobipy.GRB.INTERRUPTED
    assert model.Params.Method == gurobipy.GRB.METHOD_AUTO and model.Params.TimeLimit == math.inf


@needs_highspy
def test_ctrl_c_stops_a_run_over_highspy_once_the_lp_solve_returns() -> None:
    import highspy

    size = ASSIGNMENT_SIZE
    columns = np.arange(size * size)
    lp = highspy.HighsLp()
    lp.num_col_, lp.num_row_ = size * size, 2 * size
    lp.col_cost_ = np.random.default_rng(0).random(size * size)
    lp.col_lower_, lp.col_upper_ = np.zeros(size * size), np.full(size * size, highspy.kHighsInf)
    lp.row_lower_ = lp.row_upper_ = np.ones(2 * size)
    lp.a_matrix_.format_ = highspy.MatrixFormat.kColwise
    lp.a_matrix_.start_ = np.arange(0, 2 * size * size + 1, 2)
    lp.a_matrix_.index_ = np.stack([columns // size, size + columns % size], axis=1).flatten()
    lp.a_matrix_.value_ = np.ones(2 * size * size)

    model = highspy.Highs()  # type: ignore[no-untyped-call]
    model.setOptionValue("output_flag", False)
    model.setOptionValue("presolve", "off")
    model.passModel(lp)

    # Ctrl-C comes once the simplex has started, told by its first callback, which stops
    # itself. Ctrl-C may come while that callback runs: the master solver holds it back.
    simplex = highspy.cb.HighsCallbackType.kCallbackSimplexInterrupt
    started = threading.Event()

    def on_simplex(*_: Any) -> None:
        model.stopCallback(simplex)
        started.set()

    model.setCallback(on_simplex, None)
    model.startCallback(simplex)

    def interrupt(done: threading.Event) -> None:
        while not started.wait(0.01):
            if done.is_set():
                return

        _thread.interrupt_main()

    # HiGHS does not stop on Ctrl-C: Python raises the exception when the solve returns, and
    # the solve was not aborted.
    interrupted_run(HighspyMasterSolver(model), interrupt)
    assert model.getModelStatus() == highspy.HighsModelStatus.kOptimal
