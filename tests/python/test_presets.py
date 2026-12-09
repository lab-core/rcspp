#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""``rcspp.presets`` -- one call per resource kind, through the Python surface.

Each preset must match the hand-built model. Also pins the Python-only rule that the first
registered resource is a ``"real"`` cost resource, and that the memory presets keep a path
elementary in every search direction.
"""

import os
import sys

import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

import rcspp  # noqa: E402
from rcspp import presets  # noqa: E402
from rcspp.graph import AlgorithmParams, ResourceGraph  # noqa: E402
from rcspp.resource import (  # noqa: E402
    AdditionExtensionFunction,
    CapacityExtensionFunction,
    IntersectionFeasibilityFunction,
    MinMaxDominanceFunction,
    MinMaxFeasibilityFunction,
    NgPathExtensionFunction,
    SubsetDominanceFunction,
    TimeWindowExtensionFunction,
    TimeWindowFeasibilityFunction,
    TrivialCostFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

WINDOWS = {0: (0.0, 100.0), 1: (0.0, 100.0), 2: (0.0, 100.0)}
ARCS = [(3.0, 4.0, 0, 1), (5.0, 6.0, 1, 2), (10.0, 2.0, 0, 2)]


def _finish(rg):
    for node_id in (0, 1, 2):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id == 2))
    for cost, time, origin, destination in ARCS:
        rg.add_arc((cost, time), origin, destination, cost=cost)
    return rg


def _solved(rg):
    result = rg.solve(algorithm="simple")
    return [(s.cost, tuple(s.path_arc_ids)) for s in result.solutions]


# -- The module is exported ---------------------------------------------------


def test_presets_is_exported_from_the_package():
    assert rcspp.presets is presets
    assert "presets" in rcspp.__all__


# -- Preset versus hand-built -------------------------------------------------


def test_window_resource_matches_the_hand_built_model():
    by_preset = ResourceGraph()
    presets.add_cost_resource(by_preset)
    presets.add_window_resource(by_preset, "real", WINDOWS)
    _finish(by_preset)

    by_hand = ResourceGraph()
    by_hand.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    by_hand.add_real_resource(
        TimeWindowExtensionFunction(WINDOWS),
        TimeWindowFeasibilityFunction(WINDOWS),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    _finish(by_hand)

    assert _solved(by_preset) == _solved(by_hand)


def test_capacity_resource_matches_the_hand_built_model():
    capacity = 20

    by_preset = ResourceGraph()
    presets.add_cost_resource(by_preset)
    presets.add_capacity_resource(by_preset, "int", capacity)
    for node_id in (0, 1, 2):
        by_preset.add_node(node_id, source=(node_id == 0), sink=(node_id == 2))
    for cost, _time, origin, destination in ARCS:
        by_preset.add_arc((cost, 5), origin, destination, cost=cost)

    by_hand = ResourceGraph()
    by_hand.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    by_hand.add_int_resource(
        CapacityExtensionFunction(capacity),
        MinMaxFeasibilityFunction(0, capacity),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    for node_id in (0, 1, 2):
        by_hand.add_node(node_id, source=(node_id == 0), sink=(node_id == 2))
    for cost, _time, origin, destination in ARCS:
        by_hand.add_arc((cost, 5), origin, destination, cost=cost)

    assert _solved(by_preset) == _solved(by_hand)


def test_cost_resource_matches_the_hand_built_model():
    by_preset = ResourceGraph()
    presets.add_cost_resource(by_preset)
    for node_id in (0, 1, 2):
        by_preset.add_node(node_id, source=(node_id == 0), sink=(node_id == 2))
    for cost, _time, origin, destination in ARCS:
        by_preset.add_arc(cost, origin, destination, cost=cost)

    by_hand = ResourceGraph()
    by_hand.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    for node_id in (0, 1, 2):
        by_hand.add_node(node_id, source=(node_id == 0), sink=(node_id == 2))
    for cost, _time, origin, destination in ARCS:
        by_hand.add_arc(cost, origin, destination, cost=cost)

    assert _solved(by_preset) == _solved(by_hand)


# -- The properties the presets exist for -------------------------------------


def test_preset_built_model_solves_bidirectionally():
    """A preset-built model is coherent backwards: the bidirectional solve finds a path."""
    rg = ResourceGraph()
    presets.add_cost_resource(rg)
    presets.add_window_resource(rg, "real", WINDOWS)
    _finish(rg)

    params = AlgorithmParams()
    params.half_way_point = 5.0
    params.critical_resource_index = 1
    result = rg.solve(direction="bidirectional", params=params)
    assert len(result.solutions) > 0


def test_capacity_preset_takes_a_uniform_capacity_only():
    """No per-node caps and no floor: the capacity preset solves in every direction.

    A floor is never checked backward, so it is :func:`presets.add_range_resource`'s, which is
    forward only.
    """
    rg = ResourceGraph()
    presets.add_cost_resource(rg)
    with pytest.raises(TypeError):
        presets.add_capacity_resource(rg, "int", 20, per_node={1: 5})
    with pytest.raises(TypeError):
        presets.add_capacity_resource(rg, "int", 20, minimum=5)


def test_registration_order_contract_is_enforced():
    """A preset does not exempt a caller from the cost-resource-first rule."""
    rg = ResourceGraph()
    with pytest.raises(ValueError, match="first registered resource"):
        presets.add_capacity_resource(rg, "int", 20)


def _cycle_graph(add_memory):
    """0 -> 1 -> 2 -> 3, with 2 -> 1 closing a cycle that pays off: going around twice
    is the cheapest walk, so only a memory that forbids revisiting node 1 keeps the path
    elementary.

    The time window (slot 1) bounds the walk and is the bidirectional search's clock.
    """
    rg = ResourceGraph()
    presets.add_cost_resource(rg)
    presets.add_window_resource(rg, "real", {node: (0.0, 100.0) for node in range(4)})
    add_memory(rg)
    for node_id in range(4):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id == 3))
    # (cost, time, memory): the memory reads the arc's endpoints, so its value is empty.
    for cost, origin, destination in [(-1.0, 0, 1), (-5.0, 1, 2), (-5.0, 2, 1), (-1.0, 2, 3)]:
        rg.add_arc((cost, 10.0, set()), origin, destination, cost=cost)
    return rg


def _best(rg, direction, params=None):
    if params is None:
        result = rg.solve(direction=direction)
    else:
        result = rg.solve(direction=direction, params=params)
    return min(s.cost for s in result.solutions), result


@pytest.mark.parametrize(
    "add_memory",
    [
        lambda rg: presets.add_elementary_resource(rg, "bitset", range(4)),
        lambda rg: presets.add_ng_path_resource(rg, "bitset", {n: set(range(4)) for n in range(4)}),
    ],
    ids=["elementary", "ng-path with full neighbourhoods"],
)
def test_memory_presets_forbid_the_cycle_in_every_direction(add_memory):
    """Both presets keep the path elementary, forward and bidirectionally."""
    forward, result = _best(_cycle_graph(add_memory), "forward")
    assert forward == pytest.approx(-7.0)  # 0-1-2-3; the cycle 1-2-1 is forbidden
    for solution in result.solutions:
        assert len(solution.path_node_ids) == len(set(solution.path_node_ids))

    params = AlgorithmParams()
    params.half_way_point = 15.0
    params.critical_resource_index = 1
    bidirectional, _ = _best(_cycle_graph(add_memory), "bidirectional", params)
    assert bidirectional == pytest.approx(forward)


def test_ng_path_preset_matches_the_hand_built_model():
    """The ng preset is the four-object form, forbidding ``{v}`` at each node."""
    neighborhoods = {0: {0, 1}, 1: {1, 2}, 2: {1, 2}, 3: {3}}

    def by_hand(rg):
        rg.add_bitset_resource(
            NgPathExtensionFunction(neighborhoods),
            IntersectionFeasibilityFunction({n: {n} for n in range(4)}, forbidden=True),
            TrivialCostFunction(),
            SubsetDominanceFunction(),
        )

    preset, _ = _best(
        _cycle_graph(lambda rg: presets.add_ng_path_resource(rg, "bitset", neighborhoods)),
        "forward",
    )
    hand_built, _ = _best(_cycle_graph(by_hand), "forward")
    assert preset == pytest.approx(hand_built)


# -- The hard range ------------------------------------------------------------


def _range_graph(add_range, n_nodes, arcs, sinks):
    """A graph with a cost slot, the resource *add_range* registers, and *arcs* as
    ``(origin, destination, cost, load)``; returns the graph and ``{arc_id: arc}``."""
    rg = ResourceGraph()
    presets.add_cost_resource(rg)
    add_range(rg)
    for node_id in range(n_nodes):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id in sinks))
    by_id = {}
    for arc in arcs:
        origin, destination, cost, load = arc
        by_id[rg.add_arc((cost, load), origin, destination, cost=cost)] = arc
    return rg, by_id


def _random_range_model(seed):
    """A random DAG from node 0 to one or two sinks, with loads 0 to 3 and costs of both
    signs, heavier arcs costing more (so value dominance would drop the paths that reach
    the minimum); a minimum of 3 to 7 at the sinks, a maximum 0 to 3 above it."""
    import random

    rng = random.Random(seed)
    n_nodes = rng.randint(6, 8)
    sinks = {n_nodes - 1} if rng.random() < 0.5 else {n_nodes - 2, n_nodes - 1}
    arcs = []
    for origin in range(n_nodes):
        if origin in sinks:
            continue
        for destination in range(origin + 1, n_nodes):
            if rng.random() < 0.6:
                load = rng.randint(0, 3)
                arcs.append((origin, destination, rng.randint(-5, 5) + 2 * load, load))
    minimum = rng.randint(3, 7)
    return n_nodes, arcs, sinks, minimum, minimum + rng.randint(0, 3)


def _every_path(arcs, sinks):
    """Every path from node 0 to a sink, as lists of arcs."""
    out = {}
    for arc in arcs:
        out.setdefault(arc[0], []).append(arc)
    paths = []

    def walk(node_id, path):
        if node_id in sinks and path:
            paths.append(list(path))
        for arc in out.get(node_id, []):
            path.append(arc)
            walk(arc[1], path)
            path.pop()

    walk(0, [])
    return paths


@pytest.mark.parametrize("resource_type", ["int", "real"])
def test_range_resource_matches_the_hand_built_model(resource_type):
    """The preset is the four-object form with the minimum at the sinks."""
    arcs = [(0, 1, 1.0, 2), (0, 2, 4.0, 1), (1, 3, 1.0, 0), (2, 3, 1.0, 3), (1, 2, 1.0, 1)]
    bounds = {3: (3, 5)}

    def by_hand(rg):
        add = getattr(rg, f"add_{resource_type}_resource")
        add(
            CapacityExtensionFunction(5),
            MinMaxFeasibilityFunction(0, 5, bounds),
            TrivialCostFunction(),
            MinMaxDominanceFunction(0, 5, bounds),
        )

    preset, _ = _range_graph(
        lambda rg: presets.add_range_resource(rg, resource_type, 5, minimum=3, min_at=[3]),
        4,
        arcs,
        {3},
    )
    hand_built, _ = _range_graph(by_hand, 4, arcs, {3})
    assert _solved(preset) == _solved(hand_built)
    assert min(cost for cost, _ in _solved(preset)) == pytest.approx(5.0)  # 0-2-3 or 0-1-2-3


@pytest.mark.parametrize("seed", range(30))
def test_range_resource_matches_every_path(seed):
    """Every exact algorithm, preprocessing on and off, finds the best path that reaches
    the minimum at its sink and never exceeds the maximum, as trying every path does."""
    n_nodes, arcs, sinks, minimum, maximum = _random_range_model(seed)
    feasible = [
        path
        for path in _every_path(arcs, sinks)
        if minimum <= sum(arc[3] for arc in path) <= maximum
    ]
    best = min((sum(arc[2] for arc in path) for path in feasible), default=None)
    for resource_type in ("int", "real"):
        for algorithm in ("simple", "pushing", "pulling"):
            for preprocess in (True, False):
                rg, by_id = _range_graph(
                    lambda g, t=resource_type: presets.add_range_resource(
                        g, t, maximum, minimum=minimum, min_at=sinks
                    ),
                    n_nodes,
                    arcs,
                    sinks,
                )
                solutions = rg.solve(algorithm=algorithm, preprocess=preprocess).solutions
                where = (resource_type, algorithm, preprocess)
                if best is None:
                    assert not solutions, where
                    continue
                assert min(s.cost for s in solutions) == pytest.approx(best), where
                for solution in solutions:
                    path = [by_id[arc_id] for arc_id in solution.path_arc_ids]
                    assert minimum <= sum(arc[3] for arc in path) <= maximum, where
                    assert solution.cost == pytest.approx(sum(arc[2] for arc in path)), where


@pytest.mark.parametrize("preprocess", [True, False])
def test_range_resource_keeps_the_path_value_dominance_drops(preprocess):
    """At node 3 the label of 0-1-3 (load 0, cost 0) is smaller and cheaper than that of
    0-2-3 (load 2, cost 5), but only the second can reach the minimum of 2: value
    dominance drops it and finds no path, the range keeps it."""
    arcs = [(0, 1, 0.0, 0), (0, 2, 5.0, 2), (1, 3, 0.0, 0), (2, 3, 0.0, 0), (3, 4, 0.0, 0)]
    bounds = {4: (2, 10)}

    def with_value_dominance(rg):
        rg.add_int_resource(
            CapacityExtensionFunction(10),
            MinMaxFeasibilityFunction(0, 10, bounds),
            TrivialCostFunction(),
            ValueDominanceFunction(),
        )

    for algorithm in ("simple", "pulling"):
        rg, _ = _range_graph(with_value_dominance, 5, arcs, {4})
        assert not rg.solve(algorithm=algorithm, preprocess=preprocess).solutions
        rg, _ = _range_graph(
            lambda g: presets.add_range_resource(g, "int", 10, minimum=2, min_at=[4]),
            5,
            arcs,
            {4},
        )
        solutions = rg.solve(algorithm=algorithm, preprocess=preprocess).solutions
        assert [s.cost for s in solutions] == pytest.approx([5.0])


def test_range_resource_is_forward_only_with_a_minimum():
    """A minimum above 0 cannot be checked backward: the backward and bidirectional solves are
    refused. Without one the range is the capacity preset, and solves bidirectionally."""
    arcs = [(0, 1, 1.0, 2), (1, 2, 1.0, 2)]
    params = AlgorithmParams()
    params.half_way_point = 2.0
    params.critical_resource_index = 1

    rg, _ = _range_graph(
        lambda g: presets.add_range_resource(g, "int", 5, minimum=3, min_at=[2]), 3, arcs, {2}
    )
    assert rg.check_model("backward")
    for direction in ("backward", "bidirectional"):
        with pytest.raises(RuntimeError):
            rg.solve(direction=direction, params=params)
    assert [s.cost for s in rg.solve(direction="forward").solutions] == pytest.approx([2.0])

    rg, _ = _range_graph(lambda g: presets.add_range_resource(g, "int", 5), 3, arcs, {2})
    assert not rg.check_model("bidirectional")
    by_capacity, _ = _range_graph(
        lambda g: presets.add_capacity_resource(g, "int", 5), 3, arcs, {2}
    )
    assert _solved(rg) == _solved(by_capacity)
    assert rg.solve(direction="bidirectional", params=params).solutions


def test_range_resource_refuses_a_minimum_it_cannot_place():
    rg = ResourceGraph()
    presets.add_cost_resource(rg)
    with pytest.raises(ValueError, match="min_at"):
        presets.add_range_resource(rg, "int", 5, minimum=3)
    with pytest.raises(ValueError, match="above the maximum"):
        presets.add_range_resource(rg, "int", 5, minimum=6, min_at=[2])


def test_every_public_preset_is_in_all():
    """The presets, and the letters the finite-state ones return."""
    public = {name for name in dir(presets) if name.startswith("add_")}
    letters = {"PeriodLetters", "RunLetters", "SequenceLetters"}
    assert public | letters == set(presets.__all__)
