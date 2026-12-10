#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The three examples of this extension, solved with rcspp's graphs, and the graph of example 3
that combines its type with an ``int`` resource.

Run it after installing the extension: ``python examples/cpp_extension/example.py``.
TESTPYPI.md has the same script, for an extension built from scratch as ``my_ext``.
"""

from rcspp import ResourceGraph
from rcspp.resource import (
    AdditionExtensionFunction,
    MinMaxFeasibilityFunction,
    TrivialCostFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

# Importing the extension also adds ResourceGraph.add_my_float_resource (example 3).
from rcspp_example_extension import (
    FuelCost,
    FuelDominance,
    FuelExtension,
    FuelFeasibility,
    ScaledAdditionExtensionFunction,
)

# Two paths from 0 to 3, as (value, weight, origin, destination):
# - through 1, values 1 + 1 = 2 and weights 4 + 4 = 8;
# - through 2, values 2 + 2 = 4 and weights 1 + 1 = 2.
ARCS = [(1.0, 4.0, 0, 1), (1.0, 4.0, 1, 3), (2.0, 1.0, 0, 2), (2.0, 1.0, 2, 3)]


def add_nodes_and_arcs(graph, with_weight=False):
    for node_id in range(4):
        graph.add_node(node_id, source=(node_id == 0), sink=(node_id == 3))

    for value, weight, origin, destination in ARCS:
        consumption = (value, weight) if with_weight else value
        graph.add_arc(consumption, origin, destination, cost=value)


def solve(name, graph):
    best = graph.solve(algorithm="simple").solutions[0]
    print(f"{name}: cost {best.cost}, path {best.path_node_ids}")
    return best


# 1. One new function: the cost is 2 * (the path's values).
graph = ResourceGraph()
graph.add_real_resource(
    ScaledAdditionExtensionFunction(2.0),
    TrivialFeasibilityFunction(),
    ValueCostFunction(),
    ValueDominanceFunction(),
)
add_nodes_and_arcs(graph)
best = solve("1. ScaledAdditionExtensionFunction(2.0)", graph)
assert best.cost == 4.0 and best.path_node_ids == [0, 1, 3]

# 2. Four new functions: fuel = 2 * the values, within a tank of 10, at 1.5 per unit.
graph = ResourceGraph()
graph.add_real_resource(FuelExtension(2.0), FuelFeasibility(10.0), FuelCost(1.5), FuelDominance())
add_nodes_and_arcs(graph)
best = solve("2. fuel resource", graph)
assert best.cost == 6.0 and best.path_node_ids == [0, 1, 3]

# 3. A new type: a my_float weight bounded by 5 cuts the cheaper path (weight 8).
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
add_nodes_and_arcs(graph, with_weight=True)
best = solve("3. my_float weight <= 5", graph)
assert best.cost == 4.0 and best.path_node_ids == [0, 2, 3]

# 3b. The new type with a built-in one: real + int + my_float, a graph class of the extension
# (RCSPP_REGISTER_GRAPH in my_float_resource.cpp). Three paths from 0 to 4, as
# (value, int weight, my_float weight, middle node), both weights bounded by 5:
# - through 1, values 1 + 1 = 2, int weights 4 + 4 = 8: the int bound cuts it;
# - through 2, values 2 + 2 = 4, my_float weights 4 + 4 = 8: the my_float bound cuts it;
# - through 3, values 3 + 3 = 6, weights 1 + 1 = 2 on both: the only feasible path.
PATHS = [(1.0, 4, 1.0, 1), (2.0, 1, 4.0, 2), (3.0, 1, 1.0, 3)]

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

for value, int_weight, float_weight, middle in PATHS:
    graph.add_arc((value, int_weight, float_weight), 0, middle, cost=value)
    graph.add_arc((value, int_weight, float_weight), middle, 4, cost=value)

best = solve("3b. int weight <= 5 and my_float weight <= 5", graph)
assert best.cost == 6.0 and best.path_node_ids == [0, 3, 4]

print("The extension works with rcspp.")
