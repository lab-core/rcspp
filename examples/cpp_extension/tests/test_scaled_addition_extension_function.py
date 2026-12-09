#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Example 1: a new extension function of a real resource."""

import pytest
from rcspp.graph import ResourceGraph
from rcspp.resource import TrivialFeasibilityFunction, ValueCostFunction, ValueDominanceFunction
from rcspp_example_extension import ScaledAdditionExtensionFunction


def scaled_cost_graph(factor):
    # Two paths from 0 to 3: through 1 (arcs 1 + 4 = 5) and through 2 (arcs 2 + 2 = 4).
    graph = ResourceGraph()
    graph.add_real_resource(
        ScaledAdditionExtensionFunction(factor),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    for node_id in range(4):
        graph.add_node(node_id, source=(node_id == 0), sink=(node_id == 3))

    for value, origin, destination in [(1.0, 0, 1), (4.0, 1, 3), (2.0, 0, 2), (2.0, 2, 3)]:
        graph.add_arc(value, origin, destination, cost=value)

    return graph


def test_the_function_scales_the_cost():
    result = scaled_cost_graph(2.0).solve(algorithm="simple")

    # The cheapest path goes through 2, and the cost is 2.0 * (2 + 2).
    assert result.solutions[0].cost == pytest.approx(8.0)
    assert result.solutions[0].path_node_ids == [0, 2, 3]


@pytest.mark.parametrize("direction", ["backward", "bidirectional"])
def test_a_declared_accumulate_kind_allows_backward_solves(direction):
    result = scaled_cost_graph(2.0).solve(algorithm="simple", direction=direction)

    assert result.solutions[0].cost == pytest.approx(8.0)
    assert result.solutions[0].path_node_ids == [0, 2, 3]


def test_a_wrong_constructor_argument_raises_type_error():
    with pytest.raises(TypeError):
        ScaledAdditionExtensionFunction("two")
