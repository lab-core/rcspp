#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Solves the LP relaxation of a vehicle routing problem with time windows by column
generation, then an integer plan over the routes it generated.

Run from the repository's root, after installing rcspp (see ``examples/python/vrp/README.md``)::

    python examples/python/solve_vrp.py instances/C101_25.txt
    python examples/python/solve_vrp.py C101_25 --master gurobipy --no-integer
    python examples/python/solve_vrp.py R101_25 --ng 8
    python examples/python/solve_vrp.py C101_25 --subproblem-only
"""

from __future__ import annotations

import argparse
import logging
import math
import os
import sys

# The vrp package is next to this script; rcspp is the installed one (or a build's, through
# PYTHONPATH: see the README).
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from vrp.column_generation import MASTERS, column_generation, integer_routes  # noqa: E402
from vrp.graph import pricing_graph  # noqa: E402
from vrp.instance import find_instance, read_solomon  # noqa: E402


def parse_arguments(arguments: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Column generation for a vehicle routing problem with time windows."
    )
    parser.add_argument("instance", help="a Solomon file, or its name in instances/ (C101_25)")
    parser.add_argument(
        "--master", choices=MASTERS, default="highspy", help="the master's LP solver"
    )
    parser.add_argument(
        "--max-solutions",
        type=int,
        metavar="N",
        help="the most routes a pricing call returns (default: all)",
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=math.inf,
        metavar="S",
        help="column generation's time limit",
    )
    parser.add_argument(
        "--ng",
        type=int,
        default=0,
        metavar="N",
        help="ng-routes: no cycle within each customer's N nearest customers (default: 0, "
        "cycles allowed; 8 is a good start, the search slows down quickly as N grows)",
    )
    parser.add_argument(
        "--integer",
        action=argparse.BooleanOptionalAction,
        default=True,
        help="solve the master with integer routes after the LP (default: yes)",
    )
    parser.add_argument(
        "--subproblem-only",
        action="store_true",
        help="price once with zero duals and print the routes found: no master, no LP solver",
    )
    return parser.parse_args(arguments)


def main(arguments: list[str] | None = None) -> None:
    options = parse_arguments(arguments)
    instance = read_solomon(find_instance(options.instance))
    graph = pricing_graph(instance, ng_size=options.ng)
    print(
        f"{instance.name}: {len(instance.customers) - 1} customers, "
        f"capacity {instance.capacity:g}, "
        f"{graph.number_of_nodes()} nodes, {graph.number_of_arcs()} arcs"
    )

    # Pricing alone: with zero duals, the reduced cost of a route is its distance.
    if options.subproblem_only:
        result = graph.solve()
        print(f"Routes found: {len(result)} (search {result.status_string()})")

        for route in result.solutions:
            print(f"  {route.cost:10.4f}  {list(route.path_node_ids)}")

        return

    # Column generation, its log one line per iteration; then the integer plan, if asked.
    logging.basicConfig(format="  %(message)s", stream=sys.stdout)
    logging.getLogger("rcspp.column_generation").setLevel(logging.INFO)
    model, cg = column_generation(
        instance, graph, options.master, options.max_solutions, options.timeout, log_frequency=1
    )
    result = cg.run(solve_integer=options.integer)

    # No LP value when no LP was solved: a time limit before the first, or a solver error.
    if result.objective is None:
        print(f"{result.status.name}: no LP solved")
    else:
        print(f"{result.status.name}: LP {result.objective:.4f}")

    status = result.integer_status

    if status is None:  # --no-integer
        return

    if result.integer_objective is None:
        print(f"Integer solve: {status.name}, no solution")
        return

    routes = integer_routes(model, cg, instance, graph)
    print(
        f"Integer solve: {status.name}, {len(routes)} routes, "
        f"cost {result.integer_objective:.4f}"
    )

    for route in routes:
        print(f"  {route.cost:10.4f}  {route.customers}")


if __name__ == "__main__":
    main()
