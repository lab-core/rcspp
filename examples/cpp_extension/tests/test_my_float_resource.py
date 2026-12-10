#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The example extension's resource type works with rcspp's graphs."""

import pytest
import rcspp_example_extension  # noqa: F401  (adds the my_float resource type)
from rcspp.graph import ResourceGraph
from rcspp.resource import (
    AdditionExtensionFunction,
    MinMaxFeasibilityFunction,
    TrivialCostFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)


def test_a_my_float_bound_cuts_the_cheapest_path():
    # Through 1: cost 1 + 1 = 2, weight 4 + 4 = 8. Through 2: cost 2 + 2 = 4, weight 1 + 1 = 2.
    graph = ResourceGraph()
    graph.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    graph.add_my_float_resource(
        AdditionExtensionFunction(),
        MinMaxFeasibilityFunction(0.0, 5.0),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    for node_id in range(4):
        graph.add_node(node_id, source=(node_id == 0), sink=(node_id == 3))

    for cost, weight, origin, destination in [
        (1.0, 4.0, 0, 1),
        (1.0, 4.0, 1, 3),
        (2.0, 1.0, 0, 2),
        (2.0, 1.0, 2, 3),
    ]:
        graph.add_arc((cost, weight), origin, destination, cost=cost)

    result = graph.solve(algorithm="simple")

    # The weight bound of 5 cuts the path through 1.
    assert result.solutions[0].cost == pytest.approx(4.0)
    assert result.solutions[0].path_node_ids == [0, 2, 3]


def test_an_int_bound_and_a_my_float_bound_each_cut_a_path():
    # Three paths from 0 to 4:
    #   through 1: cost 2, int weight 8, my_float weight 2: the int bound of 5 cuts it;
    #   through 2: cost 4, int weight 2, my_float weight 8: the my_float bound of 5 cuts it;
    #   through 3: cost 6, int weight 2, my_float weight 2: the only feasible one.
    graph = ResourceGraph()
    graph.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    graph.add_int_resource(
        AdditionExtensionFunction(),
        MinMaxFeasibilityFunction(0, 5),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    graph.add_my_float_resource(
        AdditionExtensionFunction(),
        MinMaxFeasibilityFunction(0.0, 5.0),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    for node_id in range(5):
        graph.add_node(node_id, source=(node_id == 0), sink=(node_id == 4))

    for cost, int_weight, float_weight, middle in [
        (1.0, 4, 1.0, 1),
        (2.0, 1, 4.0, 2),
        (3.0, 1, 1.0, 3),
    ]:
        graph.add_arc((cost, int_weight, float_weight), 0, middle, cost=cost)
        graph.add_arc((cost, int_weight, float_weight), middle, 4, cost=cost)

    result = graph.solve(algorithm="simple")

    # The extension's RCSPP_REGISTER_GRAPH class, not a class of rcspp._core.
    assert type(graph._graph).__name__ == "_real_int_my_float_resource_graph"
    assert result.solutions[0].cost == pytest.approx(6.0)
    assert result.solutions[0].path_node_ids == [0, 3, 4]


def test_the_type_cannot_be_registered_twice():
    from rcspp.graph import _register_extension

    with pytest.raises(ValueError):
        _register_extension(rcspp_example_extension, ["my_float"])
