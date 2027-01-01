#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The bidirectional algorithm, through the Python surface.

The algorithm itself is tested in C++. These tests cover the binding: name and enum,
params, the search direction, the model checks and their refusal raised as an exception,
and CapacityExtensionFunction for signed types only.
"""

import os
import sys

import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

import rcspp._core.resource as _resource  # noqa: E402
from rcspp.graph import (  # noqa: E402
    ALGORITHMS,
    Algorithm,
    AlgorithmParams,
    ResourceGraph,
    SearchDirection,
)
from rcspp.resource import (  # noqa: E402
    AdditionExtensionFunction,
    CapacityExtensionFunction,
    MinMaxFeasibilityFunction,
    TimeWindowExtensionFunction,
    TimeWindowFeasibilityFunction,
    TrivialCostFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

# -- Helpers ------------------------------------------------------------------


def _cost_only_graph(arc_costs):
    """A line graph whose single resource is the cost."""
    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    for node_id in range(len(arc_costs) + 1):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id == len(arc_costs)))
    for i, cost in enumerate(arc_costs):
        rg.add_arc(cost, i, i + 1, cost=cost)
    return rg


def _time_window_graph(windows, arcs):
    """Cost in slot 0, a time window in slot 1 (usable as the bidirectional clock)."""
    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_real_resource(
        TimeWindowExtensionFunction(windows),
        TimeWindowFeasibilityFunction(windows),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    for node_id in sorted(windows):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id == max(windows)))
    for cost, time, origin, destination in arcs:
        rg.add_arc((cost, time), origin, destination, cost=cost)
    return rg


def _bidirectional_params(half_way_point, critical_resource_index=0):
    p = AlgorithmParams()
    p.half_way_point = half_way_point
    p.critical_resource_index = critical_resource_index
    return p


# -- Reachability and agreement with the forward search -----------------------


def test_bidirectional_is_a_direction_not_an_algorithm():
    """A bidirectional search is a direction of any labelling algorithm; no algorithm is
    named so."""
    assert "bidirectional" not in ALGORITHMS
    assert not hasattr(Algorithm, "Bidirectional")

    rg = _cost_only_graph([1.0, 2.0, 3.0])
    result = rg.solve(direction="bidirectional", params=_bidirectional_params(5.0))
    assert len(result.solutions) > 0


def test_unknown_algorithm_message_lists_the_algorithms():
    """The error lists the valid names."""
    rg = _cost_only_graph([1.0])
    with pytest.raises(ValueError, match="simple"):
        rg.solve(algorithm="not-an-algorithm")


@pytest.mark.parametrize(
    "arc_costs, half_way_point",
    [([1.0, 2.0, 3.0, 4.0], 5.0), ([2.0, -3.0, 1.0, 5.0, -1.0], 2.0)],
)
def test_matches_simple_on_a_small_instance(arc_costs, half_way_point):
    """Same optimum as algorithm='simple'.

    Compared with pytest.approx: a joined path sums two cost chains, so the last bits
    can differ from a forward accumulation.
    """
    expected = _cost_only_graph(arc_costs).solve(algorithm="simple").solutions[0].cost

    result = _cost_only_graph(arc_costs).solve(
        direction="bidirectional", params=_bidirectional_params(half_way_point)
    )
    assert len(result.solutions) > 0
    assert result.solutions[0].cost == pytest.approx(expected, abs=1e-9)


def test_matches_simple_with_a_time_window_clock():
    """With a real clock the bound is in force, and the answer matches the forward
    one."""
    windows = {0: (0.0, 100.0), 1: (0.0, 100.0), 2: (0.0, 100.0), 3: (0.0, 5.0)}
    # The cheap route 0 -> 2 -> 3 arrives at 6 and misses node 3's window.
    arcs = [
        (10.0, 1.0, 0, 1),
        (10.0, 1.0, 1, 3),
        (1.0, 3.0, 0, 2),
        (1.0, 3.0, 2, 3),
    ]

    expected = _time_window_graph(windows, arcs).solve(algorithm="simple").solutions[0].cost
    assert expected == pytest.approx(20.0, abs=1e-9)

    result = _time_window_graph(windows, arcs).solve(
        direction="bidirectional",
        params=_bidirectional_params(3.0, critical_resource_index=1),
    )
    assert len(result.solutions) > 0
    assert result.solutions[0].cost == pytest.approx(expected, abs=1e-9)


def test_short_route_is_found():
    """An optimum that never reaches the half-way point is still found (as a forward
    label that reached a sink, since the join cannot produce it)."""
    windows = {0: (0.0, 1000.0), 1: (0.0, 1000.0), 2: (0.0, 1000.0)}
    arcs = [(1.0, 1.0, 0, 1), (1.0, 1.0, 1, 2)]

    result = _time_window_graph(windows, arcs).solve(
        direction="bidirectional",
        params=_bidirectional_params(50.0, critical_resource_index=1),
    )
    assert len(result.solutions) > 0
    assert result.solutions[0].cost == pytest.approx(2.0, abs=1e-9)


# -- Params -------------------------------------------------------------------


def test_params_are_settable():
    """The two bidirectional params round-trip through AlgorithmParams."""
    p = AlgorithmParams()
    assert p.critical_resource_index == 0
    assert p.half_way_point == 0.0

    p.critical_resource_index = 2
    p.half_way_point = 12.5
    assert p.critical_resource_index == 2
    assert p.half_way_point == 12.5


# -- Diagnostics on the result ------------------------------------------------


def test_result_reports_whether_the_bound_was_in_force():
    """The result reports whether the half-way point was in force."""
    windows = {node_id: (0.0, 1000.0) for node_id in range(5)}
    arcs = [(1.0, 10.0, i, i + 1) for i in range(4)]

    result = _time_window_graph(windows, arcs).solve(
        direction="bidirectional",
        params=_bidirectional_params(20.0, critical_resource_index=1),
    )
    assert result.bidirectional.half_way_used is True
    assert result.bidirectional.number_of_joined_paths >= 0


def test_a_cost_only_model_reports_the_bound_off():
    """Cost cannot be a clock (reduced costs go negative), so the bound switches off and
    the result says so."""
    result = _cost_only_graph([1.0, 2.0, 3.0]).solve(
        direction="bidirectional",
        params=_bidirectional_params(3.0),
    )
    assert result.bidirectional.half_way_used is False


def test_a_forward_solve_has_no_bidirectional_diagnostics():
    """The diagnostics are bidirectional-only; other algorithms report None."""
    result = _cost_only_graph([1.0, 2.0, 3.0]).solve(algorithm="simple")
    assert result.bidirectional is None


def test_the_result_counts_the_extended_labels():
    """Every algorithm counts its extensions, in every direction: the exact labelling
    searches, the dives and the tabu searches."""
    windows = {node_id: (0.0, 1000.0) for node_id in range(5)}
    arcs = [(1.0, 10.0, i, i + 1) for i in range(4)]

    for direction in ("forward", "backward"):
        result = _time_window_graph(windows, arcs).solve(algorithm="simple", direction=direction)
        assert result.number_of_extended_labels > 0, direction

    result = _time_window_graph(windows, arcs).solve(
        direction="bidirectional",
        params=_bidirectional_params(20.0, critical_resource_index=1),
    )
    assert result.number_of_extended_labels > 0

    for algorithm in ("greedy", "bound_guided_greedy", "dominance_dive"):
        result = _time_window_graph(windows, arcs).solve(algorithm=algorithm)
        assert result.solutions, algorithm
        assert result.number_of_extended_labels > 0, algorithm

    params = AlgorithmParams()
    params.max_iterations = 5
    for algorithm in ("tabu", "dominance_tabu", "dominance_improving_tabu"):
        result = _time_window_graph(windows, arcs).solve(algorithm=algorithm, params=params)
        assert result.solutions, algorithm
        assert result.number_of_extended_labels > 0, algorithm


def test_half_way_point_reaches_the_algorithm():
    """Half-way points below and above the path's total clock all return the optimum."""
    windows = {node_id: (0.0, 1000.0) for node_id in range(5)}
    arcs = [(1.0, 10.0, i, i + 1) for i in range(4)]

    for half_way_point in (5.0, 20.0, 500.0):
        result = _time_window_graph(windows, arcs).solve(
            direction="bidirectional",
            params=_bidirectional_params(half_way_point, critical_resource_index=1),
        )
        assert len(result.solutions) > 0
        assert result.solutions[0].cost == pytest.approx(4.0, abs=1e-9)


# -- Refused by the model checks -----------------------------------------------


def test_undeclared_resource_raises_at_setup():
    """A model that cannot express backward semantics raises before the first label,
    naming the component.

    A capacity with a time window's feasibility function is only wrong in combination:
    the window opens at 0.5, which the capacity never waits for, so the backward search
    would reject deadlines a forward path meets. Forward solves on the same model still
    work.
    """
    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_real_resource(
        CapacityExtensionFunction(10.0),
        TimeWindowFeasibilityFunction({1: (0.5, 10.0)}, 10.0),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc((1.0, 1.0), 0, 1, cost=1.0)

    # Forward-only is fine on exactly this model.
    assert len(rg.solve(algorithm="simple").solutions) > 0

    with pytest.raises(RuntimeError, match="component 1: its feasibility function rejects"):
        rg.solve(direction="bidirectional", params=_bidirectional_params(1.0))


# -- CapacityExtensionFunction --------------------------------------------------


def test_capacity_extension_function_is_bound_for_signed_types_only():
    """Signed only: extending a capacity backwards subtracts, and unsigned would
    wrap."""
    assert hasattr(_resource, "CapacityExtensionFunction_real")
    assert hasattr(_resource, "CapacityExtensionFunction_int")
    assert not hasattr(_resource, "CapacityExtensionFunction_uint")

    with pytest.raises(TypeError, match="uint"):
        CapacityExtensionFunction(5).create("uint")


def test_capacity_extension_function_takes_a_capacity():
    """The capacity is required, and is the same at every node."""
    assert CapacityExtensionFunction(5.0).create("real") is not None
    assert CapacityExtensionFunction(capacity=9).create("int") is not None
    with pytest.raises(TypeError):
        CapacityExtensionFunction()


def test_a_capacity_that_differs_from_its_feasibility_function_is_refused():
    """A capacity whose cap differs from its feasibility function's is refused.

    The capacity clamps backward labels to its own cap, so it must be the one the
    feasibility function enforces forward.
    """
    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_real_resource(
        CapacityExtensionFunction(4.0),
        MinMaxFeasibilityFunction(0.0, 5.0),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc((1.0, 1.0), 0, 1, cost=1.0)

    assert len(rg.solve(algorithm="simple").solutions) > 0
    with pytest.raises(
        RuntimeError, match="clamped to 4.0+, below the largest value its feasibility function"
    ):
        rg.solve(direction="bidirectional", params=_bidirectional_params(1.0))


def test_capacity_model_solves_with_a_capacity_clock():
    """A capacity is a usable bidirectional clock (the same capacity written with
    AdditionExtensionFunction solves too, but it is not a threshold, so it cannot be the
    clock)."""
    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_real_resource(
        CapacityExtensionFunction(5.0),
        MinMaxFeasibilityFunction(0.0, 5.0),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    for node_id in range(4):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id == 3))
    # The cheap route weighs 4 + 4 = 8 and busts the capacity of 5.
    rg.add_arc((1.0, 4.0), 0, 1, cost=1.0)
    rg.add_arc((1.0, 4.0), 1, 3, cost=1.0)
    rg.add_arc((3.0, 1.0), 0, 2, cost=3.0)
    rg.add_arc((3.0, 1.0), 2, 3, cost=3.0)

    expected = rg.solve(algorithm="simple").solutions[0].cost
    assert expected == pytest.approx(6.0, abs=1e-9)

    result = rg.solve(
        direction="bidirectional",
        params=_bidirectional_params(3.0, critical_resource_index=1),
    )
    assert len(result.solutions) > 0
    assert result.solutions[0].cost == pytest.approx(expected, abs=1e-9)


# -- The search direction -------------------------------------------------------

_WINDOWS = {0: (0.0, 100.0), 1: (0.0, 100.0), 2: (0.0, 100.0), 3: (0.0, 5.0)}
# The cheap route 0 -> 2 -> 3 arrives at 6 and misses node 3's window.
_ARCS = [(10.0, 1.0, 0, 1), (10.0, 1.0, 1, 3), (1.0, 3.0, 0, 2), (1.0, 3.0, 2, 3)]


def _capacity_mismatch_graph():
    """A capacity of 4 beside a feasibility cap of 5.

    Refused backward and bidirectionally.
    """
    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_real_resource(
        CapacityExtensionFunction(4.0),
        MinMaxFeasibilityFunction(0.0, 5.0),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc((1.0, 1.0), 0, 1, cost=1.0)
    return rg


@pytest.mark.parametrize("direction", ["backward", "bidirectional"])
def test_simple_runs_in_every_direction(direction):
    """``simple`` searches backward and bidirectionally.

    It finds the forward optimum.
    """
    expected = _time_window_graph(_WINDOWS, _ARCS).solve(algorithm="simple").solutions[0].cost

    result = _time_window_graph(_WINDOWS, _ARCS).solve(
        algorithm="simple",
        direction=direction,
        params=_bidirectional_params(3.0, critical_resource_index=1),
    )
    assert len(result.solutions) > 0
    assert result.solutions[0].cost == pytest.approx(expected, abs=1e-9)


@pytest.mark.parametrize("direction", ["backward", "bidirectional"])
@pytest.mark.parametrize("algorithm", ["pushing", "pulling", "astar", "dominance_dive"])
def test_every_labelling_algorithm_runs_in_every_direction(algorithm, direction):
    """``pushing``, ``pulling``, ``astar`` and ``dominance_dive`` search backward and
    bidirectionally, as ``simple`` does.

    They find the forward optimum.
    """
    expected = _time_window_graph(_WINDOWS, _ARCS).solve(algorithm=algorithm).solutions[0].cost

    result = _time_window_graph(_WINDOWS, _ARCS).solve(
        algorithm=algorithm,
        direction=direction,
        params=_bidirectional_params(3.0, critical_resource_index=1),
    )
    assert len(result.solutions) > 0
    assert result.solutions[0].cost == pytest.approx(expected, abs=1e-9)


@pytest.mark.parametrize(
    "algorithm",
    ["greedy", "tabu", "bound_guided_greedy", "dominance_tabu", "dominance_improving_tabu"],
)
def test_greedy_and_tabu_search_backward_but_not_bidirectionally(algorithm):
    """``greedy`` and the tabu searches search forward or backward, finding the same
    cheapest path here; asked for a bidirectional search, they raise ValueError."""
    params = AlgorithmParams()
    params.max_iterations = 10  # the tabu search refuses to run without a finite budget
    rg = _cost_only_graph([1.0, 2.0])
    forward = rg.solve(algorithm=algorithm, params=params)
    backward = rg.solve(algorithm=algorithm, direction="backward", params=params)
    assert backward.solutions
    assert min(s.cost for s in backward) == pytest.approx(min(s.cost for s in forward))
    with pytest.raises(ValueError, match="cannot search bidirectional"):
        rg.solve(algorithm=algorithm, direction="bidirectional", params=params)


def test_a_retired_algorithm_value_is_refused():
    """``Algorithm(6)`` was ``Bidirectional``: it is refused, not run as another
    algorithm, and ``BoundGuidedGreedy`` takes the next value."""
    assert int(Algorithm.BoundGuidedGreedy) == 7
    with pytest.raises(ValueError, match="unknown algorithm: 6"):
        _cost_only_graph([1.0]).solve(algorithm=Algorithm(6))


def test_a_new_algorithm_takes_the_next_value():
    """``DominanceDive``, ``DominanceTabu`` and ``DominanceImprovingTabu`` take the
    values after ``BoundGuidedGreedy``, so ``Algorithm(n)`` keeps naming the algorithm
    it named."""
    assert int(Algorithm.DominanceDive) == 8
    assert int(Algorithm.DominanceTabu) == 9
    assert int(Algorithm.DominanceImprovingTabu) == 10
    assert Algorithm(8) == Algorithm.DominanceDive


def test_an_unknown_direction_is_refused():
    """A misspelt direction names the valid ones."""
    with pytest.raises(ValueError, match="forward, backward, bidirectional"):
        _cost_only_graph([1.0]).solve(direction="sideways")


def test_the_direction_is_set_for_the_call_only():
    """The caller's params keep their direction; the enum is accepted too."""
    params = AlgorithmParams()
    assert params.direction == SearchDirection.Forward
    rg = _cost_only_graph([1.0, 2.0])
    rg.solve(algorithm="simple", direction=SearchDirection.Backward, params=params)
    assert params.direction == SearchDirection.Forward


# -- The model checks, and why the bound was off ---------------------------------


def test_check_model_lists_the_problems_without_solving():
    """check_model returns one line per problem for the direction asked.

    A forward search needs no check, so it returns none.
    """
    rg = _capacity_mismatch_graph()
    for direction in ("backward", "bidirectional", SearchDirection.Bidirectional):
        problems = rg.check_model(direction)
        assert any("clamped to 4" in problem for problem in problems), problems
    assert rg.check_model("forward") == []
    assert rg.check_model() == rg.check_model("bidirectional")
    assert _time_window_graph(_WINDOWS, _ARCS).check_model() == []


def test_a_backward_solve_is_refused_by_the_checks_too():
    """A backward solve runs the same checks first, and raises RuntimeError."""
    rg = _capacity_mismatch_graph()
    assert len(rg.solve(algorithm="simple").solutions) > 0
    with pytest.raises(RuntimeError, match="a backward search cannot run on this model"):
        rg.solve(algorithm="simple", direction="backward")


def test_half_way_off_reason():
    """The result says why the bound was off, and nothing when it was in force."""
    off = _cost_only_graph([1.0, 2.0]).solve(
        direction="bidirectional", params=_bidirectional_params(0.0)
    )
    assert off.bidirectional.half_way_used is False
    assert "no half_way_point" in off.bidirectional.half_way_off_reason

    on = _time_window_graph(_WINDOWS, _ARCS).solve(
        direction="bidirectional",
        params=_bidirectional_params(3.0, critical_resource_index=1),
    )
    assert on.bidirectional.half_way_used is True
    assert on.bidirectional.half_way_off_reason == ""

    assert _cost_only_graph([1.0]).solve(algorithm="simple").bidirectional is None


def test_join_after_early_stop_defaults_to_joining():
    """join_after_early_stop defaults to True and can be set to False."""
    params = AlgorithmParams()
    assert params.join_after_early_stop is True
    params.join_after_early_stop = False
    assert params.join_after_early_stop is False
