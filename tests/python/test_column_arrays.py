#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""ColumnArrays: a solve's paths below a threshold as column arrays, in one call
(SolveResult.column_arrays), and columns built in Python."""

import gc
import math
import os
import sys
from collections.abc import Callable
from typing import Any

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../python/src"))

from rcspp._core.graph import (  # noqa: E402
    Column,
    ColumnArrays,
    Row,
    Solution,
    SolveResult,
)
from rcspp.graph import ResourceGraph  # noqa: E402
from rcspp.resource import (  # noqa: E402
    AdditionExtensionFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

_FLOAT_ARRAYS = ("column_costs", "reduced_costs", "row_coefficients")
_INTEGER_ARRAYS = (
    "column_starts",
    "row_indices",
    "path_arc_starts",
    "path_arc_ids",
    "path_node_starts",
    "path_node_ids",
)


def _solution(
    reduced_cost: float,
    cost: float,
    rows: list[tuple[int, float]],
    arcs: list[int],
    nodes: list[int],
) -> Solution:
    column = Column()
    column.cost = cost
    column.rows = [Row(index=index, coefficient=value) for index, value in rows]
    solution = Solution()
    solution.cost = reduced_cost
    solution.column = column
    solution.path_arc_ids = arcs
    solution.path_node_ids = nodes
    return solution


def _result(*solutions: Solution) -> SolveResult:
    result = SolveResult()
    result.solutions = list(solutions)
    return result


def _two_path_graph() -> ResourceGraph:
    """Two paths from the source 0 to the sink 3: 0 -> 1 -> 3 costs 3 and covers row 0,
    0 -> 2 -> 3 costs 5 and covers row 1."""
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
    graph.add_node(3, sink=True)
    graph.add_arc(3.0, 0, 1, cost=3.0, rows=[(0, 1.0)])
    graph.add_arc(0.0, 1, 3, cost=0.0)
    graph.add_arc(5.0, 0, 2, cost=5.0, rows=[(1, 1.0)])
    graph.add_arc(0.0, 2, 3, cost=0.0)
    return graph


def test_keeps_the_paths_below_the_threshold_in_arrays() -> None:
    result = _result(
        _solution(-3.0, 10.0, [(0, 1.0), (2, 1.0)], [4, 5, 6], [0, 1, 3, 9]),
        _solution(0.5, 11.0, [(1, 1.0)], [7], [0, 9]),
        _solution(-1.0, 12.0, [(1, 1.0)], [8, 9], [0, 2, 9]),
    )

    arrays = result.column_arrays(0.0)

    assert len(arrays) == 2
    np.testing.assert_array_equal(arrays.column_costs, [10.0, 12.0])
    np.testing.assert_array_equal(arrays.reduced_costs, [-3.0, -1.0])
    np.testing.assert_array_equal(arrays.column_starts, [0, 2, 3])
    np.testing.assert_array_equal(arrays.row_indices, [0, 2, 1])
    np.testing.assert_array_equal(arrays.row_coefficients, [1.0, 1.0, 1.0])
    np.testing.assert_array_equal(arrays.path_arc_starts, [0, 3, 5])
    np.testing.assert_array_equal(arrays.path_arc_ids, [4, 5, 6, 8, 9])
    np.testing.assert_array_equal(arrays.path_node_starts, [0, 4, 7])
    np.testing.assert_array_equal(arrays.path_node_ids, [0, 1, 3, 9, 0, 2, 9])
    assert arrays.best_reduced_cost == -3.0
    assert not arrays.proven


def test_the_best_reduced_cost_is_the_threshold_when_no_path_is_below() -> None:
    arrays = _result(_solution(2.0, 1.0, [], [], [])).column_arrays(1.0)

    assert len(arrays) == 0
    np.testing.assert_array_equal(arrays.column_starts, [0])
    assert arrays.best_reduced_cost == 1.0


def _assert_no_columns(arrays: ColumnArrays) -> None:
    """Arrays of no column: empty, a single 0 in each starts array, each array of its dtype."""
    for name in _FLOAT_ARRAYS:
        assert getattr(arrays, name).dtype == np.float64, name

    for name in _INTEGER_ARRAYS:
        assert getattr(arrays, name).dtype == np.int64, name

    for name in (
        "column_costs",
        "reduced_costs",
        "row_indices",
        "row_coefficients",
        "path_arc_ids",
        "path_node_ids",
    ):
        assert getattr(arrays, name).shape == (0,), name

    for name in ("column_starts", "path_arc_starts", "path_node_starts"):
        np.testing.assert_array_equal(getattr(arrays, name), [0])


def test_an_empty_solve_gives_empty_arrays() -> None:
    arrays = SolveResult().column_arrays(0.0)

    assert len(arrays) == 0
    _assert_no_columns(arrays)
    assert arrays.best_reduced_cost == 0.0


def test_a_threshold_no_path_beats_gives_arrays_of_no_column() -> None:
    graph = _two_path_graph()
    result = graph.solve()
    best = min(solution.cost for solution in result)

    # Only a path strictly below the threshold is kept.
    arrays = result.column_arrays(best)

    _assert_no_columns(arrays)
    assert arrays.best_reduced_cost == best


def test_rows_are_sorted_and_a_repeated_row_merged() -> None:
    result = _result(_solution(-1.0, 5.0, [(7, 1.0), (3, 2.0), (7, 0.5)], [1], [0, 1]))

    arrays = result.column_arrays(0.0)

    np.testing.assert_array_equal(arrays.row_indices, [3, 7])
    np.testing.assert_array_equal(arrays.row_coefficients, [2.0, 1.5])


def test_a_real_solve_gives_its_solutions_columns() -> None:
    graph = _two_path_graph()
    graph.update_reduced_costs(np.array([10.0, 0.0]))
    result = graph.solve()
    arrays = result.column_arrays(float("inf"))

    assert len(arrays) == len(result) > 0
    assert arrays.proven == result.proven

    for position, solution in enumerate(result):
        assert arrays.reduced_costs[position] == solution.cost
        assert arrays.column_costs[position] == solution.column.cost
        nodes = arrays.path_node_ids[
            arrays.path_node_starts[position] : arrays.path_node_starts[position + 1]
        ]
        arcs = arrays.path_arc_ids[
            arrays.path_arc_starts[position] : arrays.path_arc_starts[position + 1]
        ]
        assert nodes.tolist() == list(solution.path_node_ids)
        assert arcs.tolist() == list(solution.path_arc_ids)


def test_an_array_outlives_its_column_arrays() -> None:
    result = _result(_solution(-3.0, 10.0, [(0, 1.0), (2, 1.0)], [4, 5, 6], [0, 1, 3, 9]))
    arrays = result.column_arrays(0.0)
    row_indices = arrays.row_indices
    path_node_ids = arrays.path_node_ids
    del arrays, result
    gc.collect()

    np.testing.assert_array_equal(row_indices, [0, 2])
    np.testing.assert_array_equal(path_node_ids, [0, 1, 3, 9])


def test_the_arrays_outlive_their_solve_and_graph() -> None:
    graph = _two_path_graph()
    result = graph.solve()
    expected = [solution.column.cost for solution in result]
    arrays = result.column_arrays(math.inf)
    column_costs = arrays.column_costs
    path_node_ids = arrays.path_node_ids
    del graph, result
    gc.collect()

    np.testing.assert_array_equal(arrays.column_costs, expected)
    del arrays
    gc.collect()

    np.testing.assert_array_equal(column_costs, expected)
    assert path_node_ids[0] == 0


def _built(**changes: Any) -> ColumnArrays:
    """Two columns built in Python: rows 0, 2 and row 1, each with a path; *changes* replace
    any argument."""
    arguments: dict[str, Any] = {
        "column_costs": np.array([10.0, 12.0]),
        "reduced_costs": np.array([-3.0, -1.0]),
        "column_starts": np.array([0, 2, 3]),
        "row_indices": np.array([0, 2, 1]),
        "row_coefficients": np.array([1.0, 1.0, 1.0]),
        "path_arc_starts": np.array([0, 2, 3]),
        "path_arc_ids": np.array([4, 5, 8]),
        "path_node_starts": np.array([0, 3, 5]),
        "path_node_ids": np.array([0, 1, 9, 0, 9]),
    }
    arguments.update(changes)
    return ColumnArrays(**arguments)


def test_columns_built_in_python_keep_their_arrays() -> None:
    arrays = _built(best_reduced_cost=-4.0, proven=True)

    assert len(arrays) == 2
    np.testing.assert_array_equal(arrays.column_costs, [10.0, 12.0])
    np.testing.assert_array_equal(arrays.reduced_costs, [-3.0, -1.0])
    np.testing.assert_array_equal(arrays.column_starts, [0, 2, 3])
    np.testing.assert_array_equal(arrays.row_indices, [0, 2, 1])
    np.testing.assert_array_equal(arrays.row_coefficients, [1.0, 1.0, 1.0])
    np.testing.assert_array_equal(arrays.path_arc_starts, [0, 2, 3])
    np.testing.assert_array_equal(arrays.path_arc_ids, [4, 5, 8])
    np.testing.assert_array_equal(arrays.path_node_starts, [0, 3, 5])
    np.testing.assert_array_equal(arrays.path_node_ids, [0, 1, 9, 0, 9])
    assert arrays.best_reduced_cost == -4.0
    assert arrays.proven


def test_columns_built_in_python_get_their_rows_in_order() -> None:
    arrays = _built(row_indices=np.array([7, 3, 7]), column_starts=np.array([0, 3, 3]))

    np.testing.assert_array_equal(arrays.column_starts, [0, 2, 2])
    np.testing.assert_array_equal(arrays.row_indices, [3, 7])
    np.testing.assert_array_equal(arrays.row_coefficients, [1.0, 2.0])


def test_columns_built_in_python_need_no_path() -> None:
    arrays = ColumnArrays([1.0], [-2.0], [0, 1], [4], [1.0])

    np.testing.assert_array_equal(arrays.path_arc_starts, [0, 0])
    assert arrays.path_arc_ids.size == 0
    np.testing.assert_array_equal(arrays.path_node_starts, [0, 0])
    assert arrays.path_node_ids.size == 0
    assert arrays.best_reduced_cost == -2.0
    assert not arrays.proven


def test_no_columns_built_in_python_has_no_best() -> None:
    arrays = ColumnArrays([], [], [0], [], [])

    assert len(arrays) == 0
    assert arrays.best_reduced_cost == math.inf


def test_columns_built_in_python_are_copied() -> None:
    column_costs = np.array([10.0, 12.0])
    arrays = _built(column_costs=column_costs, row_indices=np.array([0, 2, 1], dtype=np.int32))
    column_costs[0] = 99.0

    assert arrays.column_costs[0] == 10.0
    assert arrays.row_indices.dtype == np.int64


def _solved() -> ColumnArrays:
    """Two columns from a solve, every array of them holding entries."""
    return _result(
        _solution(-3.0, 10.0, [(0, 1.0), (2, 1.0)], [4, 5, 6], [0, 1, 3, 9]),
        _solution(-1.0, 12.0, [(1, 1.0)], [8, 9], [0, 2, 9]),
    ).column_arrays(0.0)


@pytest.mark.parametrize("make", [_solved, _built], ids=["solved", "built"])
@pytest.mark.parametrize("name", _FLOAT_ARRAYS + _INTEGER_ARRAYS)
def test_the_arrays_are_read_only(make: Callable[[], ColumnArrays], name: str) -> None:
    array = getattr(make(), name)

    assert not array.flags.writeable

    with pytest.raises(ValueError, match="read-only"):
        array[1] = 0

    with pytest.raises(ValueError):
        array.setflags(write=True)


def _built_without_paths() -> ColumnArrays:
    """Two columns built in Python without their paths: their arc and node arrays empty."""
    return ColumnArrays(
        np.array([10.0, 12.0]),
        np.array([-3.0, -1.0]),
        np.array([0, 2, 3]),
        np.array([0, 2, 1]),
        np.array([1.0, 1.0, 1.0]),
    )


@pytest.mark.parametrize(
    "make",
    [
        lambda: SolveResult().column_arrays(0.0),
        lambda: ColumnArrays([], [], [0], [], []),
        _built_without_paths,
    ],
    ids=["empty-solve", "empty-built", "built-without-paths"],
)
@pytest.mark.parametrize("name", _FLOAT_ARRAYS + _INTEGER_ARRAYS)
def test_empty_arrays_stay_read_only(make: Callable[[], ColumnArrays], name: str) -> None:
    array = getattr(make(), name)

    assert not array.flags.writeable

    with pytest.raises(ValueError):
        array.setflags(write=True)


@pytest.mark.parametrize(
    ("changes", "message"),
    [
        ({"reduced_costs": np.array([-3.0])}, "reduced_costs must hold one entry per column"),
        (
            {"row_coefficients": np.array([1.0, 1.0])},
            "row_coefficients must hold one entry per row index",
        ),
        (
            {"column_starts": np.array([0, 3])},
            "column_starts must hold one entry per column plus one",
        ),
        ({"column_starts": np.array([1, 2, 3])}, "column_starts must start at 0"),
        (
            {"column_starts": np.array([0, 2, 1])},
            "column_starts must start at 0, never fall, and end at 3",
        ),
        ({"row_indices": np.array([0, -2, 1])}, "row_indices must not be negative"),
        ({"row_indices": np.array([0.0, 2.0, 1.0])}, "row_indices must hold integers"),
        ({"column_costs": np.array([[10.0, 12.0]])}, "column_costs must be one-dimensional"),
        ({"path_arc_ids": None}, "path_arc_starts and path_arc_ids go together"),
        (
            {"path_node_ids": np.array([0, 1, 9])},
            "path_node_starts must start at 0, never fall, and end",
        ),
    ],
)
def test_columns_built_in_python_that_do_not_fit_are_refused(
    changes: dict[str, Any], message: str
) -> None:
    with pytest.raises(ValueError, match=message):
        _built(**changes)
