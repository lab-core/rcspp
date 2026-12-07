# The new stack, task by task (`T-1.40`)

How each task of `refactor.md` §5 is built: what is ported from where, what is cut, the tests, the commits. Written
one layer at a time, just before its code (the user, 2026-12-06); later layers wait for what the earlier ones teach.

Common to every layer:

| what | rule |
|---|---|
| branches | the layer's branch `feature/column-generation-v2-<layer>` from the previous layer's (the first from `feature/column-generation-v2`, `D-563`); the plan stays on `feature/column-generation` (`D-565`) |
| worktree | `C:\dev\rcspp-v2`, its own `build-python` (Release, `USE_PYTHON`, `USE_HIGHS`) and `build/clangd` |
| porting | from the old stack (`backup/column-generation-2026-12-03/stack`, `0f66c914`) or the prototype (`test/column-generation-column-arrays`); a port is a fresh commit (no cherry-pick of mixed commits), its message says what it keeps |
| review | each code commit left uncommitted for the user's review, committed when told |
| checks, each commit | builds; `tests/python` pass; pre-commit clean (clang-format, clang-tidy, cppcheck, cpplint, markdownlint, ruff, pyright on the stubs); no plan references in code (`D-55`) |

## L0. Prerequisites

Branch `feature/column-generation-v2-prerequisites`. The core changes the package needs, and the one call of
`D-536`. No package code yet: `rcspp.column_generation` does not exist on `main` and comes with L1.

### What the old stack changed in the core, and where each goes

`git log origin/main..0f66c914` on `cpp/rcspp`, `python/bindings`, `python/src/rcspp/graph.py`, `_core`:

| commit | change | goes to |
|---|---|---|
| `25ac6da61` + `fb4cc09b6` | `SolveResult.extended_labels`, every search counts (dives, tabu too); its binding, stub, tests in `test_bidirectional.py` | **L0, commit 1** (the statistics read it, `D-561`) |
| `7a860ad97` | `Solution.cost`'s comment: the reduced cost after `update_reduced_costs`, `column.cost` the original | **L0, commit 2** (the call returns both) |
| `b8800adc9`, `c524ad158` (its `graph.py` part) | `graph.py`: `_algorithm()`, `_chosen_direction()` helpers and type hints | **L0, commit 3** (the graph pricer resolves algorithms through them, L1.5) |
| `9c300983f` | `active_call.hpp`: the GIL release and Ctrl-C check in their own header | L5 (only the C++ example's pricer uses it) |
| `c1f68d0cc` | the build installs the headers, `rcspp::rcspp` alias | L5 (the C++ example's `find_package`) |
| `c55966164`, `71cdead20` | the C++ example's hooks in `rcspp.cpp`, `graph_impl.hpp` | L5 |
| `4bd9a1bf2` | `_core.build_config` | out (the benchmark's, `D-532`); back with L5 if the timing script wants it |

### Commits

| # | commit | from | content | tests |
|---|---|---|---|---|
| 1 | `feat(algorithm): count extended labels in a solve's result` | `25ac6da61` + `fb4cc09b6`, squashed | `algorithm.hpp` `annotate`, `SolveResult::extended_labels`, every search's count, binding, stub | `test_bidirectional.py`'s 2 tests |
| 2 | `docs(core): what Solution.cost and its column's cost hold` | `7a860ad97` | comment only | none |
| 3 | `refactor(python): one place resolves a search's algorithm and direction` | `b8800adc9`, `c524ad158`'s `graph.py` hunks | helpers, type hints; no behaviour change | existing graph tests |
| 4 | `feat(python): a solve's columns as arrays in one call` | `5ef999c62` | `SolveResult.column_arrays(threshold) -> ColumnArrays`, **node ids cut** (`D-562`); stub by hand | `test_column_arrays.py` (7 tests; the node-id asserts removed, one test that paths' arcs match `Solution.path_arc_ids`) |
| 5 | `feat(python): ColumnArrays from numpy arrays` | new | a constructor taking the 7 arrays (+ `best_reduced_cost`, `proven`), checked (lengths, `starts` monotone, ends match), for Python pricers (`D-562`); copies once | shapes accepted and refused |
| 6 | `perf(python): column arrays without a copy` (if it pays) | new (`F-237`'s next gain) | the vectors moved into numpy arrays owned by a capsule instead of copied (`to_numpy` copies today) | the same tests; kept only if the slide's bucket cell gains (timed by L0.9's replay on the prototype first) |

`ColumnArrays` after commit 4:

| field | type | meaning |
|---|---|---|
| `costs` | float64, one per column | `Solution.column.cost`: the arcs' original costs, no dual |
| `reduced_costs` | float64, one per column | `Solution.cost`: at the duals written in the graph |
| `starts`, `row_indices`, `values` | int64, int64, float64 | CSR, rows sorted in a column, a repeated row summed |
| `path_starts`, `arc_ids` | int64 | each column's arcs |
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
| Commit 6 | decided by a timing on the prototype before porting: if the copy is under 5 % of the call, dropped |
