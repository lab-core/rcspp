# Options

How to say what a run does and which runs a benchmark makes: in [TOML](https://toml.io) files, on the command line,
or both. The first sections explain how options are given; [the reference](#reference) lists every one.

## Words

| word | what | example |
|---|---|---|
| option | a top-level name of a run | `instance`, `layer`, `master` |
| block | the table an option holds; every option but `layer` | `{ type = "gurobipy", parameters = { Presolve = 1 } }` |
| type | the key of a block that picks its object, for the blocks that have several | `type = "gurobipy"` |
| parameter | any other key of a block | `cost_factor` in `start` |
| name | a word standing for a whole block: a preset, a definition of your own, a type, an instance's name | `master = "one-thread"` |

Three kinds of settings, never mixed:

| kind | what they decide | in a run's `run.toml` |
|---|---|---|
| run options | what is solved and how: change one and the result may change | yes, expanded |
| benchmark options | how a list of runs is carried out: `processes`, `repeats`, `timeout`, `machine`, `logs` | no |
| flags | where things are and what to do, such as the output folder | no; `command.txt` has them |

A run option `column_generation.timeout_s` stops the solve from inside; a benchmark's timeout kills a run's process.

## What each place can hold

| place | named blocks | `[defaults]` | run options | `[matrix]`, `[[runs]]` | benchmark options |
|---|---|---|---|---|---|
| [`presets.toml`](column_generation_benchmark/presets.toml) | yes | yes | no | no | no |
| a benchmark file | yes | yes | in `[defaults]`, `[matrix]` (or `[[matrix]]`), `[[runs]]` | yes | `[benchmark]` |
| a run file | no | no | yes, at the top level | no | no |
| a runner's command line | no | no | yes, over the run file | no | no |
| `benchmark.py`'s command line | no | no | yes, over every run | no | `--processes`, `--repeats`, `--timeout`, `--machine`, `--no-logs` |

Anything else in a place stops everything with an error, before the first run.

## A run file

A run file is one run: its options at the top level. Write only what differs from the presets' defaults
(`package`, `highspy`, `exact`, `artificial`):

```toml
instance = "R201_25"
master = { type = "gurobipy", parameters = { Presolve = 1 } }
start = "single-customer"
"column_generation.timeout_s" = 600     # quoted: one parameter of the block
```

The `run.toml` a run records holds every option, expanded, so the run reads the same after a preset changes:

```toml
instance = { type = "solomon", name = "R201_25" }
layer = "package"
master = { type = "gurobipy", parameters = { Presolve = 1 } }
pricing = { stages = [{ algorithm = "simple" }] }
start = { type = "single-customer" }
graph = {}
column_generation = { timeout_s = 600.0 }
integer = { solve = true, timeout_s = 60.0, column_type = "binary" }
statistics = { process = true, solution = true }
```

## Where a run's options come from

From the lowest to the highest, each over the ones before:

1. the presets' `[defaults]`;
2. the benchmark file's `[defaults]`;
3. the run file a `[[runs]]` entry names with `from`;
4. the run's own entry: one point of `[matrix]`, or one `[[runs]]` entry (for a runner: its run file);
5. the command line.

Each place's names are first replaced by their tables. Then a block **merges** into the block below it: the
parameters it gives replace those below, the others stay. A block that names another `type` **replaces** the one
below, keeping nothing of it.

```toml
[defaults]
master = { type = "gurobipy", parameters = { Presolve = 1 } }

[[runs]]                                  # gurobipy, Presolve = 1 and Method = 0: merged
master = { parameters = { Method = 0 } }

[[runs]]                                  # highspy, no parameters: another type replaces
master = "highspy"
```

## Names: presets and your own

A block can be given by a name, looked up in this order:

1. a named block of the place's file, or of the presets: `[master.one-thread]` defines `master = "one-thread"`;
2. a type: `master = "gurobipy"` is `{ type = "gurobipy" }`;
3. for `instance` only, an instance's name: `instance = "C101_25"` is `{ type = "solomon", name = "C101_25" }`.

The presets ([`presets.toml`](column_generation_benchmark/presets.toml)):

| name | what |
|---|---|
| `pricing = "exact"` | the exact search alone: `{ stages = [{ algorithm = "simple" }] }` |
| `start = "artificial"` | big-M with the package's cost factor: `{ type = "artificial", cost_factor = 1e4 }` |

Define your own in a benchmark file, under the option's name, and use it anywhere in that file, in the run files its
`[[runs]]` name with `from`, and on `benchmark.py`'s command line:

```toml
[master.one-thread]
type = "gurobipy"
parameters = { Presolve = 1 }

[pricing.heuristic-first]
stages = [{ algorithm = "tabu", max_solutions = 20, max_iterations = 1000 }, { algorithm = "simple" }]

[matrix]
master = ["highspy", "one-thread"]
pricing = ["exact", "heuristic-first"]
```

A definition with a preset's name replaces the preset in that file (`[pricing.exact]`). A run file and a runner's
command line can use the presets' names, not define any.

## Dotted names

`<option>.<parameter> = value` sets one parameter and leaves the block's others as they are. In a file, deeper
tables work too: `"master.parameters.Presolve" = 1`. On the command line, one level only: give the deeper table
whole, `--master.parameters "{ Presolve = 1 }"`.

| where | how |
|---|---|
| a run file, `[defaults]`, a `[[runs]]` entry | `"start.cost_factor" = 1e3`, quoted |
| `[matrix]` | `"start.cost_factor" = [1e3, 1e5]`, quoted: unquoted, TOML reads a table and the matrix refuses it |
| the command line | `--start.cost_factor 1e3`, `--master.parameters "{ Presolve = 1 }"` |

Unquoted in a run file, `start.cost_factor = 1e3` is TOML for `start = { cost_factor = 1e3 }`: a block without a
type, which merges the same way. In one place, dotted names apply after the whole blocks: `master = "one-thread"`
then `"master.parameters.Method" = 0` gives both parameters.

## Reference

### `instance`

| type | parameters | name alone |
|---|---|---|
| `solomon` | `name`: a file `instances/<name>.txt` of the tree, in Solomon's VRPTW format; `vehicles`: the master row "at most that many routes", 1 or more (absent: no such row, any number of routes) | `instance = "C101_25"` |

`vehicles` gives the column generation's lower bound the limit on the routes it needs: without it, the bound is unknown
until the end, so the `column_generation` stops on the bound never fire (the run is as without them; the runner and
`benchmark.py` warn). As many vehicles as customers or more leaves the LP value as it is, though not always the
iterations (the row can be tight at a degenerate LP, and its dual then changes the pricing); fewer is another problem,
with a fleet. A run with `vehicles` has `-vehicles_<N>` after the instance in its name.

### `layer`

`package` (the shipped pure-Python package), `cpp-bindings` (the C++ example through its Python bindings) or
`cpp-native` (the C++ example in a C++ program, without Python; Solomon instances only). Not a
block: a name only. A runner runs its own layer: when neither its run file nor its command line names one, the run's
layer is the runner's; one that names another layer is refused. `--layer` on the command line goes over the run
file's, so a run of one layer runs again on another.

### `master`

| type | what | layers |
|---|---|---|
| `highspy` | HiGHS through its Python package; on `cpp-bindings` the model is copied to C++ and solved there | `package`, `cpp-bindings` |
| `gurobipy` | Gurobi through its Python package; needs a licence | `package`, `cpp-bindings` |
| `highs` | HiGHS from C++, the example's own master; needs the example built with HiGHS | `cpp-bindings`, `cpp-native` |
| `gurobi` | Gurobi's C++ API, the example's own master; needs the example built with Gurobi, and a licence | `cpp-native` |

`parameters` (a table, empty by default) goes to the solver as it is: `{ Presolve = 1, Method = 0 }` for Gurobi. A
`[matrix]` point whose layer and master do not go together is dropped and listed before the first run, wherever the
master comes from (the command line's `--master highs` over a matrix of layers drops the `package` points); a matrix
with every point dropped, a `[[runs]]` entry or a run file with such a pair are an error.

Every master solve sets some of the solver's parameters from the layer's own, and puts the given values back after
it: they would never reach a solve, so they are refused here. Threads, the time limit and the MIP gap have run
options instead.

| solver | refused | instead |
|---|---|---|
| HiGHS (`highspy`, `highs`) | `threads`, `time_limit`, `output_flag`, `solve_relaxation`, `mip_rel_gap` | `column_generation.threads`, `column_generation.timeout_s`, `integer.relative_gap` |
| Gurobi (`gurobipy`, `gurobi`; names in any case) | `Threads`, `TimeLimit`, `OutputFlag`, `MIPGap` | `column_generation.threads`, `column_generation.timeout_s`, `integer.relative_gap` |

### `pricing`

No type. Two forms: `stages`, below, or a pricing schedule, `schedule` and `elements` (see [a pricing
schedule](#a-pricing-schedule)); a table that gives one form replaces the other's, a table that gives both is refused.

`stages`, a non-empty list, tried in order: a stage that finds no column hands over to the next. Each stage
is `algorithm` and any field of `rcspp.graph.AlgorithmParams`:

| key | what | default |
|---|---|---|
| `algorithm` | `simple`, `pushing`, `pulling`, `astar` (exact); `greedy`, `tabu` (heuristic) | required |
| `max_solutions` | stop after this many columns | no limit |
| `max_iterations` | a heuristic's iterations; a `tabu` stage without it is refused | no limit |
| `timeout_s` | the stage's time limit, in seconds | none |
| `direction` | `forward`, `backward`, `bidirectional` (by name); `greedy` and `tabu` refuse any but `forward` | `forward` |
| any other field | as `AlgorithmParams` documents it; a set is written as a list (`tabu_exempt_node_ids = [0]`) | the engine's |
| `bucket_width` | label buckets: the width of a bucket, a whole number of at least 1 | 100 |
| `bucket_resource` | label buckets: the resource that splits the labels, `cost`, `time` or `load` | `cost` |
| `sort_resource` | label buckets: the resource that orders the labels in a bucket, `cost`, `time` or `load` | `cost` |

A heuristic stage should be followed by an exact one: without it, no iteration ends with a proof. Without a cap,
`greedy` can enumerate every path; give it `max_solutions` and `timeout_s`. On the command line, `--stage` writes a
stage as `algorithm:key=value,key=value`, a list as `key=[0,26]` (see [the command line](#the-command-line)).

A bidirectional stage's `half_way_point` is a value of its `critical_resource_index`, which counts the graph's real
resources: 0 the cost (the distance), 1 the time, 2 the load. The default, 0, cannot hold a half-way point: the search
logs that it turns it off and runs both directions to their ends (the LP is the same, the search slower). On the time,
about half the depot's closing time: `{ algorithm = "simple", direction = "bidirectional", half_way_point = 600,
critical_resource_index = 1 }` on a C1 instance.

Any of the three bucket keys makes the stage keep its labels in buckets (`BucketAlgorithmParams`) instead of a
list: an exact stage only, since `greedy` and `tabu` keep their own path and never read the labels' container. The
LP is the list's; only the time changes. For example
`{ algorithm = "simple", bucket_width = 20, bucket_resource = "time" }`, on the command line
`--stage simple:bucket_width=20,bucket_resource=time`.

Beside `stages`, `preprocess` (true or false, absent: true) is the pricer's, for every stage: whether each search
reduces the graph first. `"pricing.preprocess" = false` turns it off and keeps the stages; on the command line,
`--pricing.preprocess false`. The LP is the same either way; only the time changes.

#### A pricing schedule

The package layer only, for now (the others refuse it, and so does a replay, which runs the stages): how each pricing
call runs, as a tree of elements. `elements` holds each element's table, by name, and `schedule` names the root; an
element with children names them. A file holds one table per element:

```toml
[pricing.tabu-then-exact]
schedule = "main"

[pricing.tabu-then-exact.elements.main]
type = "sequence"
children = ["tabu", "exact"]
merge = [{ type = "deduplicated" }]
limits = { seconds = 30 }

[pricing.tabu-then-exact.elements.tabu]
type = "search"
algorithm = "tabu"
params = { max_iterations = 20, max_solutions = 10 }

[pricing.tabu-then-exact.elements.exact]
type = "search"
algorithm = "simple"
```

| type | what | keys, beside `type` and `limits` |
|---|---|---|
| `search` | a leaf: one search of the graph | `algorithm` (as a stage's; `simple` if absent), `params` (a table of `AlgorithmParams` fields, as a stage's but no bucket keys), `direction`, `exact` |
| `delegate` | a leaf: the graph pricer's own call, its stages (`simple` alone in the benchmark) | none |
| `sequence` | runs its children one after another, until one proves or `stop` says so | `children` (names, in order), `stop` (a rule's table; `found_columns`, its `children` 1 if absent: stop at the first child with columns; `wait_for_all`), `merge` (a list of rules' tables, in order: `keep_all`, the default; `deduplicated`) |

`limits` is `{ seconds = ..., columns = ... }`, each optional: a leaf's own limits, or a sequence's for all its
children (no `columns`); a parent's remainder caps its children's. A schedule is read as the package reads it: an
unknown name, a cycle or an element the root never reaches is refused, with the element's name. The run warns, in its
output, when its schedule may end unproven (no exact search that a seconds limit cannot cut). A matrix over
schedules lists definitions: `pricing = ["exact", "tabu-then-exact"]`; one parameter is set with a dotted key,
`"pricing.elements.tabu.params.max_iterations" = [20, 50]`.

### `start`

| type | what | parameters |
|---|---|---|
| `artificial` | big-M: one costly artificial column per row, from the layer | `cost_factor`, required |
| `single-customer` | one route per customer, from the instance | none |

Each artificial column costs `cost_factor` times the largest arc cost (at least 1). The preset `artificial` gives
1e4, the package's own factor: a larger cost gives large duals, on which HiGHS's warm-started dual simplex can fail;
a smaller one misses the solutions whose columns cost more than it per row they cover. `{ type = "artificial" }`
alone merges into the default start and keeps its factor.

### `graph`

No type; the routes pricing searches.

| parameter | what | absent |
|---|---|---|
| `relaxation` | `none`: a route may visit a customer again; `ng`: ng-routes, no return to a customer the route still remembers; `elementary`: no customer twice | `none` |
| `ng_size` | with `ng` only, and required there: each customer remembers its `ng_size` nearest customers, itself included (ties by number), and a route keeps a customer in memory while the customers it visits next remember it; at least 2 | none |

```toml
graph = { relaxation = "ng", ng_size = 8 }
```

The LP can only rise from `none` to `ng` to `elementary`. A larger `ng_size` remembers more and searches longer;
one at least the customer count gives the elementary LP. Elementary routes, and ng with a large `ng_size`, can make
pricing very slow: on the 20 or 25 customers of RC201_12, R201_25 or C101_25 an elementary run did not finish in two
minutes, where `none` and ng 8 take under a second. Avoid them with the artificial start, whose large duals make
every customer worth a visit.

The parameters merge as a block's do: over `{ relaxation = "ng", ng_size = 8 }` in `[defaults]`, a run's
`"graph.relaxation" = "elementary"` keeps the `ng_size` and is refused, and so is a whole table. Leave `graph` out of
`[defaults]` and give each run its own, as in a matrix:

```toml
[matrix]
graph = [{}, { relaxation = "ng", ng_size = 8 }, { relaxation = "elementary" }]
```

### `column_generation`

No type; the column generation's own parameters. Each is optional: absent, the layer's default holds.

| parameter | what | absent |
|---|---|---|
| `max_iterations` | the most LP solves | no limit |
| `timeout_s` | the run's wall-clock limit, in seconds | no limit |
| `tolerances` | `absolute` or `relative`, by name or as a table with `reduced_cost`, `feasibility`, `optimality_gap` | the layer's (the package's: `absolute`) |
| `threads` | the master solver's threads in every solve, a whole number; 0 lets the solver choose | 0 (1 in a benchmark of more than one process) |
| `absolute_gap` | stop (`AbsoluteGapLimit`) when the LP value minus the lower bound is at most this; 0 or more | 0: off |
| `relative_gap` | stop (`RelativeGapLimit`) when the LP value minus the lower bound is at most this times the LP value's magnitude; 0 or more | 0: off |
| `cutoff` | the cost of a known solution: stop (`Cutoff`) when the lower bound reaches it | `inf`: off |
| `integer_objective` | `true`: costs are integers, the lower bound rounds up, for the cutoff and for a stop (`IntegerObjectiveGap`) when it reaches the LP value rounded up | `false` |
| `log_frequency` | a line every that many iterations, the last one and how the run ended, in the run's output (`log.txt` under a benchmark): time, LP and pricing times, columns, LP value, bound, gap; 0 or more | 0: none |
| `debug_checks` | checks that the master solver and the pricer agree, after every LP solve and pricing call, a list of names in any order: `pricer_reduced_costs` (each new column's reduced cost against its cost, rows and the duals), `dual_signs` (the duals' signs against their rows), `master_reduced_costs` (no column of the master with a negative reduced cost; 0 for those in use), `objective` (the LP value against its columns' values); a failed check stops the run (`crashed`) with the check, the iteration and the values in its output. Each costs time: every entry of the master for `master_reduced_costs` | `[]`: none |

The lower bound is the Lagrangian bound of each iteration (`result.json`'s `lower_bound`, the best of the run); the
stops are checked after an iteration that added columns and has a bound, in the order of the table, the first reached
giving the status. They need `instance.vehicles`, the row that limits the routes: without it they never fire, and
the runner and `benchmark.py` warn.

`tolerances = "relative"` is `{ type = "relative" }`, and merges as that table:
`"column_generation.tolerances.reduced_cost" = 1e-7` over it keeps the type. `{ type = "absolute", reduced_cost =
1e-6 }` sets one value. `max_iterations` and `timeout_s` are 0 or more; `timeout_s = inf` is no limit.

### `integer`

No type. Once column generation is over, the **integer master over the generated columns**: the same master with
its generated columns made integer, solved by the master's solver. It gives a feasible solution and an upper bound,
not the integer optimum: there is no branching, and the best solution may need columns column generation never
produced.

| parameter | what | absent |
|---|---|---|
| `solve` | solve it or not | the instance type's: on for `solomon` |
| `timeout_s` | its time limit, in seconds: positive and finite, as it can take far longer than the LP | 60 |
| `relative_gap` | the solver's MIP gap, at which it stops | the layer's (the package's: 1e-4) |
| `column_type` | `integer`, or `binary` (integer, at most 1) | the instance type's: `binary` for `solomon` |
| `threads` | the solver's threads in the integer solve; 0 lets the solver choose. HiGHS keeps the count of a process's first solve, so with `highspy` and `highs` it must equal `column_generation.threads` (a runner refuses another) | `column_generation.threads` |

With rows covered exactly once, as Solomon's, `integer` and `binary` give the same solutions; `binary` gives the
solver the bounds. Its time is `integer_seconds`, outside `solve_seconds`, so column generation times compare
whether it is on or off. Different masters build different columns, so their integer results can differ even where
their LP values are equal. A run that sets these as its instance type does is named as one that leaves them out.

### `statistics`

No type. One parameter per statistic, on or off, and `iterations`:

| parameter | what it adds to `result.json` | costs the run | default |
|---|---|---|---|
| `process` | the process's peak memory and processor time | two system calls once the run is over | on |
| `solution` | `solution_columns`; writes `solution.json`, the last LP solution and the integer one (see the README) | the LP's values and duals, read once the run is over; one more LP solve when a limit stopped the run after pricing | on |
| `iterations` | nothing; writes `iterations.jsonl`, one line per iteration, flushed as it is written, with the groups listed (below) | a line per iteration; each group its own cost | `[]`: no file |

`iterations` lists groups by name, in any order (`iterations = ["times", "duals"]`). A line always has `iteration`,
`objective`, `lower_bound` (null when unknown), `new_columns`, `total_columns` and `elapsed_seconds`; each group adds:

| group | fields | costs each iteration |
|---|---|---|
| `times` | `relaxation_seconds`, `pricing_seconds` (adding the columns to the master included) | nothing more |
| `pricers` | `pricers`: per pricer its `status`, `new_columns`, `min_reduced_cost` (its convexity dual included; null without a column), `seconds`, and `stages`, each stage it ran: `stage`, `path` (its leaf in a pricing schedule, e.g. `sequence[1].search`; null on the C++ layers), `status` (the search's), `new_columns`, `seconds` | a clock read per pricer and stage |
| `search` | in each stage, `extended_labels` and `bidirectional` (`half_way_used`, `half_way_off_reason`, `number_of_joined_paths`; null from another search); needs `pricers` | nothing more |
| `duals` | `duals`, one per master row | a copy |
| `master_values` | `master_values`: `[id, value]` of each column the LP solution uses, read before the new columns go in | a read of every column's value |
| `columns` | `added_columns`: each new column's `id`, `cost`, `path` and `rows`, as `solution.json` lists them | a copy of each column; large with many columns per iteration |

Recording costs the loop time: the summary flags the cells whose runs record, as their times do not compare with
runs that do not.

### `replay`

No type; optional. A **replay** prices the duals another run recorded instead of running column generation: the
run builds its instance, graph and pricer as any run, then calls the pricer once per dual vector of a dual file
(`analysis.py duals`, see [ANALYSIS.md](ANALYSIS.md)), with no master. The same duals go through every pricing setup
and every layer, so the runs compare on what pricing does, without the master's tie-breaking.

| parameter | what | absent |
|---|---|---|
| `duals` | the dual file, its path absolute or from the current folder | required |
| `first` | the source's first iteration to price, 1 or more | its first |
| `last` | the source's last iteration to price, at least `first` | its last |
| `every` | one iteration in that many, from `first`, 1 or more | 1: every one |

```toml
instance = "C101_25"
replay = { duals = "results/C101_25-package-highspy-exact-artificial.duals.json", every = 5 }
pricing = { stages = [{ algorithm = "pulling" }] }
```

Each call gets the request the loop would have sent: only columns whose reduced cost, convexity dual included, is
below minus the reduced-cost tolerance, and `column_generation.timeout_s` for the call (not the whole run, so a call
does not depend on which others the run makes). The tolerance is the loop's: the run's `column_generation.tolerances`
at the source's cost scale, never below the dual tolerance of the source's master solver (its parameters, else the
solver's default; a source over Gurobi needs gurobipy and a licence to read it). The columns found are counted, then
dropped: nothing continues after the last vector.

A replay has no master, no start and no integer solve: it ignores `master`, `start` and `integer`, its `run.toml` and
its name leave them out, and runs that differ only there are one run. It refuses (a matrix drops the point, as a
master a layer has not):

- `column_generation` options other than `tolerances` and `timeout_s`;
- the `duals` and `master_values` groups of `statistics.iterations`.

Before the first call, the runner checks the dual file against the run's instance: the instance file's digest, the
number of master rows (`instance.vehicles` adds one) and `instance.vehicles`. A file that differs stops the run before
its folder is written.

A replay records as any run, each field with its replay meaning:

| field | in a replay |
|---|---|
| `iteration` | the source's iteration |
| `objective` | the source's LP value at that iteration |
| `lower_bound` | the call's Lagrangian bound, as a loop's: the source's LP value plus the paths `instance.vehicles` allows times the call's best reduced cost when negative; the LP value itself when the call proved no column improves; null when unknown (a call that proved nothing, or no `instance.vehicles`). `result.json`'s is the best of the calls |
| `new_columns` | the columns the call found |
| `total_columns`, `relaxation_seconds` | null: no master |
| `pricers`, `search`, `columns` groups | as in a loop; each column's `id` is null |

`result.json` has `status` `Replayed`, `proven` (the last call proved that no improving column exists), `iterations`
(the calls), `proved_iterations` (the calls that proved it), `columns` (found by every call), `pricing_seconds`,
`solve_seconds`, `objective` (the source's LP value at the last call), `duals_file` and `duals_digest` (the first 12
hexadecimal digits of the file's SHA-256); the master's and the integer solve's fields are null. A replay writes no
`solution.json`. `analysis.py replay` checks replays against their source and against each other, and compares their
times; record the `pricers` group for its checks of calls that found no column.

## A benchmark file

```toml
[benchmark]                     # benchmark options
processes = 1                   # runs at a time
repeats = 3                     # rounds: every run once, then again

[pricing.heuristic-first]       # a definition
stages = [
  { algorithm = "greedy", max_solutions = 100, timeout_s = 60 },   # capped in solutions and in time
  { algorithm = "simple" },                                        # the exact search for the proof
]

[defaults]                      # a run under every other one
start = "single-customer"

[matrix]                        # a run whose options are lists: 2 x 3 x 2 = 12 runs, minus 2 dropped
instance = ["C101_25", "R201_25"]
master = ["highspy", "gurobipy", "highs"]
layer = ["package", "cpp-bindings"]

[[runs]]                        # one more run, outside the product
instance = "R201_50"
pricing = "heuristic-first"
"column_generation.timeout_s" = 600

[[runs]]                        # a recorded run again, one option changed
from = "old/runs/R201_50-package-gurobipy-exact-artificial-r1/run.toml"
master = "highspy"
```

[`example.toml`](example.toml) is a complete file that runs as it is.

- The runs are the matrix's combinations, then the `[[runs]]`; without either, one run of the defaults.
- Several matrices, when one product would make too many runs: `[[matrix]]` instead of `[matrix]`, each expanded on
  its own, one after the other.

```toml
[[matrix]]                      # every exact algorithm on one layer: 3 x 4 = 12 runs
instance = ["C101_25", "R201_25", "RC201_12"]
"pricing.stages" = [[{ algorithm = "simple" }], [{ algorithm = "pushing" }], [{ algorithm = "pulling" }],
                    [{ algorithm = "astar" }]]

[[matrix]]                      # the forward search on the two other layers: 3 x 2 = 6 runs
instance = ["C101_25", "R201_25", "RC201_12"]
layer = ["cpp-bindings", "cpp-native"]
master = ["highs"]
```

- `from` is a path, relative to the benchmark file's folder or absolute; the entry's options go over the file's.
- Runs that come out the same are kept once.
- Every run is expanded and checked before the first one starts.

`[benchmark]` holds the benchmark options; `benchmark.py`'s command line goes over them:

| option | what | default | command line |
|---|---|---|---|
| `processes` | runs at a time, each in its own process | 1 | `--processes` |
| `repeats` | rounds: every run once, then again | 1 | `--repeats` |
| `timeout` | seconds after which a run's process is killed; its status is `timeout` | none | `--timeout` |
| `machine` | the machine's label, for every record | none | `--machine` |
| `logs` | each run's output kept in its `log.txt` | `true` | `--no-logs` |

With more than one process, every run that leaves `column_generation.threads` unset gets 1, so that runs side by
side do not share the processors; its name shows it (`...-column_generation_9b01e4`), as any run that sets it.

## The command line

Every run option is `--<option> <value>` and every parameter `--<option>.<parameter> <value>`; both go over the files.
A script's `--help` lists them all, with its own flags.

```bash
--master gurobipy                                   # a name
--master "{ type = 'gurobipy', parameters = { Presolve = 1 } }"   # a table
--start.cost_factor 1e3                             # one parameter
--master.parameters "{ Presolve = 1, Method = 0 }"   # a solver's parameters: one table
--stage tabu:max_solutions=20,max_iterations=1000 --stage simple   # the pricing's stages, in order
--stage "tabu:max_iterations=10,tabu_exempt_node_ids=[0,26]"        # a list in a stage
--processes 2 --repeats 3 --timeout 600            # benchmark.py only
```

- A value is read as a TOML value (`8`, `true`, `inf`, `{ ... }`), else as text: `--instance C101_25`.
  `--name=value` works too.
- `--stage` and `--pricing` do not go together. In a stage, the commas inside brackets belong to the value.
- A parameter is one level deep (`--master.parameters`, not `--master.parameters.Presolve`): give a deeper one as a
  table. There is no `--<option>.type`: give the block as a name or a table.
- A runner's flags (`--file`, `--output`, `--overwrite`, `--build`, `--machine`, `--check build`) are in the
  [README](README.md#run-once).
- An unknown option, or one without its value, stops the command. So does a shortened one: `--repeat` is not
  `--repeats`.
- Quote a table as one argument, with single quotes inside for its strings: `"{ type = 'gurobipy' }"` reads the same
  in bash and in PowerShell. Double quotes inside single quotes (`'{ type = "gurobipy" }'`) work in bash and in
  PowerShell 7.3 or later, not in Windows PowerShell 5.1, which drops them.

## A run's name

A run's folder is named after its instance, layer, master, pricing and start, then any other block that differs from
the presets' `[defaults]`, then its round: `C101_25-package-highspy-exact-artificial-r1`. A replay has no master
and no start: `C101_25-package-exact-replay_5d1e07-r1`. A block shows as:

1. the name of the preset or definition it equals: `one-thread`, `exact`;
2. else its type, when it is that type with its defaults: `highspy`, `single-customer`;
3. else its type (or its option) and a fingerprint of its table: `artificial_3fa2c1`, `column_generation_9b01e4`.

The name depends only on a run's options, not on how they were written nor on which file gave them: a block a
benchmark's `[defaults]` sets shows in each run's name, as a runner shows it for the same run file
(`...-statistics_0a3668`). Two different runs that would get the same name, even in another case (`Fast`, `fast`:
one folder on Windows and macOS), each get a fingerprint of their options added.
