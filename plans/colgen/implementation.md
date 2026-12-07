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
| `python/src/rcspp/column_generation/` | none | **L1**, the whole package in one move | `__init__`, `column_generation_loop`, `master_problem` (the store), `master_solver`, `master_solver_support`, `master_solvers/` (highspy, gurobipy), `pricer`, `graph_pricer`, `params`, `statistics`, `types`; L1 then changes the contracts, L2 the loop | `tolerances` (`D-550`), `convergence` (`D-552`), `master_initialization` (`D-530`), `debug_checks` (`D-530`), `registry` (the benchmark's), `master_solver_self_test` (its checks to the tests, `D-520`) |
| `tests/python` | engine tests | L0 | `test_column_arrays.py`, `test_bidirectional.py`'s 2 tests | |
| | | L1 | `column_generation_fakes`, `test_column_generation{,_loop,_master,_highspy,_gurobipy,_graph_pricer,_statistics,_end_to_end}` | `_all_features` (`D-372`, the benchmark's), `_debug_checks`, `_registry` |
| | | L4 | `test_column_generation_docs`, `test_vrp`, `test_vrp_vehicle_types` | |
| `examples/python` | the old VRP (`vrp/vrp.py`, `vrp/cg/`, `instance_reader.py`, `solve_vrp.py`) | L4 | replaced: `vrp/{column_generation,graph,instance,vehicle_types}.py`, `vrp/README.md`, `solve_vrp.py`, `solve_vehicle_types.py`; then made the simplest (L4.1) | |
| `docs/advanced` | | L4 | `column-generation.md`, then rewritten (L4.3); `algorithms.md`'s lines | |
| `examples/column_generation/` (the C++ example: library, bindings, `cpp_column_generation` Python package, tests) | none | L5 | as is, then the dropped features cut (`D-533`) | |
| `examples/cpp` | the old C++ VRP, Boost subproblem, `benchmark_main`, `benchmark_large_main`, `ng_cg_comparison_main` | L5 | replaced: `solve_vrp.cpp`, `vrp/{column_generation,graph,instance}`, `vrp/README.md`, `tests/` | the old ones go, as on the old stack |
| `benchmarks/column_generation/` | none | never | | the whole benchmark, runners, analysis, replay (`D-532`): stays on #137 |
| root: `CMakeLists.txt`, `pyproject.toml`, `.github/`, `.pre-commit-config.yaml`, `.flake8` | | each layer its part | L1: `pyproject.toml`'s `highspy`, `gurobipy` extras, `tests/python/requirements.txt`; L5: the example's CMake options, CI, `benchmark.yml` gone with the old benchmark mains | the benchmark's CI and excludes |

Between L0 and L4, `main`'s old VRP examples stay as they are: nothing uses the package before L4.

## 2. L0. Prerequisites

Branch `feature/column-generation-v2-prerequisites`. The core changes the package needs, and the one call of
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
| Where the layer PRs go | each layer's PR into `feature/column-generation-v2`, reviewed one by one; v2 into `main` once, at the end (`D-526`'s "one PR per layer" kept, `main` untouched until the package is whole) |
