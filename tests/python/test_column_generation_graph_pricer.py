#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The pure-Python graph pricer: a ResourceGraph priced from Python, alone."""

import gc
import math
import os
import sys
from types import SimpleNamespace
from typing import Any, cast

import numpy as np
import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

from rcspp._core.graph import (  # noqa: E402
    Algorithm,
    AlgorithmParams,
    AlgorithmStatus,
    ColumnArrays,
    SearchDirection,
    SolveResult,
)
from rcspp.column_generation import (  # noqa: E402
    GraphPricer,
    Pricer,
    PricingRequest,
    PricingResult,
    PricingStage,
    PricingStatus,
    StageRequest,
)
from rcspp.graph import BucketAlgorithmParams, ResourceGraph  # noqa: E402
from rcspp.resource import (  # noqa: E402
    AdditionExtensionFunction,
    MinMaxFeasibilityFunction,
    TrivialCostFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

# Path A, 0 -> 1 -> 3, costs 3 and covers row 0; path B, 0 -> 2 -> 3, costs 5 and covers row 1.
COST_A = 3.0
COST_B = 5.0


def two_path_graph(sink: bool = True) -> ResourceGraph:
    """Two paths from the source 0 to the sink 3, each covering one master row."""
    graph = ResourceGraph()
    graph.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    graph.add_node(0, source=True)
    graph.add_node(1)
    graph.add_node(2)
    graph.add_node(3, sink=sink)
    graph.add_arc(COST_A, 0, 1, cost=COST_A, rows=[(0, 1.0)])
    graph.add_arc(0.0, 1, 3, cost=0.0)
    graph.add_arc(COST_B, 0, 2, cost=COST_B, rows=[(1, 1.0)])
    graph.add_arc(0.0, 2, 3, cost=0.0)
    return graph


# Duals that change which paths are cheapest: one per node, row = node id (layered_graph).
DUAL_SETS = [
    [0.0] * 11,
    [0.0, 4.0, 0.0, 1.0, 0.0, 6.0, 2.0, 0.0, 3.0, 5.0, 0.0],
    [0.0, 0.0, 7.0, 0.0, 5.0, 0.0, 1.0, 8.0, 0.0, 2.0, 0.0],
]


def layered_graph() -> ResourceGraph:
    """A source (0), three layers of three nodes (1-9) fully linked, and a sink (10).

    Two resources: the cost, and a time of at most 6, so that several paths reach the sink.
    Each arc into node v covers row v.
    """
    graph = ResourceGraph()
    graph.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    graph.add_real_resource(
        AdditionExtensionFunction(),
        MinMaxFeasibilityFunction(0.0, 6.0),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    graph.add_node(0, source=True)

    for node in range(1, 10):
        graph.add_node(node)

    graph.add_node(10, sink=True)

    def add_arc(origin: int, destination: int) -> None:
        cost = float((origin * 7 + destination * 3) % 11) + 1.0
        time = float((origin * 5 + destination) % 3) + 1.0
        graph.add_arc((cost, time), origin, destination, cost=cost, rows=[(destination, 1.0)])

    for node in range(1, 4):
        add_arc(0, node)

    for layer in range(2):
        for origin in range(1, 4):
            for destination in range(1, 4):
                add_arc(3 * layer + origin, 3 * (layer + 1) + destination)

    for node in range(7, 10):
        add_arc(node, 10)

    return graph


def columns_of(result: PricingResult) -> list[tuple[float, float, tuple[int, ...]]]:
    """A call's columns as (reduced cost, cost, rows), in order."""
    columns = result.columns
    starts = columns.column_starts.tolist()
    rows = columns.row_indices.tolist()
    return sorted(
        (round(reduced, 9), cost, tuple(rows[starts[j] : starts[j + 1]]))
        for j, (reduced, cost) in enumerate(
            zip(columns.reduced_costs.tolist(), columns.column_costs.tolist())
        )
    )


def threshold(value: float, timeout_s: float = math.inf) -> PricingRequest:
    """A request for the paths of reduced cost below `value`."""
    return PricingRequest(reduced_cost_threshold=value, timeout_s=timeout_s)


def no_columns(threshold: float) -> ColumnArrays:
    """A search result's columns, when it found no path."""
    return ColumnArrays([], [], [0], [], [])


def not_a_proof() -> Any:
    """A complete search that found nothing and is not a proof."""
    return SimpleNamespace(
        column_arrays=no_columns,
        number_of_extended_labels=0,
        bidirectional=None,
        status=AlgorithmStatus.Complete,
        memory_pressure_triggered=True,
        proven=False,
        proof_lost_by="memory_pressure",
    )


class Searches:
    """Stands in for ``graph.solver``: the solvers it makes record each search.

    Each search answers as a complete one that found nothing, a proof, or as the test
    says. With a clock, each search moves it 10 seconds on.
    """

    def __init__(self, answer: Any = None, clock: list[float] | None = None) -> None:
        self.answer = answer or SimpleNamespace(
            column_arrays=no_columns,
            number_of_extended_labels=0,
            bidirectional=None,
            status=AlgorithmStatus.Complete,
            memory_pressure_triggered=False,
            proven=True,
            proof_lost_by="",
        )
        self.clock = clock
        self.algorithms: list[Algorithm] = []
        self.timeouts: list[float] = []

    def solver(self, algorithm: Algorithm, params: Any = None, direction: Any = None) -> Any:
        """A solver of ``algorithm`` whose searches are recorded."""

        def solve(*arguments: Any, timeout_s: float, **keywords: Any) -> Any:
            if self.clock is not None:
                self.clock[0] += 10.0

            self.algorithms.append(algorithm)
            self.timeouts.append(timeout_s)
            return self.answer

        return SimpleNamespace(solve=solve)


def pricer_of(
    searches: Searches, monkeypatch: pytest.MonkeyPatch, stages: Any = None
) -> GraphPricer:
    """A pricer of ``stages`` on the two-path graph, whose solvers are ``searches``'."""
    graph = two_path_graph()
    monkeypatch.setattr(graph, "solver", searches.solver)
    return GraphPricer(graph, stages)


# MARK: One pricing call


def test_returns_the_paths_below_the_threshold_as_columns() -> None:
    pricer = GraphPricer(two_path_graph())

    # Reduced costs: A 3 - 10 = -7, B 5 - 0 = 5.
    result = pricer.price(np.array([10.0, 0.0]), threshold(0.0))

    assert result.proven and result.status == PricingStatus.Optimal
    columns = result.columns
    assert len(columns) == 1
    assert columns.reduced_costs.tolist() == [-7.0]
    assert columns.column_costs.tolist() == [COST_A]
    assert columns.column_starts.tolist() == [0, 1]
    assert columns.row_indices.tolist() == [0] and columns.row_coefficients.tolist() == [1.0]
    assert len(columns.path_node_ids) > 0 and len(columns.path_arc_ids) > 0


def test_nothing_below_the_threshold_is_a_proof() -> None:
    pricer = GraphPricer(two_path_graph())
    result = pricer.price(np.array([1.0, 1.0]), threshold(-0.5))

    assert result.proven and result.status == PricingStatus.Optimal
    assert len(result.columns) == 0


def test_the_default_request_asks_for_negative_reduced_costs() -> None:
    pricer = GraphPricer(two_path_graph())
    assert len(pricer.price(np.array([10.0, 0.0])).columns) == 1
    assert len(pricer.price(np.array([1.0, 1.0])).columns) == 0


def budgeted(algorithm: str, labels: int) -> PricingStage:
    """A stage of `algorithm` that takes at most `labels` labels."""
    params = AlgorithmParams()
    params.max_iterations = labels
    return PricingStage(algorithm, params)


def test_a_stage_that_finds_columns_stops_the_call_and_proves_only_if_its_search_does() -> None:
    # A dive cut short by its budget, after it found a column: no proof.
    stages = [budgeted("dominance_dive", 2), PricingStage("simple")]
    result = GraphPricer(two_path_graph(), stages).price(np.array([10.0, 0.0]), threshold(0.0))
    assert len(result.columns) == 1
    assert not result.proven and result.status == PricingStatus.SolverLimit

    # A dive that tried every path: a proof, as the engine says.
    stages = [PricingStage("greedy"), PricingStage("simple")]
    result = GraphPricer(two_path_graph(), stages).price(np.array([10.0, 0.0]), threshold(0.0))
    assert len(result.columns) == 1
    assert result.proven and result.status == PricingStatus.Optimal


def test_a_stage_that_finds_nothing_without_a_proof_hands_over_to_the_next() -> None:
    pricer = GraphPricer(two_path_graph(), [budgeted("greedy", 2), PricingStage("simple")])
    result = pricer.price(np.array([10.0, 0.0]), threshold(0.0))

    # The greedy stage ran out of labels; the simple one found the column, and proves it.
    assert pricer.last_stage_index == 1
    assert len(result.columns) == 1
    assert result.proven and result.status == PricingStatus.Optimal


def test_a_dive_that_tries_every_path_proves_and_ends_the_call() -> None:
    pricer = GraphPricer(two_path_graph(), [PricingStage("greedy"), PricingStage("simple")])
    result = pricer.price(np.array([1.0, 1.0]), threshold(-0.5))

    assert pricer.last_stage_index == 0
    assert result.proven and result.status == PricingStatus.Optimal


def test_every_call_starts_from_the_first_stage(monkeypatch: pytest.MonkeyPatch) -> None:
    searches = Searches(not_a_proof())
    pricer = pricer_of(searches, monkeypatch, [PricingStage("greedy"), PricingStage("simple")])
    pricer.price(np.array([1.0, 1.0]), threshold(-0.5))
    pricer.price(np.array([1.0, 1.0]), threshold(-0.5))

    assert searches.algorithms == [Algorithm.Greedy, Algorithm.Simple] * 2


def test_a_stage_that_proves_ends_the_call(monkeypatch: pytest.MonkeyPatch) -> None:
    # Nothing below the threshold, proven by the first stage: the next one does not run.
    searches = Searches()
    pricer = pricer_of(searches, monkeypatch, [PricingStage("simple"), PricingStage("greedy")])
    result = pricer.price(np.array([1.0, 1.0]), threshold(-0.5))

    assert searches.algorithms == [Algorithm.Simple]
    assert result.proven and result.status == PricingStatus.Optimal


def test_a_bucket_stage_and_its_params() -> None:
    stage = PricingStage("simple", BucketAlgorithmParams(bucket_width=10))
    pricer = GraphPricer(two_path_graph(), [stage])
    result = pricer.price(np.array([0.0, 10.0]), threshold(0.0))
    assert result.columns.column_costs.tolist() == [COST_B]

    # The params converted for the engine serve every call.
    result = pricer.price(np.array([10.0, 0.0]), threshold(0.0))
    assert result.columns.column_costs.tolist() == [COST_A]


def test_a_search_that_is_not_a_proof_proves_nothing(monkeypatch: pytest.MonkeyPatch) -> None:
    for status, lost_by in [
        (AlgorithmStatus.Timeout, "timeout"),
        (AlgorithmStatus.Interrupted, "interrupted"),
        # Stopped by a cap: on solutions, on the search's own limits, on memory.
        (AlgorithmStatus.MaxSolutions, "max_solutions"),
        (AlgorithmStatus.Truncated, "truncated"),
        (AlgorithmStatus.MemoryLimit, "memory_limit"),
        # Complete, but labels were dropped: the search finished and is not a proof.
        (AlgorithmStatus.Complete, "memory_pressure"),
        (AlgorithmStatus.Complete, "relaxed_admission"),
        (AlgorithmStatus.Complete, "incumbent_prune"),
    ]:
        answer = SimpleNamespace(
            column_arrays=no_columns,
            number_of_extended_labels=0,
            bidirectional=None,
            status=status,
            memory_pressure_triggered=lost_by == "memory_pressure",
            proven=False,
            proof_lost_by=lost_by,
        )
        pricer = pricer_of(Searches(answer), monkeypatch)
        result = pricer.price(np.array([1.0, 1.0]), threshold(-0.5))
        assert not result.proven and result.status == PricingStatus.SolverLimit


def test_a_path_at_the_threshold_is_not_a_column() -> None:
    # A path of reduced cost exactly the threshold is not below it.
    result = GraphPricer(two_path_graph()).price(np.array([5.0, 0.0]), threshold(-2.0))
    assert len(result.columns) == 0


# MARK: Time


def test_the_time_of_a_call_caps_the_limit_of_a_stage(monkeypatch: pytest.MonkeyPatch) -> None:
    capped, free = AlgorithmParams(), AlgorithmParams()
    capped.timeout_s = 100.0
    searches = Searches(not_a_proof())
    pricer = pricer_of(
        searches, monkeypatch, [PricingStage("greedy", capped), PricingStage("simple", free)]
    )
    pricer.price(np.array([1.0, 1.0]), threshold(-0.5, timeout_s=50.0))

    first, second = searches.timeouts
    assert 49.0 < first <= 50.0 and 49.0 < second <= 50.0

    # Within the stage's own limit when that is the smaller.
    pricer.price(np.array([1.0, 1.0]), threshold(-0.5, timeout_s=500.0))
    assert searches.timeouts[2] == 100.0 and 499.0 < searches.timeouts[3] <= 500.0


def test_a_stage_gets_the_time_the_stages_before_left(monkeypatch: pytest.MonkeyPatch) -> None:
    # A clock that each search moves 10 seconds on.
    clock = [0.0]
    searches = Searches(not_a_proof(), clock)
    module = sys.modules[GraphPricer.__module__]
    monkeypatch.setattr(module, "time", SimpleNamespace(perf_counter=lambda: clock[0]))
    stages = [PricingStage("greedy"), PricingStage("greedy"), PricingStage("simple")]
    pricer = pricer_of(searches, monkeypatch, stages)
    pricer.price(np.array([1.0, 1.0]), threshold(-0.5, timeout_s=50.0))

    assert searches.timeouts == [50.0, 40.0, 30.0]


def test_the_reduced_costs_update_counts_in_the_time(monkeypatch: pytest.MonkeyPatch) -> None:
    # A clock that the update moves 10 seconds on, and each search too.
    clock = [0.0]
    searches = Searches(not_a_proof(), clock)
    module = sys.modules[GraphPricer.__module__]
    monkeypatch.setattr(module, "time", SimpleNamespace(perf_counter=lambda: clock[0]))
    pricer = pricer_of(searches, monkeypatch, [PricingStage("greedy"), PricingStage("simple")])
    update = pricer.graph.update_reduced_costs

    def slow_update(*arguments: Any) -> None:
        clock[0] += 10.0
        update(*arguments)

    monkeypatch.setattr(pricer.graph, "update_reduced_costs", slow_update)
    pricer.price(np.array([1.0, 1.0]), threshold(-0.5, timeout_s=50.0))

    assert searches.timeouts == [40.0, 30.0]


def test_a_call_out_of_time_does_not_run_the_next_stage(monkeypatch: pytest.MonkeyPatch) -> None:
    searches = Searches()
    pricer = pricer_of(searches, monkeypatch, [PricingStage("greedy"), PricingStage("simple")])
    result = pricer.price(np.array([1.0, 1.0]), threshold(-0.5, timeout_s=0.0))

    assert searches.algorithms == [Algorithm.Greedy]
    assert searches.timeouts == [0.0]
    assert len(result.columns) == 0


def test_a_real_search_with_no_time_left_proves_nothing() -> None:
    result = GraphPricer(two_path_graph()).price(np.array([1.0, 1.0]), threshold(-0.5, 0.0))
    assert not result.proven and result.status == PricingStatus.SolverLimit


def test_the_params_are_read_when_the_pricer_is_built(monkeypatch: pytest.MonkeyPatch) -> None:
    params = AlgorithmParams()
    params.timeout_s = 7.0
    searches = Searches()
    pricer = pricer_of(searches, monkeypatch, [PricingStage("simple", params)])
    params.timeout_s = 1.0
    pricer.price(np.array([1.0, 1.0]), threshold(-0.5, timeout_s=50.0))

    assert searches.timeouts == [7.0]

    # The caller's params are left as they were, and a call does not change them.
    assert params.timeout_s == 1.0


def test_an_interruption_reaches_the_caller(monkeypatch: pytest.MonkeyPatch) -> None:
    def interrupted(*arguments: Any, **keywords: Any) -> Any:
        raise KeyboardInterrupt

    def solver(*arguments: Any) -> Any:
        return SimpleNamespace(solve=interrupted)

    graph = two_path_graph()
    monkeypatch.setattr(graph, "solver", solver)
    pricer = GraphPricer(graph)

    with pytest.raises(KeyboardInterrupt):
        pricer.price(np.array([1.0, 1.0]), threshold(-0.5))


# MARK: The pricer itself


def test_a_graph_pricer_is_a_pricer() -> None:
    assert isinstance(GraphPricer(two_path_graph()), Pricer)


def test_arcs_added_after_the_pricer_are_priced_too() -> None:
    graph = two_path_graph()
    pricer = GraphPricer(graph)
    graph.add_arc(1.0, 0, 3, cost=1.0, rows=[(2, 1.0)])

    result = pricer.price(np.array([0.0, 0.0, 10.0]), threshold(0.0))
    assert result.columns.column_costs.tolist() == [1.0]


def test_the_pricer_keeps_its_graph_alive() -> None:
    def build() -> GraphPricer:
        return GraphPricer(two_path_graph())

    pricer = build()
    gc.collect()
    assert pricer.graph.number_of_arcs() == 4
    result = pricer.price(np.array([10.0, 0.0]), threshold(0.0))
    assert result.columns.column_costs.tolist() == [COST_A]


def test_a_stage_keeps_one_solver_across_calls(monkeypatch: pytest.MonkeyPatch) -> None:
    graph = layered_graph()
    solver = cast(Any, graph).solver
    solvers: list[Any] = []

    def recorded(*arguments: Any) -> Any:
        solvers.append(solver(*arguments))
        return solvers[-1]

    monkeypatch.setattr(graph, "solver", recorded)

    # One solver per algorithm stage, built with the pricer; none for a function stage.
    def search(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        return graph.solve("simple", request.upper_bound)

    pricer = GraphPricer(graph, ["simple", search])
    assert len(solvers) == 1
    duals = np.array(DUAL_SETS[1])
    pricer.price(duals, threshold(0.0))
    created = solvers[0].number_of_created_labels
    assert created > 0

    # The calls after it reuse its labels: no new solver, no new label.
    pricer.price(duals, threshold(0.0))
    pricer.price(duals, threshold(0.0))
    assert len(solvers) == 1
    assert solvers[0].number_of_created_labels == created


@pytest.mark.parametrize(
    "stage",
    [
        PricingStage("simple"),
        PricingStage("pulling"),
        PricingStage("simple", direction="backward"),
        PricingStage("simple", BucketAlgorithmParams(bucket_width=2)),
        PricingStage("greedy"),
    ],
)
def test_a_kept_solver_prices_as_a_new_search(stage: PricingStage) -> None:
    # The same stage as a function that makes a new search at each call.
    def new_search(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        return graph.solve(
            stage.algorithm,
            request.upper_bound,
            stage.params,
            request.preprocess,
            request.cost_index,
            stage.direction,
        )

    kept = GraphPricer(layered_graph(), stage)
    new = GraphPricer(layered_graph(), new_search)

    # Over rounds of duals, back to the first ones: the same columns, and the same proof. The
    # threshold is high enough that each round returns columns, which change with the duals.
    for duals in [*DUAL_SETS, DUAL_SETS[0]]:
        kept_result = kept.price(np.array(duals), threshold(30.0))
        new_result = new.price(np.array(duals), threshold(30.0))
        assert columns_of(new_result)
        assert columns_of(kept_result) == columns_of(new_result)
        assert kept_result.proven == new_result.proven


def test_refused_graphs_and_stages() -> None:
    with pytest.raises(RuntimeError, match="no source or no sink"):
        GraphPricer(two_path_graph(sink=False)).price(np.array([0.0, 0.0]), threshold(0.0))

    with pytest.raises(IndexError, match="cost index"):
        GraphPricer(two_path_graph(), cost_index=3).price(np.array([0.0, 0.0]), threshold(0.0))

    with pytest.raises(ValueError, match="non-negative"):
        GraphPricer(two_path_graph(), cost_index=-1)

    with pytest.raises(ValueError, match="Unknown algorithm 'dijkstra'"):
        GraphPricer(two_path_graph(), [PricingStage("dijkstra")])

    with pytest.raises(ValueError, match="no stage"):
        GraphPricer(two_path_graph(), [])


@pytest.mark.parametrize(
    "algorithm",
    ["greedy", Algorithm.BoundGuidedGreedy, "tabu", "dominance_tabu", "dominance_improving_tabu"],
)
def test_a_stage_that_cannot_search_bidirectional_is_refused_when_built(algorithm: Any) -> None:
    # The engine would refuse it only at the first search: in a run, after the first LP solve.
    params = AlgorithmParams()
    params.max_iterations = 100

    with pytest.raises(ValueError, match="cannot search bidirectional, only forward or backward"):
        GraphPricer(two_path_graph(), [PricingStage(algorithm, params, "bidirectional")])

    # From the params' direction too.
    params.direction = SearchDirection.Bidirectional

    with pytest.raises(ValueError, match="cannot search bidirectional"):
        GraphPricer(two_path_graph(), [PricingStage(algorithm, params)])

    # Forward and backward are fine.
    for direction in ("forward", "backward"):
        GraphPricer(two_path_graph(), [PricingStage(algorithm, params, direction)])


def test_a_tabu_stage_needs_a_finite_number_of_iterations() -> None:
    # The tabu searches refuse the default number of iterations and search nothing.
    for algorithm in (
        "tabu",
        Algorithm.Tabu,
        "dominance_tabu",
        Algorithm.DominanceImprovingTabu,
    ):
        with pytest.raises(ValueError, match="tabu stage needs a finite params.max_iterations"):
            GraphPricer(two_path_graph(), [PricingStage(algorithm)])

    with pytest.raises(ValueError, match="tabu stage needs a finite params.max_iterations"):
        GraphPricer(two_path_graph(), [PricingStage("tabu", AlgorithmParams())])

    params = AlgorithmParams()
    params.max_iterations = 100
    pricer = GraphPricer(two_path_graph(), [PricingStage("tabu", params)])

    # With them, it searches: it finds the path the exact search finds with these duals.
    result = pricer.price(np.array([10.0, 0.0]), PricingRequest())
    assert result.columns.column_costs.tolist() == [COST_A]


def test_wrong_types_are_refused() -> None:
    with pytest.raises(TypeError, match="expected a ResourceGraph"):
        GraphPricer(object())  # type: ignore[arg-type]

    with pytest.raises(TypeError, match="cost_index must be an integer"):
        GraphPricer(two_path_graph(), cost_index=0.5)  # type: ignore[arg-type]


def test_the_stages_are_one_simple_stage_by_default(monkeypatch: pytest.MonkeyPatch) -> None:
    stage = PricingStage()
    assert (stage.algorithm, stage.params, stage.direction) == ("simple", None, None)
    searches = Searches()
    pricer = pricer_of(searches, monkeypatch)
    result = pricer.price(np.array([1.0, 1.0]), threshold(-0.5))
    assert searches.algorithms == [Algorithm.Simple]

    # Exact: its proof proves.
    assert result.proven and result.status == PricingStatus.Optimal


def test_a_name_is_a_stage_with_the_defaults() -> None:
    assert GraphPricer(two_path_graph(), "greedy").stages == (PricingStage("greedy"),)
    pricer = GraphPricer(two_path_graph(), Algorithm.Greedy)
    assert pricer.stages == (PricingStage(Algorithm.Greedy),)


def test_one_stage_needs_no_list() -> None:
    stage = PricingStage("greedy", direction="backward")
    assert GraphPricer(two_path_graph(), stage).stages == (stage,)

    def search(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        return graph.solve("simple", request.upper_bound)

    assert GraphPricer(two_path_graph(), search).stages == (search,)


def test_a_list_mixes_names_stages_and_functions(monkeypatch: pytest.MonkeyPatch) -> None:
    def search(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        raise LookupError("the function's turn")

    stage = PricingStage("simple")
    searches = Searches(not_a_proof())
    pricer = pricer_of(searches, monkeypatch, ("greedy", search, stage))
    assert pricer.stages == (PricingStage("greedy"), search, stage)

    # In turn: the name's search, which proves nothing, then the function.

    with pytest.raises(LookupError, match="^the function's turn$"):
        pricer.price(np.array([1.0, 1.0]), threshold(-0.5))

    assert searches.algorithms == [Algorithm.Greedy] and pricer.last_stage_index == 1


def test_a_name_is_checked_when_the_pricer_is_built() -> None:
    with pytest.raises(ValueError, match="^Unknown algorithm 'gredy'"):
        GraphPricer(two_path_graph(), "gredy")

    with pytest.raises(ValueError, match="^Unknown algorithm 'gredy'"):
        GraphPricer(two_path_graph(), ["simple", "gredy"])


# MARK: Stages with their own search


def test_a_stage_request_has_the_defaults_of_a_search() -> None:
    request = StageRequest()
    assert (request.upper_bound, request.timeout_s) == (0.0, math.inf)
    assert request.preprocess and request.cost_index == 0


def test_a_function_stage_is_asked_what_the_call_asks() -> None:
    requests: list[StageRequest] = []

    def search(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        requests.append(request)
        return graph.solve("simple", request.upper_bound, None, request.preprocess)

    pricer = GraphPricer(two_path_graph(), [search], preprocess=False)
    result = pricer.price(np.array([10.0, 0.0]), threshold(-1.0, timeout_s=5.0))

    assert result.columns.column_costs.tolist() == [COST_A]
    assert result.proven and result.status == PricingStatus.Optimal
    (request,) = requests
    assert request.upper_bound == -1.0 and 0.0 < request.timeout_s <= 5.0
    assert not request.preprocess and request.cost_index == 0


def test_a_tabu_stage_proves_nothing_once_it_made_an_arc_tabu() -> None:
    # Both paths improve: the tabu search finds them, and each makes arcs tabu.
    result = GraphPricer(two_path_graph(), [budgeted("tabu", 100)]).price(np.array([10.0, 10.0]))
    assert len(result.columns) == 2
    assert not result.proven and result.status == PricingStatus.SolverLimit


def test_a_function_stage_proves_what_its_result_proves() -> None:
    def search(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        return graph.solve("simple", request.upper_bound)

    def nothing(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        return SolveResult()  # not a proof

    # Nothing found, by a search that is a proof.
    assert GraphPricer(two_path_graph(), [search]).price(np.array([1.0, 1.0])).proven

    result = GraphPricer(two_path_graph(), [nothing]).price(np.array([1.0, 1.0]))
    assert not result.proven and result.status == PricingStatus.SolverLimit


def test_the_paths_a_search_returns_at_the_threshold_are_not_columns() -> None:
    # A search of its own may return paths that are not below the threshold: here the path of
    # reduced cost -2, the threshold.
    found: list[float] = []

    def search(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        result = graph.solve("simple", request.upper_bound + 1.0)
        found.extend(solution.cost for solution in result.solutions)
        return result

    pricer = GraphPricer(two_path_graph(), [search])
    result = pricer.price(np.array([5.0, 0.0]), threshold(-2.0))

    assert found == [-2.0]
    assert len(result.columns) == 0
    assert result.proven and result.status == PricingStatus.Optimal


def test_a_function_stage_that_returns_something_else_is_refused() -> None:
    def search(graph: ResourceGraph, request: StageRequest) -> Any:
        return []

    pricer = GraphPricer(two_path_graph(), [search])

    with pytest.raises(TypeError, match="a stage returned list, not a SolveResult"):
        pricer.price(np.array([0.0, 0.0]))


# MARK: The stages and the last one run


def test_the_pricer_shows_its_stages_and_the_last_one_run(monkeypatch: pytest.MonkeyPatch) -> None:
    tabu = AlgorithmParams()
    tabu.max_iterations = 100
    stages = [PricingStage("greedy"), PricingStage("tabu", tabu), PricingStage("simple")]
    searches = Searches(not_a_proof())
    pricer = pricer_of(searches, monkeypatch, stages)
    assert pricer.stages == tuple(stages) and pricer.last_stage_index is None

    # Nothing found and no proof until the last stage; then a proof at the first.
    pricer.price(np.array([1.0, 1.0]))
    assert pricer.last_stage_index == 2
    searches.answer = Searches().answer
    pricer.price(np.array([1.0, 1.0]))
    assert pricer.last_stage_index == 0
    assert GraphPricer(two_path_graph()).stages == (PricingStage(),)


def test_the_result_lists_the_stages_run() -> None:
    stages = [budgeted("greedy", 2), PricingStage("simple", direction="bidirectional")]
    pricer = GraphPricer(two_path_graph(), stages)

    # The greedy stage runs out of labels and hands over to the simple one, which finds the
    # column.
    greedy, simple = pricer.price(np.array([10.0, 0.0])).stages

    assert (greedy.stage, simple.stage) == (0, 1)
    assert greedy.status == AlgorithmStatus.Truncated
    assert simple.status == AlgorithmStatus.Complete
    assert (greedy.number_of_columns_returned, simple.number_of_columns_returned) == (0, 1)
    assert greedy.seconds >= 0.0 and simple.seconds >= 0.0
    assert greedy.number_of_extended_labels == 2 and greedy.bidirectional is None
    assert simple.number_of_extended_labels is not None and simple.number_of_extended_labels > 0
    assert simple.bidirectional is not None

    # Nothing can beat the threshold: the first stage proves it, and only it ran.
    (proof,) = pricer.price(np.array([1.0, 1.0])).stages
    assert proof.stage == 0 and proof.number_of_columns_returned == 0


def test_the_next_stage_returns_what_it_finds() -> None:
    requests: list[StageRequest] = []

    def nothing(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        requests.append(request)
        return SolveResult()

    stages: list[Any] = [nothing, PricingStage("simple")]
    pricer = GraphPricer(two_path_graph(), stages)
    result = pricer.price(np.array([10.0, 0.0]), threshold(-0.5))

    assert result.columns.column_costs.tolist() == [COST_A]
    assert result.proven and result.status == PricingStatus.Optimal

    # The default options reach the stage.
    (request,) = requests
    assert request.upper_bound == -0.5 and request.preprocess and request.cost_index == 0


def test_a_stage_is_a_pricing_stage_or_a_function() -> None:
    not_a_stage: Any = 42

    message = (
        "^GraphPricer: a stage must be an algorithm's name, a PricingStage or a function, "
        "got int$"
    )

    with pytest.raises(TypeError, match=message):
        GraphPricer(two_path_graph(), [PricingStage(), not_a_stage])

    with pytest.raises(TypeError, match=message):
        GraphPricer(two_path_graph(), not_a_stage)
