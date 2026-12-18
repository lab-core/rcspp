#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Example 2: a real resource whose four functions all come from the extension."""

import pytest
from rcspp.graph import ResourceGraph
from rcspp_example_extension import FuelCost, FuelDominance, FuelExtension, FuelFeasibility


def fuel_graph(tank):
    # Two paths from 0 to 3: through 1 (arcs 3 + 3 = 6) and through 2 (arcs 4 + 4 = 8). The fuel
    # used is 2 * the arcs, and the cost 1.5 * the fuel used.
    graph = ResourceGraph()
    graph.add_real_resource(FuelExtension(2.0), FuelFeasibility(tank), FuelCost(1.5), FuelDominance())
    for node_id in range(4):
        graph.add_node(node_id, source=(node_id == 0), sink=(node_id == 3))

    for value, origin, destination in [(3.0, 0, 1), (3.0, 1, 3), (4.0, 0, 2), (4.0, 2, 3)]:
        graph.add_arc(value, origin, destination, cost=value)

    return graph


def test_the_four_functions_make_the_cost():
    result = fuel_graph(tank=100.0).solve(algorithm="simple")

    # Through 1: fuel 2 * 6 = 12, cost 1.5 * 12.
    assert result.solutions[0].cost == pytest.approx(18.0)
    assert result.solutions[0].path_node_ids == [0, 1, 3]


def test_a_path_that_needs_more_fuel_than_the_tank_is_infeasible():
    # The tank holds 15: through 1 needs 12, through 2 needs 16.
    result = fuel_graph(tank=15.0).solve(algorithm="simple")
    assert [solution.path_node_ids for solution in result.solutions] == [[0, 1, 3]]

    # The tank holds 10: no path fits.
    assert fuel_graph(tank=10.0).solve(algorithm="simple").solutions == []


def test_the_classes_derive_from_rcspp_function_bases():
    bases = [cls.__mro__[1].__name__ for cls in (FuelExtension, FuelFeasibility, FuelCost, FuelDominance)]
    assert bases == [
        "ExtensionFunction_real",
        "FeasibilityFunction_real",
        "CostFunction_real",
        "DominanceFunction_real",
    ]
