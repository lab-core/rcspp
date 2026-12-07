# The new stack, task by task (`T-1.40`)

How each task of `refactor.md` §5 is built: what moves from where, what changes after, the tests, the commits.
Written one layer at a time, just before its code (the user, 2026-12-06); later layers wait for what the earlier
ones teach. §1 is the map of the whole stack; §2 onwards, one section per layer.

Common to every layer:

| what | rule |
|---|---|
| branches | the layer's branch `feature/column-generation-v2-<layer>` from the previous layer's (the first from `feature/column-generation-v2`, `D-563`); the plan stays on `feature/column-generation` (`D-565`) |
| **move, then change** (the user, 2026-12-06) | each layer starts with **one move commit**: the files it needs, **as they are** on the old stack (`backup/column-generation-2026-12-03/stack`, `0f66c914`) or the prototype (`test/column-generation-column-arrays`), code already reviewed; then one commit per change (the decisions' cuts and rewrites), so each diff shows only what changed. A file dropped whole is not moved (listed in §1); a part dropped is a visible deletion. The move commit may hold the import glue a missing file needs, said in its message |
| worktree | `C:\dev\rcspp-dev` (the user, 2026-12-06): `extern/pybind11` initialised; `build-python` (Visual Studio 18, Release, `-DUSE_PYTHON=ON -DUSE_TESTS=OFF -DUSE_EXAMPLES=OFF`, the `C:\dev\rcspp\.venv` Python); the built `_core*.pyd` copied into `python/src/rcspp/` for `tests/python`. Untracked `benchmarks/column_generation/results/` there: old results, left alone |
| review | each code commit left uncommitted for the user's review, committed when told |
| checks, each commit | builds; `tests/python` pass; pre-commit clean (clang-format, clang-tidy, cppcheck, cpplint, markdownlint, ruff, pyright on the stubs); no plan references in code (`D-55`) |
| CHANGELOG | written fresh per layer, not moved |

## 1. The map: what each folder holds, layer by layer

The old stack adds about 50 k lines to `main` (`git diff --numstat origin/main 0f66c914`), 25 k of them the
benchmark. `main` already has an older VRP example in C++ and Python, with its own column generation (a hand-written
master, a Boost subproblem, benchmark mains); the old stack replaced it, and so does the new one, at L4 and L5.

| folder | on `main` | moves in | what moves | never moves |
|---|---|---|---|---|
| `cpp/rcspp` | the engine | L0 | extended labels (`algorithm.hpp`, `solve_result.hpp`), `Solution.cost`'s comment | |
| | | L5 | the header install, `rcspp::rcspp` (`CMakeLists.txt`, the umbrella script), with `tests/find_package/`, `cmake/` | |
| `python/bindings` | the engine's bindings | L0 | `extended_labels`; `column_arrays`, `ColumnArrays` (the prototype) | |
| | | L5 | `active_call.hpp`, the C++ example's hooks (`rcspp.cpp`, `graph_impl.hpp`) | |
| `python/src/rcspp/graph.py`, `_core/` | | L0 | the algorithm and direction helpers, type hints, the stubs | `build_config` (the benchmark's) |
| `python/src/rcspp/column_generation/` | none | **L1**, the whole package in one move (all 19 files: the loop imports every module, so a partial move would be a rewrite) | everything; L1 then deletes the dropped features, one commit each (§3), L2 rewrites the contracts and the loop | none: `tolerances`, `convergence`, `master_initialization`, `debug_checks`, `registry`, `master_solver_self_test` move, then go as visible deletions in L1 |
| `tests/python` | engine tests | L0 | `test_column_arrays.py`, `test_bidirectional.py`'s 2 tests | |
| | | L1 | `column_generation_fakes`, `test_column_generation{,_loop,_master,_highspy,_gurobipy,_graph_pricer,_statistics,_end_to_end,_debug_checks,_registry,_all_features}` | `_docs` (with the docs, L4) |
| | | L4 | `test_column_generation_docs`, `test_vrp`, `test_vrp_vehicle_types` | |
| `examples/python` | the old VRP (`vrp/vrp.py`, `vrp/cg/`, `instance_reader.py`, `solve_vrp.py`) | L4 | replaced: `vrp/{column_generation,graph,instance,vehicle_types}.py`, `vrp/README.md`, `solve_vrp.py`, `solve_vehicle_types.py`; then made the simplest (L4.1) | |
| `docs/advanced` | | L4 | `column-generation.md`, then rewritten (L4.3); `algorithms.md`'s lines | |
| `examples/column_generation/` (the C++ example: library, bindings, `cpp_column_generation` Python package, tests) | none | L5 | as is, then the dropped features cut (`D-533`) | |
| `examples/cpp` | the old C++ VRP, Boost subproblem, `benchmark_main`, `benchmark_large_main`, `ng_cg_comparison_main` | L5 | replaced: `solve_vrp.cpp`, `vrp/{column_generation,graph,instance}`, `vrp/README.md`, `tests/` | the old ones go, as on the old stack |
| `benchmarks/column_generation/` | none | never | | the whole benchmark, runners, analysis, replay (`D-532`): stays on #137 |
| root: `CMakeLists.txt`, `pyproject.toml`, `.github/`, `.pre-commit-config.yaml`, `.flake8` | | each layer its part | L1: `pyproject.toml`'s `numpy` dependency, `highspy`, `gurobipy` extras and `[tool.pyright]` (its paths cut to what exists), `tests/python/requirements.txt`; L5: the example's CMake options, CI, `benchmark.yml` gone with the old benchmark mains | the benchmark's CI and excludes |

Between L0 and L4, `main`'s old VRP examples stay as they are: nothing uses the package before L4.

## 2. L0. Prerequisites

Branch `feature/column-generation-v2-prerequisites`, **PR #143** (draft, into v2, 2026-12-07; 4 commits, the fourth
the C++ counter tests and the changelog, missed by the move). The core changes the package needs, and the one call of
`D-536`. No package code: it moves with L1.

### The old stack's core commits, and where each goes

`git log origin/main..0f66c914` on `cpp/rcspp`, `python/bindings`, `python/src/rcspp/graph.py`, `_core`:

| commit | change | goes to |
|---|---|---|
| `25ac6da61` + `fb4cc09b6` | `SolveResult.extended_labels`, every search counts (dives, tabu too); binding, stub, 2 tests | L0 (the statistics read it, `D-561`) |
| `7a860ad97` | `Solution.cost`'s comment: the reduced cost after `update_reduced_costs`, `column.cost` the original | L0 (the call returns both) |
| `b8800adc9`, `c524ad158` (its `graph.py` part) | `graph.py`: `_algorithm()`, `_chosen_direction()`, type hints | L0 (the graph pricer uses them, L1.5) |
| `9c300983f` | `active_call.hpp`: the GIL release and Ctrl-C check | L5 (the C++ example's pricer) |
| `c1f68d0cc` | the header install, `rcspp::rcspp` | L5 (the C++ example's `find_package`) |
| `c55966164`, `71cdead20` | the C++ example's hooks | L5 |
| `4bd9a1bf2` | `_core.build_config` | never (the benchmark's, `D-532`) |

### Commits

| # | commit | content | tests |
|---|---|---|---|
| 0 | `feat(python): a solve's columns as arrays, and the core changes the column generation package needs` (**move**) | as is: the 4 core commits above (extended labels, the comment, the `graph.py` helpers) and the prototype's part 1 (`5ef999c62`: `SolveResult.column_arrays(threshold) -> ColumnArrays`, its stub, node ids included) | `test_bidirectional.py`'s 2 tests, `test_column_arrays.py` (7) |
| ~~1~~ | dropped: the node ids stay (`D-566`, the user, 2026-12-06) | | |
| 2 | `feat(python): ColumnArrays from numpy arrays` | a constructor taking the 9 arrays, `best_reduced_cost`, `proven`; checked (lengths, `starts` rising, ends matching); copies once; for Python pricers (`D-562`) | shapes accepted and refused |
| 3 | `perf(python): column arrays without a copy` | the vectors handed to numpy, owned by a capsule, instead of copied (`F-237`'s next gain) | one test that an array outlives its `ColumnArrays`. **Timed 2026-12-06:** the copy was 31 % of the call on the slide's bucket cell (0.057 of 0.183 s, 14 vectors, 421,599 columns, 225 MB; prototype build, the 9 arrays copied again after the call); after it, a synthetic 30,000-path result's 14 calls take 0.068 s instead of 0.105 (35 % less). Kept |

`ColumnArrays` (node ids kept, `D-566`):

| field | type | meaning |
|---|---|---|
| `costs` | float64, one per column | `Solution.column.cost`: the arcs' original costs, no dual |
| `reduced_costs` | float64, one per column | `Solution.cost`: at the duals written in the graph |
| `starts`, `row_indices`, `values` | int64, int64, float64 | CSR, rows sorted in a column, a repeated row summed |
| `path_starts`, `arc_ids` | int64 | each column's arcs |
| `node_starts`, `node_ids` | int64 | each column's nodes |
| `best_reduced_cost` | float | the lowest reduced cost of every path found, the threshold when none is lower |
| `proven` | bool | `SolveResult::proven` as is (already on `main`): the search's best is optimal |
| `len()` | int | the number of columns |

### Not in L0

| task | where now | why |
|---|---|---|
| L0.6 another binding | done: none needed | `update_reduced_costs` 0.001 s per 14 calls |
| L0.8 the timing script | with L5.2 | it compares the package with the C++ example's bindings: neither exists on the new stack before L2 and L5; until then L0.9 measures on the prototype |

### Open for L0

| point | proposal |
|---|---|
| Where the layer PRs go | decided (`D-567`): each layer's PR into `feature/column-generation-v2`, v2 into `main` once, at the end |

## 3. L1. The package, moved, then cut

Branch `feature/column-generation-v2-package`, from L0's, **PR #144** (draft, on #143's branch so that it shows L1
alone, 2026-12-07; no description yet, the user reviews first; 12 commits, `b9086e610`-`5f12228d4`, all done).
**A change to the layers (`D-567`):** `refactor.md` had
L1 rewrite the contracts and L2 the loop. The code does not allow that order: the loop calls the master methods
that L1 would cut (`row_bounds`, `primal`, `largest_user_cost`) for features that L2 drops (debug checks, the
artificial start, tolerances, used columns). So:

| layer | does | review |
|---|---|---|
| **L1, the package moved and cut** | the move, then **one deletion commit per dropped feature**, nothing rewritten; the loop keeps running after each | mostly red diffs: what goes, and that the tests still pass |
| **L2, the contracts and the loop rewritten** | on the smaller base: the master solver's 3 methods, the adapters, the pricer on `ColumnArrays`, the graph pricer, the store, the convexity row, the statuses, the result, the integer solve, statistics' names | the new code |

The move comes from the old stack (`0f66c914`, reviewed), not the prototype's part 2 (`ec039165e`, unreviewed): L2
borrows from part 2 where it fits.

### Commits

| # | commit | deletes, with every use and test | decision |
|---|---|---|---|
| 0 | `feat(python): the column generation package` (**move**), `b9086e610` | nothing: the 19 package files and 12 test files as they are; `pyproject.toml`'s numpy, extras and pyright (paths to the C++ example and the benchmark left out; the wheel's CMake options stay for L5); `tests/python/requirements.txt` gains `highspy` but keeps `mip` (`test_vrp.py` stays until L4); `.flake8`'s A005 ignores for `types.py`, `statistics.py`. 698 passed | |
| 1 | `refactor(column_generation): no component registry`, `4ed544ce7` | `registry.py` (`make_tolerances`, `make_initialization`, names in the params), its test; an algorithm by name stays (`graph.py`'s `_algorithm`) | S8 (the benchmark's) |
| 2 | `refactor(column_generation): the master solver self-test in the tests`, `76830c524` | `master_solver_self_test.py` from the package, its checks a helper of the adapter tests (`master_solver_script` in `column_generation_fakes.py`) | `D-520` |
| 3 | `refactor(column_generation): no debug checks`, `e94b254ae` | `debug_checks.py`, `params.debug_checks`, the loop's `_check_solution` (dual signs, reduced costs), `test_column_generation_debug_checks.py` | `D-530` |
| 4 | `refactor(column_generation): no Lagrangian bound`, `7b7232757` | `IterationInfo.lower_bound`, `ColumnGenerationResult.lower_bound`, the gap params and `_early_stop`'s 4 stops, `_paths_allowed`, `PricingResult.min_reduced_cost_bound`, the convexity row's upper bound, the log's bound and gap | `D-534` |
| 5 | `refactor(column_generation): no initialization`, `2cfe6e0b5` | `master_initialization.py`, the store's `add_artificial_columns`, `ColumnTag.ARTIFICIAL`, `Statistics.artificial_*`, the `Infeasible` status (artificial columns used), `params.initialization`, `ColumnTag` (`MasterColumn.pricer` an `int`); the user's model starts feasible (`D-558`): every test that used the artificial start covers its rows with variables of its own | `D-530`, `D-551` |
| 6 | `refactor(column_generation): no on_converged`, `b8c63775f` | `convergence.py` (`ConvergenceAction`, `ConvergenceContext`), `params.on_converged`, `_column_values` | `D-530`, `D-552` |
| 7 | `refactor(column_generation): one reduced cost tolerance`, `824d643b6` | `tolerances.py`, `_compute_tolerance_context`, `largest_user_cost`'s use; `params.reduced_cost_tolerance: float = 1e-9`, used as `max(it, master.dual_tolerance())` | `D-550` (the one small addition of L1) |
| 8 | `refactor(column_generation): no relaxation params`, `d5839d667` | `RelaxationParams`, `params.relaxation`; the LP solve takes only the time left (`solve_relaxation(timeout_s)`) | `D-530`, `D-556` (3) |
| 9 | `refactor(column_generation): no used columns`, `ce5317426` | `_nonzero_values`, `primal`'s uses, the `master_values` and `columns` statistics switches | `D-553`, `D-561` |
| 10 | `refactor(column_generation): the master solver without rows and options`, `9645123ff` | `add_rows`, `RowBatch`, `RowSense`, `Capabilities`, `OptionValue`, `set_option`, `farkas`, `row_bounds`, `primal`, `largest_user_cost` from `MasterSolver` and both adapters; the store's `add_rows`, `add_rows_between`, `RowRange`, and `ConvexityRow.max_paths` with them (the master can no longer make the row, `D-521`): the tests build their rows in the model, the self-test checks objectives and duals only | `D-520`, `D-521`, `D-534` |
| 11 | `refactor(column_generation): no pricing changes`, `5f12228d4` | `PricingChanges`, `Pricer.update`, `Pricer.cost_scale`, `PricingResult.exact_stage`: the status alone proves (`Optimal`, `Infeasible`, `NotApplicable`), so a Python pricer answering `Optimal` now proves; the graph pricer answers `Optimal` only after an exact stage's proof, as before. 555 passed, 1 skipped | `D-528`, `D-550` |

After it, the package still runs end to end (the loop, both adapters, the graph pricer, the tests), with the features
`D-530`-`D-561` dropped and nothing new. Each commit's tests: the deleted feature's tests go with it; the rest pass
unchanged, or lose only the asserts on what went.

### L2's order (written in full before its code)

The master solver's interface (3 required, optional `objective`, `solve_integer`, `dual_tolerance`;
`solve(time_limit)`; `add_columns` returning the first index: `D-527`, `D-556`) → the HiGHS adapter (`D-556`'s 10
points, `addCols` once, the minimal integer solve: `D-559`, `D-560`) → the gurobipy adapter → the model taken as is
(`D-531`) → `Pricer`, `PricingResult` on `ColumnArrays` (`D-528`, `D-562`) → `GraphPricer` and the stages on
`column_arrays` (`D-529`, `D-524`) → the store in numpy, `cg.columns`, `add_pricer` on `ColumnGeneration` (`D-522`,
`D-523`, `D-554`, `D-566`) → the convexity row (`D-538`) → the statuses, `on_iteration`'s `Stopped`, the result,
`run(solve_integer=True)`, statistics' names (`D-551`-`D-553`, `D-559`-`D-561`). L3 then: several pricers, the
stabilization plug (`D-564`).

### Decided for L1

The layers as above, each PR into `feature/column-generation-v2` (`D-567`, the user, 2026-12-07); commit 7 keeps
the one float (`D-550`), not a hard-coded tolerance.
