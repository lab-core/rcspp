#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Column generation for a fleet of several vehicle types: one pricing graph and one pricer
per type, all over the same customer rows.

Each type has its capacity, its costs (fixed per route, and per distance), and may limit
how long its routes are and how many of its vehicles the plan uses. The master chooses the
routes, so it also chooses the fleet: how many vehicles of each type are worth using.
"""

from __future__ import annotations

import math
from collections.abc import Callable
from dataclasses import dataclass
from typing import Any

from vrp.column_generation import add_row, add_variable, new_model, solution_values
from vrp.graph import pricing_graph
from vrp.instance import Customer, Instance, distance

# rcspp.graph exports AlgorithmParams too, but by a loop that type checkers cannot follow.
from rcspp._core.graph import AlgorithmParams
from rcspp.column_generation import (
    ColumnGeneration,
    ColumnGenerationParams,
    GraphPricer,
    IterationInfo,
    PricingStage,
)


@dataclass(frozen=True)
class VehicleType:
    """A kind of vehicle: what it carries, what it costs, and its limits."""

    name: str
    #: Its capacity, as a share of the instance's: the same fleet fits every Solomon class
    #: (capacity 200 in C1, 1000 in R2).
    capacity_share: float = 1.0
    #: Paid once per route: what using one more vehicle costs, whatever it drives.
    fixed_cost: float = 0.0
    cost_per_distance: float = 1.0
    max_distance: float = math.inf
    #: The most vehicles of this type in the plan; none by default.
    max_vehicles: int | None = None

    def capacity(self, instance: Instance) -> float:
        return self.capacity_share * instance.capacity

    def route_cost(self, length: float) -> float:
        return self.fixed_cost + self.cost_per_distance * length


# Fleets ready to use. The larger vehicle costs more to use and to drive, and pays off when
# its load saves routes: on C101_25, truck-and-van uses 2 trucks and 2 vans; three-sizes allows
# one truck only, and uses 5 vans with it. "single" is the plain VRP.
FLEETS = {
    "single": [VehicleType("vehicle")],
    "truck-and-van": [
        VehicleType("truck", fixed_cost=100.0, cost_per_distance=1.2),
        VehicleType("van", capacity_share=0.3, fixed_cost=20.0),
    ],
    "three-sizes": [
        VehicleType("truck", fixed_cost=100.0, cost_per_distance=1.2, max_vehicles=1),
        VehicleType("van", capacity_share=0.3, fixed_cost=20.0),
        VehicleType("bike", capacity_share=0.1, fixed_cost=10.0, max_distance=60.0),
    ],
}
DEFAULT_FLEET = "truck-and-van"


def describe(vehicle_type: VehicleType, instance: Instance) -> str:
    """One line for the output: the type and its settings."""
    parts = [
        f"capacity {vehicle_type.capacity(instance):g}",
        f"fixed cost {vehicle_type.fixed_cost:g}",
        f"{vehicle_type.cost_per_distance:g} per distance",
    ]

    if vehicle_type.max_distance != math.inf:
        parts.append(f"routes up to {vehicle_type.max_distance:g} long")

    if vehicle_type.max_vehicles is not None:
        parts.append(f"at most {vehicle_type.max_vehicles}")

    return f"{vehicle_type.name}: {', '.join(parts)}"


# MARK: The master


def reaches_alone(instance: Instance, customer: Customer) -> bool:
    """Whether the route depot, customer, depot keeps to the time windows, as the pricing
    graph checks them: the customer reached before its window closes (waiting for it to
    open), and the depot again before it closes."""
    depot = instance.depot
    length = distance(depot, customer)
    arrival = max(depot.ready_time + depot.service_time + length, customer.ready_time)
    return (
        arrival <= customer.due_time
        and arrival + customer.service_time + length <= depot.due_time
    )


def starting_types(instance: Instance, vehicle_types: list[VehicleType]) -> list[int | None]:
    """For each customer, the type of its starting route, depot to customer and back: the
    cheapest type that can drive it and has no vehicle limit (a limited type could not
    drive one route per customer). ``None`` when no such type can, or when the route misses
    a time window (:func:`reaches_alone`): the customer starts from a slack instead."""
    starting: list[int | None] = []

    for customer in instance.customers[1:]:
        length = 2 * distance(instance.depot, customer)
        candidates = [
            (vehicle_type.route_cost(length), index)
            for index, vehicle_type in enumerate(vehicle_types)
            if vehicle_type.max_vehicles is None
            and customer.demand <= vehicle_type.capacity(instance)
            and length <= vehicle_type.max_distance
            and reaches_alone(instance, customer)
        ]
        starting.append(min(candidates)[1] if candidates else None)

    return starting


def column_generation(
    instance: Instance,
    vehicle_types: list[VehicleType],
    master: str,
    max_solutions: int | None = None,
    timeout_s: float = math.inf,
    log_frequency: int = 0,
    ng_size: int = 0,
    on_iteration: Callable[[IterationInfo], None] | None = None,
) -> tuple[Any, ColumnGeneration]:
    """The master model and the loop that prices the routes of every vehicle type for it.

    The model has one row per customer, ``= 1``, then a row ``<= max_vehicles`` per limited
    type. Its own variables, columns ``0`` to ``n - 1``, are one per customer: its starting
    route (:func:`starting_types`), or a slack dearer than serving the customer on any
    one-customer route, so that the first LP has a solution. Pricer ``k`` prices the routes
    of ``vehicle_types[k]`` in its own graph, with the type's row as its convexity row when
    it is limited.

    Args:
        instance: The customers.
        vehicle_types: The fleet; at least one type.
        master: ``"highspy"`` or ``"gurobipy"``.
        max_solutions: The most routes each pricing call returns; ``None`` returns every
            improving route found.
        timeout_s: The run's time limit, in seconds.
        log_frequency: Log a line every this many iterations; 0 logs nothing.
        ng_size: With ng-routes, the size of each customer's neighbourhood (see
            :func:`vrp.graph.pricing_graph`); 0 allows every cycle.
        on_iteration: Called after each iteration, e.g. to read :func:`customers_on_slacks`.
    """
    if not vehicle_types:
        raise ValueError("column_generation: no vehicle type")

    model = new_model(master)
    depot = instance.depot
    customers = instance.customers[1:]

    for _ in customers:
        add_row(model, "=", 1.0)

    # A slack costs 10 times the dearest route to one customer, and at least 1 (those routes
    # may all be free): dearer than serving the customer on any one-customer route.
    dearest = max(
        vehicle_type.route_cost(2 * distance(depot, customer))
        for vehicle_type in vehicle_types
        for customer in customers
    )
    slack_cost = max(1.0, 10 * dearest)

    for row, (customer, index) in enumerate(
        zip(customers, starting_types(instance, vehicle_types))
    ):
        if index is None:
            add_variable(model, slack_cost, [row])
        else:
            cost = vehicle_types[index].route_cost(2 * distance(depot, customer))
            add_variable(model, cost, [row])

    params = ColumnGenerationParams(
        timeout_s=timeout_s, log_frequency=log_frequency, on_iteration=on_iteration
    )
    cg = ColumnGeneration(model, params)
    search = AlgorithmParams()

    if max_solutions is not None:
        search.max_solutions = max_solutions

    # One graph and one pricer per type, in the order given: pricer k is vehicle_types[k].
    for vehicle_type in vehicle_types:
        graph = pricing_graph(
            instance,
            vehicle_type.capacity(instance),
            vehicle_type.fixed_cost,
            vehicle_type.cost_per_distance,
            vehicle_type.max_distance,
            ng_size,
        )
        limit = None

        if vehicle_type.max_vehicles is not None:
            limit = add_row(model, "<=", float(vehicle_type.max_vehicles))

        cg.add_pricer(GraphPricer(graph, [PricingStage("simple", search)]), convexity_row=limit)

    return model, cg


# MARK: The plan


def customers_on_slacks(
    model: Any, instance: Instance, vehicle_types: list[VehicleType]
) -> list[int]:
    """The customers whose slack the model's last solution uses, even a little.

    In the LP's optimum, a slack means that the fleet may be too small for the customer: no
    combination of the routes, within the vehicle limits, serves it at less than its slack's
    cost. It is not a proof: the slack's cost is finite, and serving the customer might cost
    even more.
    """
    values = solution_values(model)
    starting = starting_types(instance, vehicle_types)
    return [
        customer.number
        for customer, index, value in zip(instance.customers[1:], starting, values)
        if index is None and value > 1e-6
    ]


@dataclass(frozen=True)
class FleetRoute:
    """A route of the integer plan, with the vehicle that drives it."""

    vehicle_type: VehicleType
    customers: list[int]
    cost: float
    distance: float
    load: float


def route_distance(instance: Instance, customers: list[int]) -> float:
    """The length of the route from the depot through ``customers`` and back."""
    stops = [instance.depot, *(instance.customers[number] for number in customers), instance.depot]
    return sum(distance(first, second) for first, second in zip(stops, stops[1:]))


def integer_plan(
    model: Any, cg: ColumnGeneration, instance: Instance, vehicle_types: list[VehicleType]
) -> tuple[list[FleetRoute], list[int]]:
    """The routes of the model's solution, each with its vehicle type, and the customers
    served by no route (their slack is used), after ``cg.run(solve_integer=True)`` found
    one.

    The integer solve leaves the starting routes and the slacks continuous, but each covers
    one customer alone, whose row is ``= 1`` and whose other routes are integer: so it is 0
    or 1 too.
    """
    values = solution_values(model)
    routes: list[tuple[int, list[int]]] = []
    not_served: list[int] = []

    for customer, index, value in zip(
        instance.customers[1:], starting_types(instance, vehicle_types), values
    ):
        if value <= 0.5:
            continue

        if index is None:
            not_served.append(customer.number)
        else:
            routes.append((index, [customer.number]))

    for column in cg.columns:
        if values[column.id] > 0.5:
            routes.append((column.pricer, column.path_node_ids[1:-1]))

    plan: list[FleetRoute] = []

    for index, customers in routes:
        vehicle_type = vehicle_types[index]
        length = route_distance(instance, customers)
        load = sum(instance.customers[number].demand for number in customers)
        plan.append(
            FleetRoute(vehicle_type, customers, vehicle_type.route_cost(length), length, load)
        )

    return plan, not_served
