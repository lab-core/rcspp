#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The Python VRP example with several vehicle types (examples/python): one pricer per
type, checked on a fleet problem small enough to list every route, then on Solomon
instances and from the command line."""

import importlib.util
import os
import re
import sys
from dataclasses import replace

import pytest

_HERE = os.path.dirname(os.path.abspath(__file__))
# rcspp from the source tree; the example's vrp package and script from examples/python.
sys.path.insert(0, os.path.join(_HERE, "..", "..", "python", "src"))
sys.path.insert(0, os.path.join(_HERE, "..", "..", "examples", "python"))

import solve_vehicle_types  # noqa: E402
from vrp.column_generation import column_generation as single_type_column_generation  # noqa: E402
from vrp.graph import pricing_graph  # noqa: E402
from vrp.instance import Customer, Instance, distance, find_instance, read_solomon  # noqa: E402
from vrp.vehicle_types import (  # noqa: E402
    FLEETS,
    FleetRoute,
    VehicleType,
    column_generation,
    customers_on_slacks,
    integer_plan,
    route_distance,
    starting_types,
)

from rcspp.column_generation import (  # noqa: E402
    ColumnGeneration,
    ColumnGenerationResult,
    ColumnGenerationStatus,
    SolverStatus,
)

# Accuracy of the values checked: within what LP solvers return.
TOLERANCE = 1e-6


def has_gurobi_license() -> bool:
    """Whether gurobipy is installed and Gurobi can build a model on this machine."""
    if importlib.util.find_spec("gurobipy") is None:
        return False

    import gurobipy

    try:
        gurobipy.Model().dispose()
    except gurobipy.GurobiError:
        return False

    return True


MASTERS = [
    pytest.param(
        "highspy",
        marks=pytest.mark.skipif(
            importlib.util.find_spec("highspy") is None, reason="highspy not installed"
        ),
    ),
    pytest.param(
        "gurobipy", marks=pytest.mark.skipif(not has_gurobi_license(), reason="no Gurobi licence")
    ),
]


# MARK: A truck or vans


# The depot at (0, 0) and three customers, of demands 6, 5 and 3:
#
#   customer 1 at (3, 4), 5 from the depot
#   customer 2 at (3, -4), 5 from the depot, 8 from customer 1
#   customer 3 at (6, 0), 6 from the depot, 5 from customers 1 and 2
#
# Route lengths: one customer 10, 10 or 12; {1, 2} 18; {1, 3} and {2, 3} 16; all three 20.
def three_customers() -> Instance:
    """Three customers small enough to list every route.

    No service time, and customer 3 is due by 12: a route that came back to it (depot,
    3, 2, 3 arrives at 16) is late, so every route visits each customer at most once,
    and the routes listed are all of them.
    """
    depot = Customer(0, 0.0, 0.0, 0.0, 0.0, 1000.0, 0.0)
    return Instance(
        "three customers",
        3,
        11.0,
        [
            depot,
            Customer(1, 3.0, 4.0, 6.0, 0.0, 1000.0, 0.0),
            Customer(2, 3.0, -4.0, 5.0, 0.0, 1000.0, 0.0),
            Customer(3, 6.0, 0.0, 3.0, 0.0, 12.0, 0.0),
        ],
    )


# The capacities are shares of the instance's 11. The truck carries 11, every pair but no
# three customers (14): {1} 20, {2} 20, {3} 22, {1, 2} 28, {1, 3} 26, {2, 3} 26. The van
# carries 9, not the pair {1, 2} (11), and costs 5 less per route: {1} 15, {2} 15, {3} 17,
# {1, 3} 21, {2, 3} 21.
TRUCK = VehicleType("truck", fixed_cost=10.0)
VAN = VehicleType("van", capacity_share=9.0 / 11.0, fixed_cost=5.0)
BIKE = VehicleType("bike", capacity_share=6.0 / 11.0, fixed_cost=2.0)

# Each case: the fleet, the LP, the best plan, and the types it uses (every best plan, when
# there are several). The values come from every route above, listed by hand.
CASES = {
    # The LP takes half of truck {1, 2}, van {1, 3} and van {2, 3}; two vans do better.
    "truck and van": ([TRUCK, VAN], 35.0, 36.0, {"van"}),
    "trucks only": ([TRUCK], 40.0, 46.0, {"truck"}),
    "vans only": ([VAN], 36.0, 36.0, {"van"}),
    # One van serves at most two customers: a truck serves the third, or a pair.
    "at most one van": ([TRUCK, replace(VAN, max_vehicles=1)], 35.0, 41.0, {"truck", "van"}),
    # No type without a limit: every customer starts from a slack.
    "at most one of each": (
        [replace(TRUCK, max_vehicles=1), replace(VAN, max_vehicles=1)],
        35.0,
        41.0,
        {"truck", "van"},
    ),
    # A van that drives at most 12 serves one customer: the LP is the trucks' again.
    "short van routes": ([TRUCK, replace(VAN, max_distance=12.0)], 40.0, 41.0, {"truck", "van"}),
    # The truck at 1.2 per distance: {1} 22, {2} 22, {3} 24.4, {1, 2} 31.6, {1, 3} and
    # {2, 3} 29.2.
    "dearer truck, at most one van": (
        [replace(TRUCK, cost_per_distance=1.2), replace(VAN, max_vehicles=1)],
        36.8,
        43.0,
        {"truck", "van"},
    ),
    # The bike carries one customer: {1} 12, {2} 12, {3} 14. With a van: 33.
    "truck, van and bike": ([TRUCK, VAN, BIKE], 33.0, 33.0, {"van", "bike"}),
}


def check_routes(
    instance: Instance,
    vehicle_types: list[VehicleType],
    cg: ColumnGeneration,
    elementary: bool = True,
) -> None:
    """Every route generated fits its own type's capacity and length, and costs what its
    type charges; with ``elementary``, it also visits each customer at most once."""
    for column in cg.columns:
        vehicle_type = vehicle_types[column.pricer]
        customers = list(column.path_node_ids[1:-1])
        length = route_distance(instance, customers)

        if elementary:
            assert len(set(customers)) == len(customers)

        load = sum(instance.customers[number].demand for number in customers)

        assert load <= vehicle_type.capacity(instance)
        assert length <= vehicle_type.max_distance + TOLERANCE
        assert column.cost == pytest.approx(vehicle_type.route_cost(length))


def check_plan_route(route: FleetRoute, instance: Instance) -> None:
    """The route, driven in the order of its customers, keeps to every time window, the
    depot's at the end included, and its distance, load and cost are its customers'."""
    stops = [instance.depot, *(instance.customers[i] for i in route.customers), instance.depot]
    time = instance.depot.ready_time
    length = 0.0

    for origin, destination in zip(stops, stops[1:]):
        step = distance(origin, destination)
        time = max(time + origin.service_time + step, destination.ready_time)
        length += step

        assert time <= destination.due_time + TOLERANCE

    assert route.distance == pytest.approx(length)
    assert route.load == sum(stop.demand for stop in stops)
    assert route.cost == pytest.approx(route.vehicle_type.route_cost(length))


@pytest.mark.parametrize("master", MASTERS)
@pytest.mark.parametrize("case", CASES)
def test_a_fleet_of_three_customers(master: str, case: str) -> None:
    vehicle_types, lp, best_plan, used_types = CASES[case]
    instance = three_customers()
    model, cg = column_generation(instance, vehicle_types, master)
    result = cg.run(end_with_mip=True)

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(lp, abs=TOLERANCE)
    check_routes(instance, vehicle_types, cg)

    # Over the routes generated, the best plan: here they hold one.
    assert result.final_mip_status == SolverStatus.Optimal
    assert result.final_mip_objective == pytest.approx(best_plan, abs=TOLERANCE)
    routes, not_served = integer_plan(model, cg, instance, vehicle_types)

    assert not_served == []
    assert sum(route.cost for route in routes) == pytest.approx(best_plan, abs=TOLERANCE)
    assert {route.vehicle_type.name for route in routes} == used_types
    assert sorted(customer for route in routes for customer in route.customers) == [1, 2, 3]


@pytest.mark.parametrize("master", MASTERS)
def test_one_truck_cannot_serve_every_customer(master: str) -> None:
    """The three customers weigh 14, more than the truck carries: one stays on its
    slack."""
    instance = three_customers()
    vehicle_types = [replace(TRUCK, max_vehicles=1)]
    model, cg = column_generation(instance, vehicle_types, master)

    # The LP needs 1.5 trucks to cover every pair of customers by halves: it takes a slack.
    assert cg.run().status == ColumnGenerationStatus.Optimal
    assert customers_on_slacks(model, instance, vehicle_types)

    result = cg.run(end_with_mip=True)

    assert result.final_mip_status == SolverStatus.Optimal
    routes, not_served = integer_plan(model, cg, instance, vehicle_types)

    assert len(routes) == 1
    assert len(not_served) == 1
    assert sorted(routes[0].customers + not_served) == [1, 2, 3]


def test_each_capacity_changes_the_lp() -> None:
    pytest.importorskip("highspy")
    instance = three_customers()

    def lp(vehicle_types: list[VehicleType]) -> float:
        objective = column_generation(instance, vehicle_types, "highspy")[1].run().objective
        assert objective is not None
        return objective

    # With room for all three customers, one route serves them: 25 by van, 30 by truck.
    roomy = 15.0 / 11.0
    assert lp([TRUCK, replace(VAN, capacity_share=roomy)]) == pytest.approx(25.0, abs=TOLERANCE)
    assert lp([replace(TRUCK, capacity_share=roomy), VAN]) == pytest.approx(30.0, abs=TOLERANCE)


# MARK: Solomon instances


@pytest.mark.parametrize("master", MASTERS)
def test_one_vehicle_type_is_the_plain_vrp(master: str) -> None:
    instance = read_solomon(find_instance("C101_25"))
    result = column_generation(instance, FLEETS["single"], master)[1].run()
    plain = single_type_column_generation(instance, pricing_graph(instance), master)[1].run()

    assert result.objective == pytest.approx(plain.objective, rel=1e-9)
    assert result.objective == pytest.approx(191.8136197786562, rel=1e-6)


@pytest.mark.parametrize("fleet", ["truck-and-van", "three-sizes"])
def test_every_route_fits_its_type_on_c101_25(fleet: str) -> None:
    pytest.importorskip("highspy")
    instance = read_solomon(find_instance("C101_25"))
    vehicle_types = FLEETS[fleet]
    model, cg = column_generation(instance, vehicle_types, "highspy")
    result = cg.run(end_with_mip=True)

    assert result.status == ColumnGenerationStatus.Optimal

    # Solomon's time windows do not keep a route from visiting a customer twice.
    check_routes(instance, vehicle_types, cg, elementary=False)

    assert result.final_mip_status == SolverStatus.Optimal
    routes, not_served = integer_plan(model, cg, instance, vehicle_types)

    assert not_served == []
    assert sorted(customer for route in routes for customer in route.customers) == list(
        range(1, 26)
    )

    # The customers are in the order visited: driven backwards, a route would be late.
    for route in routes:
        check_plan_route(route, instance)


def test_a_limited_type_starts_from_slacks() -> None:
    pytest.importorskip("highspy")
    instance = read_solomon(find_instance("C101_25"))
    result = column_generation(instance, [VehicleType("truck", max_vehicles=3)], "highspy")[1].run()

    # Three trucks are enough for C101_25: the plain VRP's LP uses fewer.
    assert result.status == ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(191.8136197786562, rel=1e-6)


def test_a_customer_starts_on_the_cheapest_type_that_can_drive_it() -> None:
    """The van costs 5 less per route.

    With routes up to 11, it cannot drive to customer 3 and back (12).
    """
    instance = three_customers()

    assert starting_types(instance, [TRUCK, VAN]) == [1, 1, 1]
    assert starting_types(instance, [TRUCK, replace(VAN, max_distance=11.0)]) == [1, 1, 0]


def test_a_customer_out_of_reach_in_time_starts_from_a_slack() -> None:
    """Customer 3, 6 from the depot, due by 4: no route reaches it in time.

    A depot that closes at 9 leaves every round trip (10 at least) late.
    """
    instance = three_customers()
    late = replace(instance.customers[3], due_time=4.0)
    customers = [*instance.customers[:3], late]

    assert starting_types(replace(instance, customers=customers), [TRUCK]) == [0, 0, None]

    depot = replace(instance.depot, due_time=9.0)
    customers = [depot, *instance.customers[1:]]

    assert starting_types(replace(instance, customers=customers), [TRUCK]) == [None] * 3


def test_a_slack_costs_10_times_the_dearest_route_to_one_customer() -> None:
    """The dearest is the truck's to customer 3: 10, and 12 of distance."""
    pytest.importorskip("highspy")
    limited = [replace(TRUCK, max_vehicles=1), replace(VAN, max_vehicles=1)]
    model, _ = column_generation(three_customers(), limited, "highspy")

    assert list(model.getLp().col_cost_) == pytest.approx([220.0] * 3)


def test_a_slack_costs_at_least_1() -> None:
    """Every customer at the depot and routes without a fixed cost: every one-customer route
    is free, and a slack must still cost more."""
    pytest.importorskip("highspy")
    depot = Customer(0, 0.0, 0.0, 0.0, 0.0, 1000.0, 0.0)
    customer = Customer(1, 0.0, 0.0, 1.0, 0.0, 1000.0, 0.0)
    instance = Instance("at the depot", 1, 10.0, [depot, customer])
    model, _ = column_generation(instance, [VehicleType("truck", max_vehicles=1)], "highspy")

    assert list(model.getLp().col_cost_) == [1.0]


def test_the_truck_limit_binds_on_c101_25() -> None:
    """Three-sizes allows one truck; without the limit, the LP takes more."""
    pytest.importorskip("highspy")
    instance = read_solomon(find_instance("C101_25"))
    fleet = FLEETS["three-sizes"]
    unlimited = [replace(fleet[0], max_vehicles=None), *fleet[1:]]

    def lp(vehicle_types: list[VehicleType]) -> float:
        objective = column_generation(instance, vehicle_types, "highspy")[1].run().objective
        assert objective is not None
        return objective

    assert lp(unlimited) == pytest.approx(475.0388, abs=1e-4)
    assert lp(fleet) == pytest.approx(476.8609, abs=1e-4)


def test_a_capacity_is_a_share_of_the_instance() -> None:
    instance = read_solomon(find_instance("R201_25"))

    assert VehicleType("van", capacity_share=0.25).capacity(instance) == pytest.approx(250.0)


def test_no_vehicle_type() -> None:
    with pytest.raises(ValueError, match="no vehicle type"):
        column_generation(three_customers(), [], "highspy")


# MARK: Command line


def test_command_line_default_fleet(capsys: pytest.CaptureFixture[str]) -> None:
    pytest.importorskip("highspy")
    solve_vehicle_types.main(["C101_25"])
    output = capsys.readouterr().out

    assert "truck: capacity 200, fixed cost 100, 1.2 per distance" in output
    assert "van: capacity 60, fixed cost 20, 1 per distance" in output
    assert "Optimal: LP 475.0388" in output

    # The plan depends on the routes generated, and so on the LP solver: only what holds for
    # any plan is checked. It costs the LP or more, and its routes add up to it.
    plan = re.search(r"Final MIP: Optimal, cost ([\d.]+)", output)
    fleet = re.search(r"Fleet: (\d+) truck, (\d+) van", output)
    routes = re.findall(r"^ +(truck|van)  cost +([\d.]+)", output, re.MULTILINE)

    assert plan is not None and fleet is not None
    assert float(plan[1]) >= 475.0388
    assert sum(float(cost) for _, cost in routes) == pytest.approx(float(plan[1]), abs=0.01)

    types = [name for name, _ in routes]
    assert [types.count("truck"), types.count("van")] == [int(fleet[1]), int(fleet[2])]


def test_command_line_customer_not_served(capsys: pytest.CaptureFixture[str]) -> None:
    """On the toy instance, customer 2 is too heavy for a van or a bike, and the one
    truck is better used for three others."""
    pytest.importorskip("highspy")
    solve_vehicle_types.main(["toy", "--fleet", "three-sizes"])
    output = capsys.readouterr().out

    assert "The LP needs a slack for the customers [2]" in output
    assert "No vehicle serves the customers [2] in this plan" in output


def test_command_line_no_lp_slack_after_a_time_limit(
    capsys: pytest.CaptureFixture[str], monkeypatch: pytest.MonkeyPatch
) -> None:
    """No LP slack is printed after a time limit.

    The LP of `toy` uses customer 2's slack, but the run was cut short: other routes could have
    replaced the slack.
    """
    pytest.importorskip("highspy")
    run = ColumnGeneration.run

    def cut_short(self: ColumnGeneration, end_with_mip: bool = False) -> ColumnGenerationResult:
        return replace(run(self, end_with_mip), status=ColumnGenerationStatus.TimeLimit)

    monkeypatch.setattr(ColumnGeneration, "run", cut_short)
    solve_vehicle_types.main(["toy", "--fleet", "three-sizes"])
    output = capsys.readouterr().out

    assert "TimeLimit: LP 1913.0642" in output
    assert "The LP needs a slack" not in output


def test_command_line_without_slacks(capsys: pytest.CaptureFixture[str]) -> None:
    pytest.importorskip("highspy")
    solve_vehicle_types.main(["toy", "--fleet", "truck-and-van"])
    output = capsys.readouterr().out

    assert "slack" not in output
    assert "No vehicle serves" not in output


def test_command_line_time_limit_before_the_first_lp(capsys: pytest.CaptureFixture[str]) -> None:
    """No LP value to print, and no slack read; the final MIP still runs, on the
    starting routes and slacks."""
    pytest.importorskip("highspy")
    solve_vehicle_types.main(["toy", "--fleet", "three-sizes", "--timeout", "0"])
    output = capsys.readouterr().out

    assert "TimeLimit: no LP solved" in output
    assert "The LP needs a slack" not in output
    assert "Final MIP: Optimal" in output


def test_command_line_three_sizes(capsys: pytest.CaptureFixture[str]) -> None:
    pytest.importorskip("highspy")
    solve_vehicle_types.main(["C101_25", "--fleet", "three-sizes", "--no-integer"])
    output = capsys.readouterr().out

    assert "truck: capacity 200, fixed cost 100, 1.2 per distance, at most 1" in output
    assert "bike: capacity 20, fixed cost 10, 1 per distance, routes up to 60 long" in output
    assert "Optimal: LP 476.8609" in output
    assert "Final MIP" not in output
