# Simplification after the meeting of 2026-12-02

The user's and the colleagues' feedback (2026-12-02): a user must find the feature small and easy, or they write
their own; the pricing schedule is easy to add by hand when needed. §1-§3 are the first proposal, §4 the user's answers,
§5 the points one by one, §6 a small roadmap. Facts checked on `97ec7a7e` (#132) and `c0da6420` (#137).

## 1. Where we are (sizes)

| piece | where | size |
|---|---|---|
| the package | `python/src/rcspp/column_generation/` | 4.5 k lines, 60 public names, tests 9 k lines |
| core and binding changes it needs | `cpp/rcspp/algorithm/solution.hpp`, `solve_result.hpp`, `python/bindings/active_call.hpp`, `graph.py`, `pyproject.toml` extras | ~1 k lines |
| the C++ example layer, its bindings, the C++ VRP example | `examples/column_generation/`, `examples/cpp/vrp/` | 14.6 k lines (bindings 3.5 k) |
| the benchmark and the analysis tool | `benchmarks/column_generation/` | 17 k lines, 3 layers, option blocks, fingerprints |
| PRs | #61-#132 (16 drafts), #137 replay, #139 schedule | ~60 k lines, the C++ example first (#61-#80) |

The stack's order makes a reviewer read the C++ example (8 PRs) before reaching the package (#88), and every
feature exists three times (`D-308`).

## 2. The small points

| point | proposal |
|---|---|
| Draw without the instance | The runner writes the graph once per instance in the results folder: nodes, arcs (origin, destination, cost), positions when the instance reader has them. `draw` uses the positions, else places nodes by classical MDS on the arc costs (symmetrized, missing pairs by shortest paths; ~15 lines of numpy): exact up to a rotation for Euclidean instances such as Solomon's, an approximation otherwise. Built in the light tool (§4), not in the 17 k-line one |
| Faster `add_columns` | Today (`master_problem.py:230`): one `to_arrays()` C++ call per column, Python lists, `np.concatenate`, one `MasterColumn` object per column. Proposal: (a) one binding call turning a list of `Solution` (or the `SolveResult`) into `(cost, starts, rows, values)` arrays; (b) the master's columns stored as growing numpy arrays (cost, pricer, artificial flag, CSR entries), the paths in one list read only when asked. **`D-16` reminder:** the format of (a) and (b) is numpy CSR arrays, `scipy.sparse` or C++ CSR: the user's call (`Q-97`). Measure first: `T-1.30`'s profile on the slim package |
| A smaller master solver interface | The loop calls: `add_columns`, `solve_relaxation`, `objective`, `duals`, `primal`, `number_of_rows`, `row_bounds` (artificial start's signs, debug checks). Keep those 7 abstract; out of the ABC: `set_option` (the user sets options on their own model), `capabilities`, `add_rows` (rows are built in the user's model), `farkas` (never used), `largest_user_cost` and `dual_tolerance` (defaults, overridable), `solve_integer` (on the two concrete classes only). The self-test (300 lines) moves to the tests |
| Pricers in the loop object | `ColumnGeneration` holds the pricers and their convexity rows and adds the convexity 1 itself. `MasterProblem` becomes internal (the column store) or merges into `ColumnGeneration` (`Q-95`): one object less for the user |
| Start merging | §5: a new, small stack on `main`, the package first |

## 3. The major points

### 3.1 YAML instead of TOML (benchmark files only)

- The package reads no file: it takes Python objects. Only the benchmark's input and run records change.
- PyYAML's `safe_load` (YAML 1.1) has traps: `on`/`off`/`yes`/`no` read as booleans, `1e-6` read as a string
  (no dot). Either `ruamel.yaml` (YAML 1.2) or PyYAML with the loader's type checks (it has them): `Q-99`.
- YAML anchors replace the named `[pricing.<name>]` setups: `exact: &exact [{algorithm: simple}]`.

### 3.2 The package, ready to go

Target user code (the docs' first example, today 60 lines with `MasterProblem`, `ConvexityRow`, `primal(ids)`):

```python
cg = ColumnGeneration(model, [GraphPricer(graph, max_paths=2)])   # model: highspy.Highs or gurobipy.Model
result = cg.run()
for column in result.used_columns():          # value, cost, path
    print(column.value, column.cost, column.path)
integer = cg.solve_integer(timeout_s=10)
```

| change | why |
|---|---|
| `ColumnGeneration(model, pricers, params)` wraps a `highspy.Highs` or `gurobipy.Model` by its type; a `MasterSolver` is still accepted | no adapter to pick |
| `max_paths` / `convexity_row` given with the pricer | no `ConvexityRow`, no `add_pricer` |
| `result.used_columns()`, `result.objective`, `result.bound` | no ids, no `primal(ids)` |
| starting columns as `(cost, rows)` or a path, `cg.add_columns(...)` | the VRP example builds `Solution` from `rcspp._core.graph` today (a private module) |
| stages stay (heuristic then exact) as the one pricing strategy | the schedule's simple case, enough for most users |
| one `on_iteration(info) -> bool` callback (stop when it returns `True`) | replaces `ConvergenceAction`/`ConvergenceContext` |
| tolerances: two floats in `ColumnGenerationParams` (today's default kind kept) | replaces `Tolerances`, its 2 classes, the context, the registry |
| debug checks: one `debug_checks: bool` | keeps `T-2.7`'s value, no public class |
| statistics: `IterationInfo` through the callback, `result.iterations` when asked | `Statistics`, `StatisticsParams` internal |
| out of the package: `registry` (to the benchmark), the self-test (to tests), `PricingChanges`/`update` (branch-and-price, a direction only, `D-275`), `Search`/`StageRequest` (custom searches) | |

Target: ~15 public names (`ColumnGeneration`, `ColumnGenerationParams`, `ColumnGenerationResult`,
`ColumnGenerationStatus`, `GraphPricer`, `PricingStage`, `Pricer`, `PricingResult`, `MasterSolver`,
`HighspyMasterSolver`, `GurobipyMasterSolver`, `IterationInfo`, the column record), ~2.5 k lines. New names need
the user's OK (`D-12`): `used_columns`, `debug_checks`, `max_paths` on the pricer (`Q-96`).

### 3.3 A light benchmark

| keep | drop or park |
|---|---|
| one script over the package: a YAML file of instances and runs, each run a dict passed to `ColumnGenerationParams` and the pricer's stages | the three layers, the matrix, option blocks and fingerprints, the run folders' layout |
| one `results.csv` row per run (instance, run, status, LP, bound, time, master and pricing time, iterations, columns); per-iteration CSV when asked | `summary.py`, the analysis tool's commands but `draw` and `convergence` (rewritten small on the CSV) |
| `instances.py`'s Solomon reader and the Python VRP graph | replay (`T-1.26`), the all-features files (`D-372`), the tuner (`T-1.37`), pages (`T-1.36`) |

Target ~500 lines and its tests. A tuner later is Optuna over this script, without a framework.

```yaml
instances: [C101_25, R201_25]
master: highspy
runs:
  - name: exact
    stages: [{algorithm: simple}]
  - name: tabu-first
    stages: [{algorithm: tabu, max_solutions: 20, max_iterations: 1000}, {algorithm: simple}]
```

### 3.4 The schedule: dropped for now

PR #139 closed unmerged (`D-516`), its branch kept (`feature/column-generation-pricing-schedule`);
`T-2.1`, `T-2.9`-`T-2.15` parked; `Q-80`-`Q-85`, `Q-92` moot. Stages stay. The docs get a short section, "your own
pricing loop": a `Pricer` subclass that runs a budget or a parallel by hand (easy to add when needed).

## 4. The user's answers (2026-12-02, second round)

| on | answer | recorded |
|---|---|---|
| the C++ examples | keep only the C++ example (the layer and the native program); its Python bindings go; it may end on `main` | `D-518`, `Q-94` |
| the benchmark | the package only; the verbose output files stay; the input probably simplified, to see when we get there (maybe TOML is the problem, maybe not) | `D-519`, `Q-98` |
| the analysis tool | kept as is for now, maybe on a branch of its own; later | `D-519` |
| draw, `add_columns`, the master solver's interface, pricers in the loop | yes, as §2 | `D-520` |
| the plan | the first proposal's order too strict: go over the points one by one | this section |

## 5. The points, one by one

Each point is a commit or a few, independent unless "after" says so. Done on one working branch (§6), cut into PRs at
the end. Sizes: S < 200 lines changed, M < 1 k, L more.

| # | point | how | size | after | status |
|---|---|---|---|---|---|
| S1 | Close #139, park the schedule | close the PR with a comment, keep the branch; the plan's rows parked | S | — | **done** 2026-12-02: #139 closed, branch kept at `c3215efbb`; `T-2.1`, `T-2.9`-`T-2.15` parked |
| S2 | Master solver interface: 7 methods | §2; `set_option`, `capabilities`, `add_rows`, `farkas` out; `solve_integer` on the two classes; the self-test to the tests; the convexity row's `max_paths` then needs a row in the user's model, or the two classes keep a private `add_rows` (`Q-102`) | M | — | decided (`D-520`) |
| S3 | Pricers in `ColumnGeneration` | the loop holds pricers and convexity rows, adds the convexity 1; `MasterProblem` internal (`Q-95`) | M | S2 | decided (`D-520`) |
| S4 | `add_columns` in one batch | one binding call for a list of solutions, the column store in numpy arrays; the format first (`Q-97`, `D-16`); a before/after time on C101_25 | M | S3 | decided (`D-520`), format open |
| S5 | The model taken as is | `ColumnGeneration(highspy.Highs or gurobipy.Model, ...)` wraps by type; a `MasterSolver` still accepted | S | S3 | proposal (`Q-96`) |
| S6 | Reading the result | `result.used_columns()` (value, cost, path), no ids | S | S3 | proposal (`Q-96`) |
| S7 | Starting columns without `rcspp._core` | `add_columns` takes `(cost, rows)` or a path; the VRP example uses it | S | S4 | proposal |
| S8 | Fewer public names | tolerances as floats, one stop callback, registry to the benchmark, `PricingChanges`, `Search` out; each removal its own commit, so any can be kept | M | S3 | proposal (`Q-100`) |
| S9 | Docs and the Python VRP example on the new API | the docs' first example ≤ 20 lines; a "your own pricing loop" section | M | S2-S8 | — |
| S10 | C++ example without its bindings | `examples/column_generation/bindings`, `python/cpp_column_generation`, their tests and stubs removed; the layer frozen | M (removal) | — | decided (`D-518`) |
| S11 | Benchmark: package only | the `cpp-bindings` and `cpp-native` runners and their options out; `layer` gone from the input; outputs unchanged | M (removal) | S10 | decided (`D-519`) |
| S12 | Benchmark: the input | look at what is left after S11, then decide: fewer blocks, no fingerprints, TOML or YAML (`Q-99`, `D-517` reopened by `D-519`) | M | S11 | open |
| S13 | Draw without the instance | the runner writes the graph (nodes, arcs, costs, positions if known) once per instance; `draw` uses positions, else MDS | S-M | S11 | decided (`D-520`) |
| S14 | The speed comparison | a short script: the package's benchmark and the native program on the same instances, one table | S | S10, S11 | proposal |
| S15 | The analysis tool and replay | as they are; on their own branch or with the benchmark: decided when cutting PRs | — | S11 | later (`D-519`) |
| S16 | Cut into PRs and merge | from the working branch's final content (`Q-93`): prerequisites, the package, the benchmark, the C++ example, the analysis tool | — | the points wanted | open |
| S17 | After the merge | profile (`T-1.30`), stabilization (`T-2.4`), the pool (`T-2.2`) | — | S16 | later |

## 6. A small roadmap

| step | points | note |
|---|---|---|
| 0 | wait for the other chat's rebase onto `main`; one working branch on its head | everything already in the stack stays reachable |
| 1 | S1, S10 | removals, no design: a quick start |
| 2 | S2, S3, then S4 | the agreed package changes; `Q-95`, `Q-97` first |
| 3 | S5-S8, then S9 | the ready-to-go API, one point at a time, each reviewed alone |
| 4 | S11, S13, S14, then S12 | the benchmark; the input last, once its size is seen |
| 5 | S15, S16 | decide the cut, open the PRs, merge |
| 6 | S17 | features again, package first |

Steps 2-3 and step 4 can run in parallel chats once step 1 is done (one touches the package, the other the benchmark).

## 7. Open questions

| ID | question | proposal |
|---|---|---|
| Q-93 | How to cut the PRs: from the working branch's final content, or the old stack slimmed PR by PR? | from the final content (S16) |
| Q-95 | `MasterProblem`: internal column store, or merged into `ColumnGeneration`? | internal class, not exported |
| Q-96 | The names (`D-12`): `ColumnGeneration(model, pricers)`, `used_columns`, `max_paths` on `GraphPricer` | as written |
| Q-97 | `D-16`: the column batch and the column store in numpy CSR arrays, `scipy.sparse` or C++ CSR | numpy arrays, one binding call |
| Q-99 | The benchmark's input format, after S11 | decide at S12 |
| Q-100 | Which package features stay: bound and early stops, debug checks, statistics, vehicle types | all four, one parameter each |
| Q-101 | `solve_integer` in the package, or left to the user's model? | in the package |
| Q-102 | `max_paths` once `add_rows` leaves the interface: the user builds the row, or the two classes add it privately? | the two classes, privately |
