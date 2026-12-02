# Simplification after the meeting of 2026-12-02

The user's and the colleagues' feedback (2026-12-02): a user must find the feature small and easy, or they write
their own; the pricing schedule is easy to add by hand when needed. This file is a proposal: nothing here is decided
until its `Q-` is answered (`Q-93`-`Q-101`). Facts checked on `97ec7a7e` (#132) and `c0da6420` (#137).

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
`T-2.1`, `T-2.9`-`T-2.15` parked; `Q-80`-`Q-85`, `Q-92` moot. Stages stay. The docs get a short "your own pricing loop"
section: a `Pricer`
subclass that runs a budget or a parallel by hand (the colleagues' point: easy to add when needed).

## 4. The two open questions of the user

**The C++ examples (`Q-94`).** Two C++ things exist beside the package: the C++ layer seen from Python
(`cpp-bindings`, 3.5 k lines of bindings and stubs) and the C++ program (`cpp-native`, the C++ VRP on the C++ layer).
Proposal: keep the C++ layer and the native program as a **speed reference**, frozen at the basic loop (stages,
artificial start, HiGHS, Gurobi): no new feature goes there (supersedes `D-308`'s three layers). Drop the bindings:
package vs native already brackets the cost of Python. Merge it after the package, as its own optional PR, or keep it
on a branch if the colleagues do not want it in `main`. The speed comparison is a short script that runs both on the
light benchmark's instances, not a layer of the runner.

**The benchmark's size (`Q-98`).** The light runner of §3.3, package only. The 3-layer benchmark, the analysis tool
and replay stay on their branches with a tag (`archive/column-generation-2026-12`), not merged: they are the
record of the measurements already in `benchmark-results/colgen/`, and a source to copy from.

## 5. Merge chunks

The other chat's rebase onto `main` (2026-12-02) gives the source files compatible with `main`; the new stack starts
from there. Every PR is new, built from `main`; the old drafts close with a link to the new ones (`Q-93`).

| # | PR | contents | size (est.) |
|---|---|---|---|
| M1 | core and binding prerequisites | `solution.hpp`, `solve_result.hpp`, `active_call.hpp`, `graph.py`, the installable package (#80's part), `pyproject.toml` extras; the batch column export of §2 if decided | ~1 k |
| M2 | the package | §3.2's package, its tests, `docs/advanced/column-generation.md`, the Python VRP example | ~2.5 k + tests |
| M3 | the light benchmark | §3.3, YAML; `draw` without the instance, `convergence` | ~0.5-1 k + tests |
| M4 | the C++ example (optional, `Q-94`) | the C++ layer, the C++ VRP, the native program, the comparison script | ~8 k |
| — | #60 theory docs, `T-1.8` | independent of the above; after M2, the theory page names the package | |

Each PR passes CI alone; M2 is the one the colleagues review first.

## 6. What comes next, in order

| step | what | task |
|---|---|---|
| 1 | answer `Q-93`-`Q-101` | — |
| 2 | slim the package on a new branch from `main` (+ M1): §2's interface, §3.2 | `T-1.40` |
| 3 | profile the slim package (cheap C1/R1 iterations): decides §2's `add_columns` work | `T-1.30`, re-scoped |
| 4 | the light benchmark (M3) | `T-1.41` |
| 5 | stabilization: smoothing with automatic α, one parameter | `T-2.4`, re-scoped to the package only |
| 6 | the column pool, if step 3 or users ask | `T-2.2` |

Parked: `T-2.1` and its tasks, `T-1.22` (presets become two stage setups in the docs), `T-1.26`'s merge, `T-1.35`,
`T-1.36`, `T-1.37`, `T-2.8`. `T-1.34` stays a reminder.

## 7. Questions for the user

| ID | question | proposal |
|---|---|---|
| Q-93 | A new stack from `main` (M1-M4), the old drafts closed and archived, or slim the existing stack in place? | new stack: the old one's first 8 PRs are the C++ example |
| Q-94 | The C++ example: keep the layer and the native program frozen, drop the bindings? In `main` or on a branch? | keep frozen, drop bindings, in `main` as M4 if the colleagues agree |
| Q-95 | `MasterProblem`: internal column store, or merged into `ColumnGeneration`? | internal class, not exported |
| Q-96 | The names of §3.2 (`D-12`): `used_columns`, `debug_checks`, `max_paths` on `GraphPricer`, `ColumnGeneration(model, pricers)` | as written |
| Q-97 | `D-16`: the column batch and the column store in numpy CSR arrays, `scipy.sparse` or C++ CSR | numpy arrays (no new dependency), the conversion in one binding call |
| Q-98 | The light benchmark only (package), the 3-layer one archived? | yes |
| Q-99 | YAML: `ruamel.yaml` (1.2) or PyYAML with type checks? | PyYAML + the loader's checks (more common, the checks exist) |
| Q-100 | Which package features stay: the Lagrangian bound and early stops (`T-2.3`), debug checks (`T-2.7`), per-iteration statistics (`T-2.5`), several vehicle types (`T-1.9`) | all four, each behind one parameter |
| Q-101 | `solve_integer` on the result's model: in the package or left to the user's model? | in the package (one call), the VRP example uses it |
