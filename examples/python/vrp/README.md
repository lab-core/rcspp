# Python VRP example

Column generation for the vehicle routing problem with time windows (VRPTW), with rcspp's column generation package
`rcspp.column_generation`. It reads an instance in Solomon's format, solves the LP relaxation of the route-choice
model, then picks an integer set of routes among those it generated.

- **Master:** your own highspy or gurobipy model: one row per customer, "visited exactly once", and one starting
  route per customer (depot, customer, depot) as the model's own variables, so that the first LP has a solution.
  The package adds one column per route found, costing what its arcs cost in the graph, its distance here; the
  starting routes are priced from the same arcs. A customer that even its own route cannot serve (too heavy, or out of
  reach in time) is refused with an error.
- **Pricing:** a route is a path from the depot back to the depot in rcspp's `ResourceGraph`, within the vehicle's
  capacity and each customer's time window. Each iteration, the duals of the master become reduced costs on the arcs,
  and rcspp's exact search returns the routes with a negative reduced cost.
- **Integer plan:** the master with integer routes, over the routes generated. It is a heuristic: the best plan may
  need a route that column generation never produced.

## Install

From the repository's root, with one of the two LP solvers for the master:

```bash
pip install ".[highspy]"     # HiGHS, open source: the default
pip install ".[gurobipy]"    # Gurobi: needs a licence (free for academics)
```

To run on a CMake build instead of an installed package, build the Python module and put its folder first on
`PYTHONPATH`, with highspy or gurobipy installed:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DUSE_PYTHON=ON
cmake --build build --config Release
export PYTHONPATH=build/python     # PowerShell: $env:PYTHONPATH = "build/python"
```

## Run

```bash
python examples/python/solve_vrp.py instances/C101_25.txt
python examples/python/solve_vrp.py C101_25 --master gurobipy --no-integer
python examples/python/solve_vrp.py R201_25 --ng 8
python examples/python/solve_vrp.py C101_5 --subproblem-only
```

An instance is a file, or the name of one in `instances/`.

| option                           | meaning                                                                               |
| -------------------------------- | ------------------------------------------------------------------------------------- |
| `--master highspy` or `gurobipy` | the master's LP solver; highspy by default                                            |
| `--max-solutions N`              | the most routes a pricing call returns; all improving routes found by default         |
| `--timeout S`                    | column generation's time limit, in seconds; none by default                           |
| `--ng N`                         | ng-routes: no cycle within each customer's `N` nearest customers; off by default      |
| `--integer`, `--no-integer`      | solve the integer plan after the LP, or not; on by default                            |
| `--subproblem-only`              | price once with zero duals and print the routes found: no master, no LP solver needed |

## Output

```text
C101_25: 25 customers, capacity 200, 27 nodes, 650 arcs
  run started: 1 pricers, 0 generated columns so far, no time limit
  iteration 1  0.02 s  master 0.004 s  adds 0.000 s  pricing 0.012 s  columns +100 / 100  LP value 1132.2
  iteration 2  0.02 s  master 0.001 s  adds 0.000 s  pricing 0.005 s  columns +82 / 182  LP value 459.816
  ...
  iteration 21  0.07 s  master 0.001 s  adds 0.000 s  pricing 0.002 s  columns +6 / 620  LP value 191.814
  iteration 22  0.07 s  master 0.002 s  adds 0.000 s  pricing 0.002 s  columns +0 / 620  LP value 191.814
  Optimal after 22 iterations, 0.07 s (master 0.02 s, adds 0.00 s, pricing 0.04 s of which search 0.04 s), 620 columns generated, LP value 191.814
  final MIP started: 620 generated columns
  final MIP Optimal, 0.19 s, value 191.814
Optimal: LP 191.8136
Final MIP: Optimal, 3 routes, cost 191.8136
     95.8847  [13, 17, 18, 19, 15, 16, 14, 12]
     59.4882  [5, 3, 7, 8, 10, 11, 9, 6, 4, 2, 1]
     36.4407  [20, 24, 25, 23, 22, 21]
```

- **The graph:** the depot is node 0 and again node 26, the sink, where a route ends.
- **The log**, one line per iteration (the package's, `log_frequency=1`): the time so far, in the master, in adding
  the routes to it and in pricing, the routes added and in all, and the master's LP value. The first LP is high: it
  starts from one route per customer.
- **`Optimal`:** the last pricing proved that no route has a negative reduced cost, so the LP value is the relaxation's
  optimum and also a lower bound on any plan's distance. Other endings (`TimeLimit`, `NotProven`...) are described in
  `docs/advanced/column-generation.md`.
- **The integer plan:** each route's cost (here its distance) and its customers in the order visited. Here it
  reaches the LP's value, so it is optimal; on most instances it is above.

The number of iterations and of routes depends on the LP solver: HiGHS and Gurobi can give different duals at the
same LP optimum, and pricing then finds other routes. The LP value is the same.

## Route relaxations

Nothing keeps a route from visiting a customer twice: the search is fast, the bound weaker. `--ng N` gives each
customer a neighbourhood, itself and its `N - 1` nearest customers, and a route may not visit a customer again while
it remembers it: it forgets it on reaching a customer whose neighbourhood does not hold it. On R201_25, whose wide
time windows let routes cycle, the LP rises from 449.6598 to 461.3023 with `--ng 8`; on C101_25 it does not move.

The search slows down quickly as `N` grows: 8 is a good start, and about 16 the most on 25 customers. `N` the number
of customers forbids every cycle (elementary routes), which finishes only on about 10 customers.

## Several vehicle types

`solve_vehicle_types.py` solves the same problem with a fleet of several vehicle types: one pricing graph and one
pricer per type, all over the same customer rows. The master chooses the routes, and so the fleet: how many vehicles
of each type are worth using.

```bash
python examples/python/solve_vehicle_types.py C101_25
python examples/python/solve_vehicle_types.py C101_50 --fleet three-sizes      # a truck, vans and a bike
python examples/python/solve_vehicle_types.py toy --fleet three-sizes          # a customer not served
python examples/python/solve_vehicle_types.py R201_25 --master gurobipy --ng 8
```

A route costs its vehicle's fixed cost (paid once per route: what using one more vehicle costs, whatever it drives)
plus its cost per distance times the distance. A type may also limit how long its routes are, and how many of its
vehicles the plan uses: a row `<= max_vehicles` in the model, which the type's pricer gets as its convexity row.

| fleet                     | types                                                                                         |
| ------------------------- | --------------------------------------------------------------------------------------------- |
| `single`                  | one vehicle, the instance's capacity: the plain VRP, the same LP as `solve_vrp.py`            |
| `truck-and-van` (default) | a truck (full capacity, fixed 100, 1.2 per distance) and a van (30 %, fixed 20)               |
| `three-sizes`             | at most one such truck, the van, and a bike (10 %, fixed 10, routes up to 60 long)            |

The capacities are shares of the instance's, so a fleet fits every Solomon class. To try another fleet, edit `FLEETS`
in `vehicle_types.py`. The other options are `solve_vrp.py`'s. The output lists the types, the log, then the plan's
fleet and each route with its type:

```text
C101_25: 25 customers
  truck: capacity 200, fixed cost 100, 1.2 per distance
  van: capacity 60, fixed cost 20, 1 per distance
  run started: 2 pricers, 0 generated columns so far, no time limit
  iteration 1  0.02 s  master 0.002 s  adds 0.001 s  pricing 0.019 s  columns +182 / 182  LP value 1632.2
  ...
  Optimal after 14 iterations, 0.12 s (master 0.03 s, adds 0.01 s, pricing 0.08 s of which search 0.08 s), 711 columns generated, LP value 475.039
  final MIP started: 711 generated columns
  final MIP Optimal, 0.35 s, value 485.717
Optimal: LP 475.0388
Final MIP: Optimal, cost 485.7166
Fleet: 2 truck, 2 van
       truck  cost   215.0617  distance   95.8847  load    190  [13, 17, 18, 19, 15, 16, 14, 12]
       truck  cost   171.3859  distance   59.4882  load    160  [5, 3, 7, 8, 10, 11, 9, 6, 4, 2, 1]
         van  cost    54.2426  distance   34.2426  load     60  [24, 25, 23]
         van  cost    45.0265  distance   25.0265  load     50  [20, 22, 21]
```

The larger vehicle pays off only where its load saves routes: on C101_25 the plan mixes trucks and vans; with
`three-sizes`, one truck only, the LP rises to 476.8609 and the plan takes 5 vans. On R101_25, whose time windows
keep the routes short and light, no fleet uses a truck.

**Starting the master.** Each customer starts with one variable of the model's own: the route depot, customer, depot
on the cheapest type without a vehicle limit that can drive it within the time windows, or, when no such type can, a
slack dearer than serving the customer on any one-customer route (10 times the dearest of them, and at least 1). On
`toy` with `three-sizes`, customer 2 is too heavy for a van or a bike, and the one truck serves three others:

```text
Optimal: LP 1913.0642
The LP needs a slack for the customers [2]: the fleet may be too small
Final MIP: Optimal, cost 1913.0642
No vehicle serves the customers [2] in this plan
```

- **The LP's slack** is a strong sign: no combination of the routes, within the vehicle limits, serves the customer
  for less than its slack. It is not a proof, since the slack has a finite cost. The example reads it at the last
  iteration, which adds no column, and prints it only when the run ends `Optimal`: after a time limit it says nothing.
- **The plan's slack** proves less: the final MIP picks among the routes generated only, and a plan serving
  everyone may need others.
- **A proof** would take a second run, a "phase 1": every slack at cost 1, every route at cost 0 (graphs without a
  fixed cost or a cost per distance). Its LP is the least total slack: above 0, no plan serves every customer.

## Files

| file                        | contents                                                                                                        |
| --------------------------- | --------------------------------------------------------------------------------------------------------------- |
| `../solve_vrp.py`           | the command line: reads the instance, runs column generation, prints                                            |
| `../solve_vehicle_types.py` | the command line with several vehicle types                                                                     |
| `instance.py`               | `read_solomon`: the instance as `Instance` and `Customer` dataclasses                                           |
| `graph.py`                  | `pricing_graph`: the resources (cost, time, load, and the ng memory), the nodes and the arcs, each with its row |
| `column_generation.py`      | the model's rows and variables under highspy or gurobipy, the master model, the loop and the plan's routes      |
| `vehicle_types.py`          | `VehicleType`, the fleets, the master with one pricer per type, and the plan by type                            |

The tests are in `tests/python/test_vrp.py` and `tests/python/test_vrp_vehicle_types.py`.

## Going further

- **A heuristic stage before the exact search.** Exact pricing is slow while the duals are poor. In
  `column_generation`, give `add_graph_pricer` a `PricingStage("greedy")` before the `"simple"` one: the exact search
  then runs only when the heuristic finds nothing.
- **A fleet limit.** The instance's number of vehicles is not used. Add a row "at most that many routes" to the model,
  `<= instance.vehicles`, and pass its index as `cg.add_graph_pricer(graph, stages, convexity_row=...)`: each generated
  route gets a 1 in it. The starting routes must go: one per customer is usually more than the vehicles. Make them
  slacks instead, outside the new row and at a high cost (10 times the dearest starting route, say), so that the first
  LP still has a solution. A slack at 1 in the plan is a customer not served, not a route. `vehicle_types.py`
  does so for each type with a `max_vehicles`.
- **The master's model.** `master_model` builds a plain highspy or gurobipy model: add rows, variables or solver
  options there before the run, a time limit for the final MIP for one.
