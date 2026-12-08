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


def test_the_type_cannot_be_registered_twice():
    from rcspp.graph import _register_extension

    with pytest.raises(ValueError):
        _register_extension(rcspp_example_extension, ["my_float"])
