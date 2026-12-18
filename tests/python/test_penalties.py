#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Soft constraints from Python: ``rcspp.penalty`` and the presets' soft sides.

The penalties against the C++ ``make`` they call; the soft range and the soft window
against trying every path of small random graphs, the penalties computed here from their
definitions; the total-cost graph chosen exactly when a side is soft.
"""

import os
import random
import sys

import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

import rcspp  # noqa: E402
from rcspp import presets  # noqa: E402
from rcspp.graph import AlgorithmParams, BucketAlgorithmParams, ResourceGraph  # noqa: E402
from rcspp.penalty import (  # noqa: E402
    LinearPenalty,
    Penalty,
    PiecewiseLinearPenalty,
    QuadraticPenalty,
)

# -- The penalties -------------------------------------------------------------


def _py_cost(penalty, excess):
    """What *penalty* charges for *excess*, from its definition (not from C++)."""
    if penalty is None or excess <= 0:
        return 0.0
    limit = _py_limit(penalty)
    if limit is not None:
        excess = min(excess, limit)
    if isinstance(penalty, LinearPenalty):
        return penalty.slope * excess
    if isinstance(penalty, QuadraticPenalty):
        return penalty.a * excess * excess + penalty.b * excess
    total, start = 0.0, 0.0
    for slope, up_to in penalty.pieces:
        end = float("inf") if up_to is None else up_to
        total += slope * (min(excess, end) - start)
        if excess <= end:
            break
        start = end
    return total


def _py_limit(penalty):
    """The largest excess *penalty* allows: 0 for a hard side (None)."""
    if penalty is None:
        return 0
    if isinstance(penalty, PiecewiseLinearPenalty):
        return penalty.pieces[-1][1]
    return penalty.up_to


def _allows(penalty, excess):
    limit = _py_limit(penalty)
    return excess <= 0 or limit is None or excess <= limit + 1e-9


def test_penalty_is_exported_from_the_package():
    assert rcspp.penalty.LinearPenalty is LinearPenalty
    assert "penalty" in rcspp.__all__


@pytest.mark.parametrize("value_type", ["int", "real"])
def test_make_returns_the_simplest_class(value_type):
    """As in C++: a single piece is linear, a quadratic without its square too, a limit
    of 0 is the hard penalty."""
    cases = [
        (LinearPenalty(2.0), "linear"),
        (LinearPenalty(2.0, up_to=0), "hard"),
        (PiecewiseLinearPenalty([(2.0, 1), (3.0, None)]), "piecewise_linear"),
        (PiecewiseLinearPenalty([(2.0, 1), (2.0, 4)]), "linear"),
        (PiecewiseLinearPenalty([(2.0, None)]), "linear"),
        (QuadraticPenalty(2.0, 1.0), "quadratic"),
        (QuadraticPenalty(0.0, 1.0), "linear"),
    ]
    for penalty, kind in cases:
        assert penalty._make(value_type).kind() == kind, penalty


@pytest.mark.parametrize("value_type", ["int", "real"])
def test_costs_and_limits_match_their_definitions(value_type):
    penalties = [
        LinearPenalty(2.0),
        LinearPenalty(1.5, up_to=3),
        PiecewiseLinearPenalty([(1.0, 2), (4.0, None)]),
        PiecewiseLinearPenalty([(0.0, 1), (1.0, 3), (2.5, 5)]),
        QuadraticPenalty(2.0, 1.0),
        QuadraticPenalty(0.5, 0.0, up_to=4),
    ]
    for penalty in penalties:
        made = penalty._make(value_type)
        assert made.limit() == _py_limit(penalty), penalty
        assert not made.is_hard()
        for excess in (-1.0, 0.0, 0.5, 1.0, 2.0, 3.5, 7.0):
            assert made.cost(excess) == pytest.approx(_py_cost(penalty, excess)), (penalty, excess)


@pytest.mark.parametrize("value_type", ["int", "real"])
def test_refused_penalties_raise_value_error(value_type):
    refused = [
        LinearPenalty(-1.0),
        LinearPenalty(float("inf")),
        LinearPenalty(1.0, up_to=-2),
        PiecewiseLinearPenalty([]),
        PiecewiseLinearPenalty([(3.0, 1), (2.0, None)]),  # not convex
        PiecewiseLinearPenalty([(1.0, 2), (2.0, 1)]),  # ends out of order
        PiecewiseLinearPenalty([(1.0, None), (2.0, 3)]),  # an end missing before the last
        QuadraticPenalty(-1.0),
        QuadraticPenalty(1.0, -0.5),
    ]
    for penalty in refused:
        with pytest.raises(ValueError):
            penalty._make(value_type)


def test_an_int_resource_takes_integer_limits_only():
    assert LinearPenalty(1.0, up_to=2.0)._make("int").limit() == 2
    for penalty in (LinearPenalty(1.0, up_to=2.5), PiecewiseLinearPenalty([(1.0, 0.5)])):
        with pytest.raises(ValueError, match="integers"):
            penalty._make("int")
    assert LinearPenalty(1.0, up_to=2.5)._make("real").limit() == 2.5
    with pytest.raises(ValueError):
        LinearPenalty(1.0)._make("bitset")


def test_from_function_samples_a_convex_function_on_the_integers():
    penalty = PiecewiseLinearPenalty.from_function(lambda e: e * e, up_to=3)
    assert penalty.pieces == ((1, 1), (3, 2), (5, 3))
    made = penalty._make("int")
    assert made.kind() == "piecewise_linear"
    assert made.limit() == 3
    assert [made.cost(e) for e in range(5)] == [0, 1, 4, 9, 9]
    # A linear function is a LinearPenalty.
    assert PiecewiseLinearPenalty.from_function(lambda e: 2 * e, 4)._make("int").kind() == "linear"


def test_from_function_refusals():
    with pytest.raises(ValueError, match="convex"):
        PiecewiseLinearPenalty.from_function(lambda e: e**0.5, 4)._make("int")
    with pytest.raises(ValueError, match="int resource only"):
        PiecewiseLinearPenalty.from_function(lambda e: e * e, 3)._make("real")
    with pytest.raises(ValueError, match="f\\(0\\)"):
        PiecewiseLinearPenalty.from_function(lambda e: e + 1, 3)
    for up_to in (0, 2.0, True, None):
        with pytest.raises(ValueError, match="up_to"):
            PiecewiseLinearPenalty.from_function(lambda e: e, up_to)


def test_penalties_compare_and_print_as_their_calls():
    assert LinearPenalty(2.0) == LinearPenalty(2.0)
    assert LinearPenalty(2.0) != LinearPenalty(2.0, up_to=3)
    assert LinearPenalty(2.0) != QuadraticPenalty(0.0, 2.0)
    assert len({LinearPenalty(2.0), LinearPenalty(2.0), QuadraticPenalty(1.0)}) == 2
    sampled = PiecewiseLinearPenalty.from_function(lambda e: e, 2)
    assert sampled != PiecewiseLinearPenalty([(1, 1), (1, 2)])  # the first is for int only
    assert repr(LinearPenalty(2.0, up_to=3)) == "LinearPenalty(2.0, up_to=3)"
    assert repr(LinearPenalty(2.0)) == "LinearPenalty(2.0)"
    assert repr(QuadraticPenalty(1.0)) == "QuadraticPenalty(1.0, 0.0)"
    assert repr(QuadraticPenalty(1.0, 2.0, 4)) == "QuadraticPenalty(1.0, 2.0, up_to=4)"
    assert repr(PiecewiseLinearPenalty([(1.0, 2)])) == "PiecewiseLinearPenalty([(1.0, 2)])"
    assert LinearPenalty(2.0)._make("real") == LinearPenalty(2.0)._make("real")
    assert not LinearPenalty(2.0)._make("real") == LinearPenalty(3.0)._make("real")
    assert isinstance(LinearPenalty(1.0), Penalty)


# -- Shared model helpers ------------------------------------------------------


def _every_path(arcs, sinks):
    """Every path from node 0 to a sink, as lists of arcs ``(origin, destination,
    ...)``."""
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


def _random_dag(rng, sinks_choice=True):
    n_nodes = rng.randint(6, 8)
    two_sinks = sinks_choice and rng.random() < 0.5
    sinks = {n_nodes - 2, n_nodes - 1} if two_sinks else {n_nodes - 1}
    pairs = [
        (origin, destination)
        for origin in range(n_nodes)
        if origin not in sinks
        for destination in range(origin + 1, n_nodes)
        if rng.random() < 0.6
    ]
    return n_nodes, sinks, pairs


def _build(n_nodes, sinks, arcs, register):
    """A graph: the cost, what *register* adds, and the arcs ``(origin, destination,
    cost, *values)`` with ``(cost, *values)`` as their consumption; returns it and
    ``{arc_id: arc}``."""
    rg = ResourceGraph()
    presets.add_cost_resource(rg)
    register(rg)
    for node_id in range(n_nodes):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id in sinks))
    by_id = {}
    for arc in arcs:
        by_id[rg.add_arc((arc[2], *arc[3:]), arc[0], arc[1], cost=arc[2])] = arc
    return rg, by_id


def _bidirectional(half_way_point, critical_resource_index):
    params = AlgorithmParams()
    params.half_way_point = half_way_point
    params.critical_resource_index = critical_resource_index
    return params


SIDES = [
    None,
    LinearPenalty(2.0),
    LinearPenalty(1.5, up_to=2),
    PiecewiseLinearPenalty([(1.0, 1), (4.0, None)]),
    QuadraticPenalty(1.0, 0.5),
    QuadraticPenalty(0.5, 0.0, up_to=3),
]

# -- The soft range ------------------------------------------------------------


def _random_soft_range(seed):
    """A random DAG, arcs ``(origin, destination, cost, clock, load)``, a range of 3 to
    7 up to 0 to 3 more at the sinks, and its sides (at least one soft)."""
    rng = random.Random(seed)
    n_nodes, sinks, pairs = _random_dag(rng)
    arcs = []
    for origin, destination in pairs:
        load = rng.randint(0, 3)
        arcs.append((origin, destination, rng.randint(-5, 5) + 2 * load, rng.randint(1, 3), load))
    minimum = rng.randint(3, 7)
    below, above = SIDES[seed % len(SIDES)], SIDES[(seed // len(SIDES)) % len(SIDES)]
    if below is None and above is None:
        below = LinearPenalty(3.0)
    return n_nodes, sinks, arcs, minimum, minimum + rng.randint(0, 3), below, above


def _range_best(arcs, sinks, minimum, maximum, below, above, scale):
    """The best cost over every path, and each path's cost, ``{tuple(path): cost}``."""
    costs = {}
    for path in _every_path(arcs, sinks):
        total = scale * sum(arc[4] for arc in path)
        shortfall, excess = minimum - total, total - maximum
        if _allows(below, shortfall) and _allows(above, excess):
            costs[tuple(path)] = (
                sum(arc[2] for arc in path) + _py_cost(below, shortfall) + _py_cost(above, excess)
            )
    return min(costs.values(), default=None), costs


@pytest.mark.parametrize("seed", range(36))
def test_soft_range_matches_every_path(seed):
    """Forward (Simple, Pushing, Pulling; preprocessing on and off), backward and
    bidirectional, the minimum at every sink: the best path, its cost with its
    penalties.

    A floor (*below* hard, or limited short of the minimum) is forward only: the other
    directions raise RuntimeError.
    """
    n_nodes, sinks, arcs, minimum, maximum, below, above = _random_soft_range(seed)
    floor = _py_limit(below) is not None and minimum - _py_limit(below) > 0
    for resource_type, scale in (("int", 1), ("real", 0.75)):
        scaled = [(o, d, c, t, scale * load) for o, d, c, t, load in arcs]
        best, costs = _range_best(arcs, sinks, minimum, maximum, below, above, scale)

        def register(rg, t=resource_type):
            presets.add_capacity_resource(rg, "real", 1000.0)  # a clock, for the half-way point
            presets.add_range_resource(
                rg, t, maximum, minimum=minimum, min_at=sinks, below=below, above=above
            )

        runs = [(a, p, "forward", None) for a in ("simple", "pushing", "pulling") for p in (1, 0)]
        runs += [("simple", 1, "backward", None), ("simple", 1, "bidirectional", 4.0)]
        for algorithm, preprocess, direction, half_way in runs:
            rg, by_id = _build(n_nodes, sinks, scaled, register)
            params = None if half_way is None else _bidirectional(half_way, 1)
            if direction != "forward" and floor:
                assert rg.check_model(direction)
                with pytest.raises(RuntimeError):
                    rg.solve(direction=direction, params=params)
                continue
            solutions = rg.solve(
                algorithm=algorithm,
                preprocess=bool(preprocess),
                direction=direction,
                params=params,
            ).solutions
            where = (resource_type, algorithm, preprocess, direction)
            assert rg._registered_order[-1] == f"penalized_{resource_type}"
            if best is None:
                assert not solutions, where
                continue
            assert min(s.cost for s in solutions) == pytest.approx(best), where
            for solution in solutions:
                path = tuple(arcs[scaled.index(by_id[arc_id])] for arc_id in solution.path_arc_ids)
                assert solution.cost == pytest.approx(costs[path]), where


def test_soft_range_with_a_sink_left_out_of_min_at_is_refused_backward():
    """Sink 3 is not in min_at, and its path is short of the minimum: forward, it pays
    nothing there; the model checks see that a backward reading would charge it."""
    arcs = [(0, 1, 1.0, 2), (1, 2, 1.0, 1), (1, 3, 1.0, 0)]

    def register(rg):
        presets.add_range_resource(rg, "int", 5, minimum=3, min_at=[2], below=LinearPenalty(4.0))

    rg, _ = _build(4, {2, 3}, arcs, register)
    assert rg.check_model("forward") == []
    assert rg.check_model("backward")
    assert rg.check_model("bidirectional")
    assert sorted(s.cost for s in rg.solve().solutions) == pytest.approx([2.0, 2.0])


@pytest.mark.parametrize("seed", range(6))
def test_soft_range_beside_an_ng_path_memory(seed):
    """A third type: the int_set memory goes in the same total-cost graph; on a DAG it
    forbids nothing."""
    n_nodes, sinks, arcs, minimum, maximum, below, above = _random_soft_range(seed)
    best, _ = _range_best(arcs, sinks, minimum, maximum, below, above, 1)
    memory_arcs = [(o, d, c, load, set()) for o, d, c, _, load in arcs]

    def register(rg):
        presets.add_range_resource(
            rg, "int", maximum, minimum=minimum, min_at=sinks, below=below, above=above
        )
        presets.add_ng_path_resource(rg, "int_set", {v: range(n_nodes) for v in range(n_nodes)})

    rg, _ = _build(n_nodes, sinks, memory_arcs, register)
    solutions = rg.solve().solutions
    assert rg._graph_canonical[0] == "real" and "int_set" in rg._graph_canonical
    if best is None:
        assert not solutions
    else:
        assert min(s.cost for s in solutions) == pytest.approx(best)


# -- The soft window -----------------------------------------------------------

LATE = [
    LinearPenalty(3.0),
    LinearPenalty(2.0, up_to=3),
    PiecewiseLinearPenalty([(1.0, 2), (5.0, None)]),
    QuadraticPenalty(0.5, 1.0),
]


def _random_soft_window(seed):
    """A random DAG, arcs ``(origin, destination, cost, travel time)``, and a window per
    node; cheap arcs are slow, so the cheapest paths arrive late."""
    rng = random.Random(seed)
    n_nodes, sinks, pairs = _random_dag(rng)
    arcs = []
    for origin, destination in pairs:
        time = rng.randint(1, 4)
        arcs.append((origin, destination, rng.randint(-3, 3) - 2 * time, time))
    windows = {0: (0, 1000)}
    for node_id in range(1, n_nodes):
        earliest = rng.randint(0, 2 * node_id)
        windows[node_id] = (earliest, earliest + rng.randint(0, 3))
    return n_nodes, sinks, arcs, windows, LATE[seed % len(LATE)]


def _window_costs(arcs, sinks, windows, late, scale):
    """Each feasible path's cost: wait when early, pay ``late`` at each late arrival."""
    costs = {}
    for path in _every_path(arcs, sinks):
        time, cost, feasible = 0.0, 0.0, True
        for origin, destination, arc_cost, travel in path:
            earliest, latest = windows[destination]
            time = max(scale * earliest, time + scale * travel)
            lateness = time - scale * latest
            feasible = feasible and _allows(late, lateness)
            cost += arc_cost + _py_cost(late, lateness)
        if feasible:
            costs[tuple(path)] = cost
    return min(costs.values(), default=None), costs


@pytest.mark.parametrize("seed", range(32))
def test_soft_window_matches_every_path(seed):
    n_nodes, sinks, arcs, windows, late = _random_soft_window(seed)
    for resource_type, scale in (("int", 1), ("real", 0.5)):
        scaled = [(o, d, c, scale * t) for o, d, c, t in arcs]
        by_node = {v: (scale * e, scale * lt) for v, (e, lt) in windows.items()}
        if resource_type == "int":
            by_node = {v: (int(e), int(lt)) for v, (e, lt) in by_node.items()}
            scaled = [(o, d, c, int(t)) for o, d, c, t in scaled]
        best, costs = _window_costs(arcs, sinks, windows, late, scale)
        for algorithm in ("simple", "pushing", "pulling"):
            for preprocess in (True, False):
                rg, by_id = _build(
                    n_nodes,
                    sinks,
                    scaled,
                    lambda g, t=resource_type: presets.add_window_resource(
                        g, t, by_node, late=late
                    ),
                )
                solutions = rg.solve(algorithm=algorithm, preprocess=preprocess).solutions
                where = (resource_type, algorithm, preprocess)
                if best is None:
                    assert not solutions, where
                    continue
                assert min(s.cost for s in solutions) == pytest.approx(best), where
                for solution in solutions:
                    path = tuple(
                        arcs[scaled.index(by_id[arc_id])] for arc_id in solution.path_arc_ids
                    )
                    assert solution.cost == pytest.approx(costs[path]), where


def test_soft_window_is_forward_only():
    windows = {0: (0, 100), 1: (0, 2), 2: (0, 100)}
    arcs = [(0, 1, 0.0, 5), (1, 2, 0.0, 1)]
    rg, _ = _build(
        3,
        {2},
        arcs,
        lambda g: presets.add_window_resource(g, "int", windows, late=LinearPenalty(1.0)),
    )
    assert rg.check_model("forward") == []
    assert rg.check_model("backward")
    assert rg.solve().solutions[0].cost == pytest.approx(3.0)  # 3 late at node 1
    with pytest.raises(RuntimeError):
        rg.solve(direction="backward")


def test_soft_window_default_max_bounds_the_nodes_without_a_window():
    """Node 1 has no window: [0, default_max]; arriving at 5 is 3 late."""
    arcs = [(0, 1, 0.0, 5), (1, 2, 0.0, 1)]
    rg, _ = _build(
        3,
        {2},
        arcs,
        lambda g: presets.add_window_resource(
            g, "int", {0: (0, 100), 2: (0, 100)}, default_max=2, late=LinearPenalty(1.0)
        ),
    )
    assert rg.solve().solutions[0].cost == pytest.approx(3.0)


# -- Hard by default, and the total-cost graph ---------------------------------


def _class_name(rg):
    rg.update()
    return type(rg._graph).__name__


def test_hard_sides_keep_todays_graph():
    """Every penalty None: the class and the solutions of the hard presets."""
    arcs = [(0, 1, 1.0, 2), (0, 2, 4.0, 1), (1, 3, 1.0, 0), (2, 3, 1.0, 3), (1, 2, 1.0, 1)]
    hard, _ = _build(
        4, {3}, arcs, lambda g: presets.add_range_resource(g, "int", 5, minimum=3, min_at=[3])
    )
    explicit, _ = _build(
        4,
        {3},
        arcs,
        lambda g: presets.add_range_resource(
            g, "int", 5, minimum=3, min_at=[3], below=None, above=None
        ),
    )
    assert _class_name(hard) == _class_name(explicit) == "_real_int_resource_graph"
    assert [s.cost for s in hard.solve().solutions] == [s.cost for s in explicit.solve().solutions]
    windows = {v: (0, 100) for v in range(4)}
    window, _ = _build(4, {3}, arcs, lambda g: presets.add_window_resource(g, "int", windows))
    assert _class_name(window) == "_real_int_resource_graph"


def test_a_soft_side_makes_a_total_cost_graph():
    arcs = [(0, 1, 1.0, 2), (1, 2, 1.0, 1)]
    for register in (
        lambda g: presets.add_range_resource(g, "int", 1, above=LinearPenalty(5.0)),
        lambda g: presets.add_range_resource(g, "real", 9, 4, [2], below=LinearPenalty(1.0)),
        lambda g: presets.add_window_resource(g, "int", {1: (0, 1)}, late=LinearPenalty(1.0)),
        # A penalty whose limit is 0 is hard, but its type is still the penalised one.
        lambda g: presets.add_range_resource(g, "int", 9, above=LinearPenalty(1.0, up_to=0)),
    ):
        rg, _ = _build(3, {2}, arcs, register)
        assert _class_name(rg).startswith("_tc_")
    rg, _ = _build(
        3, {2}, arcs, lambda g: presets.add_range_resource(g, "int", 1, above=LinearPenalty(5.0))
    )
    assert rg.solve().solutions[0].cost == pytest.approx(2.0 + 5.0 * 2)


def test_registration_order_and_consumption_order_are_kept():
    """Cost, a soft int range, a real capacity: each arc's (cost, load, weight) goes to
    its resource whatever the class's slot order."""
    arcs = [(0, 1, 1.0, 3, 1.0), (0, 1, 2.0, 0, 9.0), (1, 2, 1.0, 1, 1.0)]

    def register(rg):
        presets.add_range_resource(rg, "int", 2, above=LinearPenalty(10.0))
        presets.add_capacity_resource(rg, "real", 5.0)

    rg, _ = _build(3, {2}, arcs, register)
    # 0-1 (load 3, weight 1) then 1-2: 2 over the maximum, cost 2 + 20; the other arc weighs 9.
    assert rg.solve().solutions[0].cost == pytest.approx(22.0)
    assert rg._full_registration_order == ["real", "penalized_int", "real"]


def test_two_soft_ranges_of_one_type_keep_their_values():
    """Two penalised int resources: each arc's two loads go to the ranges in the order they
    were registered (A at most 3, 10 per unit over; B at most 5, 1 per unit over)."""
    arcs = [(0, 1, 1.0, 4, 0), (1, 2, 1.0, 0, 0), (0, 2, 5.0, 0, 6)]

    def register(rg):
        presets.add_range_resource(rg, "int", 3, above=LinearPenalty(10.0))
        presets.add_range_resource(rg, "int", 5, above=LinearPenalty(1.0))

    rg, _ = _build(3, {2}, arcs, register)
    # 0-1-2: 2 + 10 (A one over); 0-2: 5 + 1 (B one over).
    assert sorted(s.cost for s in rg.solve().solutions) == pytest.approx([6.0, 12.0])


def test_clone_and_solver_of_a_total_cost_graph():
    arcs = [(0, 1, 1.0, 4), (1, 2, 1.0, 1), (0, 2, 9.0, 0)]
    rg, _ = _build(
        3, {2}, arcs, lambda g: presets.add_range_resource(g, "int", 3, above=LinearPenalty(1.0))
    )
    expected = rg.solve().solutions[0].cost
    assert expected == pytest.approx(4.0)  # 2 for the arcs, 2 over the maximum
    assert rg.clone().solve().solutions[0].cost == pytest.approx(expected)
    solver = rg.solver()
    assert solver.solve().solutions[0].cost == pytest.approx(expected)
    assert solver.solve().solutions[0].cost == pytest.approx(expected)


def test_buckets_on_a_penalised_resource():
    """BucketAlgorithmParams name the soft range by its registration position."""
    arcs = [(0, 1, 1.0, 4), (1, 2, 1.0, 1), (0, 2, 9.0, 0)]
    rg, _ = _build(
        3, {2}, arcs, lambda g: presets.add_range_resource(g, "int", 3, above=LinearPenalty(1.0))
    )
    params = BucketAlgorithmParams(bucket_width=2, bucket_resource_pos=1)
    assert rg.solve(params=params).solutions[0].cost == pytest.approx(4.0)


# -- Refusals ------------------------------------------------------------------


def test_soft_presets_refuse_like_the_hard_ones():
    rg = ResourceGraph()
    presets.add_cost_resource(rg)
    with pytest.raises(ValueError, match="min_at"):
        presets.add_range_resource(rg, "int", 5, minimum=2, below=LinearPenalty(1.0))
    with pytest.raises(ValueError, match="above the maximum"):
        presets.add_range_resource(rg, "int", 5, 6, [1], above=LinearPenalty(1.0))
    with pytest.raises(ValueError):
        presets.add_range_resource(rg, "int", 5, above=LinearPenalty(-1.0))
    with pytest.raises(ValueError, match="integers"):
        presets.add_window_resource(rg, "int", {}, late=LinearPenalty(1.0, up_to=0.5))
    with pytest.raises(TypeError, match="late"):
        presets.add_window_resource(rg, "int", {}, late=3.0)
    with pytest.raises(TypeError, match="below"):
        presets.add_range_resource(rg, "int", 5, below="hard")
    assert rg._pending and len(rg._pending) == 1  # nothing registered by the refusals


def test_soft_presets_need_the_cost_first_and_an_unbuilt_graph():
    rg = ResourceGraph()
    with pytest.raises(ValueError, match="cost"):
        presets.add_range_resource(rg, "int", 5, above=LinearPenalty(1.0))
    presets.add_cost_resource(rg)
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.update()
    with pytest.raises(RuntimeError, match="add_window_resource"):
        presets.add_window_resource(rg, "int", {}, late=LinearPenalty(1.0))
