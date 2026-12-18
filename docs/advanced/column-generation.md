---
title: Column Generation
---

# Column Generation

RCSPP arises naturally as the pricing subproblem in column-generation (CG)
algorithms for vehicle routing and crew scheduling. This page describes the
column generation package, then the parts it is built on, for a loop of your
own.

## Concept

In a CG loop the LP master provides dual values `π` (one per constraint). The
pricing subproblem finds a path (column) with _negative reduced cost_:

```text
reduced_cost = arc_cost_sum - Σ π[i] * coefficient[i]
```

If no such column exists, the LP is optimal.

Each arc carries a list of `Row` objects `(index, coefficient)` describing its
contribution to each LP constraint. The solver recomputes arc costs from duals
via `update_reduced_costs(duals)`, then calls `solve(upper_bound=-1e-9)` to
find only negative-RC columns.

---

## The column generation package

`rcspp.column_generation` runs the whole loop: it solves the master LP, prices its duals on
resource graphs, adds the columns found, and stops when no column improves. The master is your
own LP model, built in highspy or gurobipy; the package adds its columns and reads its duals.
The sections after this one show the loop written by hand, with the library's parts.

### A run

Three customers of demands 4, 5 and 6, served by vehicles of capacity 11, at most 3 of them:

```python
import highspy
import numpy as np

from rcspp import presets
from rcspp.column_generation import ColumnGeneration
from rcspp.graph import ResourceGraph

demands = [4.0, 5.0, 6.0]
distances = [
    [0.0, 10.0, 10.0, 10.0],
    [10.0, 0.0, 4.0, 5.0],
    [10.0, 4.0, 0.0, 6.0],
    [10.0, 5.0, 6.0, 0.0],
]
customers = len(demands)
sink = customers + 1

# The pricing graph: the depot is the source 0 and the sink 4.  An arc into customer j
# covers the master's row j - 1.
graph = ResourceGraph()
presets.add_cost_resource(graph)
presets.add_capacity_resource(graph, "real", 11.0)
presets.add_elementary_resource(graph, "bitset", range(sink + 1))
graph.add_node(0, source=True)

for customer in range(1, customers + 1):
    graph.add_node(customer)

graph.add_node(sink, sink=True)

for origin in range(customers + 1):
    for destination in range(1, sink + 1):
        place = 0 if destination == sink else destination

        if place == origin:
            continue

        distance = distances[origin][place]
        demand = 0.0 if destination == sink else demands[destination - 1]
        rows = [] if destination == sink else [(destination - 1, 1.0)]
        graph.add_arc((distance, demand, set()), origin, destination, distance, rows)

# The master, your own LP: each customer served once (rows 0 to 2), at most 3 vehicles
# (row 3), and a dear slack per customer, so that the first LP is feasible.
model = highspy.Highs()
model.setOptionValue("output_flag", False)
model.addRows(customers, np.ones(customers), np.ones(customers), 0, [], [], [])
model.addRow(0.0, 3.0, 0, [], [])

for row in range(customers):
    model.addCol(1000.0, 0.0, highspy.kHighsInf, 1, [row], [1.0])

model.setOptionValue("time_limit", 60.0)  # for the final MIP

cg = ColumnGeneration(model)
cg.add_graph_pricer(graph, ["greedy", "simple"], convexity_row=3)
result = cg.run(end_with_mip=True)

print(result.status, result.objective)                  # Optimal 37.5
print(result.final_mip_status, result.final_mip_objective)  # Optimal 44.0

for column in cg.columns:
    print(column.column_id, column.cost, column.path_node_ids)  # 3 24.0 (0, 1, 2, 4) ...
```

### The master: your model

`ColumnGeneration(model)` takes a `highspy.Highs` or a `gurobipy.Model` as it is, and works on it
through `HighspyMasterSolver` or `GurobipyMasterSolver` (`pip install rcspp[highspy]` or
`rcspp[gurobipy]`).

- **The rows are yours**, numbered from 0 in the model's order; a graph's arc rows refer to them.
  Do not delete rows during a run.
- **Your own variables** (starting columns, slacks, anything else) stay in the model, and the loop
  ignores them: they are not in `cg.columns`, and the final MIP leaves them continuous. The
  first LP must be feasible: add starting columns or slacks, as above.
- **An LP**: integer, semi-continuous and semi-integer variables are refused (and, for Gurobi, SOS,
  general and quadratic constraints, several objectives and scenarios; a quadratic objective is
  accepted), and the model must stay an LP during a run (see the final MIP below). A
  maximizing model works too (below).
- **The options are yours**: the solves change a few, and put yours back after them. An LP solve
  sets its time limit, and under Gurobi uses primal simplex while `Method` is automatic. When the
  solver answers "infeasible or unbounded", to an LP or to the final MIP, it solves again to tell
  the two apart: HiGHS with `presolve` off, Gurobi with `DualReductions` at 0. HiGHS also solves
  again, from scratch, an LP whose solve failed. For HiGHS,
  `ColumnGeneration(HighspyMasterSolver(model, retry_solves=False))` turns both off.
- **After the run**, the model holds the generated columns: continuous, or integer when the
  final MIP came last. `cg.master_solver` is the master solver built over it: its
  `duals()` are the last LP's as the pricers saw them, and HiGHS's counts its
  `number_of_retried_solves`.
- **Ctrl-C** ends the run with `KeyboardInterrupt`. Under HiGHS it waits for the end of the
  current solve.

### A maximizing model

The loop knows only minimization. The two provided master solvers, `HighspyMasterSolver` and
`GurobipyMasterSolver`, can take maximizing models and handle the inversion: they negate the costs of
the columns they add, the objective and the duals. A master solver of your own must show its
model as a minimization the same way (below).

So, for a maximizing model, the graph's arc costs are the negated profits, and `result.objective`,
`result.final_mip_objective` and the column costs (`MasterColumn.cost`, the pricers'
`ColumnArrays`) are the model's values negated: a model whose own value is -4 gives
`result.objective == 4.0`. The results are not converted back.

### Pricers and stages

`cg.add_pricer(pricer, convexity_row=None)` adds a pricer, and `cg.add_graph_pricer(graph, stages,
convexity_row=None)` a `GraphPricer(graph, stages)`, as above; call one of them once per pricing
problem (vehicle types, depots...). A pricer's convexity row, if any, bounds how many of its
paths the solution uses (row 3 above): each of its columns gets a 1 in that row, and the row's
dual is the pricer's threshold.

`GraphPricer(graph, stages)` prices a `ResourceGraph` whose arcs carry rows. At each call it
writes the reduced costs into the graph's cost component, then runs its stages from the first: it
stops at the first stage that finds a path below the threshold, or whose search proves that none
exists. Order the stages from the cheapest to the most exact: `stages` is one stage or a
sequence of them, one `simple` stage by default. A stage is:

- a `PricingStage(algorithm, params, direction)`: an algorithm with the arguments of
  `ResourceGraph.solve`; a tabu stage needs a finite `params.max_iterations`;
- an algorithm, its name (`"greedy"`) or an `Algorithm`, for a `PricingStage` with the defaults;
- or a function `stage(graph, request)` of yours (a `StageFunction`), e.g. several calls of
  `solve`: it searches the graph as the `StageRequest` asks and returns one of its `SolveResult`s.

A stage proves that no path is cheaper than the best one it returned or, when it returned none,
that none is below the threshold. It does when its search's result says so (`SolveResult.proven`).
The engine sets it for every algorithm: a search is a proof when it finished and dropped no label
that could hide a cheaper path. So an exact search proves unless a limit cut it short, and a
heuristic proves only when it ran out of paths to try: a dive that tried every path is a proof, one
cut short by its budget is not, and neither is a tabu search once it made an arc tabu. A proof does
not say that every path below the threshold was returned, since a search drops the paths that others
dominate.

A function stage proves what the result it returns proves: return a result for the graph as the
pricer gave it, since a search on a graph you changed proves nothing about the pricer's. To decide
the proof yourself, write your own pricer (below).

`pricer.last_stage_index` tells which stage the last call ended with.

A `GraphPricer` takes two more arguments, for which you build it and pass it to `cg.add_pricer`:
`cost_index`, the cost component that holds the reduced costs (its index among the graph's `real`
resources, 0 by default), and `preprocess`, whether each search first reduces the graph (`True` by
default).

Each algorithm stage keeps one solver for the pricer's life, built with the pricer (see "One solver
per pricing problem" below): a call reuses the labels of the calls before it instead of allocating
them again. A stage's params are read once, when the pricer is built. Between calls, a stage holds
the labels of its largest search; `params.max_retained_labels` bounds them (0 releases them after
every call).

### What a run proves and returns

A run ends with one of these statuses (`ColumnGenerationStatus`):

| status                        | meaning                                                                                                             |
| ----------------------------- | ------------------------------------------------------------------------------------------------------------------- |
| `Optimal`                     | no pricer found a column, and every one proved that none exists: the LP is optimal                                  |
| `NotProven`                   | no pricer found a column, but some pricer did not prove it (a search cut short, a tabu search...)                   |
| `RestrictedMasterInfeasible`  | the master LP, with the columns it has, is infeasible: add starting columns or slacks                               |
| `Unbounded`                   | the master LP is unbounded: look for a missing convexity row or bound                                               |
| `TimeLimit`, `IterationLimit` | `ColumnGenerationParams.timeout_s` or `max_iterations` was reached                                                  |
| `Stopped`                     | `on_iteration` returned `True` or numpy's `True` (on an iteration that proved the LP optimal, the run is `Optimal`) |
| `SolverError`                 | an LP solve failed for another reason                                                                               |

A column improves when its reduced cost, the dual of its pricer's convexity row included, is below
minus `ColumnGenerationParams.reduced_cost_tolerance` (1e-9 by default), or minus the LP solver's own
tolerance when that is larger: 1e-7 for HiGHS and 1e-6 for Gurobi, unless you changed it on the
model. `Optimal` means optimal within that tolerance; for costs far from 1, use a larger one.

The result also gives `objective` (the last LP's value), `number_of_iterations` and `statistics`:
`number_of_generated_columns`, and the times of the loop (`total_seconds`, without the final MIP), of
the master solver's LP solves (`master_seconds`: the solves, the duals and objective read), of
its adding the columns (`column_add_seconds`), of the pricers' calls (`pricing_seconds`), of the
searches in them (`search_seconds`: the sum of their stages' time, 0 from a pricer without
stages) and of the final MIP (`final_mip_seconds`, beside the total). What the total leaves
after the master, the column adds and the search is the loop's own work, the pricers' work
around their searches, the `on_iteration` hook, the stabilization and the log.
`cg.columns` lists the generated columns: each one's index in the model (`column_id`), its
pricer, its cost and its path. `cg.column_arrays()` gives them all as arrays (a
`GeneratedColumns`: their `ColumnArrays`, each one's index in the model and its pricer), cheaper to
read often, from an `on_iteration` hook say.

`cg.run()` again goes on from the columns it has, e.g. after a change to the model or a pricer.

### Following a run

`ColumnGenerationParams(on_iteration=hook)` calls `hook(info)` after each iteration (an LP solve,
then pricing and the columns added). `info`, an `IterationInfo`, gives the LP value, the columns
added and the total, the times, the duals, and what each pricer did (`PricerInfo`: its status,
whether its call is a proof at the duals it priced, its columns, its best reduced cost, its time
and its stages). Returning `True` stops the run with the status `Stopped`, or `Optimal` when that
iteration proved the LP optimal; change the model if you need to, then `run()` again.

`ColumnGenerationParams(log_frequency=n)` logs a line when the run starts, every `n` iterations
and at the end, and one before and after the final MIP, to the logger
`rcspp.column_generation` at level INFO.

### Stabilization

The LP's duals often swing from one iteration to the next, and column generation then takes
many iterations to settle. A stabilization prices other duals instead, near the ones that worked
before: `ColumnGenerationParams(stabilization=choose)` calls `choose(context)` (a `Stabilization`)
before each round of pricing. It returns the duals to price, one per row (any array or list of
numbers: the loop copies it), or `None` for the LP's own. None is provided: you write the method.

A round of pricing calls every pricer once, at one set of duals; an iteration has one round,
plus one more per mispricing (below). `context`, a `StabilizationContext`, gives the iteration,
the round about to start (`pricing_round`, from 1 in the run, mispricings included), the LP's
duals (`lp_duals`) and value, the mispricings so far at this iteration
(`number_of_mispricings`), and the previous round only, which may belong to the iteration
before: its duals (`priced_duals`), whether they were stabilized (`stabilized`), what each
pricer did (`pricers`, as `PricerInfo`s) and each pricer's columns as it returned them, those
the loop did not add included (`columns`, as `ColumnArrays`). At the run's first round there is
no previous round: `priced_duals` is `None`, `stabilized` false, `pricers` and `columns` empty.
Its arrays are read-only: copy one to change it. They never change afterwards, whatever the
master solver does with its own: keep one from round to round without a copy.

What the loop guarantees, whatever the stabilization returns:

- Each pricer gets the duals returned, and a threshold with its convexity dual taken from them:
  its reduced costs are computed at those duals.
- The loop adds only the columns whose reduced cost **at the LP's duals** is negative, from their
  costs and entries; the others would not move the LP now and are dropped.
- A round that adds no column is a **mispricing**: the LP is not solved again, and the
  stabilization is called again with the same LP and `number_of_mispricings` one higher.
- Only a round at the LP's duals (`None`, or the same values) proves the LP optimal: a proof at
  other duals is a proof about those, not about the LP's. A round at the LP's duals is
  not checked: its columns are added as the pricers return them.
- After `max_mispricings_per_iteration` mispricings in a row (`ColumnGenerationParams`, 10 by
  default), the loop prices the LP's duals itself and warns once per run on the logger
  `rcspp.column_generation`; the stabilization is called again from the next iteration. The
  limit is there so that a stabilization cannot stall a run. Each mispricing costs a whole round
  of pricing: a smoothing with a high `alpha` (0.95, say) may need a higher limit, and the
  stabilization can return `None` sooner itself.
- So the run always ends: the stabilization decides how fast, not whether.

An iteration is still an LP solve: `on_iteration` and the log see each LP once, after its last
round, with that round's pricers, and `IterationInfo.number_of_mispricings` counts its
mispricings. `Statistics.number_of_mispricings` counts the run's; the log shows them when there are
some. Each round's pricers get the run's time left; a time limit reached during mispricings ends
the run `TimeLimit`. With a heuristic first stage, the stabilized duals may keep giving columns the
LP's duals reject, so the exact stage never runs: return `None` after a few mispricings, or the
fallback ends it.

The stabilization's answer is checked: anything but `None` or an array of numbers raises a
`TypeError`, an array that is not one finite value per row a `ValueError`; an exception in it
ends the run and is raised from `run()`. `run()` again starts the context afresh
(`pricing_round` 1, no `priced_duals`), but the stabilization keeps any state it holds itself:
build a new one for each run, or reset it when `context.pricing_round == 1`.

Neame's smoothing, for example, prices a mix of the duals priced last and the LP's. Build `model`
anew for it: the first example's final MIP left its model integer (see "The final MIP" below). Then
add the pricers to `cg` and run it, as in that example.

```python
from rcspp.column_generation import ColumnGeneration, ColumnGenerationParams


def neame(alpha):
    """Neame's smoothing: price at alpha * the duals priced last + (1 - alpha) * the LP's."""

    def stabilization(context):
        # The run's first round, and after a few mispricings: the LP's own duals.
        if context.priced_duals is None or context.number_of_mispricings >= 3:
            return None

        return alpha * context.priced_duals + (1.0 - alpha) * context.lp_duals

    return stabilization


cg = ColumnGeneration(model, ColumnGenerationParams(stabilization=neame(0.5)))
```

After a mispricing, the duals priced last are already a mix, so smoothing them again moves
toward the LP's duals: each mispricing brings the next round closer, and the method needs no
state of its own. Wentges' smoothing is not Neame's with another `alpha`: it mixes the LP's
duals with those of the best Lagrangian bound so far, and that bound needs the right-hand sides
of your rows and the bounds of your own variables, which the loop does not know. Write it with
your model's numbers in your stabilization.

### The final MIP

`cg.run(end_with_mip=True)` solves the model once more after the loop, however it ended, with
the generated columns integer, and gives `final_mip_status` and `final_mip_objective`: the value of
the best solution found, whatever the status (a solve stopped by its time limit usually has one),
`None` when it found none; the model holds the solution. It is a heuristic: the best plan may need
columns the loop never generated. The solve runs under the model's own settings, so set a time
limit on the model first. Only the generated columns become integer: mark your own variables
yourself if they must be, after the last `run()`, since the model must stay an LP during a run.
Mark them continuous again before running again: an LP solve that finds a variable integer (yours,
or a generated column you marked through `cg.columns`) raises a `ValueError`. Under HiGHS that
solve first runs as a MIP, within the run's time limit, however long that takes: checking before
each LP solve would copy the model every time.

The generated columns stay integer after the final MIP. The next `cg.run()` makes them continuous
again, but a new `ColumnGeneration(model)` refuses the model with a `ValueError`: make the columns of
`cg.columns` continuous first, or go on with the same `cg`.

### Your own master solver or pricer

Another LP solver plugs in as a `MasterSolver` subclass: `add_columns(column_costs, column_starts,
row_indices, row_coefficients)` (columns in compressed sparse column form, as below, returning the
first new column's index), `solve(timeout_s)`, `duals()` and `objective()`; `dual_tolerance()` and
`solve_integer()` are optional. After `solve_integer()`, `objective()` gives the best solution's
value whatever the status, or `math.inf` when there is none. The master is seen as a minimization,
with the duals as `d(objective)/d(rhs)`: `>= 0` on a `>=` row, `<= 0` on a `<=` row. Pass it to
`ColumnGeneration` in place of the model.

A pricer of your own subclasses `Pricer`: `price(duals, request)` returns a `PricingResult` with
its columns as a `ColumnArrays` (built from numpy arrays: `ColumnArrays(column_costs, reduced_costs,
column_starts, row_indices, row_coefficients, proven=...)`). `proven=True` says that no column has a
lower reduced cost than the best one returned or, when none is returned, that none is below
`request.reduced_cost_threshold`; the columns of a graph search (`SolveResult.column_arrays`) carry
the search's own. The loop reads it only when no column is added at the LP's duals, to end the run
`Optimal` or `NotProven`. `PricingResult(proven=...)` overrides the columns' flag, without building
them again; left at `None`, the columns' flag counts. The reduced costs leave out the convexity
dual, which the threshold already holds. `duals` is read-only: copy it to change it.

The columns are in compressed sparse column form: column `j`'s rows are
`row_indices[column_starts[j]:column_starts[j + 1]]`, with the matching `row_coefficients`, so
`column_starts` has one value more than there are columns, from 0 to the number of entries. From
one list of rows per column, say:

```python
rows = [[0, 3, 7], [1, 3]]
column_starts = np.concatenate(([0], np.cumsum([len(r) for r in rows])))  # [0, 3, 5]
columns = ColumnArrays(
    column_costs, reduced_costs, column_starts, np.concatenate(rows), np.ones(column_starts[-1])
)
```

A pricer can still search a graph with the engine, and give the proof its own rule:

```python
from rcspp.column_generation import Pricer, PricingRequest, PricingResult


class MyPricer(Pricer):
    def __init__(self, graph):
        self.graph = graph

    def price(self, duals, request=PricingRequest()):
        self.graph.update_reduced_costs(duals, 0)
        searched = self.graph.solve("simple", request.reduced_cost_threshold)
        columns = searched.column_arrays(request.reduced_cost_threshold)
        return PricingResult(columns=columns, proven=searched.proven and my_own_rule())
```

---

## Your own loop

The parts below are for a loop of your own. Like the loop below, the package calls
`update_reduced_costs`, then searches below a threshold. It does not use `PricingPool`: it keeps no
pool of columns to price again.

### Minimal Python CG loop

```python
import math
from rcspp.graph import ResourceGraph
from rcspp.resource import (
    AdditionExtensionFunction, MinMaxFeasibilityFunction,
    ValueCostFunction, ValueDominanceFunction,
)

# Build graph
rg = ResourceGraph()
rg.add_real_resource(
    AdditionExtensionFunction(),
    MinMaxFeasibilityFunction(0.0, math.inf),
    ValueCostFunction(),
    ValueDominanceFunction(),
)

n_customers = 5
for i in range(n_customers + 2):
    rg.add_node(i, source=(i == 0), sink=(i == n_customers + 1))

for i in range(n_customers + 1):
    for j in range(1, n_customers + 2):
        if i != j:
            dist = distance_matrix[i][j]
            # Row: this arc "visits" customer j → constraint index j-1
            rg.add_arc(
                (dist,), i, j, cost=dist,
                rows=[(j - 1, 1.0)] if 1 <= j <= n_customers else [],
            )

# CG loop
duals = [0.0] * n_customers

while True:
    rg.update_reduced_costs(duals, cost_index=0)
    result = rg.solve(upper_bound=-1e-9)

    if not result.solutions:
        break   # LP optimal

    for sol in result.solutions:
        master.add_column(sol.column)

    duals = master.solve_and_get_duals()
```

---

### One solver per pricing problem

`rg.solve()` builds a new algorithm at every call, and with it every label of the search. A
pricing problem is solved again at every iteration, so keep one solver for it instead: each of its
solves reuses the labels of the solves before it rather than allocating new ones. A `GraphPricer`
does so for each of its algorithm stages; this is for a loop of your own.

```python
pricing = rg.solver("pulling")  # once, before the loop

while True:
    rg.update_reduced_costs(duals, cost_index=0)
    result = pricing.solve(upper_bound=-1e-9, timeout_s=time_left)

    if not result.solutions:
        # LP optimal only if the search proves it: a timeout proves nothing
        lp_optimal = result.proven
        break

    for sol in result.solutions:
        master.add_column(sol.column)

    duals = master.solve_and_get_duals()
```

- A solver solves its graph as it stands at each solve: reduced costs updated, and arcs added,
  removed or restored since, are taken into account. It keeps the graph alive.
- `rg.solver(algorithm, params, direction)` reads its arguments once. Each `solve` may set its own
  `timeout_s` and `max_solutions`, in place of the params'. `params.could_be_non_optimal()` does
  not see them: read the result's `status`. A solve that returns no column proves the LP optimal
  only when `result.proven` is true: a `Complete` status alone is not a proof (memory pressure,
  a relaxed admission rule or masked arcs leave it `Complete`; see `proof_lost_by`).
- A solver keeps the labels of its largest solve, whatever `params.release_after_solve` says.
  `params.max_retained_labels` bounds them: a solve that ends with more releases them all (0
  releases them after every solve).
- `solver.number_of_created_labels` counts the labels allocated since the solver was built: a
  solve that needs no more labels than one before it allocates none.
- A solver is not thread-safe: do not solve its graph from two threads at once.

In C++, keep the algorithm: build it once with `release_after_solve = false`, and solve with it.
The last argument of `ResourceGraph::solve`, a `SolveLimitParams`, gives one solve its own time
limit or number of solutions in place of the params'.

<!-- docs-check: given std::vector<double> duals; double time_left_s = 10.0; -->

```cpp
using Labels = LabelList<ResourceTypeComposition<RealResource, IntResource>>;
AlgorithmParams<Labels> params;
params.release_after_solve = false;  // keep the labels for the next iteration
auto pricing = graph.create_algorithm<strategy::Pulling>(params);

bool lp_optimal = false;
while (true) {
    graph.update_reduced_costs(duals);
    const SolveResult result = graph.solve(pricing.get(), /*upper_bound=*/-1e-9,
                                           /*preprocess=*/true, /*cost_index=*/0,
                                           SolveLimitParams{.timeout_s = time_left_s});
    if (result.solutions.empty()) {
        // LP optimal only if the search proves it: a timeout proves nothing
        lp_optimal = result.proven;
        break;
    }
    // add result.solutions to the master, solve it, and read the new duals
}
std::cout << (lp_optimal ? "LP optimal\n" : "stopped early\n");
```

---

### `PricingPool` — column pool with activity tracking

For large CG applications, reusing previously found columns across iterations
is critical. `PricingPool` manages the column pool and exposes fast
numpy-based pricing.

```python
from rcspp.pricing_pool import PricingPool
import numpy as np

pool = PricingPool(n_constraints=n_customers, max_cols=100_000)

# CG loop
duals = np.zeros(n_customers)

while True:
    rg.update_reduced_costs(duals.tolist())
    result = rg.solve(upper_bound=-1e-9)

    if result.solutions:
        new_ids = pool.add_columns(result.solutions)
        for sol in result.solutions:
            master.add_column(sol.column)

    # Price ALL stored columns (fast numpy path)
    ids, rcs = pool.price(duals, threshold=-1e-9)

    if len(ids) == 0 and not result.solutions:
        break   # no new and no stored negative-RC column

    # Mark which columns are in the LP basis (for activity tracking)
    pool.update_activity(master.get_basis_column_ids())
    duals = np.array(master.solve_and_get_duals())
```

#### B&B node filtering

At each branch-and-bound node, certain arcs are forbidden. Create a
`FilteredPricingPool` view instead of rebuilding the pool:

```python
node_pool = pool.new_filter(forbidden_arc_ids=[forbidden_arc])
ids, rcs = node_pool.price(duals)
```

#### Cleanup

```python
# Remove columns that have not been used recently
pool.remove_stale(max_age=50, min_usage_rate=0.01)

# Or custom predicate
pool.global_remove_if(lambda col_id, sol, act: act.age > 100)
```

---

### Cross-process parallel pricing

For parallel B&B or multi-commodity CG, share the column pool across
processes using shared memory:

```python
# Master process
pool   = PricingPool(n_constraints=200, max_cols=50_000)
handle = pool.handle()    # serialisable dict — pass to workers

# Worker process (no pybind11 C++ needed — numpy only)
from rcspp.pricing_pool import PricingPool
shared = PricingPool.attach(handle)      # SharedPricingPool
indices, rcs = shared.price(np.array(duals))
```

The shared pool uses a memory-mapped numpy array; `price()` is lock-free and
safe to call from multiple processes simultaneously.

---

## Arc rows: multiple commodity constraints

```python
# Arc visits customer 3 (constraint 3) AND uses one vehicle (constraint 0)
rg.add_arc(
    (dist,), i, j, cost=dist,
    rows=[(0, 1.0), (3, 1.0)],
)
```

Rows can also be added after construction:

```python
rg.add_rows_to_arc(arc_id, [(constraint_idx, coeff)])

# Bulk add (numpy-friendly)
rg.add_rows(np.array([
    [arc_id_0, constraint_0, coeff_0],
    [arc_id_1, constraint_1, coeff_1],
    # ...
]))
```
