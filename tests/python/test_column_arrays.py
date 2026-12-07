#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""SolveResult.column_arrays: a solve's paths below a threshold as column arrays, in one
call."""

import os
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../python/src"))

from rcspp._core.graph import Column, Row, Solution, SolveResult  # noqa: E402
from rcspp.graph import ResourceGraph  # noqa: E402
from rcspp.resource import (  # noqa: E402
    AdditionExtensionFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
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
    np.testing.assert_array_equal(arrays.costs, [10.0, 12.0])
    np.testing.assert_array_equal(arrays.reduced_costs, [-3.0, -1.0])
    np.testing.assert_array_equal(arrays.starts, [0, 2, 3])
    np.testing.assert_array_equal(arrays.row_indices, [0, 2, 1])
    np.testing.assert_array_equal(arrays.values, [1.0, 1.0, 1.0])
    np.testing.assert_array_equal(arrays.path_starts, [0, 3, 5])
    np.testing.assert_array_equal(arrays.arc_ids, [4, 5, 6, 8, 9])
    np.testing.assert_array_equal(arrays.node_starts, [0, 4, 7])
    np.testing.assert_array_equal(arrays.node_ids, [0, 1, 3, 9, 0, 2, 9])
    assert arrays.best_reduced_cost == -3.0
    assert not arrays.proven


def test_the_best_reduced_cost_is_the_threshold_when_no_path_is_below() -> None:
    arrays = _result(_solution(2.0, 1.0, [], [], [])).column_arrays(1.0)

    assert len(arrays) == 0
    np.testing.assert_array_equal(arrays.starts, [0])
    assert arrays.best_reduced_cost == 1.0


def test_an_empty_solve_gives_empty_arrays() -> None:
    arrays = SolveResult().column_arrays(0.0)

    assert len(arrays) == 0
    assert arrays.row_indices.size == 0
    assert arrays.best_reduced_cost == 0.0


def test_rows_are_sorted_and_a_repeated_row_merged() -> None:
    result = _result(_solution(-1.0, 5.0, [(7, 1.0), (3, 2.0), (7, 0.5)], [1], [0, 1]))

    arrays = result.column_arrays(0.0)

    np.testing.assert_array_equal(arrays.row_indices, [3, 7])
    np.testing.assert_array_equal(arrays.values, [2.0, 1.5])


def test_a_real_solve_gives_its_solutions_columns() -> None:
    graph = _two_path_graph()
    graph.update_reduced_costs(np.array([10.0, 0.0]))
    result = graph.solve()
    arrays = result.column_arrays(float("inf"))

    assert len(arrays) == len(result) > 0
    assert arrays.proven == result.proven

    for position, solution in enumerate(result):
        assert arrays.reduced_costs[position] == solution.cost
        assert arrays.costs[position] == solution.column.cost
        nodes = arrays.node_ids[arrays.node_starts[position] : arrays.node_starts[position + 1]]
        arcs = arrays.arc_ids[arrays.path_starts[position] : arrays.path_starts[position + 1]]
        assert nodes.tolist() == list(solution.path_node_ids)
        assert arcs.tolist() == list(solution.path_arc_ids)
