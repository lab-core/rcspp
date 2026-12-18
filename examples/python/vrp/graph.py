#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The pricing graph of a vehicle routing problem with time windows."""

from __future__ import annotations

import math

from vrp.instance import Instance, distance

from rcspp import presets
from rcspp.graph import ResourceGraph


def sink(instance: Instance) -> int:
    """The sink's node: the depot again, as the end of a route, numbered after the last
    customer."""
    return len(instance.customers)


def ng_neighborhoods(instance: Instance, ng_size: int) -> dict[int, set[int]]:
    """Each customer's ``ng_size`` nearest customers: itself, then the ``ng_size - 1``
    nearest others (ties by number); the depot and the sink none.

    The customer comes first even when others share its spot: the engine adds it to its
    neighbourhood anyway, which would then hold one customer too many.
    """
    depot = instance.depot
    neighborhoods: dict[int, set[int]] = {depot.number: set(), sink(instance): set()}

    for customer in instance.customers[1:]:
        others = sorted(
            (distance(customer, other), other.number)
            for other in instance.customers[1:]
            if other is not customer
        )
        nearest = {number for _, number in others[: ng_size - 1]}
        neighborhoods[customer.number] = {customer.number, *nearest}

    return neighborhoods


def pricing_graph(
    instance: Instance,
    capacity: float | None = None,
    fixed_cost: float = 0.0,
    cost_per_distance: float = 1.0,
    max_distance: float = math.inf,
    ng_size: int = 0,
) -> ResourceGraph:
    """A route is a path from the depot (node 0) to the sink, through customers 1 to n.

    Resources: the cost; the time, within each customer's window (travel plus the service at
    the customer left); the load, within the capacity; and, with ``max_distance``, the
    distance driven. Without ``ng_size``, nothing keeps a route from visiting a customer twice:
    column generation over these routes gives a weaker bound than over elementary ones, and a
    faster search.

    The master has one row per customer, row ``i - 1`` for customer ``i``: an arc out of a
    customer covers its row.

    Args:
        instance: The customers.
        capacity: The vehicle's capacity; the instance's by default.
        fixed_cost: Paid once per route, on the arc that leaves the depot: what using one
            more vehicle costs, whatever it drives.
        cost_per_distance: The cost of each unit of distance driven.
        max_distance: The longest route allowed; none by default, and then the graph has no
            distance resource.
        ng_size: With ng-routes, the size of each customer's neighbourhood: a route may not
            visit a customer again while it remembers it, and it forgets it on reaching a
            customer whose neighbourhood does not hold it. 0 (the default) allows every cycle. The
            search slows down quickly as it grows: 8 is a good start, 16 about the most on 25
            customers. The number of customers forbids every cycle, as elementary routes,
            which finish only on about 10 customers.
    """
    depot = instance.depot
    end = sink(instance)
    windows = {
        customer.number: (customer.ready_time, customer.due_time) for customer in instance.customers
    }

    # The route is back at the depot before it closes.
    windows[end] = windows[depot.number]
    limits_distance = max_distance != math.inf

    # The resources: the cost first.
    graph = ResourceGraph()
    presets.add_cost_resource(graph)
    presets.add_window_resource(graph, "real", windows)
    presets.add_capacity_resource(
        graph, "real", instance.capacity if capacity is None else capacity
    )

    if limits_distance:
        presets.add_capacity_resource(graph, "real", max_distance)

    if ng_size > 0:
        presets.add_ng_path_resource(graph, "bitset", ng_neighborhoods(instance, ng_size))

    # The nodes.
    graph.add_node(depot.number, source=True)

    for customer in instance.customers[1:]:
        graph.add_node(customer.number)

    graph.add_node(end, sink=True)

    # The arcs: from the depot or a customer to every other customer, and from every customer
    # to the sink. The depot's arcs cover no row, and carry the fixed cost and the time the depot
    # opens: the search starts every route at time 0, whatever the depot's window.
    for origin in instance.customers:
        rows = [] if origin is depot else [(origin.number - 1, 1.0)]
        destinations = [(customer.number, customer) for customer in instance.customers[1:]]

        if origin is not depot:
            destinations.append((end, depot))

        for node, destination in destinations:
            if destination is origin:
                continue

            length = distance(origin, destination)
            cost = cost_per_distance * length
            time = origin.service_time + length

            if origin is depot:
                cost += fixed_cost
                time += depot.ready_time

            consumption: list[float | set[int]] = [cost, time, destination.demand]

            if limits_distance:
                consumption.append(length)

            # The ng memory is read from the arc's ends: its value on the arc is empty.
            if ng_size > 0:
                consumption.append(set())

            graph.add_arc(tuple(consumption), origin.number, node, cost, rows)

    return graph
