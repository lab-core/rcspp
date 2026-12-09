<!-- markdownlint-disable -->
<!-- The PR description of L4.2, as posted: the first line is the title, the rest the body. -->

feat(examples): a Python VRP example with several vehicle types

A second Python VRP example, on top of #152: a fleet of several vehicle types, one pricing graph and one pricer per type, all over the same customer rows. It is the example of a column generation with several pricers and of a convexity row. Read it commit by commit: each one passes the tests on its own.

## What the example shows

```python
fleet = FLEETS["three-sizes"]        # VehicleType("truck", fixed_cost=100.0, cost_per_distance=1.2, max_vehicles=1), ...
model, cg = column_generation(instance, fleet, "highspy")
result = cg.run(solve_integer=True)
routes, not_served = integer_plan(model, cg, instance, fleet)
```

- **A vehicle type** has a capacity (a share of the instance's, so a fleet fits every Solomon class), a fixed cost per route, a cost per distance, and optionally a longest route and a vehicle limit. Three fleets are ready to use (`single`, `truck-and-van`, `three-sizes`); others are a few lines in `FLEETS`.
- **The master is the user's own model**: one `= 1` row per customer, then a `<= max_vehicles` row per limited type, which that type's pricer gets as its `convexity_row`.
- **Each customer starts with one variable of the model's own**: its route depot, customer, depot on the cheapest type without a vehicle limit that can drive it within the time windows; or, when none can, a slack dearer than serving the customer on any one-customer route (10 times the dearest of them, and at least 1). The first LP always has a solution, without artificial columns in the package.
- **The plan** says which vehicle drives which route, read from the model's values: the starting routes and slacks, then `cg.columns`, whose pricer is the vehicle type. The integer solve leaves the starting routes and slacks continuous, but each covers one `= 1` row alone, beside binary columns, so it is 0 or 1 too.
- **A fleet too small**: the example names the customers whose slack the LP's optimum uses ("the fleet may be too small"), and those the integer plan leaves on their slack ("not served in this plan"). Neither is a proof; the README says why, and how a phase 1 run would prove it.

## The command line

```bash
python examples/python/solve_vehicle_types.py C101_25
python examples/python/solve_vehicle_types.py C101_50 --fleet three-sizes      # a truck, vans and a bike
python examples/python/solve_vehicle_types.py toy --fleet three-sizes          # a customer not served
python examples/python/solve_vehicle_types.py R201_25 --master gurobipy --ng 8
```

Options: `--fleet` (`truck-and-van` by default), and `solve_vrp.py`'s: `--master highspy|gurobipy` (highspy by default), `--max-solutions N`, `--timeout S`, `--ng N`, `--no-integer`.

## Results (highspy)

| instance | fleet | LP | integer plan | vehicles |
|---|---|---|---|---|
| C101_25 | `single` | 191.8136 | 191.8136 | 3 vehicles, the plain VRP's LP |
| C101_25 | `truck-and-van` | 475.0388 | 485.7166 | 2 trucks, 2 vans |
| C101_25 | `three-sizes` | 476.8609 | 498.5925 | 1 truck (its limit binds), 5 vans |
| C101_50 | `three-sizes` | 1024.91 | 1091.13 | 1 truck, 11 vans, 1 bike |
| toy | `three-sizes` | 1913.0642 | 1913.0642 | 1 truck, 2 vans; customer 2 not served |

On `toy`, customer 2 is too heavy for a van or a bike, and the one truck serves three others. On R101_25, whose time windows keep the routes short and light, no fleet uses a truck.

## Commits

1. `b5e77529c` the model helpers: `new_model`, `add_row(model, sense, rhs)`, `add_variable(model, cost, rows)`, `solution_values(model)` hold what differs between a highspy and a gurobipy model; `solve_vrp.py`'s example uses them, unchanged otherwise. A row takes a sense, not two bounds: Gurobi's ranged row adds a variable of its own, which would shift the variables' indices
2. `6e7fb9c1e` the example: `vrp/vehicle_types.py`, `solve_vehicle_types.py`, `tests/python/test_vrp_vehicle_types.py`
3. `e27a5b147` the LP's slacks after the run, read by `on_iteration` at the iteration that adds no column (Gurobi drops the values once a column is added)
4. `2e9ac79cb` docs: the README's "Several vehicle types" section, a line in `examples/README.md`, the changelog
5. `548a79514` the command line after an unproven run: the LP's slacks printed only after an `Optimal` run (after a time limit, more columns could have replaced them), and the status alone without an LP value (`--timeout 0` raised a `TypeError`); the README's Files table realigned
6. `b85ab7009` the starting routes keep to the time windows: `reaches_alone` checks the round trip as the pricing graph does, and a customer reached too late starts from a slack instead of a route that could report it served; the slack costs at least 1, so it stays dearer than a free route

## Tests

- `tests/python/test_vrp_vehicle_types.py`, 34 tests, under highspy and gurobipy (skipped without a licence):
  - a three-customer instance small enough to list every route: 8 fleets (limits, a short-route van, a dearer truck, a bike), each with its LP, its best plan and the types it uses, checked by hand;
  - one truck too small for the three customers: the LP's slack, and one customer left out of the plan;
  - each capacity changing the LP; one type giving the plain VRP's LP; every route generated fitting its type's capacity, length and cost on C101_25; a limited type alone, started from slacks; a customer out of reach in time started from a slack; a slack costing at least 1 when every route is free; the truck limit binding on C101_25; a capacity as a share of the instance's; no type refused;
  - the command line: the default fleet, `three-sizes`, a customer not served on `toy`, no slack on `toy` with `truck-and-van`, a time limit before the first LP.
- The model helpers under both masters in `tests/python/test_vrp.py`.
- The whole Python suite: 721 passed (Windows, highspy and gurobipy). pre-commit and pyright clean.

## Not in this PR

- The test that runs the package's docs page: the next PR, on top of this one.

🤖 Generated with [Claude Code](https://claude.com/claude-code)

