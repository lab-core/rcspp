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

L2's plan: §4.

### Decided for L1

The layers as above, each PR into `feature/column-generation-v2` (`D-567`, the user, 2026-12-07); commit 7 keeps
the one float (`D-550`), not a hard-coded tolerance.

## 4. L2. The contracts and the loop, rewritten

Branch `feature/column-generation-v2-contracts`, from L1's (`5f12228d4`); its PR on the branch of #144, as #144 on
the branch of #143. **No move commit:** L1 moved the whole package; the prototype's part 2 (`ec039165e`, unreviewed,
on the old contracts) is borrowed inside commit 4, said in its message. Every commit is new code, so each is left
uncommitted for the user's review (unlike L1's deletions, done in one pass).

### Commits

Each keeps the package running end to end; its tests change with it (the end-to-end and all-features tests run at
every commit, both solvers).

| # | commit | content | decisions |
|---|---|---|---|
| 1 | `refactor(column_generation): the master solver's interface`, `c4cdcdea5` | required `add_columns(costs, starts, row_indices, values) -> int` (the first new variable's index in the model; plain int64/float64 arrays; `ColumnBatch`, the ids and the provided master solvers' id-to-index maps out: the store records the index), `solve(timeout_s) -> SolverStatus` (was `solve_relaxation`), `duals()`, `objective()`; optional `dual_tolerance()`, `restore_user_model()`, `solve_integer` (as is until commit 11); `number_of_rows` out: the provided master solvers refuse a row their model lacks, a convexity row is checked against the duals' length at the first solve. The provided master solvers follow by renames only | `D-527`, `D-573`, `D-556` (7), (8) |
| 2 | `refactor(column_generation): the HiGHS master solver on the user's LP`, `885dc163c` | an LP checked once at the start (integer, semi-continuous, semi-integer variables: a clear error); columns continuous in `[0, +inf)`; one `addCols` per batch, the int64 arrays cast once; only the time limit set, put back after each solve (HiGHS's `solve_relaxation` option out: the generated columns marked continuous again at the next LP solve, one flag, the user, 2026-12-07); maximizing kept (negated costs, objective, duals); `rows=` out; the re-solves and Ctrl-C kept; the user's variables ignored; `master_solver_support.py` out if nothing else uses it | `D-556`, `D-536` |
| 3 | `refactor(column_generation): the gurobipy master solver on the user's LP`, `4a0f9432f` | the same 10 points (the LP checked with `IsMIP`: SOS and general constraints refused too; the rows read with `getConstrs()`; its `restore_user_model` out, nothing left to do); columns added with one `addVar(column=...)` per column: gurobipy has no batch column add (`addMVar` takes no coefficients, F-234), the one documented exception to `D-536`; no tolerance links in the docstrings (the user, 2026-12-07) | `D-556`, `D-562` |
| 4 | `perf(column_generation): the columns as arrays, from the pricer to the master`, `34b76b174` | `PricingResult.columns` a `ColumnArrays` for every pricer (Python pricers build one from numpy, L0 commit 2; `ColumnArrays` exported by the package); `GraphPricer` returns `SolveResult.column_arrays(threshold)`, `.solutions` never read; the store keeps each batch's `ColumnArrays` with its pricer and first model index; the convexity 1 added in one numpy operation, a column already in that row refused; `MasterColumn.solution` out, `MasterColumn(id, pricer, cost, path_node_ids, path_arc_ids)` built when read (from commit 7); the repeated-row warning out (`ColumnArrays` sums repeats in C++). Borrows `ec039165e` where it fits | `D-523`, `D-536`, `D-538`, `D-562`, `D-566`, F-233 |
| 5 | `refactor(column_generation): a pricer says what it proved`, `3cace9140` | `PricingResult.proved: bool` decides the proof; `status` stays, for the statistics only (`Unknown` by default); the graph pricer's `proved` is an exact stage's `proven` (`D-524`). Replaces L1's "the status alone proves" | `D-528` |
| 6 | `refactor(column_generation): a stage is a PricingStage or the user's callable`, `63d860f89` | a stage is `PricingStage(algorithm, params, direction, exact)` or `stage(graph, request: StageRequest) -> SolveResult`, its proof the result's `proven`; `PricingStage.search` and `Search` out; the rule fixed: stop at the first stage that returns columns, proves none exists, or runs out of time | `D-529` |
| 7 | `refactor(column_generation): ColumnGeneration holds the pricers and the columns`, `80e433834` | `ColumnGeneration(solver, params)`, `cg.add_pricer(pricer, convexity_row=k)` (checked: a `Pricer`, an integer row), `run()` and `run()` again; `cg.columns` (the `MasterColumn` of commit 4, `id` the variable's index in the model); `MasterProblem` deleted, not kept internal (the user, 2026-12-07: the loop stores its pricers and column batches itself, `_add_columns` adds the convexity 1), `ConvexityRow` and `PricerEntry` out; starting columns are the user's variables; the store's tests become one-iteration run tests | `D-522`, `D-538`, `D-554`, `D-566` |
| 8 | `feat(column_generation): the model taken as is`, `3935e05fb` | `ColumnGeneration(model)` with a `highspy.Highs` or a `gurobipy.Model`, its adapter found by the object's module name (neither package imported unless used); a `MasterSolver` still accepted; anything else a `TypeError` | `D-531` |
| 9 | `feat(column_generation): on_iteration can stop the run`, `0c413d2b5` | `on_iteration(info) -> bool \| None`, `True` ends the run `Stopped`; called after each complete iteration, before the stop checks; an exception propagates, the model restored; `info` built only for the callback or the log; `RestrictedMasterInfeasible`'s message: add starting columns or slack variables to the model | `D-551`, `D-552` |
| 10 | `refactor(column_generation): statistics without switches`, `f819c6ff9` | `StatisticsParams` out, and `PricingRequest.search_details` with it (the graph pricer always lists its stages); measured whenever `IterationInfo` is built; `relaxation_seconds` to `master_seconds`; `PricerIterationInfo` to `PricerInfo`, `search_details` to `stages`; `min_reduced_cost` from `ColumnArrays.best_reduced_cost`; `Statistics(generated_columns, total_seconds, master_seconds, pricing_seconds, integer_seconds)` | `D-525`, `D-561` |
| 11 | `refactor(column_generation): the integer solve, a run flag`, `3c7e66606` | `run(solve_integer=False)`; the master's optional `solve_integer()` without arguments: the loop's columns marked integer (never binary), the user's settings, continuous again at the next LP solve; `IntegerParams`, `ColumnType`, `DEFAULT_RELATIVE_GAP`, `solve_restricted_master_integer`, both MIP deadline machineries out; `restore_user_model` out of the interface and `run()`'s `finally`; the result's `integer_status`, `integer_objective`; `solve_integer=True` without the method: an error before the LP loop (`NotImplementedError`); `integer_objective` only after `Optimal`; HiGHS's integer solve keeps the user's `time_limit` as is (its MIP solver reads its own clock: 0.2 s stopped in ~0.5 s, the shifted limit overran to 8.5 s), the thread retry out with it; Ctrl-C now waits for the end of a HiGHS integer solve | `D-555`, `D-559`, `D-560`, `D-574` |
| 12 | `docs(column_generation): the changelog`, `d42d0d65f` | written fresh: the package as users will meet it (L1's cuts and L2's contracts together, since none of it is on `main`) | §0's rule |

L2 pushed (the user, 2026-12-07), then joined to L1 in PR #144 (`D-575`): `feature/column-generation-v2-package`
fast-forwarded to `d42d0d65f`, #146 closed.

The review fixes of #144 (`D-577`), pushed: `768aa3547` (the solves' effects as docstrings), `247f038ba`, `c3f8491e4`,
`de6e14de5`, `124791b74`, `6d16f489b` (after the docs commit `1d477cccf`).

After commit 12, not commits: L2.5 (the per-iteration Python cost on C201_50) and L1.8 (`Q-106`'s rule, `D-572`,
on `speed.toml`), results in `speed-measurement.md`.

### Points decided here (proposed, the user to confirm)

| point | proposal | why |
|---|---|---|
| no move commit | L2 starts at commit 1; the prototype borrowed in commit 4 | the package is already on the branch; part 2 is on the old contracts |
| `add_columns`' argument | four plain arrays, no `ColumnBatch` | one call, nothing to learn; the store already holds the arrays |
| `number_of_rows` | out of the interface | the 3 required of `D-527`; the duals give the count |
| callbacks overriding a master solver's methods (the colleagues, 2026-12-07) | not now: a subclass overrides one method in 3 lines and keeps `super()` (the time limit, Ctrl-C, re-solves, the maximizing sign); stabilization (`D-564`) and `on_iteration` cover the likely uses; addable later as keyword arguments of the provided master solvers' constructors, if the colleagues bring a case (`Q-141`) | one way to change a behaviour |
| `restore_user_model` | **out, in commit 11** (`D-574`): after commit 3 (LP only) and commit 11 (no binary bounds) neither provided master solver has anything left to restore; the options come back after each solve; the columns stay integer when the integer solve came last (`D-555`); a user's own master solver undoes its changes within its solve | nothing left for it to do |
| `proved` next to `status` | as `D-528`: `proved` decides | one field to read; `status` free to describe what happened |
| commit order | the provided master solvers first, the API last | each commit stays small and the tests keep running; the API changes the tests most, so it comes once |
| the branch's name | `feature/column-generation-v2-contracts` | `D-563`'s `-<layer>` |

## 5. L3.2. Stabilization (`D-580`-`D-588`, `stabilization.md`)

Branch `feature/column-generation-v2-stabilization`, from #144's head **once its review fixes are in** (not before:
the user, 2026-12-08); its PR into `feature/column-generation-v2-package`. Each commit left uncommitted for the
user's review, with its tests and docs; the package's tests at every commit, both master solvers. Before coding,
re-read the loop as the fixes leave it (`_iterate`, `_price`, `_add_columns`, `_pricer_info`): the sketches were
written on `6d16f489b`.

| # | commit | content | decisions |
|---|---|---|---|
| 1 | `feat(column_generation): a pricer's proof in PricerInfo` | `PricerInfo.proved` from `PricingResult.proved` in `_pricer_info`; the statistics test (a pricer that proves, one that does not); "Following a run" names it | `D-583` |
| 2 | `feat(column_generation): stabilization, the duals to price chosen by a callable` | `ColumnGenerationParams.stabilization`; `StabilizationContext` in `statistics.py`, exported; in `_iterate` the rounds (read-only view of the duals, the callable or the fallback, at the LP's duals by `np.array_equal`, mispricings counted, the time checked after each, `TimeLimit` when it ran out mid-rounds); `_price(priced_duals, lp_duals or None, ...)`: the threshold at the priced duals, the `ColumnArrays` type check moved before `_improving`; `_improving` (bincount, the same object when all kept) and `_kept` (the CSR slices, used for rows, arcs, nodes; check a Python pricer's columns without paths go through); `_checked_duals` (copy, shape, finite, three messages); `_MAX_MISPRICINGS = 10` and the warning once per run; `PricerInfo.new_columns` as added; `IterationInfo.mispricings`, `Statistics.mispricings`, the log; the loop's tests (`stabilization.md` §8); the docs' "Stabilization" section (contract, guarantees, the loop always ends, state across runs) | `D-580`-`D-586` |
| 3 | `docs(column_generation): Neame's smoothing as an example of stabilization` | `neame(alpha)` and the Wentges sentence in the docs; the end-to-end test on the docs' 3 customers, `max_solutions = 1` (the file's `Toy` if it is that instance, else built in the test); the all-features run with `neame(0.5)` | `D-587` |
| 4 | `docs: the changelog for stabilization` | `CHANGELOG.md`: the callable, the context, the counts | `D-588` |

## 6. L4.1. The Python VRP example (`D-603`, `D-604`, `D-611`)

Branch `feature/column-generation-v2-examples` from #150's head `0552f58ef` (`D-611`), in `../rcspp-dev`; its PR
into `feature/column-generation-v2-stabilization`. Each commit left uncommitted for the user's review. The docs
test is not here (`D-611`).

| # | commit | content | status |
|---|---|---|---|
| 1 | `feat(examples): the Python VRP example on the column generation package` | `main`'s `vrp.py`, `cg/`, `instance_reader.py`, `__main__.py` removed; `instance.py`, `graph.py`, `__init__.py` from #137 as they are; `column_generation.py` new: `master_model` (the rows and the starting routes as the model's own variables, highspy or gurobipy), `column_generation` (one `"simple"` stage, `max_solutions`, `timeout_s`, `log_frequency`), `integer_routes` (the model's values: the starting variables, then `cg.columns`); `solve_vrp.py`: `--master` highspy by default, the log at `log_frequency=1` on stdout, `run(solve_integer=...)`; `test_vrp.py` from #137, ported (20 tests, both masters); `mip` out of the requirements and its filters out of `conftest.py` (as on #137) | `0810e603d` |
| 2 | `feat(examples): ng-routes in the Python VRP example` | `pricing_graph(..., ng_size=0)`: each customer's `ng_size` nearest (itself first, as the benchmark's `ng_neighborhoods`), a `"bitset"` resource last; `--ng N`; tests | `d5a4c2d90` |
| 3 | `docs(examples): the Python VRP example's README` | `vrp/README.md` shorter, one vehicle type; `examples/README.md`'s Python part; the root `README.md` and `docs/index.md`, Python side (`D-606`); `CHANGELOG.md` | `3bf8f0474` |

As built, commit 1:

- C101_25 as on #137: 22 iterations, 620 routes, LP 191.8136, the same 3 routes (highspy); 29 iterations under
  gurobipy. Whole suite 679 passed; pre-commit and pyright clean.
- The starting routes stay continuous in the integer solve (`D-558`), and are still 0 or 1: each covers one `= 1`
  row alone, the other columns there are binary. Said in `integer_routes`' docstring.
- No time limit on the integer solve (`--integer-timeout` out, `D-560`); `column_generation.py` is ~130 lines with
  its docstrings, not ~60.
- `test_command_line_needs_a_master` became `..._highspy_by_default`; the iteration lines checked through `caplog`.

As built, commit 2:

- `ng_neighborhoods(instance, ng_size)` public in `graph.py`; the arcs' ng value an empty set; the docstring and
  `--ng`'s help say large sizes are slow (`F-153`: 8 a good start, about 16 the most on 25 customers, elementary
  on about 10). `C101_25 --ng 25` ran over 10 min, as `F-153` says.
- R201_25: LP 449.6598 without, 461.3023 with ng 8 (as `F-153`); C101_25 and R101_25 the same LP either way.
- Tests (23): the neighbourhoods on the tiny instance; cycles with large duals without ng, none with ng 3; the
  command line on R201_25 with and without `--ng 8`. Whole suite 682 passed; pre-commit and pyright clean.

As built, commit 3:

- `vrp/README.md` from #137's, cut to one vehicle type: `--master` highspy by default, `--ng`, no
  `--integer-timeout`, the package's log as output (real C101_25 lines), a "Route relaxations" section (the R201_25
  values, the size advice of `F-153`), "Going further" on the new API (a `greedy` stage first, a fleet row as
  `convexity_row` with the starting routes in it).
- `examples/README.md`: the intro and the Python part only (its C++ part is `main`'s, `D-607`). Root `README.md`:
  the intro, "VRP examples" prerequisites (highspy or gurobipy for Python), "Building the C++ VRP example", a line
  for the Python one. `docs/index.md` unchanged: its one line ("C++ benchmark and Python VRP examples") still holds.
- `CHANGELOG.md`: one "Behaviour changes" entry, as #137's, with highspy by default and `--ng`.

Checked by the user by hand (2026-12-08). Why ng 8 raises R201_25's LP: without a memory, 2,817 of the 3,035
generated routes have a cycle, and 7 of the 11 routes in the LP's solution do (e.g. `[0, 11, 19, 11, 19, 11, 19, 7,
18, 7, 8, 6, 8, 6, 26]` at 0.2): a route visiting a customer twice covers its row twice, at no extra demand on
the others. With ng 8, 630 of 1,379 still have a cycle (outside the neighbourhoods), none in the LP's solution.

## 7. L4.2. Several vehicle types (`D-605`, `D-612`, `D-613`)

Branch `feature/column-generation-v2-vehicle-types` from #152's head `3bf8f0474`, in `../rcspp-dev`; its PR into
`feature/column-generation-v2-examples`. Each commit left uncommitted for the user's review. Ported from #137's
`vehicle_types.py`, `solve_vehicle_types.py`, `test_vrp_vehicle_types.py`.

| # | commit | content | status |
|---|---|---|---|
| 1 | `refactor(examples): the VRP example's model helpers` | `add_row`, `add_variable`, `solution_values` in `column_generation.py` (highspy and gurobipy); `master_model` and `integer_routes` on them; tests | `2320319cc` (was `6a4fd2aa3`) |
| 2 | `feat(examples): a Python VRP example with several vehicle types` | `VehicleType` (`capacity_share`), `FLEETS` (`three-sizes` with at most 2 trucks), the model (rows, `<= max_vehicles` rows, starting routes on the cheapest unlimited type, slacks), one pricer per type with `convexity_row` when limited, the plan by type; `solve_vehicle_types.py` (`--fleet`, `--master`, `--max-solutions`, `--timeout`, `--no-integer`, `--ng`); the tests but the parser's | `8a03f3fb1` (was `25f8c32bc`) |
| 2b | `feat(examples): the LP's slacks in the vehicle types example` | `customers_on_slacks`, `column_generation(..., on_iteration)`, the line after the run, the plan's message softened; tests: the LP's slack on the three customers (both masters), the command line on `toy` with and without a slack (`D-614`) | `613b05adb` |
| 3 | `docs(examples): several vehicle types in the VRP example's README` | the README section, `examples/README.md`'s line, the changelog | `0234c560a` |

As built, commit 1:

- `new_model(master)` too (the empty model without its output), and `add_row(model, sense, rhs)` with `"="`,
  `"<="`, `">="` instead of `D-613`'s `(lower, upper)`: Gurobi's ranged row (`addRange`) adds a variable of its
  own, which shifted the variables' indices (the helpers' test caught it); the example needs no ranged row.
- `add_row` and `add_variable` return the index; under gurobipy each call runs `model.update()` (cheap at these
  sizes). Tests: the helpers under both masters (each sense, a variable on several rows, the values of a solve), an
  unknown sense, an unknown master. Whole suite 685 passed; pre-commit and pyright clean; C101_25 unchanged.

As built, commit 2:

- **`three-sizes` allows 1 truck, not 2 (`D-613` asked for a binding limit):** on C101_25 a limit of 2 does not
  bind (LP 475.0388 with or without it, 2 trucks used); 1 does (LP 476.8609, plan 498.5925: 1 truck, 5 vans).
  On R101_25 and R201_25 no limit binds (no truck used).
- Every customer has one own variable, columns `0` to `n - 1`: its starting route or its slack.
  `starting_types(instance, vehicle_types)` says which, and the plan reader calls it again instead of keeping a
  list: `column_generation` returns `(model, cg)` as in L4.1. `integer_plan` returns `(routes, not_served)`.
- The old "one truck cannot serve every customer" ended `Infeasible`; now `Optimal`, one customer on its slack,
  reported by `integer_plan` and by the command line ("No vehicle serves the customers ...").
- truck-and-van on C101_25 as on #137: LP 475.0388, plan 485.7166, 2 trucks and 2 vans.
- The log: `basicConfig` without a level, INFO on `rcspp.column_generation` only; with the root at INFO, gurobipy's
  logger echoed Gurobi's licence lines a second time. `solve_vrp.py` in #152 had that bug: fixed on #152's branch
  (`b377d7a1e`, pushed, #152's text updated), this branch rebased onto it (the user, 2026-12-08).
- Tests (29, both masters): the three-customer fleets (8 cases), the unserved customer, the capacities, the plain
  VRP, every route fitting its type on two fleets, a limited type from slacks, the binding truck limit, a capacity
  share, no type, the command line on two fleets. Whole suite 714 passed; pre-commit and pyright clean.

As built, commit 3: the README's "Several vehicle types" section (the fleets, real C101_25 output, the truck limit,
the starting routes and slacks), the files table, "Going further"'s fleet limit; `examples/README.md`'s line; the
changelog under "Added". Open: `Q-161` (proving a fleet too small).

The README's commands (the user, 2026-12-08: one setup using every type, one with a customer not served), from a
sweep of both fleets over the small instances (highspy, 60 s): `C101_50 --fleet three-sizes` uses 1 truck, 11
vans, 1 bike (2.4 s); `toy --fleet three-sizes` leaves customer 2 unserved (its demand over the van's 15, the one
truck on customers 4, 5, 6), LP and plan 1913.0642, both masters. The van serves any one customer of every Solomon
instance here (demands at most 20 % of the capacity), so only `toy` (60 %) leaves one unserved with the named fleets.
R202_25 hits 60 s without ng-routes on both fleets. Whole suite 716 passed.

Pushed 2026-12-08: PR #153 (draft, into `feature/column-generation-v2-examples`, the user assigned), text
`vehicle-types-pr.md`. Whole suite 716 passed at the head.

## 8. L4.3. The docs PR (`D-606`, `D-612`, `D-615`)

Branch `feature/column-generation-v2-docs` from #153's head `0234c560a`, in `../rcspp-dev`; its PR into
`feature/column-generation-v2-vehicle-types`. Each commit left uncommitted for the user's review.

| # | commit | content | status |
|---|---|---|---|
| 1 | `test(column_generation): the docs page's example runs as shown` | `tests/python/test_column_generation_docs.py` from #137, ported; the page: comments as printed, a gurobipy master block, the `MyPricer` block a fragment | `2482b688f` |
| 2 | `docs(column_generation): the hand-written loop out of the column generation page` | "Minimal Python CG loop" removed; the `PricingPool` sentence; the examples' line; the quickstart's loop pointing to the page | `5db4dfaf4` |

As built, commit 1:

- **The Neame block failed after the first example** (found by the test): `run(solve_integer=True)` leaves the
  model's generated columns integer, and `ColumnGeneration(model, ...)` on it refuses a model that is not an LP. A
  reader pasting the page in order hits it. Fixed with a comment on the block's last line ("on a new model, built as
  in the first example") and the block marked a fragment; `neame` itself is tested by its copy in
  `test_column_generation_end_to_end.py` and the all-features test.
- `EXPECTED`: the two status lines and `" 24.0 [0, 1, 2, 4]"` (any id), checked under both masters; the gurobipy
  block replaces the first block from `# The master, your own LP:` to its `time_limit` line.
- Tests: 4 (marks known, the page shows what is checked, the example under highspy and gurobipy). Whole suite 720
  passed; pre-commit and pyright clean.

As built, commit 2 (+14 / -76): "Minimal Python CG loop" removed; "Your own loop" keeps its heading, its intro
now says the parts are for a loop of one's own (a graph `rg` with rows, a master of yours) and that the package does
not use `PricingPool` yet; `PricingPool`, parallel pricing and arc rows unchanged. The package section's intro: the
sentence on the hand-written loop replaced by the examples' line (plain path, outside the Sphinx tree). The
quickstart's "Column generation loop" became "Column generation": rows on arcs, `update_reduced_costs`, a link to
the page. No link pointed to the removed headings. The Sphinx build needs Doxygen's XML (not on this machine):
not run; markdownlint clean, docs test 4 passed.

Pushed 2026-12-08: PR #154 (draft, into `feature/column-generation-v2-vehicle-types`, the user assigned), text
`docs-pr.md`. Whole suite 720 passed at the head.

## 9. The review fixes of #152, #153, #154 (`D-616`)

Another chat's review (2026-12-09, Copilot's comments included): items 1-13; 11 skipped. Fix commits at the top of
each branch in `../rcspp-dev`, each left uncommitted for the user's review; a PR pushed (and its text updated) once
its commits are in, then the next branch rebased with `git rebase --onto <new head> <old head>`.

| # | branch | commit | items | status |
|---|---|---|---|---|
| A | #152 | `column_generation` builds its graph from `ng_size`; the starting routes' time-window assumption; the public import; tests | 1, 3, 4 | `c0e126257` (the second variant) |
| B | #152 | the CLI prints the status alone without an objective; a `--timeout 0` test | 2 | `8e73990cf` |
| C | #153 | the slack line only after `Optimal`; the `None` objective; style and README nits | 5, 6, 10 | `548a79514` |
| D | #153 | `starting_types` checks the windows; slack at least 1, its comment; the public import | 3, 7, 8, 9 | `b85ab7009` |
| E | #154 | the gurobipy variant without `import highspy`; the `PricingPool` block a fragment | 12, 13 | `21e3b97f2` |

Checks before each push: `test_vrp`, `test_vrp_vehicle_types`, the docs test, ruff, pyright; the reproductions of
1, 2, 5, 6 rerun.

As built, commit A: `column_generation(instance, master, max_solutions, timeout_s, log_frequency, ng_size)`, the
order of #153's; the CLI passes `ng_size`, still builds its own graph for the header and `--subproblem-only`.
Pyright (strict) refuses `from rcspp.graph import AlgorithmParams` ("unknown import symbol"): the `_core` import
kept, a comment says why. `test_vrp.py` 23 passed, pyright and pre-commit clean.

The user questioned A's double graph build (the CLI's and `column_generation`'s); a second variant, unstaged over
A's staged diff for comparison: the graph passed in again, built once, and `starting_costs(instance, graph)` reads
each starting route's cost from its two arcs (`arc.cost` is the base cost, never changed by pricing);
`master_model` and `integer_routes` take the graph; `Route.distance` became `Route.cost`, the CLI prints "cost"; a
test with `fixed_cost=100` on C101_25 (LP 491.8136). 24 passed, pyright and pre-commit clean.

As built, commit B: after a time limit before the first LP the integer solve still runs, on the starting routes
(C101_25: `TimeLimit`, integer 1132.1979, 25 routes), so the CLI prints `TimeLimit: no LP solved` and goes on; a
test on C101_5. 25 passed, pyright and pre-commit clean.

PR #152 pushed 2026-12-09 (head `8e73990cf`), its text updated (`examples-pr.md`); whole suite 684 passed. #153
rebased onto it (`--onto ... b377d7a1e`): one conflict, the helpers commit against A, resolved by taking the
helpers' file and applying A again (`master_model` on `new_model`/`add_row`/`add_variable`, the costs from
`starting_costs`); new heads `b5e77529c`, `6e7fb9c1e`, `e27a5b147`, `2e9ac79cb`, each passing the VRP tests;
whole suite 718 passed. Not force-pushed until C and D are in.

As built, commit C: the CLI prints `no LP solved` without an objective and the LP's slacks only after `Optimal`
(the comment says why); a test with `--timeout 0` on `toy` with `three-sizes`; the README's slack bullet says
"only when the run ends `Optimal`", its wrapped sentence and the Files table realigned. Item 5 has no test: a run
ending `TimeLimit` on an iteration without columns is not reproducible on demand. 60 passed (both VRP files),
pyright and pre-commit clean.

As built, commit D: `reaches_alone(instance, customer)` (arrival `max(depot ready + service + d, ready)` within
the customer's due time, back by the depot's), one more condition in `starting_types`; `slack_cost = max(1.0, 10 *
dearest)`, its comment, the docstring and the README "dearer than serving the customer on any one-customer route";
the `_core` import's comment as in #152. Tests: a customer due too early and a depot closing too early start from
slacks; a free fleet's slack costs 1. Whole suite 721 passed; `test_an_integer_solve_stopped_by_its_time_limit_
gives_its_best_solution` (#144's, `tests/python/test_column_generation_highspy.py`) failed 2 runs in 4: it gives
HiGHS 0.2 s to find a solution, too short under load. Not this stack's; to raise with the user.

PR #153 force-pushed 2026-12-09 (head `b85ab7009`), its text updated (`vehicle-types-pr.md`). #154 rebased onto
it without conflict (`--onto ... 0234c560a`): `e3aecb388`, `cc2466291`, the docs test passing at each; whole suite
725 passed. Not force-pushed until E is in.

As built, commit E: the gurobipy variant also drops the first block's `import highspy` (`HIGHSPY_IMPORT`, asserted
once), a test that the gurobipy run holds no `highspy`; "Your own loop"'s intro says its blocks are sketches over
the reader's own objects. No fragment mark there: the docs test reads only "The column generation package", so a
mark outside it would mean nothing. 5 docs tests, whole suite 726 passed; pyright and pre-commit clean.

PR #154 force-pushed 2026-12-09 (head `21e3b97f2`), its text updated (`docs-pr.md`). **The review fixes are
done:** #152 `8e73990cf`, #153 `b85ab7009`, #154 `21e3b97f2`, all pushed. Copilot's comments not answered (the user's
call). Left open: #144's flaky integer time-limit test.

The flaky test (2026-12-09): reproduced 5 in 5 with every core busy (`objective()` still `inf` after 0.2 s), 8 in
8 passing alone. Fix staged on #144's `feature/column-generation-v2-package` (from `d48135a33`), for the user's
review: the second solve gets a starting solution (every column, a cover) through `model.setSolution` and keeps
the limit at 0, so a best solution exists whatever the load; 5 in 5 under full load. Then #150, #152-#154
rebased (no conflict expected: nothing above touches the file).

Committed `d102c2694` and pushed #144 (2026-12-09); #150, #152, #153, #154 rebased in turn (`git range-diff`: every
commit unchanged) and force-pushed with leases: heads #150 `221ee5da2`, #152 `f4308948a`, #153 `c5c39147c`, #154
`8bb398875`; whole suite 726 passed at the top. The five PR texts' hashes updated (#144's lists commit 41), and the
plan's copies.
