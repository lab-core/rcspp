#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Column generation for the vehicle routing problem, with ``rcspp.column_generation``.

The master chooses routes so that every customer is visited exactly once; pricing finds new
routes in the graph of ``vrp.graph``. The master is a HiGHS (``highspy``) or Gurobi
(``gurobipy``) model.
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Any

from vrp.graph import sink
from vrp.instance import Instance, reaches_alone

# rcspp.graph exports AlgorithmParams too, but by a loop that type checkers cannot follow.
from rcspp._core.graph import AlgorithmParams
from rcspp.column_generation import (
    ColumnGeneration,
    ColumnGenerationParams,
    PricingStage,
)
from rcspp.graph import ResourceGraph

MASTERS = ("highspy", "gurobipy")


@dataclass(frozen=True)
class Route:
    """A route of the integer plan: the customers in the order visited, and its cost."""

    customers: list[int]
    cost: float


def starting_costs(instance: Instance, graph: ResourceGraph) -> list[float]:
    """The cost of each customer's starting route, depot to customer and back: its two
    arcs' costs in ``graph``, so that it costs what a route found by pricing would."""
    end = sink(instance)
    return [
        graph.get_arcs(0, customer.number)[0].cost + graph.get_arcs(customer.number, end)[0].cost
        for customer in instance.customers[1:]
    ]


def master_model(master: str, instance: Instance, graph: ResourceGraph) -> Any:
    """A ``highspy`` or ``gurobipy`` model: one row per customer, ``= 1``, row ``i - 1`` for
    customer ``i``, and one starting route per customer, depot to customer and back.

    The starting routes are the model's own variables, columns ``0`` to ``n - 1``: with them
    the first LP has a solution. Add anything else to the model before the run: rows,
    variables, options.

    Each starting route costs what ``graph``'s arcs cost (:func:`starting_costs`), and must
    keep to the instance's capacity and time windows. A tighter limit given to
    :func:`vrp.graph.pricing_graph` (``capacity``, ``max_distance``) is not checked.

    Raises:
        ValueError: If a customer's starting route is not feasible: no other route could
            serve that customer either.
    """
    not_served = [
        customer.number
        for customer in instance.customers[1:]
        if customer.demand > instance.capacity or not reaches_alone(instance, customer)
    ]

    if not_served:
        raise ValueError(
            f"{instance.name}: no route can serve the customers {not_served}: their demand is "
            "over the capacity, or their time windows cannot be met"
        )

    costs = starting_costs(instance, graph)

    if master == "highspy":
        import highspy

        model = highspy.Highs()
        model.setOptionValue("output_flag", False)

        for _ in costs:
            model.addRow(1.0, 1.0, 0, [], [])

        for row, cost in enumerate(costs):
            model.addCol(cost, 0.0, highspy.kHighsInf, 1, [row], [1.0])

        return model

    if master == "gurobipy":
        import gurobipy as gp

        model = gp.Model()
        model.Params.OutputFlag = 0
        rows = [model.addLConstr(gp.LinExpr(), gp.GRB.EQUAL, 1.0) for _ in costs]

        for row, cost in zip(rows, costs):
            model.addVar(obj=cost, column=gp.Column([1.0], [row]))

        model.update()
        return model

    raise ValueError(f"unknown master {master!r}: expected one of {', '.join(MASTERS)}")


def column_generation(
    instance: Instance,
    graph: ResourceGraph,
    master: str,
    max_solutions: int | None = None,
    timeout_s: float = math.inf,
    log_frequency: int = 0,
) -> tuple[Any, ColumnGeneration]:
    """The master model of :func:`master_model`, and the loop that prices ``graph``'s
    routes for it.

    Args:
        instance: The customers.
        graph: The pricing graph, from :func:`vrp.graph.pricing_graph`.
        master: ``"highspy"`` or ``"gurobipy"``.
        max_solutions: The most routes a pricing call returns; ``None`` returns every
            improving route found.
        timeout_s: The run's time limit, in seconds.
        log_frequency: Log a line every this many iterations; 0 logs nothing.
    """
    model = master_model(master, instance, graph)
    params = ColumnGenerationParams(timeout_s=timeout_s, log_frequency=log_frequency)
    cg = ColumnGeneration(model, params)

    # Pricing: rcspp's exact search, which proves that no route improves when it finds none.
    search = AlgorithmParams()

    if max_solutions is not None:
        search.max_solutions = max_solutions

    cg.add_graph_pricer(graph, PricingStage("simple", search))
    return model, cg


def integer_routes(
    model: Any, cg: ColumnGeneration, instance: Instance, graph: ResourceGraph
) -> list[Route]:
    """The routes of the model's solution, after ``cg.run(end_with_mip=True)`` found one.

    The final MIP leaves the starting routes continuous, but each covers one customer
    alone, whose row is ``= 1`` and whose other routes are integer: so it is 0 or 1 too.
    """
    if hasattr(model, "getSolution"):
        values = list(model.getSolution().col_value)
    else:
        values = model.getAttr("X", model.getVars())

    routes = [
        Route([customer.number], cost)
        for customer, cost, value in zip(
            instance.customers[1:], starting_costs(instance, graph), values
        )
        if value > 0.5
    ]

    for column in cg.columns:
        if values[column.column_id] > 0.5:
            routes.append(Route(list(column.path_node_ids[1:-1]), column.cost))

    return routes
