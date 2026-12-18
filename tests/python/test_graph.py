#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT

import copy
import math
import os
import sys
from collections.abc import Callable
from typing import Any, TypeAlias, TypeVar

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

import pytest  # noqa: E402

np = pytest.importorskip("numpy")

import networkx as nx  # noqa: E402

from rcspp._core.graph import AlgorithmParams as CoreAlgorithmParams  # noqa: E402
from rcspp._core.graph import BucketAlgorithmParams as CoreBucketAlgorithmParams  # noqa: E402
from rcspp._core.graph import SearchDirection  # noqa: E402
from rcspp.graph import BucketAlgorithmParams, ResourceGraph  # noqa: E402
from rcspp.resource import (  # noqa: E402
    AdditionExtensionFunction,
    MinMaxFeasibilityFunction,
    SubsetDominanceFunction,
    TrivialCostFunction,
    TrivialFeasibilityFunction,
    UnionExtensionFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

# ── helpers ───────────────────────────────────────────────────────────────────


def make_resource_graph():
    """Return a ResourceGraph with a single real resource (addition + min/max)."""
    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction(),
        MinMaxFeasibilityFunction(0.0, 100.0),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    return rg


def make_diamond():
    """3-node diamond graph:

         0 --a0(cost 1)--> 1 --a2(cost 3)--> 2
         0 --a1(cost 5)--> 2

    Arc ids assigned by insertion order: a0=0, a1=1, a2=2.
    """
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1)
    rg.add_node(2, sink=True)
    rg.add_arc(1.0, 0, 1, cost=1.0)
    rg.add_arc(5.0, 0, 2, cost=5.0)
    rg.add_arc(3.0, 1, 2, cost=3.0)
    rg.update()
    return rg


# ── force_arc tests ────────────────────────────────────────────────────────────


def test_force_arc_by_id_removes_competing_in_arc():
    """force_arc(arc_id) on arc 2 (1→2) removes arc 1 (0→2, competing in-arc of node
    2)."""
    rg = make_diamond()

    removed = rg.force_arc(2)

    assert sorted(removed) == [1], f"Expected [1], got {removed}"
    assert rg.get_arc(2) is not None, "Forced arc was removed"
    assert rg.get_arc(1) is None, "Competing arc still active"
    assert rg.get_arc(0) is not None, "Unrelated arc was removed"
    assert rg.number_of_arcs() == 2


def test_force_arc_by_id_removes_competing_out_arc():
    """force_arc(arc_id) on arc 0 (0→1) removes arc 1 (0→2, competing out-arc of node
    0)."""
    rg = make_diamond()

    removed = rg.force_arc(0)

    assert sorted(removed) == [1], f"Expected [1], got {removed}"
    assert rg.get_arc(0) is not None
    assert rg.get_arc(1) is None
    assert rg.get_arc(2) is not None
    n0 = rg.get_node(0)
    assert len(n0.out_arcs) == 1 and n0.out_arcs[0].id == 0


def test_force_arc_by_id_removes_both_sides():
    """force_arc(arc_id) on arc 1 (0→2) removes arc 0 (out of 0) and arc 2 (in to 2)."""
    rg = make_diamond()

    removed = rg.force_arc(1)

    assert sorted(removed) == [0, 2], f"Expected [0, 2], got {sorted(removed)}"
    assert rg.get_arc(1) is not None, "Forced arc was removed"
    assert rg.get_arc(0) is None
    assert rg.get_arc(2) is None
    assert rg.number_of_arcs() == 1


def test_force_arc_by_arc_object():
    """force_arc(arc) overload produces the same result as force_arc(arc_id)."""
    rg = make_diamond()
    arc = rg.get_arc(1)

    removed = rg.force_arc(arc)

    assert sorted(removed) == [0, 2], f"Expected [0, 2], got {sorted(removed)}"
    assert rg.number_of_arcs() == 1


def test_force_arc_nonexistent_id():
    """force_arc on a missing arc_id returns [] without modifying the graph."""
    rg = make_diamond()

    removed = rg.force_arc(99)

    assert removed == [], f"Expected [], got {removed}"
    assert rg.number_of_arcs() == 3


def test_force_arc_already_unique():
    """force_arc when the arc is already the only arc on both ends returns []."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc(1.0, 0, 1, cost=1.0)
    rg.update()

    removed = rg.force_arc(0)

    assert removed == [], f"Expected [], got {removed}"
    assert rg.get_arc(0) is not None
    assert rg.number_of_arcs() == 1


def test_force_arc_parallel_arcs_dedup():
    """Parallel arcs (same origin→destination) appear in both lists but are counted
    once."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc(1.0, 0, 1, cost=1.0)
    rg.add_arc(2.0, 0, 1, cost=2.0)
    rg.update()

    removed = rg.force_arc(0)

    assert removed == [1], f"Expected [1], got {removed}"
    assert rg.number_of_arcs() == 1


def test_force_arc_removed_arcs_are_restorable():
    """Arcs removed by force_arc land in the removed-arc pool and can be restored."""
    rg = make_diamond()

    rg.force_arc(2)  # removes arc 1

    assert 1 in rg.removed_arc_ids()
    rg.restore_arc(1)
    assert rg.get_arc(1) is not None
    assert rg.number_of_arcs() == 3


def test_force_arc_solve_uses_forced_path():
    """After forcing arc 2 (1→2), solve must follow 0→1→2 (cost 4), not 0→2 (cost 5)."""
    rg = make_diamond()
    rg.force_arc(2)  # only path: 0→1→2, cost 1+3=4

    sols = rg.solve()

    assert len(sols) >= 1, "Expected at least one solution"
    assert math.isclose(
        sols[0].cost, 4.0, abs_tol=1e-6
    ), f"Expected cost 4.0 after forcing arc 2, got {sols[0].cost}"
    assert sols[0].path_node_ids == [0, 1, 2]


# ── update_reduced_costs numpy tests ──────────────────────────────────────────


def _make_rg_with_rows():
    """2-arc graph where arc costs are set via rows.

    Arc 0 (0→1): base cost=10, row index=0 coef=1  → reduced = 10 - duals[0]
    Arc 1 (1→2): base cost=20, row index=1 coef=2  → reduced = 20 - 2*duals[1]
    """
    from rcspp.graph import Row

    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction(),
        MinMaxFeasibilityFunction(0.0, 100.0),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_node(0, source=True)
    rg.add_node(1)
    rg.add_node(2, sink=True)
    rg.add_arc(1.0, 0, 1, cost=10.0, rows=[Row(0, 1.0)])
    rg.add_arc(1.0, 1, 2, cost=20.0, rows=[Row(1, 2.0)])
    rg.update()
    return rg


def test_update_reduced_costs_numpy_1d():
    """update_reduced_costs accepts a 1-D numpy array and applies it correctly."""
    rg = _make_rg_with_rows()
    duals = np.array([3.0, 4.0])  # reduced: arc0 = 10-3=7, arc1 = 20-8=12

    rg.update_reduced_costs(duals)
    sols = rg.solve(preprocess=False)

    assert len(sols) >= 1
    assert math.isclose(
        sols[0].cost, 7.0 + 12.0, abs_tol=1e-6
    ), f"Expected 19.0, got {sols[0].cost}"


# ── remove_arcs / restore_arcs bulk tests ────────────────────────────────────


def test_remove_arcs_list():
    """remove_arcs(list) removes exactly the requested arcs."""
    rg = make_diamond()

    removed = rg.remove_arcs([0, 2])

    assert sorted(removed) == [0, 2]
    assert rg.get_arc(0) is None
    assert rg.get_arc(2) is None
    assert rg.get_arc(1) is not None
    assert rg.number_of_arcs() == 1


def test_remove_arcs_numpy():
    """remove_arcs(np.array) produces the same result as the list overload."""
    rg = make_diamond()

    removed = rg.remove_arcs(np.array([0, 2], dtype=np.intp))

    assert sorted(removed) == [0, 2]
    assert rg.number_of_arcs() == 1


def test_remove_arcs_skips_missing():
    """remove_arcs silently ignores ids not present in the graph."""
    rg = make_diamond()

    removed = rg.remove_arcs([0, 99])

    assert removed == [0]
    assert rg.number_of_arcs() == 2


def test_restore_arcs_list():
    """restore_arcs(list) restores exactly the requested arcs."""
    rg = make_diamond()
    rg.remove_arcs([0, 2])

    restored = rg.restore_arcs([0, 2])

    assert sorted(restored) == [0, 2]
    assert rg.number_of_arcs() == 3


def test_restore_arcs_numpy():
    """restore_arcs(np.array) produces the same result as the list overload."""
    rg = make_diamond()
    rg.remove_arcs([0, 2])

    restored = rg.restore_arcs(np.array([0, 2], dtype=np.intp))

    assert sorted(restored) == [0, 2]
    assert rg.number_of_arcs() == 3


def test_restore_arcs_skips_missing():
    """restore_arcs silently ignores ids not in the removed-arc pool."""
    rg = make_diamond()
    rg.remove_arcs([1])

    restored = rg.restore_arcs([1, 99])

    assert restored == [1]


def test_remove_restore_arcs_roundtrip():
    """Bulk remove then bulk restore leaves the graph identical."""
    rg = make_diamond()
    ids = [0, 1, 2]

    rg.remove_arcs(ids)
    assert rg.number_of_arcs() == 0

    rg.restore_arcs(ids)
    assert rg.number_of_arcs() == 3
    for arc_id in ids:
        assert rg.get_arc(arc_id) is not None


def test_update_reduced_costs_numpy_matches_list():
    """Numpy array and plain list produce identical reduced costs."""
    rg_np = _make_rg_with_rows()
    rg_list = _make_rg_with_rows()
    duals_list = [5.0, 3.0]
    duals_np = np.array(duals_list)

    rg_np.update_reduced_costs(duals_np)
    rg_list.update_reduced_costs(duals_list)

    sols_np = rg_np.solve(preprocess=False)
    sols_list = rg_list.solve(preprocess=False)

    assert len(sols_np) >= 1 and len(sols_list) >= 1
    assert math.isclose(sols_np[0].cost, sols_list[0].cost, abs_tol=1e-9)


# ── add_arc predicted-id tests ────────────────────────────────────────────────


def test_add_arc_returns_sequential_ids():
    """add_arc returns 0, 1, 2, … in insertion order."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1)
    rg.add_node(2, sink=True)

    id0 = rg.add_arc(1.0, 0, 1, cost=1.0)
    id1 = rg.add_arc(5.0, 0, 2, cost=5.0)
    id2 = rg.add_arc(3.0, 1, 2, cost=3.0)

    assert id0 == 0
    assert id1 == 1
    assert id2 == 2


def test_add_arc_predicted_id_matches_get_arc():
    """The id returned by add_arc is the id under which the arc is stored after
    flush."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)

    arc_id = rg.add_arc(2.5, 0, 1, cost=2.5)
    rg.update()

    arc = rg.get_arc(arc_id)
    assert arc is not None
    assert arc.id == arc_id
    assert math.isclose(arc.cost, 2.5)


def test_add_arc_ids_continue_across_flushes():
    """IDs are monotonically increasing even when arcs are flushed in batches."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1)
    rg.add_node(2, sink=True)

    id0 = rg.add_arc(1.0, 0, 1, cost=1.0)
    rg.update()  # flush first arc

    id1 = rg.add_arc(2.0, 1, 2, cost=2.0)
    rg.update()  # flush second arc

    assert id0 == 0
    assert id1 == 1
    assert rg.get_arc(id0) is not None
    assert rg.get_arc(id1) is not None


def test_add_arc_id_survives_remove_restore():
    """IDs continue incrementing after a remove/restore cycle; the slot is reused."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1)
    rg.add_node(2, sink=True)

    id0 = rg.add_arc(1.0, 0, 1, cost=1.0)
    id1 = rg.add_arc(5.0, 0, 2, cost=5.0)
    rg.update()

    rg.remove_arc(id0)
    rg.restore_arc(id0)

    id2 = rg.add_arc(3.0, 1, 2, cost=3.0)
    rg.update()

    assert id2 == 2  # next id after 0 and 1
    assert rg.get_arc(id0) is not None
    assert rg.get_arc(id1) is not None
    assert rg.get_arc(id2) is not None


# ── arcs no path could use ────────────────────────────────────────────────────


def test_add_arc_into_a_source_is_refused():
    """An arc into a source is on no path, so flushing it raises ValueError."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, source=True)
    rg.add_node(2, sink=True)
    rg.add_arc(-5.0, 0, 1, cost=-5.0)

    with pytest.raises(ValueError, match="arc 0 -> 1 enters source 1"):
        rg.update()


def test_add_arc_out_of_a_sink_is_refused():
    """An arc out of a sink is on no path, so flushing it raises ValueError."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_node(2)
    rg.add_arc(-10.0, 1, 2, cost=-10.0)

    with pytest.raises(ValueError, match="arc 1 -> 2 leaves sink 1"):
        rg.update()


def test_refused_arc_leaves_the_graph_and_ids_consistent():
    """A refused flush adds none of its arcs, and later arcs keep their C++ ids."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1)
    rg.add_node(2, sink=True)
    kept = rg.add_arc(1.0, 0, 1, cost=1.0)
    rg.update()

    rg.add_arc(2.0, 1, 2, cost=2.0)  # valid, but in the refused batch
    refused = rg.add_arc(3.0, 2, 1, cost=3.0)  # leaves the sink
    rg.add_rows_to_arc(refused, (0, 1.0))
    with pytest.raises(ValueError, match="leaves sink 2"):
        rg.update()
    assert rg.number_of_arcs() == 1  # only the arc flushed before

    later = rg.add_arc(2.0, 1, 2, cost=2.0)
    rg.update()
    assert later == kept + 1
    assert rg.get_arc(later) is not None
    assert rg.get_arc(later).origin().id == 1
    assert rg.get_arc(later).destination().id == 2
    assert rg.solve().solutions[0].cost == pytest.approx(3.0)


# ── Arc.rows binding (P-1: live references kept alive by the arc) ──────────────


def test_arc_rows_are_live_references():
    """Arc.rows exposes the arc's row vector as live references — kept alive by the parent arc
    (return_value_policy::reference_internal), not as a frozen copy. Reads are correct and element
    mutation writes back into the arc's C++ vector. Guards against the gratuitous
    `return_value_policy::reference` override (no keep-alive) that P-1 removed.
    """
    rg = _make_rg_with_rows()  # arc 0 carries Row(index=0, coefficient=1.0)

    arc = rg.get_arc(0)
    rows = arc.rows
    assert len(rows) == 1
    assert rows[0].index == 0
    assert abs(rows[0].coefficient - 1.0) < 1e-12

    # Mutating through the returned reference writes back into the arc's vector (reference, not a
    # copy); re-reading via a fresh get_arc/rows observes the change.
    rows[0].coefficient = 9.0
    assert abs(rg.get_arc(0).rows[0].coefficient - 9.0) < 1e-12


# ── _parse_rg_class ───────────────────────────────────────────────────────────


def test_parse_rg_class_unknown_cpp_type():
    """_parse_rg_class returns None when a component is not in the Python registry."""
    from rcspp.graph import _parse_rg_class

    assert _parse_rg_class("_unknown_cpptype_resource_graph") is None


def test_parse_rg_class_non_matching_name():
    """_parse_rg_class returns None for names that don't fit the pattern."""
    from rcspp.graph import _parse_rg_class

    assert _parse_rg_class("not_a_resource_graph") is None
    assert _parse_rg_class("_") is None


def test_parse_rg_class_keeps_the_order_of_the_name():
    """_parse_rg_class returns the types in the order the name lists them, so that a
    class whose C++ template arguments are out of order can be refused."""
    from rcspp.graph import _parse_rg_class

    assert _parse_rg_class("_real_int_set_resource_graph") == ("real", "int_set")
    assert _parse_rg_class("_int_set_real_resource_graph") == ("int_set", "real")


# ── _ensure_graph error paths ─────────────────────────────────────────────────


def test_ensure_graph_no_resources_raises():
    """Update() on a graph with no resources registered raises ValueError."""
    rg = ResourceGraph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    with pytest.raises(ValueError, match="At least one resource"):
        rg.update()


def test_ensure_graph_first_resource_not_real_raises():
    """add_int_resource as the very first call raises ValueError."""
    rg = ResourceGraph()
    with pytest.raises(ValueError, match="first registered resource"):
        rg.add_int_resource(
            AdditionExtensionFunction(),
            TrivialFeasibilityFunction(),
            TrivialCostFunction(),
            ValueDominanceFunction(),
        )


def test_add_resource_after_graph_initialized_raises():
    """add_real_resource after the graph has been flushed raises RuntimeError."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.update()
    with pytest.raises(RuntimeError, match="Cannot call add_real_resource after"):
        rg.add_real_resource(
            AdditionExtensionFunction(),
            MinMaxFeasibilityFunction(0.0, 10.0),
            ValueCostFunction(),
            ValueDominanceFunction(),
        )


def test_ensure_graph_superset_lookup():
    """Registering real+int+bitset triggers the superset C++ class search."""
    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_int_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_bitset_resource(
        UnionExtensionFunction(),
        TrivialFeasibilityFunction(),
        TrivialCostFunction(),
        SubsetDominanceFunction(),
    )
    # No direct class for (real, int, bitset); a superset class is selected.
    rg.update()
    assert "bitset" in rg._graph_canonical
    assert "int_set" in rg._graph_canonical


# ── _resolve with concrete C++ object ────────────────────────────────────────


def test_resolve_with_concrete_cpp_object():
    """Passing a typed C++ function directly (not a generic descriptor) is accepted."""
    from rcspp.resource import (
        AdditionExtensionFunction_real,
        ValueCostFunction_real,
        ValueDominanceFunction_real,
    )

    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction_real(),
        MinMaxFeasibilityFunction(0.0, 100.0),
        ValueCostFunction_real(),
        ValueDominanceFunction_real(),
    )
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc(1.0, 0, 1, cost=1.0)
    rg.update()
    assert rg.number_of_arcs() == 1


# ── reserve() paths ───────────────────────────────────────────────────────────


def test_reserve_before_flush():
    """Reserve() before any flush stores a hint applied at flush time."""
    rg = make_resource_graph()
    rg.reserve(10, 20)
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc(1.0, 0, 1, cost=1.0)
    rg.update()
    assert rg.number_of_arcs() == 1


def test_reserve_after_flush():
    """Reserve() after flush forwards directly to the C++ graph."""
    rg = make_diamond()
    rg.reserve(10, 20)
    assert rg.number_of_arcs() == 3


# ── number_of_nodes / number_of_arcs ──────────────────────────────────────────


def test_number_of_nodes_and_arcs_count_buffered_items():
    """number_of_nodes and number_of_arcs flush first, so they count everything."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    assert rg.number_of_nodes() == 2
    assert rg.number_of_arcs() == 0
    rg.add_arc(1.0, 0, 1, cost=1.0)
    assert rg.number_of_arcs() == 1
    assert rg.number_of_nodes() == 2


# ── get_arcs ──────────────────────────────────────────────────────────────────


def test_get_arcs_between_nodes():
    """get_arcs returns all arcs between a pair of nodes."""
    rg = make_diamond()
    arcs = rg.get_arcs(0, 2)
    assert len(arcs) == 1
    assert arcs[0].id == 1


# ── update_arc ────────────────────────────────────────────────────────────────


def test_update_arc():
    """update_arc modifies an arc's resource consumption in place."""
    rg = make_diamond()
    arc = rg.get_arc(0)
    rg.update_arc(arc, 2.0)
    updated = rg.get_arc(0)
    assert updated is not None


# ── add_rows_to_arc with Row objects ─────────────────────────────────────────


def test_add_rows_to_arc_with_row_objects():
    """add_rows_to_arc accepts Row objects (not just tuples)."""
    from rcspp.graph import Row

    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc(1.0, 0, 1, cost=5.0)
    arc_id = 0
    rg.add_rows_to_arc(arc_id, [Row(0, 1.5)])
    rg.update()
    arc = rg.get_arc(arc_id)
    assert len(arc.rows) == 1
    assert arc.rows[0].index == 0
    assert abs(arc.rows[0].coefficient - 1.5) < 1e-12


def test_add_rows_to_arc_single_tuple():
    """add_rows_to_arc accepts a single (index, coeff) tuple."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc(1.0, 0, 1, cost=5.0)
    rg.add_rows_to_arc(0, (2, 3.0))
    rg.update()
    arc = rg.get_arc(0)
    assert len(arc.rows) == 1
    assert arc.rows[0].index == 2


# ── add_rows with numpy ───────────────────────────────────────────────────────


def test_add_rows_with_numpy_array():
    """add_rows accepts a 2-D numpy array (arc_id, row_index, coeff)."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc(1.0, 0, 1, cost=5.0)
    data = np.array([[0, 0, 1.0], [0, 1, 2.0]], dtype=np.float64)
    rg.add_rows(data)
    rg.update()
    arc = rg.get_arc(0)
    assert len(arc.rows) == 2


# ── sort_nodes ────────────────────────────────────────────────────────────────


def test_sort_nodes_default():
    """sort_nodes() without comparator sorts by ascending id."""
    rg = make_diamond()
    rg.sort_nodes()


def test_sort_nodes_with_comp():
    """sort_nodes(comp) with a custom comparator runs without error."""
    rg = make_diamond()
    rg.sort_nodes(lambda a, b: a.id < b.id)


# ── to_string / __str__ / __repr__ ───────────────────────────────────────────


def test_to_string_empty_graph():
    """to_string on an unflushed empty graph returns empty string."""
    rg = ResourceGraph()
    assert rg.to_string() == ""


def test_str_and_repr():
    """Str() is to_string(); repr() is a one-line summary that does not flush."""
    rg = make_diamond()
    assert str(rg) == rg.to_string()
    r = repr(rg)
    assert r.startswith("<ResourceGraph: ") and "\n" not in r


def test_repr_does_not_flush_a_refused_arc():
    """Repr() does not flush, so a buffered arc that would be refused cannot raise."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc(1.0, 1, 0, cost=1.0)  # leaves the sink: refused when flushed
    r = repr(rg)
    assert "2 nodes and 1 arcs buffered" in r
    with pytest.raises(ValueError):
        rg.update()


# ── solve() error paths ───────────────────────────────────────────────────────


def test_solve_negative_cost_index_raises():
    """Solve() with cost_index < 0 raises ValueError."""
    rg = make_diamond()
    with pytest.raises(ValueError, match="cost_index must be non-negative"):
        rg.solve(cost_index=-1)


def test_solve_unknown_algorithm_raises():
    """Solve() with an unrecognised algorithm string raises ValueError."""
    rg = make_diamond()
    with pytest.raises(ValueError, match="Unknown algorithm"):
        rg.solve(algorithm="not_an_algo")


def test_solve_with_bucket_params():
    """Solve() accepts BucketAlgorithmParams; selects bucket-based algorithm."""
    rg = make_diamond()
    params = BucketAlgorithmParams(bucket_width=10)
    result = rg.solve(algorithm="pushing", params=params)
    assert len(result) >= 1


# ── update_reduced_costs error / branch paths ─────────────────────────────────


def test_update_reduced_costs_negative_cost_index_raises():
    """update_reduced_costs with cost_index < 0 raises ValueError."""
    rg = _make_rg_with_rows()
    with pytest.raises(ValueError, match="cost_index must be non-negative"):
        rg.update_reduced_costs(np.array([1.0]), cost_index=-1)


def test_update_reduced_costs_empty_dict():
    """update_reduced_costs with an empty dict is a no-op (early return)."""
    rg = _make_rg_with_rows()
    rg.update_reduced_costs({})
    sols = rg.solve(preprocess=False)
    assert len(sols) >= 1


def test_update_reduced_costs_dict_nonempty():
    """update_reduced_costs accepts a non-empty dict of duals."""
    rg = _make_rg_with_rows()
    rg.update_reduced_costs({0: 3.0, 1: 4.0})
    sols = rg.solve(preprocess=False)
    assert len(sols) >= 1
    assert math.isclose(sols[0].cost, 7.0 + 12.0, abs_tol=1e-6)


def test_update_reduced_costs_list():
    """update_reduced_costs accepts a plain Python list as duals."""
    rg = _make_rg_with_rows()
    rg.update_reduced_costs([3.0, 4.0])
    sols = rg.solve(preprocess=False)
    assert len(sols) >= 1
    assert math.isclose(sols[0].cost, 7.0 + 12.0, abs_tol=1e-6)


# ── from_networkx error paths ─────────────────────────────────────────────────


def test_from_networkx_missing_source_raises():
    """from_networkx raises if no source node is set."""
    G = nx.DiGraph()
    G.add_node(0)
    G.add_node(1, sink=True)
    rg = make_resource_graph()
    with pytest.raises(ValueError, match="no source node"):
        rg.from_networkx(G)


def test_from_networkx_missing_sink_raises():
    """from_networkx raises if no sink node is set."""
    G = nx.DiGraph()
    G.add_node(0, source=True)
    G.add_node(1)
    rg = make_resource_graph()
    with pytest.raises(ValueError, match="no sink node"):
        rg.from_networkx(G)


def test_from_networkx_arc_missing_resource_when_registered_raises():
    """from_networkx with resources registered raises when arc lacks 'resource'."""
    G = nx.DiGraph()
    G.add_node(0, source=True)
    G.add_node(1, sink=True)
    G.add_edge(0, 1)  # no 'resource' attribute
    rg = make_resource_graph()
    with pytest.raises(ValueError, match="missing a 'resource' attribute"):
        rg.from_networkx(G)


def test_from_networkx_many_arcs_missing_resource_truncated_message():
    """from_networkx error message truncates after 5 missing arcs."""
    G = nx.DiGraph()
    G.add_node(0, source=True)
    for i in range(1, 8):
        G.add_node(i)
    G.add_node(8, sink=True)
    for i in range(1, 8):
        G.add_edge(0, i)  # no 'resource' on any arc
    G.add_edge(7, 8)
    rg = make_resource_graph()
    with pytest.raises(ValueError, match=r"more\)"):
        rg.from_networkx(G)


def test_from_networkx_arc_missing_resource_no_resources_registered_raises():
    """from_networkx raises on arc missing 'resource' even with no resources
    registered."""
    G = nx.DiGraph()
    G.add_node(0, source=True)
    G.add_node(1, sink=True)
    G.add_edge(0, 1)  # no 'resource' attribute, no resources registered either
    rg = ResourceGraph()
    with pytest.raises(ValueError, match="missing 'resource' attribute"):
        rg.from_networkx(G)


# ── BucketAlgorithmParams ─────────────────────────────────────────────────────


def test_bucket_params_init_with_positions():
    """BucketAlgorithmParams stores positions and forwards kwargs to C++."""
    params = BucketAlgorithmParams(bucket_width=50, bucket_resource_pos=0, sort_resource_pos=0)
    assert params._bucket_resource_pos == 0
    assert params._sort_resource_pos == 0


def test_bucket_params_getattr():
    """BucketAlgorithmParams.__getattr__ forwards non-underscore names to C++."""
    params = BucketAlgorithmParams(bucket_width=50)
    assert params.bucket_width == 50


def test_bucket_params_getattr_private_raises():
    """BucketAlgorithmParams.__getattr__ raises AttributeError for _ names."""
    params = BucketAlgorithmParams()
    with pytest.raises(AttributeError):
        _ = params._nonexistent_private_attr


def test_bucket_params_setattr_public():
    """BucketAlgorithmParams.__setattr__ forwards public names to C++."""
    params = BucketAlgorithmParams()
    params.bucket_width = 200
    assert params.bucket_width == 200


def test_bucket_params_to_cpp_with_positions():
    """_to_cpp resolves resource positions to C++ type/index."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc(1.0, 0, 1, cost=1.0)
    params = BucketAlgorithmParams(bucket_width=10, bucket_resource_pos=0, sort_resource_pos=0)
    result = rg.solve(algorithm="pushing", params=params)
    assert len(result) >= 1


def test_bucket_params_to_cpp_out_of_range_raises():
    """_to_cpp raises ValueError when position is out of range."""
    rg = make_resource_graph()
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc(1.0, 0, 1, cost=1.0)
    params = BucketAlgorithmParams(bucket_width=10, bucket_resource_pos=99)
    with pytest.raises(ValueError, match="out of range"):
        rg.solve(params=params)


def test_prune_by_incumbent_is_settable():
    """prune_by_incumbent is bound, off by default, and usable in a solve."""
    from rcspp.graph import AlgorithmParams

    params = AlgorithmParams()
    assert params.prune_by_incumbent is False
    params.prune_by_incumbent = True
    assert params.prune_by_incumbent is True
    sols = make_diamond().solve(upper_bound=4.5, params=params)
    assert [round(s.cost, 6) for s in sols] == [4.0]


def test_bucket_params_kwargs_forwarded():
    """BucketAlgorithmParams kwargs are forwarded to the underlying C++ object."""
    params = BucketAlgorithmParams(bucket_width=50, max_solutions=3)
    assert params.max_solutions == 3


# MARK: Copies of the algorithm parameters

# copy.copy or copy.deepcopy, as the tests take them.
Copier: TypeAlias = Callable[[Any], Any]

_CoreParams = TypeVar("_CoreParams", bound=CoreAlgorithmParams)


def _public_fields(params: object) -> dict[str, object]:
    """Every public field of params and its value, the methods left out."""
    return {
        name: getattr(params, name)
        for name in dir(params)
        if not name.startswith("_") and not callable(getattr(params, name))
    }


def _changed_core_params(params: _CoreParams) -> _CoreParams:
    """Sets fields of the engine's params away from their defaults, and returns them."""
    params.max_solutions = 7
    params.timeout_s = 2.5
    params.seed = 11
    params.direction = SearchDirection.Backward
    params.dominance_ignored_components = {1, 2}
    return params


@pytest.mark.parametrize("copier", [copy.copy, copy.deepcopy])
def test_core_algorithm_params_copy_every_field_independently(copier: Copier) -> None:
    """A copy of the engine's AlgorithmParams has every field, and changing one leaves
    the other."""
    params = _changed_core_params(CoreAlgorithmParams())
    copied: CoreAlgorithmParams = copier(params)
    assert type(copied) is CoreAlgorithmParams
    assert copied is not params
    assert _public_fields(copied) == _public_fields(params)
    params.max_solutions = 1
    params.dominance_ignored_components = set()
    assert copied.max_solutions == 7
    assert _public_fields(copied)["dominance_ignored_components"] == frozenset({1, 2})


@pytest.mark.parametrize("copier", [copy.copy, copy.deepcopy])
def test_core_bucket_params_copy_keeps_the_bucket_fields(copier: Copier) -> None:
    """A copy of the engine's BucketAlgorithmParams stays one: the bucket fields are
    copied too."""
    params = _changed_core_params(CoreBucketAlgorithmParams())
    params.bucket_width = 25
    params.bucket_resource_type = "real"
    copied: CoreBucketAlgorithmParams = copier(params)
    assert type(copied) is CoreBucketAlgorithmParams
    assert _public_fields(copied) == _public_fields(params)
    params.bucket_width = 1
    assert copied.bucket_width == 25
    assert copied.max_solutions == 7


@pytest.mark.parametrize("copier", [copy.copy, copy.deepcopy])
def test_bucket_params_copy_does_not_share_the_engine_params(copier: Copier) -> None:
    """A copy of BucketAlgorithmParams keeps its positions and has engine params of its
    own."""
    params = BucketAlgorithmParams(
        bucket_width=40, bucket_resource_pos=0, sort_resource_pos=1, max_solutions=5
    )
    copied: BucketAlgorithmParams = copier(params)
    assert type(copied) is BucketAlgorithmParams
    assert copied._bucket_resource_pos == 0  # pyright: ignore[reportPrivateUsage]
    assert copied._sort_resource_pos == 1  # pyright: ignore[reportPrivateUsage]

    # Changed on the original, the engine params of the copy keep their values.
    params.bucket_width = 1
    params.max_solutions = 1
    assert copied.bucket_width == 40
    assert copied.max_solutions == 5


# ── The extension's solve() and getters ──────────────────────────────────────


@pytest.mark.parametrize(
    "left_out", [(), ("algorithm",), ("upper_bound",), ("algorithm", "upper_bound")]
)
def test_core_solve_runs_bucket_params_whatever_arguments_are_left_out(left_out):
    """The extension's solve() runs a bucket search for BucketAlgorithmParams.

    It does in every call form. It used to fall back to a plain search, ignoring the
    bucket settings and their checks, when algorithm or upper_bound was left out. The
    bucket index check shows which search ran.
    """
    from rcspp._core.graph import Algorithm
    from rcspp._core.graph import BucketAlgorithmParams as CoreBucketAlgorithmParams

    arguments = {"algorithm": Algorithm.Simple, "upper_bound": math.inf}
    for name in left_out:
        del arguments[name]
    rg = make_diamond()
    params = CoreBucketAlgorithmParams()
    params.bucket_resource_index = 5
    with pytest.raises(ValueError, match="bucket_resource_index 5 out of range"):
        rg._graph.solve(params=params, **arguments)


def test_getters_return_none_for_an_unknown_id():
    """get_node, get_arc and get_removed_arc return None, as their stubs now say."""
    rg = make_diamond()
    assert rg.get_node(99) is None
    assert rg.get_arc(99) is None
    assert rg.get_removed_arc(0) is None
    rg.remove_arc(0)
    assert rg.get_arc(0) is None
    assert rg.get_removed_arc(0) is not None


# ── ResourceGraph() takes no graph ────────────────────────────────────────────


def test_resource_graph_constructor_takes_no_graph():
    """A graph is imported with from_networkx, once the resources are registered."""
    G = nx.DiGraph()
    G.add_node(0, source=True)
    G.add_node(1, sink=True)
    G.add_edge(0, 1, resource=(1.0,), cost=2.0)
    with pytest.raises(TypeError):
        ResourceGraph(G)  # type: ignore[call-arg]
