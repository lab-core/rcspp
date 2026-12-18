#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The Python VRP example (examples/python): its instance reader, its pricing graph, its
column generation over each master and its command line."""

import importlib.util
import logging
import os
import random
import re
import sys
from dataclasses import replace
from pathlib import Path

import pytest

_HERE = os.path.dirname(os.path.abspath(__file__))
# rcspp from the source tree; the example's vrp package and script from examples/python.
sys.path.insert(0, os.path.join(_HERE, "..", "..", "python", "src"))
sys.path.insert(0, os.path.join(_HERE, "..", "..", "examples", "python"))

import solve_vrp  # noqa: E402
from vrp.column_generation import (  # noqa: E402
    Route,
    add_row,
    add_variable,
    column_generation,
    integer_routes,
    master_model,
    new_model,
    solution_values,
)
from vrp.graph import ng_neighborhoods, pricing_graph, sink  # noqa: E402
from vrp.instance import (  # noqa: E402
    Customer,
    Instance,
    distance,
    find_instance,
    reaches_alone,
    read_solomon,
)

from rcspp._core.graph import Solution  # noqa: E402
from rcspp.column_generation import ColumnGenerationStatus, SolverStatus  # noqa: E402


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


def customer(
    number: int, x: float, y: float, due_time: float = 500.0, demand: float = 10.0
) -> Customer:
    return Customer(number, x, y, demand, 0.0, due_time, 10.0)


def tiny_instance(capacity: float = 50.0) -> Instance:
    """The depot at (0, 0) and three customers around it, all in one vehicle's
    capacity."""
    depot = Customer(0, 0.0, 0.0, 0.0, 0.0, 1000.0, 0.0)
    return Instance(
        "tiny",
        3,
        capacity,
        [depot, customer(1, 1.0, 0.0), customer(2, 0.0, 1.0), customer(3, 1.0, 1.0)],
    )


def customers_of(route: Solution, instance: Instance) -> list[int]:
    return [node for node in route.path_node_ids if node not in (0, sink(instance))]


def check_route(route: Route, instance: Instance) -> None:
    """The route, driven in the order of its customers, keeps to the capacity and to
    every time window, the depot's at the end included, and costs its length."""
    stops = [instance.depot, *(instance.customers[i] for i in route.customers), instance.depot]
    time = instance.depot.ready_time
    length = 0.0

    for origin, destination in zip(stops, stops[1:]):
        step = distance(origin, destination)
        time = max(time + origin.service_time + step, destination.ready_time)
        length += step

        assert time <= destination.due_time + 1e-9

    assert sum(stop.demand for stop in stops) <= instance.capacity
    assert route.cost == pytest.approx(length)


# MARK: Instance


def test_read_solomon() -> None:
    instance = read_solomon(find_instance("C101_25"))

    assert instance.name == "C101_25"
    assert instance.vehicles == 25
    assert instance.capacity == 200
    assert len(instance.customers) == 26
    assert instance.depot == Customer(0, 40.0, 50.0, 0.0, 0.0, 1236.0, 0.0)
    assert instance.customers[1] == Customer(1, 45.0, 68.0, 10.0, 912.0, 967.0, 90.0)


def test_find_instance_by_name_or_path() -> None:
    found = find_instance("C101_5")

    assert found.name == "C101_5.txt"
    assert find_instance("C101_5.txt") == found
    assert find_instance(str(found)) == found

    with pytest.raises(FileNotFoundError):
        find_instance("no_such_instance")


def test_read_solomon_refuses_a_file_without_customers(tmp_path: Path) -> None:
    path = tmp_path / "empty.txt"
    path.write_text("EMPTY\n\nVEHICLE\nNUMBER CAPACITY\n 3 50\n")

    with pytest.raises(ValueError):
        read_solomon(path)


# MARK: Graph


def test_graph_shape() -> None:
    instance = tiny_instance()
    graph = pricing_graph(instance)

    # The depot, three customers and the sink; the depot to each customer, each customer to the
    # two others and to the sink (add_arc refuses an arc into the source or out of the sink).
    assert graph.number_of_nodes() == 5
    assert graph.number_of_arcs() == 3 + 3 * 3


def test_subproblem_with_zero_duals() -> None:
    instance = tiny_instance()
    result = pricing_graph(instance).solve()

    assert len(result) >= 1

    for route in result.solutions:
        assert route.path_node_ids[0] == 0
        assert route.path_node_ids[-1] == sink(instance)
        assert route.cost >= 0.0


def test_duals_lower_the_reduced_costs() -> None:
    instance = tiny_instance()
    graph = pricing_graph(instance)
    best = graph.solve().solutions[0].cost

    # One dual per master row, row i - 1 for customer i.
    random.seed(25)
    graph.update_reduced_costs({row: random.uniform(1, 100) for row in range(3)})

    assert graph.solve().solutions[0].cost <= best - 1e-9


def test_time_windows() -> None:
    """A customer that cannot be reached before its due time is on no route."""
    depot = Customer(0, 0.0, 0.0, 0.0, 0.0, 1000.0, 0.0)
    late = customer(2, 5.0, 0.0, due_time=0.0)
    instance = Instance("windows", 1, 100.0, [depot, customer(1, 1.0, 0.0), late])

    for route in pricing_graph(instance).solve().solutions:
        assert 2 not in route.path_node_ids


def test_a_route_is_back_before_the_depot_closes() -> None:
    """Customer 1, 1 away, is served for 10: the route is back at 12."""
    depot = Customer(0, 0.0, 0.0, 0.0, 0.0, 12.0, 0.0)
    customers = [depot, customer(1, 1.0, 0.0)]
    closes_early = [replace(depot, due_time=11.9), customers[1]]

    assert len(pricing_graph(Instance("in time", 1, 100.0, customers)).solve()) == 1
    assert len(pricing_graph(Instance("too late", 1, 100.0, closes_early)).solve()) == 0


def test_a_route_leaves_when_the_depot_opens() -> None:
    """The depot opens at 100: customer 2, 5 away and due by 104, is on no route, though a
    route leaving at 0 would reach it; due by 105, it is on one."""
    depot = Customer(0, 0.0, 0.0, 0.0, 100.0, 1000.0, 0.0)

    def customers_served(due_time: float) -> set[int]:
        instance = Instance(
            "late depot", 1, 100.0, [depot, customer(1, 1.0, 0.0), customer(2, 5.0, 0.0, due_time)]
        )
        graph = pricing_graph(instance)

        # Large duals: every customer within reach is worth a visit.
        graph.update_reduced_costs([100.0, 100.0])
        routes = graph.solve().solutions
        return {number for route in routes for number in customers_of(route, instance)}

    assert customers_served(104.0) == {1}
    assert customers_served(105.0) == {1, 2}


def test_capacity() -> None:
    """With room for one customer, no route visits two."""
    instance = tiny_instance(capacity=15.0)
    routes = pricing_graph(instance).solve().solutions

    assert routes

    for route in routes:
        assert len(customers_of(route, instance)) <= 1


def test_subproblem_on_c101_5() -> None:
    instance = read_solomon(find_instance("C101_5"))
    routes = pricing_graph(instance).solve().solutions

    assert routes

    for route in routes:
        assert route.path_node_ids[0] == 0
        assert route.path_node_ids[-1] == sink(instance)


def test_ng_neighborhoods() -> None:
    """Each customer itself, then its nearest, ties by number; the depot and the sink
    none."""
    neighborhoods = ng_neighborhoods(tiny_instance(), 2)

    assert neighborhoods == {0: set(), 4: set(), 1: {1, 3}, 2: {2, 3}, 3: {3, 1}}


def test_ng_routes_forbid_cycles() -> None:
    """With large duals, the cheapest routes revisit customers; with every customer in
    every neighbourhood, none does."""
    instance = tiny_instance()

    def revisits(ng_size: int) -> bool:
        graph = pricing_graph(instance, ng_size=ng_size)
        graph.update_reduced_costs({row: 100.0 for row in range(3)})
        routes = graph.solve().solutions
        assert routes
        return any(
            len(set(customers_of(route, instance))) < len(customers_of(route, instance))
            for route in routes
        )

    assert revisits(0)
    assert not revisits(3)


# MARK: The model


@pytest.mark.parametrize("master", MASTERS)
def test_model_helpers(master: str) -> None:
    """Each kind of row, variables over several rows, and the values of a solve: x1 at
    1, forced by its row, x0 at 0."""
    model = new_model(master)

    assert add_row(model, "=", 1.0) == 0  # x0 + x1 = 1
    assert add_row(model, "<=", 2.0) == 1  # x0 <= 2
    assert add_row(model, ">=", 1.0) == 2  # x1 >= 1
    assert add_variable(model, 1.0, [0, 1]) == 0
    assert add_variable(model, 2.0, [0, 2]) == 1

    with pytest.raises(ValueError, match="unknown sense"):
        add_row(model, "<", 1.0)

    if master == "highspy":
        model.run()
    else:
        model.optimize()

    assert solution_values(model) == pytest.approx([0.0, 1.0])


def test_unknown_master_for_a_new_model() -> None:
    with pytest.raises(ValueError, match="unknown master"):
        new_model("cplex")


# MARK: Column generation


def test_master_model_starts_with_one_route_per_customer() -> None:
    pytest.importorskip("highspy")
    instance = tiny_instance()
    model = master_model("highspy", instance, pricing_graph(instance))
    lp = model.getLp()

    assert (lp.num_row_, lp.num_col_) == (3, 3)
    assert list(lp.row_lower_) == list(lp.row_upper_) == [1.0, 1.0, 1.0]
    assert list(lp.a_matrix_.index_) == [0, 1, 2]
    assert list(lp.col_cost_) == pytest.approx([2.0, 2.0, 2 * 2**0.5])


def test_a_customer_that_no_route_can_serve_is_refused() -> None:
    """Too heavy for the vehicle, reached too late, or back too late at the depot."""
    depot, first, second, third = tiny_instance().customers
    closes_early = replace(depot, due_time=11.5)  # 1 to customer 1, 10 of service, 1 back

    for customers, refused in (
        ([depot, first, replace(second, demand=51.0), third], [2]),
        ([depot, first, second, replace(third, due_time=1.0)], [3]),
        ([closes_early, first], [1]),
    ):
        instance = Instance("refused", 3, 50.0, customers)

        with pytest.raises(ValueError, match=re.escape(f"the customers {refused}")):
            master_model("highspy", instance, pricing_graph(instance))


def test_reaches_alone_at_the_limits() -> None:
    """A route that arrives exactly when a window closes keeps to it, after a wait
    too."""
    depot = Customer(0, 0.0, 0.0, 0.0, 0.0, 30.0, 0.0)
    there = Customer(1, 5.0, 0.0, 1.0, 0.0, 5.0, 10.0)
    instance = Instance("limits", 1, 10.0, [depot, there])

    assert reaches_alone(instance, there)
    assert not reaches_alone(instance, replace(there, due_time=4.9))

    # It waits until 15, is served until 25, and is back at 30.
    assert reaches_alone(instance, replace(there, ready_time=15.0, due_time=20.0))
    assert not reaches_alone(instance, replace(there, ready_time=15.1, due_time=20.0))


def test_unknown_master() -> None:
    instance = tiny_instance()

    with pytest.raises(ValueError, match="unknown master"):
        master_model("cplex", instance, pricing_graph(instance))


@pytest.mark.parametrize("master", MASTERS)
def test_column_generation_on_the_tiny_instance(master: str) -> None:
    instance = tiny_instance()
    graph = pricing_graph(instance)
    model, cg = column_generation(instance, graph, master)
    result = cg.run(end_with_mip=True)

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.final_mip_status == SolverStatus.Optimal

    routes = integer_routes(model, cg, instance, graph)

    assert sorted(customer for route in routes for customer in route.customers) == [1, 2, 3]
    assert result.final_mip_objective == pytest.approx(sum(route.cost for route in routes))


@pytest.mark.parametrize("master", MASTERS)
def test_column_generation_on_c101_25(master: str) -> None:
    instance = read_solomon(find_instance("C101_25"))
    graph = pricing_graph(instance)
    model, cg = column_generation(instance, graph, master)
    result = cg.run(end_with_mip=True)

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(191.8136197786562, rel=1e-6)
    assert result.statistics.number_of_generated_columns == len(cg.columns)

    # Every customer on exactly one route of the integer plan.
    assert result.final_mip_status == SolverStatus.Optimal
    routes = integer_routes(model, cg, instance, graph)

    assert sorted(customer for route in routes for customer in route.customers) == list(
        range(1, 26)
    )
    assert result.final_mip_objective == pytest.approx(sum(route.cost for route in routes))

    # The customers are in the order visited: driven backwards, a route would be late.
    for route in routes:
        check_route(route, instance)


def test_the_starting_routes_cost_what_the_graph_costs() -> None:
    """With a fixed cost per route, the starting routes pay it too: C101_25's LP plus
    100 for each of its 3 routes."""
    pytest.importorskip("highspy")
    instance = read_solomon(find_instance("C101_25"))
    _, cg = column_generation(instance, pricing_graph(instance, fixed_cost=100.0), "highspy")
    result = cg.run()

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(491.8136197786562, rel=1e-6)


def test_max_solutions_caps_each_pricing_call() -> None:
    pytest.importorskip("highspy")
    instance = read_solomon(find_instance("C101_25"))
    _, cg = column_generation(instance, pricing_graph(instance), "highspy", max_solutions=5)
    result = cg.run()

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.objective == pytest.approx(191.8136197786562, rel=1e-6)
    # One pricer: at most 5 routes per iteration.
    assert result.statistics.number_of_generated_columns <= 5 * result.number_of_iterations


# MARK: Command line


def test_command_line_subproblem_only(capsys: pytest.CaptureFixture[str]) -> None:
    solve_vrp.main(["C101_5", "--subproblem-only"])
    output = capsys.readouterr().out

    assert "C101_5: 5 customers" in output
    assert "Routes found: " in output


def test_command_line_full_run(
    capsys: pytest.CaptureFixture[str], caplog: pytest.LogCaptureFixture
) -> None:
    pytest.importorskip("highspy")
    caplog.set_level(logging.INFO, logger="rcspp.column_generation")
    solve_vrp.main(["C101_25"])
    output = capsys.readouterr().out

    assert "iteration 1 " in caplog.text
    assert "Optimal: LP 191.8136" in output
    assert "Final MIP: Optimal, 3 routes, cost 191.8136" in output


def test_command_line_without_the_final_mip(capsys: pytest.CaptureFixture[str]) -> None:
    pytest.importorskip("highspy")
    solve_vrp.main(["C101_5", "--no-integer"])
    output = capsys.readouterr().out

    assert "Optimal: LP" in output
    assert "Final MIP" not in output


def test_command_line_time_limit_before_the_first_lp(capsys: pytest.CaptureFixture[str]) -> None:
    """No LP value to print; the final MIP still runs, on the starting routes."""
    pytest.importorskip("highspy")
    solve_vrp.main(["C101_5", "--timeout", "0"])
    output = capsys.readouterr().out

    assert "TimeLimit: no LP solved" in output
    assert "Final MIP: Optimal, 5 routes" in output


def test_command_line_ng_routes_raise_the_bound(capsys: pytest.CaptureFixture[str]) -> None:
    """On R201_25, whose wide windows let routes cycle, ng-routes give a higher LP."""
    pytest.importorskip("highspy")
    solve_vrp.main(["R201_25", "--no-integer"])
    solve_vrp.main(["R201_25", "--no-integer", "--ng", "8"])
    output = capsys.readouterr().out

    assert "Optimal: LP 449.6598" in output
    assert "Optimal: LP 461.3023" in output


def test_command_line_highspy_by_default() -> None:
    assert solve_vrp.parse_arguments(["C101_5"]).master == "highspy"
