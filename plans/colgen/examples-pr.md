<!-- markdownlint-disable -->
<!-- The PR description of L4.1, as posted: the first line is the title, the rest the body. -->

feat(examples): the Python VRP example on the column generation package

The Python VRP example (`examples/python/`) rewritten on `rcspp.column_generation`, on top of #150. It replaces `main`'s version, which ran its own loop over a python-mip master. The new one needs no mip and no Gurobi licence: its master is a highspy model by default, or a gurobipy one. Read it commit by commit: each one passes the tests on its own.

## What the example shows

```python
model = master_model(master, instance, graph)      # the user's highspy or gurobipy model
cg = ColumnGeneration(model, ColumnGenerationParams(log_frequency=1))
cg.add_pricer(GraphPricer(graph, [PricingStage("simple", search)]))
result = cg.run(solve_integer=True)
routes = integer_routes(model, cg, instance, graph)  # the starting routes, then cg.columns
```

- **The master is the user's own model**: one `= 1` row per customer, and one starting route per customer (depot, customer, depot) as the model's own variables, so that the first LP has a solution. No artificial columns. A starting route costs what its two arcs cost in the pricing graph, so it is priced as a route found by pricing would be, whatever the graph's cost settings (a fixed cost per route, say). The starting routes are assumed feasible (capacity, time windows): every instance in `instances/` meets this, and the docstring says so.
- **Pricing**: one exact stage on the `ResourceGraph` of routes within the capacity and the time windows.
- **The integer plan**: `run(solve_integer=True)`, then the routes read from the model's values. The integer solve leaves the starting routes continuous, but each covers one customer's `= 1` row alone, beside binary columns, so it is 0 or 1 too.
- **ng-routes**: `--ng N` gives each customer a neighbourhood of itself and its `N - 1` nearest customers, and a route may not revisit a customer while it remembers it.

## The command line

```bash
python examples/python/solve_vrp.py instances/C101_25.txt
python examples/python/solve_vrp.py C101_25 --master gurobipy --no-integer
python examples/python/solve_vrp.py R201_25 --ng 8
python examples/python/solve_vrp.py C101_5 --subproblem-only
```

Options: `--master highspy|gurobipy` (highspy by default), `--max-solutions N`, `--timeout S`, `--ng N`, `--no-integer`, `--subproblem-only`. With a time limit hit before the first LP, it prints `TimeLimit: no LP solved`, and the integer solve still runs on the starting routes. The progress is the package's own log, one line per iteration. `python -m vrp` is gone, and so are the example's `VRP` class and `InstanceReader`.

## Results

| instance | run | iterations | routes | LP | integer plan |
|---|---|---|---|---|---|
| C101_25 | highspy | 22 | 620 | 191.8136 | 191.8136, 3 routes, optimal |
| C101_25 | gurobipy | 29 | 903 | 191.8136 | |
| R201_25 | highspy | 12 | 3,035 | 449.6598 | 547.8109, 6 routes |
| R201_25 | highspy, `--ng 8` | 11 | 1,379 | 461.3023 | 464.3747, 4 routes |

On R201_25, whose wide windows let routes cycle, 7 of the 11 routes in the LP's solution without ng-routes have a cycle (`[0, 11, 19, 11, 19, 11, 19, 7, 18, 7, 8, 6, 8, 6, 26]`, say), and none with `--ng 8`. The integer plan cannot use a route that visits a customer twice (its row would be covered twice), so without ng-routes it is left with fewer useful routes. The search slows down quickly as `N` grows: 8 is a good start, about 16 the most on 25 customers, and elementary routes (`N` the number of customers) finish only on about 10 customers. The README says so.

## Commits

1. `66b3a081d` the example on the package: `main`'s `vrp.py`, `cg/`, `instance_reader.py` and `__main__.py` removed; `instance.py`, `graph.py` and the new `column_generation.py`; `solve_vrp.py`; `tests/python/test_vrp.py` rewritten (20 tests, both masters); `mip` out of the test requirements, and its warning filters out of `conftest.py`
2. `21ef12c2c` ng-routes: `ng_neighborhoods` and `pricing_graph(..., ng_size)`, `--ng N`; tests: the neighbourhoods, cycles forbidden, the higher LP on R201_25
3. `41580af77` docs: `examples/python/vrp/README.md` (install, options, output, route relaxations, going further), the Python part of `examples/README.md`, the root `README.md`, the changelog
4. `28e6929e5` the log: INFO on the column generation's logger only; with the root logger at INFO, Gurobi's licence lines came twice
5. `57f199e5d` the starting routes cost what the graph's arcs cost: they cost their distance whatever the graph, so `pricing_graph(instance, fixed_cost=100)` on C101_25 gave `Optimal` at 479.8353 instead of 491.8136; `master_model` and `integer_routes` take the graph, `Route.distance` is `Route.cost`, and the command line prints "cost"; a test with the fixed cost
6. `f4308948a` the command line without an LP value: `--timeout 0` raised a `TypeError` printing `None`; now the status alone; a test

## Tests

- `tests/python/test_vrp.py`, 25 tests: the instance reader; the graph's shape, time windows and capacity; the subproblem with and without duals; the ng neighbourhoods and the cycles they forbid; the master model; column generation on a tiny instance and on C101_25 under highspy and gurobipy (the gurobipy cases skipped without a licence), with the integer plan covering every customer once at the solve's value; `--max-solutions`; the command line, with and without the integer solve, with and without ng-routes, and a time limit before the first LP; the starting routes with a fixed cost per route.
- The whole Python suite: 684 passed (Windows, highspy and gurobipy). pre-commit and pyright clean.

## Not in this PR

- The several-vehicle-types example, one pricer per type: the next PR, on top of this one.
- The test that runs the package's docs page: a PR after that one.
- The C++ examples (`examples/cpp/`) are unchanged.

🤖 Generated with [Claude Code](https://claude.com/claude-code)

