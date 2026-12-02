# The stack rebased onto `main` `9b2faf96` (2026-12-02)

The code stack (#61 to #139) moved from `main` `f57a7658` to `main` `9b2faf96`: the second labelling-kernel stack
(#81-#87, #134) and the fixes #115, #116. Done in four chunks in `C:\dev\rcspp-rebase`, then one fix commit at the end
of each PR that `main` affected (`D-524`). The plan block moved onto #137's new head.

## What `main` changed for the stack

| change on `main` | where the stack met it |
|---|---|
| `SolveResult::proven`, `proof_lost_by` (#83) | both graph pricers and the schedule's runner proved on `status` + memory pressure only |
| `bound_guided_greedy`, `dominance_dive`, `dominance_tabu`, `dominance_improving_tabu` | the pricers' heuristic lists, the tabu iteration rule |
| Greedy, the tabu searches and the dives on the kernel: they count extended labels | #127's text and tests said greedy and tabu report 0 |
| the dives search backward (#86), not bidirectionally | the benchmark refused any greedy or tabu stage that was not forward (#125, #139) |
| `dominance_ignored_components` as registration positions, translated by `ResourceGraph.solve` (#84) | the C++ example's Python pricer hands its params to C++ without `solve` (#77) |
| the retired-name list in pre-commit grew | nothing in the stack uses a retired name |

## Conflicts and their resolution

| commit (PR) | file | resolution |
|---|---|---|
| `b3774099` (#61) | `CMakeLists.txt` | `main`'s `USE_EXAMPLES` and `custom_strategies`, and the example's option and block |
| `6c615829` (#61), `d72e0072` (#88) | `CHANGELOG.md` | `main` reworded the line the entries follow ("incumbent"): `main`'s line, then the entries |
| `3c6ee09c` (#77) | `python/src/rcspp/graph.py` | the stack's `_algorithm` / `_chosen_direction`, then `main`'s translation of the ignored components |
| `645494cc` (#97) | `.pre-commit-config.yaml` | `main`'s retired-name list, `benchmarks` added to its folders |
| `ba7de57c` (#99) | `examples/cpp/benchmark_*_main.cpp` | deleted, as the stack does (`main` only changed an include) |
| `67e01feb` (#127) | binding `graph.cpp`, `docs/advanced/algorithms.md` | `proven` and `proof_lost_by` kept; "How much a solve searched" moved under "What every algorithm returns"; the text says every algorithm counts |

Each chunk's per-file diff matched the old stack's. The fix commits then met conflicts in the package's
`graph_pricer.py` and its test at #125 (the cap statuses), #127 (`search_details` docstring) and #139 (the
restructuring into `pricing_schedule.py` and `pricing_runner.py`), resolved to the reviewed state.

## The fix commits

| PR | commit | change |
|---|---|---|
| #72 | `9cc30365` | a stage proves when it is exact and its search is `proven`; a search of one's own sets `proven` |
| #77 | `79473340` | the example's pricer: `main`'s new heuristics, the ignored components translated and put back |
| #88 | `b7c87736` | the package's pricer: the same proof rule, the new heuristics, the two dominance tabu searches need a finite `max_iterations` |
| #125 | `10097fd3` | greedy and tabu stages search backward; only bidirectional is refused (options, `cpp-native`, `OPTIONS.md`) |
| #127 | `6ca5ba65` | every algorithm counts extended labels; only C++'s `DiversificationSearch` reports 0 |
| #139 | `044cd3ea` | the schedule's runner proves on `proven`; the schedule check allows backward dives |

All committed with every hook (clang-tidy from a VS developer shell, cppcheck from `C:\Program Files\Cppcheck`).
The head tree of #139 is identical to the tree tested below.

## Checks (at #139's head, 2026-12-02)

| check | result |
|---|---|
| build: Release, HiGHS, Python 3.13 module, the example's tests, VRP example, `cpp-native` | no errors |
| `tests-column-generation` / `-highs` / `tests-vrp` / VRP command lines | 112 / 25 / 18 / 5 passed |
| package Python tests | 842 passed; 2 failed: the Gurobi interrupt tests, no scipy in `rcspp-options/.venv` |
| example's Python tests | 125 passed, 2 skipped |
| benchmark tests | 753 passed, 1 skipped (Gurobi, no licence) |

Not run locally: `tests-rcspp` (the renamed `GreedyCountsItsExtendedLabels`; the Python test checks the same).
The intermediate PR heads were not tested locally (the benchmark's source guard needs a build per level): CI.

## Branches

| PR | branch | new head | old head |
|---|---|---|---|
| #61 | `feature/column-generation-core` | `69250f3b` | `6c615829` |
| #69 | `-gurobi` | `a71a998c` | `7cedd801` |
| #72 | `-pricer` | `9cc30365` | `ae624c5f` |
| #76 | `-highs` | `76f4989a` | `fbb2efb0` |
| #77 | `-python` | `79473340` | `335a68d9` |
| #78 | `-python-masters` | `d33413a2` | `fe6a5a94` |
| #80 | `-packaging` | `91f6795c` | `fdff97cf` |
| #88 | `-pure-python` | `b7c87736` | `e5db83d3` |
| #97 | `-benchmark` | `72bf201e` | `4cba40de` |
| #98 | `-vrp-example` | `80fd37aa` | `67dd10b5` |
| #99 | `-cpp-vrp-example` | `189ba7ee` | `0df8b5b0` |
| #114 | `-vehicle-types` | `a7547314` | `498cd622` |
| #124 | `-lagrangian-bound` | `f9333933` | `39330e73` |
| #125 | `-benchmark-options` | `10097fd3` | `bd1dffa5` |
| #127 | `-statistics` | `6ca5ba65` | `3650507a` |
| #128 | `-all-features` | `daf3eeb8` | `e5e94a84` |
| #131 | `-debug-checks` | `2e8672c7` | `8cab04a1` |
| #132 | `-analysis` | `0a8bf7f3` | `97ec7a7e` |
| #137 | `-replay` | `53bc35c0` | `c0da6420` |
| #139 (closed, `D-516`) | `-pricing-schedule` | `044cd3ea`, local only | `c3215efb`, kept on origin |

Backups, `backup/main-rebase-2026-12-02/`: `final-updates` (the reviewed tree, uncommitted form), `chunk-a-updates`,
`chunk-c-updates`, `plan-branch` (the plan branch before the move), and the stale local copies of `core`, `gurobi`,
`pricer`, `highs`, `python`, `python-masters`, `packaging`, `pure-python` (2026-11-13) and `debug-checks`.

## Left

- The benchmark offers only the six old algorithms; `main`'s four new searches are a feature to add, if wanted.
- `C:\dev\rcspp-dev` and `C:\dev\rcspp-options` sit on the new heads; their builds are on the old code.
- The local `main` (`C:\dev\rcspp-main`) is at `6367ee56`, behind `origin/main`.
