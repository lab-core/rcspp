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
| F-236 | **The one call is 13x faster than the Python path it replaces** on 421,599 columns (0.185 s vs 2.38 s: copy + filter + `to_arrays`); a counting pass that reserves every vector halved it (0.36 s before) |

## 5. The prototype (L0.5)

Commit 1, **uncommitted, for review** (`D-537`, `D-538`: no row mapping, no convexity entry in the call):

| file | change |
|---|---|
| `python/bindings/graph.cpp` | `SolveResult.column_arrays(threshold) -> ColumnArrays`: one pass counts and reserves, one pass keeps `cost < threshold`, sorts each column's rows and merges a repeated row, copies costs (`Column.cost`), reduced costs (`Solution.cost`), CSR `starts`, `row_indices`, `values`, paths `path_starts`, `arc_ids`, `node_starts`, `node_ids`; `best_reduced_cost` over every path (the threshold when none is lower, as `_to_pricing_result`), `proven`. Numpy arrays, int64 indices, float64 values (+151 lines) |
| `python/src/rcspp/_core/graph.pyi` | `ColumnArrays`, `SolveResult.column_arrays` (by hand, +35) |
| `tests/python/test_column_arrays.py` | 7 tests: kept and dropped paths, empty, rows sorted and merged, a real solve against its `Solution`s |

Checks: `tests/python` 741 passed; pre-commit clean on the three files.

Commit 2, **not written** (waits for commit 1's review and `Q-118`): the package on the call; then §6's runs.

## 6. Still to do (step 5 of the task)

- Replays after commit 2: `replay_table.py before after` per algorithm and layer, both instances.
- One whole run before/after on C101_25 and C201_50 (many columns).
- The rule check: list what remains of F-235 after commit 2.

## 7. Questions

| ID | question | proposal |
|---|---|---|
| Q-115 | The names (`D-12`) | `SolveResult.column_arrays(threshold)` returning `ColumnArrays` (full words; `columns_below` reads as a list of columns; `ColumnBatch` is the master's type, with ids and bounds) |
| Q-116 | Node paths too? `D-536` names `path_starts`, `arc_ids` only | **yes**: every reader of a column's path reads `path_node_ids` (the VRP examples, the benchmark's `solution.json`), and starting columns carry nodes and no arcs; cost 8 bytes per node |
| Q-117 | Index types (numpy, `D-523`): the call gives int64 `starts` and `row_indices`; `ColumnBatch` holds uint32, highspy wants int32 `starts` | int64 from the call, kept in the store; each adapter casts once per batch (one numpy cast, already done for highspy's `starts`); `ColumnBatch`'s uint32 dropped with L1.2 |
| Q-118 | Commit 2's shape | `PricingResult.columns` becomes a `ColumnArrays` for every pricer (a Python pricer builds one from arrays: needs a constructor, or `PricingResult` takes the arrays as fields); the loop adds the convexity 1 and refuses an existing entry with numpy (`D-538`); `MasterProblem` keeps batches of arrays and builds `MasterColumn`s only when `columns` is read; `HighspyMasterSolver` keeps its ids in a numpy array, not a dict. The prototype keeps `list[Solution]` for Python pricers beside it, to stay small |

## 8. To port into `refactor.md`

| task | what |
|---|---|
| L0.5 | commit 1 as is, once named (`Q-115`-`Q-117`); the test file with it |
| L0.6 | nothing new: `update_reduced_costs` is 0.001 s per 14 calls, no other binding is needed |
| L1.4, L1.5 | `GraphPricer` calls `column_arrays` and never reads `.solutions` (F-233); `best_reduced_cost` and `proven` from it |
| L1.2, L1.6 | the F-235 loops gone: the highspy id map as an array, `MasterColumn` built on demand; gurobipy's loop documented as the one left (F-234) |
| L0.8 / `Q-106` | time the many-column cells (buckets without half-way): the few-column cells cannot show a 10 % difference through the noise (F-231, F-232) |
