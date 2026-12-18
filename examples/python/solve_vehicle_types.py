#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Solves a vehicle routing problem with time windows and several vehicle types by column
generation, one pricer per type, then an integer plan: which vehicles drive which routes.

Run from the repository's root, after installing rcspp (see ``examples/python/vrp/README.md``)::

    python examples/python/solve_vehicle_types.py C101_25
    python examples/python/solve_vehicle_types.py C101_25 --fleet three-sizes
    python examples/python/solve_vehicle_types.py R201_25 --master gurobipy --ng 8

The fleets are in ``vrp/vehicle_types.py``: edit ``FLEETS`` to try others.
"""

from __future__ import annotations

import argparse
import logging
import math
import os
import sys
from collections import Counter

# The vrp package is next to this script; rcspp is the installed one (or a build's, through
# PYTHONPATH: see the README).
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from vrp.column_generation import MASTERS  # noqa: E402
from vrp.instance import find_instance, read_solomon  # noqa: E402
from vrp.vehicle_types import (  # noqa: E402
    DEFAULT_FLEET,
    FLEETS,
    column_generation,
    customers_on_slacks,
    describe,
    integer_plan,
)

from rcspp.column_generation import ColumnGenerationStatus, IterationInfo  # noqa: E402


def parse_arguments(arguments: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Column generation for a vehicle routing problem with several vehicle types."
    )
    parser.add_argument("instance", help="a Solomon file, or its name in instances/ (C101_25)")
    parser.add_argument(
        "--fleet", choices=FLEETS, default=DEFAULT_FLEET, help="the vehicle types (see FLEETS)"
    )
    parser.add_argument(
        "--master", choices=MASTERS, default="highspy", help="the master's LP solver"
    )
    parser.add_argument(
        "--max-solutions",
        type=int,
        metavar="N",
        help="the most routes each pricing call returns (default: all)",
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
    return parser.parse_args(arguments)


def main(arguments: list[str] | None = None) -> None:
    options = parse_arguments(arguments)
    instance = read_solomon(find_instance(options.instance))
    vehicle_types = FLEETS[options.fleet]
    print(f"{instance.name}: {len(instance.customers) - 1} customers")

    for vehicle_type in vehicle_types:
        print(f"  {describe(vehicle_type, instance)}")

    # Column generation, its log one line per iteration; then the integer plan, if asked.
    logging.basicConfig(format="  %(message)s", stream=sys.stdout)
    logging.getLogger("rcspp.column_generation").setLevel(logging.INFO)
    lp_slacks: list[int] = []

    # The LP's slacks, read at an iteration that added no column: the last one. The model then
    # still holds the LP's solution, which the final MIP replaces (and Gurobi drops once a
    # column is added). They mean something only when the run ends Optimal: after a time
    # limit, more columns could have replaced them.
    def read_slacks(info: IterationInfo) -> None:
        if info.number_of_new_columns == 0:
            lp_slacks[:] = customers_on_slacks(model, instance, vehicle_types)

    model, cg = column_generation(
        instance,
        vehicle_types,
        options.master,
        options.max_solutions,
        options.timeout,
        log_frequency=1,
        ng_size=options.ng,
        on_iteration=read_slacks,
    )
    result = cg.run(end_with_mip=options.integer)

    # No LP value when no LP was solved: a time limit before the first, or a solver error.
    if result.objective is None:
        print(f"{result.status.name}: no LP solved")
    else:
        print(f"{result.status.name}: LP {result.objective:.4f}")

    if lp_slacks and result.status == ColumnGenerationStatus.Optimal:
        print(f"The LP needs a slack for the customers {lp_slacks}: the fleet may be too small")

    status = result.final_mip_status

    if status is None:  # --no-integer
        return

    if result.final_mip_objective is None:
        print(f"Final MIP: {status.name}, no solution")
        return

    routes, not_served = integer_plan(model, cg, instance, vehicle_types)
    print(f"Final MIP: {status.name}, cost {result.final_mip_objective:.4f}")

    if not_served:
        print(f"No vehicle serves the customers {not_served} in this plan")

    used = Counter(route.vehicle_type.name for route in routes)
    print("Fleet: " + ", ".join(f"{used[kind.name]} {kind.name}" for kind in vehicle_types))

    for route in routes:
        print(
            f"  {route.vehicle_type.name:>10}  cost {route.cost:10.4f}  "
            f"distance {route.distance:9.4f}  load {route.load:6g}  {route.customers}"
        )


if __name__ == "__main__":
    main()
