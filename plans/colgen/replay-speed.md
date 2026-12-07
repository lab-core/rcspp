# The replay's speed gap: measured, profiled, prototyped (`refactor.md` L0.3-L0.5)

2026-12-04. IDs reserved for this chat: `F-230`+, `D-540`+, `Q-115`+. Code on
`experiment/column-generation-replay-speed` in `C:\dev\rcspp-options` (from #137's head `0f66c914`; never pushed).
Files of this page:
`benchmark-results/colgen/replay-speed/` (dual files, benchmark TOMLs, the scripts, the profile).

## 1. Setup

| what | value |
|---|---|
| machine | the laptop (not the slide's machine, `refactor.md` §2); one run at a time, nothing else heavy |
| build | `build-python`, Release, rebuilt from `0f66c914` (it predated the licence rebase); `_core` copied into `python/src/rcspp/` for the tests |
| R201_25 source | `package`, highspy, `instance.vehicles = 25`, ng 8, single-customer start, `simple` forward: LP 461.30, integer 464.38, 14 iterations (the slide's) |
| C101_25 source | `package`, highspy, `instance.vehicles = 25`, no ng, artificial start, tabu (20 solutions, 1000 iterations) then `simple`: LP 191.81, 55 iterations (the slide says up to 56; tabu varies: 53 without `vehicles`) |
| dual files | `R201_25-vehicles_25-ng8-single-customer-exact.duals.json`, `C101_25-vehicles_25-none-artificial-tabu-first.duals.json` |
| replays | `replay-R201_25.toml`, `replay-C101_25.toml`: 3 layers x {forward, pulling backward, buckets, buckets without half-way, A*} x {no ng, ng 8}, 3 rounds; C101_25 also its source's tabu-first setup |

```bash
# in C:\dev\rcspp-options\benchmarks\column_generation, PY = ..\..\.venv\Scripts\python.exe
$PY runners/package_runner.py --build build-python --instance R201_25 --instance.vehicles 25 --start single-customer \
  --graph.relaxation ng --graph.ng_size 8 --statistics.iterations '["duals","times","pricers"]' \
  --output results/speed/source-R201_25
$PY runners/package_runner.py --build build-python --instance C101_25 --instance.vehicles 25 --start artificial \
  --stage tabu:max_solutions=20,max_iterations=1000 --stage simple \
  --statistics.iterations '["duals","times","pricers"]' --output results/speed/source-C101_25
$PY analysis.py duals results/speed/source-R201_25 results/speed/source-C101_25 --output-folder results/speed/duals
$PY benchmark.py <plan>/replay-R201_25.toml --build build-python --output results/speed/before-R201_25
python replay_table.py results/speed/before-R201_25            # medians per cell; two folders: before/after
$PY replay_probe.py results/speed/<a package replay's run folder> [--rounds 5] [--profile out.prof]
```

## 2. Baseline (L0.3): pricing seconds, all calls, median of 3 rounds

R201_25 (14 vectors):

| pricing | graph | package | C++ bindings | C++ native | package / native | columns, 1st vector |
|---|---|---|---|---|---|---|
| forward | none | 0.269 | 0.294 | 0.312 | 0.86 | 2,127 |
| pulling backward | none | 0.343 | 0.371 | 0.339 | 1.01 | 1,021 |
| buckets, half-way 500 | none | 0.186 | 0.141 | 0.139 | 1.34 | 15,753 |
| **buckets, no half-way (the slide's)** | none | **2.785** | 2.119 | 1.907 | **1.46** | 338,890 |
| A* | none | 2.144 | 1.937 | 1.942 | 1.10 | 2,127 |
| forward | ng 8 | 0.191 | 0.189 | 0.188 | 1.02 | 870 |
| pulling backward | ng 8 | 0.796 | 0.786 | 0.876 | 0.91 | 762 |
| buckets, half-way 500 | ng 8 | 0.254 | 0.171 | 0.170 | 1.50 | 27,026 |
| buckets, no half-way | ng 8 | 2.359 | 1.666 | 1.648 | 1.43 | |
| A* | ng 8 | 1.183 | 1.447 | 1.115 | 1.06 | 870 |

C101_25 (55 vectors): every cell under 0.5 s, spreads of 2-5x between rounds (e.g. pulling ng 8: package 0.23-0.71);
package / native 0.67-2.17 with no pattern but the bucket cells (1.11-1.37). Full table: `baseline-C101_25.md`.

## 3. Profile (L0.4): `GraphPricer.price` step by step

`replay_probe.py` rebuilds the replay's pricer from a run folder and times each step over the dual file (median of
3-5 rounds); cProfile on top (`profile-buckets.txt`). R201_25, no ng:

| step | buckets, no half-way (421,599 columns) | forward (3,982 columns) |
|---|---|---|
| `update_reduced_costs` | 0.001 | 0.000 |
| the search (`graph.solve`) | 1.86 | 0.258 |
| `searched.solutions` read (the vector copied into Python objects) | 0.28 | 0.001 |
| `_to_pricing_result`'s loop (cost, threshold, best) | 0.65 | 0.004 |
| **`GraphPricer.price`, all** | **2.72** | 0.261 |
| *not in a replay:* `MasterProblem.add_columns`'s `to_arrays()` each + `np.concatenate` | 1.45 | 0.010 |
| the prototype's `column_arrays(threshold)` (§4), instead of the three Python rows | **0.185** | |

cProfile, buckets: `_core.graph.solve` 1.78 s tottime, `_to_pricing_result` 0.81 s cumulative (the copy is inside it:
a property read is not a profiled call), `list.append` and `min` 421,599 calls each.

## 4. Findings

| ID | finding |
|---|---|
| F-230 | **The slide's bucket stage:** `simple`, bidirectional, `bucket_width = 20`, `bucket_resource = "time"`, no `half_way_point`: both searches run to their ends and the join returns 338,890 paths on R201_25's first vector (reproduced exactly; width 100 or 10 gives 308,269). With `half_way_point = 500, critical_resource_index = 1` it finds 15,753 in 0.19 s |
| F-231 | **The gap is Python per column, nothing else:** the package's search time equals native's (1.86 vs 1.91 s); `.solutions` and the filter loop add 0.93 s (34 % of `price`); a whole run adds 1.45 s more for `add_columns`. Few columns (forward, pulling, A*, C101_25): Python under 2 % of `price`, the layers within noise |
| F-232 | **The C++ bindings' forward 1.28 s on the slide is noise:** here 0.294 s (0.27-0.30), native 0.312, package 0.269 on R201_25 no ng; one round on the slide. This laptop's times are ~3x below the slide's on the few-column cells; the many-column cell's ratio (1.46) matches the slide's (1.56) |
| F-233 | **`SolveResult.solutions` copies the whole vector at each read** (`def_readwrite` with `stl.h`: every `Solution`, its paths and rows, into new Python objects); `SolveResult.__iter__` and `__getitem__` do not copy (`python/bindings/graph.cpp`) |
| F-234 | **gurobipy 13.0.1 has no batch column add:** `addMVar` takes bounds and objective only, `chgCoeff` one entry per call, no wrapper of `GRBaddvars`; its `addVar(column=gp.Column(...))` loop stays (`D-536`'s exception) |
| F-235 | **Other Python loops over columns on the old stack's column path:** `HighspyMasterSolver.add_columns`' id-to-index dict, one entry per column (`highspy_master_solver.py:343`); `MasterProblem.add_columns`' `to_arrays()` loop and `MasterColumn` appends (`master_problem.py:262-293`); `add_artificial_columns`' loop (`:338`); the loop's `min(column.cost ...)` twice (`column_generation_loop.py:507`, `:669`); `_compute_tolerance_context` over every master column (`:618`); `check_pricer_reduced_costs` per column (`debug_checks.py:81`); the gurobipy adapter (F-234) |
| F-236 | **The one call is 13x faster than the Python path it replaces** on 421,599 columns (0.185 s vs 2.38 s: copy + filter + `to_arrays`); a counting pass that reserves every vector halved it (0.36 s before); skipping the sort of a column already in order: 0.176 s |
| F-237 | **After the prototype, the package prices like the C++ layers** (§6): every replay cell within 0.97-1.10 of native but the slide's bucket stage on R201_25, 1.22 (2.38 vs 1.96 s; before 3.40); the rest is the call itself (0.18-0.24 s, copying 421,599 paths) and ~0.15 s in the replay's loop body, inside its timer (the previous call's result freed when `priced` is rebound, by the profile's attribution; not looked into further) |
| F-238 | **A whole run on C201_50 (13,025 columns, 60 iterations): 3.58 s to 2.28 s, the C++ bindings 2.35 s**; pricing 1.21 to 0.65 s, the master's share 2.36 to 1.62 s (adding the columns is timed there). Same iterations, columns and LP (361.80); C101_25 0.065 to 0.036 s (bindings 0.028) |
| F-239 | **The benchmark's tests need `RCSPP_BENCHMARK_BUILD=build-python`** in the replay worktree (three `build*` folders); without it every test errors at collection. With it: 740 passed, 1 skipped (Gurobi), 5 min, on the prototype |
| F-240 | **One run of `tests/python` had 2 failures** right after a rebuild; 8 runs since: 743 passed. Not reproduced, names not caught: a timing-sensitive test under load is the guess |

## 5. The prototype (L0.5)

On `test/column-generation-column-arrays` (pushed as a test, no PR): part 1 `5ef999c62`, part 2 `ec039165e`.
Two parts (`D-537`, `D-538`: no row mapping, no convexity entry in the call):

| part | file | change |
|---|---|---|
| 1 | `python/bindings/graph.cpp` | `SolveResult.column_arrays(threshold) -> ColumnArrays`: one pass counts and reserves, one keeps `cost < threshold`, sorts a column's rows when out of order and merges a repeated row, copies costs (`Column.cost`), reduced costs (`Solution.cost`), CSR `starts`, `row_indices`, `values`, paths `path_starts`, `arc_ids`, `node_starts`, `node_ids`; `best_reduced_cost` over every path (the threshold when none is lower), `proven`. int64 indices, float64 values |
| 1 | `_core/graph.pyi`, `tests/python/test_column_arrays.py` | the stub by hand; 7 tests |
| 2 | `pricer.py` | `PricingResult.column_arrays` beside `columns` (a Python pricer keeps its list); `number_of_columns()`, `best_column_reduced_cost()` |
| 2 | `graph_pricer.py` | `_to_pricing_result` on `column_arrays`; `.solutions` never read |
| 2 | `master_problem.py` | `add_column_arrays(pricer, arrays)`: rows checked, the convexity entry refused or added in numpy (`_with_entry_at_end`), one `_send`; batches kept, `MasterColumn`s made when `columns` is read (`_make_master_columns`); `number_of_columns` counted in `_send`; `largest_real_column_cost` |
| 2 | `column_generation_loop.py` | the arrays to the master; the counts and the best reduced cost from the helpers; the tolerance scale from `largest_real_column_cost` |
| 2 | `debug_checks.py` | `check_pricer_reduced_cost_arrays`, the same check in numpy |
| 2 | `highspy_master_solver.py`, `master_solver_support.py` | the id map filled by `dict.update(zip(...))`; `check_columns` by `np.unique` and a key-set intersection |
| 2 | benchmark `iterations.py`, `replay.py` | `column_count`, `best_column_reduced_cost`, `column_records`: a list (C++ bindings) or arrays (package) |
| 2 | tests | the graph pricer's tests on the arrays (a fake `column_arrays` for the fake searches); 2 master tests for `add_column_arrays` |

Checks: `tests/python` 743 passed (F-240); the benchmark's 740 passed, 1 skipped (F-239); pyright clean on the
package, the benchmark's code and the three test files; pre-commit clean. 13 files, +564 -101.

## 6. Before and after

Same session, 3 rounds, medians; "before" is the package's Python of `0f66c914` over the new `_core`. Tables:
`before-after-replays.md`. The slide's cells and two more, R201_25:

| pricing | graph | package before | package after | C++ bindings | C++ native | after / native |
|---|---|---|---|---|---|---|
| forward | none | 0.291 | 0.267 | 0.264 | 0.266 | 1.00 |
| pulling backward | none | 0.353 | 0.334 | 0.333 | 0.333 | 1.00 |
| buckets, no half-way | none | 3.401 | 2.381 | 1.967 | 1.959 | 1.22 |
| buckets, half-way 500 | none | 0.204 | 0.149 | 0.143 | 0.136 | 1.09 |
| A* | none | 1.975 | 2.087 | 2.031 | 1.939 | 1.08 |
| buckets, no half-way | ng 8 | 2.640 | 1.813 | 1.763 | 1.665 | 1.09 |

Whole runs (`whole-runs.toml`: exact pricing, highspy, artificial start; seconds):

| instance | layer | before | after | pricing, before and after | iterations, columns, LP |
|---|---|---|---|---|---|
| C101_25 | package | 0.065 | 0.036 | 0.041, 0.021 | 16, 599, 191.81 |
| C101_25 | C++ bindings | 0.036 | 0.028 | | same |
| C201_50 | package | 3.584 | 2.283 | 1.206, 0.653 | 60, 13,025, 361.80 |
| C201_50 | C++ bindings | 2.348 | 2.348 | | same |

**The C++ bindings' forward 1.28 s on the slide is noise** (F-232): 0.26-0.29 s in every run here.

**The rule (`D-536`), what is left.** No Python bytecode loop over columns, arcs or paths per iteration on the graph
pricer + highspy path, statistics off. Still per column:

| where | kind | when |
|---|---|---|
| `HighspyMasterSolver.add_columns`: `dict.update(zip(ids.tolist(), range(...)))` | C-level, one Python int and dict entry per column | every batch; an id array instead (L1.2) |
| `check_columns`: `set(ids.tolist())` and the key-set intersection | C-level, the same | every batch; gone with the id array |
| `GurobipyMasterSolver.add_columns`: `addVar` per column | Python loop | every batch; no batch call in gurobipy (F-234) |
| `MasterProblem.add_columns`: `to_arrays()` per column | Python loop | a Python pricer's list, starting columns |
| `MasterProblem._make_master_columns` | Python loop | when `columns` is read: the `columns` statistic, the `master_reduced_costs` debug check, `on_converged`'s values (`_column_values`), the runner's `solution.json` (every column, then filtered by value: only the used ones should be made, L1.6) |
| `add_artificial_columns` | Python loop per row | once per run (artificial start) |
| `check_pricer_reduced_costs` | Python loop | the debug check, a Python pricer's list |

## 7. Questions

| ID | question | proposal |
|---|---|---|
| Q-115 | The names (`D-12`) | `SolveResult.column_arrays(threshold)` returning `ColumnArrays` (full words; `columns_below` reads as a list of columns; `ColumnBatch` is the master's type, with ids and bounds) |
| Q-116 | Node paths too? `D-536` names `path_starts`, `arc_ids` only | **yes**: every reader of a column's path reads `path_node_ids` (the VRP examples, the benchmark's `solution.json`), and starting columns carry nodes and no arcs; cost 8 bytes per node |
| Q-117 | Index types (numpy, `D-523`): the call gives int64 `starts` and `row_indices`; `ColumnBatch` holds uint32, highspy wants int32 `starts` | int64 from the call, kept in the store; each adapter casts once per batch (one numpy cast, already done for highspy's `starts`); `ColumnBatch`'s uint32 dropped with L1.2 |
| Q-118 | The package's shape on the call (prototyped as §5 part 2) | for the new stack: `PricingResult.columns` a `ColumnArrays` for every pricer (a Python pricer builds one: `ColumnArrays` needs a constructor from arrays), no `list[Solution]` beside it; the loop adds the convexity 1 in numpy (`D-538`); the store keeps the arrays and makes Python objects for the used columns only; the master adapters keep ids in a numpy array |

Answered by `D-562` (the user, 2026-12-06): as proposed, but `Q-116` no (arc ids only, node ids from the arcs when
read).

## 8. To port into `refactor.md`

Ported into `refactor.md` (L0.5, L0.6, L1.2, L1.4-L1.6; L0.8 with L0.9) on 2026-12-06.

| task | what |
|---|---|
| L0.5 | part 1 as is, once named (`Q-115`-`Q-117`); the test file with it. Next gains if wanted: no node ids (`Q-116`), the arrays written into numpy directly (no vector copy) |
| L0.6 | nothing new: `update_reduced_costs` is 0.001 s per 14 calls, no other binding is needed |
| L1.4, L1.5 | `GraphPricer` calls `column_arrays` and never reads `.solutions` (F-233); `best_reduced_cost` and `proven` from it |
| L1.2, L1.6 | §6's table of what is left: the id map an array in each adapter, `MasterColumn` only for the used columns; gurobipy's loop documented as the one left (F-234) |
| L0.8 / `Q-106` | time the many-column cells (buckets without half-way): the few-column cells cannot show a 10 % difference through the noise (F-231, F-232) |
