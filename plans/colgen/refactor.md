# The refactor (`T-1.40`): the task list

The working plan of `simplification.md` §5 (layers, `D-526`) and `simplification-layers.md` (the reviews), updated
with the user's feedback of 2026-12-04 (`D-532`-`D-535`). This file is the **task list**: one row per task, its
status kept here. Philosophy: simple, fast, fewer features; anything dropped stays on the old stack's branches.

## 1. The feedback of 2026-12-04

| point | effect | recorded |
|---|---|---|
| Benchmark, runners, analysis tool, replay on a side branch | off the new stack; `T-1.41` parked; layer 5 keeps only the C++ example and the speed check | `D-532` (supersedes `D-519`) |
| C++ example **and its bindings** kept, low review effort, until the package is clearly as fast | in the new stack, last; follows the removals, no new feature | `D-533` (supersedes `D-518`) |
| Lagrangian bound, initialization, big-M, schedule, budget dropped | bound and its stops out: answers `Q-105`; the rest already out (`D-516`, `D-530`) | `D-534` |
| Kept: stabilization, statistics, logs; performance first, the package first, `add_columns` | stabilization is new code (`T-2.4`); statistics `D-525` | `D-535` |
| Master: `add_columns`, solve, duals; objective and integer solve optional | already `D-527`; how optional: by the object (`NotImplementedError`), callbacks to `run()` not now | `D-527` |
| Raw solvers wrapped; pricers on the cg object | already `D-531`, `D-522` | |
| The Python example: the simplest ever | `T-1.40`'s acceptance | |
| The master/rcspp row mapping | to discuss: §4, `Q-107` | |

## 2. The speed problem: the replay slide

`benchmark-results/colgen/presentation/analysis/slides.tex`, "Replay": R201_25's 14 dual vectors priced with no
master, ng 8 duals, one round on the laptop, seconds:

| algorithm | package | C++ bindings | C++ native | package / native | columns, first iteration |
|---|---|---|---|---|---|
| forward | 0.85 | 1.28 | 0.66 | 1.29 | 2,127 |
| pulling, backward | 1.25 | 0.65 | 0.74 | 1.69 | 1,021 |
| bidirectional, buckets | 7.16 | 3.73 | 4.60 | 1.56 | 338,890 |
| A* | 6.53 | 4.20 | 4.15 | 1.57 | 2,127 |

Same search code in all three: the package's extra time is Python around the search (reduced costs written into the
graph, the `SolveResult` turned into columns one `to_arrays()` call each, `PricingResult` building). The bindings'
pricer keeps that in C++. One round only: the bindings' forward (1.28, slower than native's 0.66 and its own
backward) looks like a warm-up or order effect; the baseline (L0.3) takes 3 rounds.

### 2.1 The fix (`D-536`)

Python's work per iteration grows with pricers and stages, never with columns, arcs or paths.

| step | today | after |
|---|---|---|
| search result | `_to_pricing_result` reads `searched.solutions`: one Python object per solution, a loop on `.cost` | the `SolveResult` stays in C++, `.solutions` never read |
| to columns | `MasterProblem.add_columns`: `to_arrays()` per column, list appends, `np.concatenate`, a `MasterColumn` each (`master_problem.py:255-292`) | **one binding call** (name: `D-12`): threshold filter, repeated rows merged, best reduced cost, proof (no mapping, `D-537`; the convexity 1 by the loop, `D-538`); returns numpy CSR `costs`, `starts`, `row_indices`, `values` and paths `path_starts`, `arc_ids` |
| pricer result, store | lists of `Solution` | the arrays as is (`D-523`, `D-528`), appended to growing numpy arrays |
| master | highspy per batch; gurobipy one `gp.Column` per column | highspy `addCols` once; gurobipy one call if it has one (to check), else its loop is the only one left |
| the result | `MasterColumn` objects | Python objects only for the used columns, at the end |

Already written up as #122's candidates 1 and 6; #122 judged them not worth it on runs with few columns (`D-140`),
the replay says otherwise. A cap on the columns kept (best N, in the same call) is a later feature, not this fix.

## 3. Branches

| what | where |
|---|---|
| the old stack, everything dropped | its 19 branches, untouched, plus `simplification.md` §5.1's backups (the user's go) |
| the benchmark line (`D-532`, `D-602`) | `feature/column-generation-replay` (#137) as is; never on `main`: rethought on a branch or repository of our own |
| the new stack | from `main`, one PR per layer (`D-526`); each layer **ports** from the old stack what it keeps: nothing is "removed", it is not brought over |
| the plan | `feature/column-generation`, the plan block on the new stack's head once it exists (`D-370`) |

## 4. The row mapping (`Q-107`)

Today a graph's arcs carry **master row indices** (`Solution.column` rows are the model's rows); `GraphPricer.price`
writes `cost - sum(duals[rows])` into the graph; the convexity row is apart, its 1 added by the loop
(`master_problem.py:231`).

| option | how | for | against |
|---|---|---|---|
| A. identity (today) | the graph's rows are numbered as the model's | nothing to learn, no copy | the graph built in the model's order; pricers share one numbering |
| B. per-pricer index array | `add_pricer(pricer, rows=master_rows, convexity_row=k)`: pricer row `r` is master row `master_rows[r]`; duals gathered `duals[master_rows]` (one numpy gather per call), columns mapped inside L0.5's batch call | graph and model built apart; each vehicle type local rows; cheap | one more argument |
| C. names | rows matched by name | readable | slow, solver-specific |

Proposal (2026-12-04, revised): **A only for now.** Nothing needs B today: a user whose model has other rows first
writes `offset + i` when building the arcs, and several pricers share the model's numbering. B can be added later as
an optional `master_rows` argument without breaking anyone; its cost would be a few ms per large batch.

## 5. Tasks

Status: `-` todo, `~` in progress, `x` done. Sizes: S < 200 lines changed, M < 1 k, L more. How each task is
built (files, commits, tests): `implementation.md`, one layer at a time.

### L0. Prerequisites (first PR from `main`)

| # | task | size | status |
|---|---|---|---|
| L0.1 | Backups of `simplification.md` §5.1 pushed: stack `0f66c914`, plans `03f13bcab`, pricing schedule `c3215efbb` (2026-12-06) | S | x |
| L0.2 | The new branch from `main`: `feature/column-generation-v2` (`D-563`), pushed at `main`'s `bdff154d` (2026-12-06) | S | x |
| L0.3 | **Speed baseline on the old stack**, while it runs: the replay of §2, 3 rounds, on C101_25 and R201_25 (+ heuristic pricing on C101_25's 56 iterations); the dual files saved under `benchmark-results/colgen/` for later | S | x |
| L0.4 | **Profile the package's replay** (buckets and forward): the share of reduced costs, column conversion, result building | S | x |
| L0.5 | One binding call, `SolveResult.column_arrays(threshold) -> ColumnArrays` (`D-536`, `D-562`), node ids kept (`D-566`), a constructor from numpy arrays, no copy into numpy: PR #143 | M | x |
| L0.6 | Any other binding the profile asks for: none (`update_reduced_costs` 0.001 s per 14 calls) | - | x |
| L0.7 | The core and binding changes the package needs, ported (`solution.hpp`, `solve_result.hpp`, `graph.py`; `active_call.hpp` with L5): PR #143 | M | x |
| L0.8 | A small timing script that outlives the benchmark (`Q-106`'s check): **moved to L5.2** (`implementation.md` L0: neither the package nor the C++ example's bindings exist on the new stack before L2, L5). **Merged into L5.2 (`D-600`)** | S | x |
| L0.9 | **The precise measurement (the user, 2026-12-06):** on the prototype (`test/column-generation-column-arrays`), the home server; per run master (LP solves), search (the engine's `graph.solve`), column add and **overhead** (total minus master minus search), in total, per iteration and per 1,000 columns, package against C++ bindings (native as reference); C101, R201, RC201 at 25, 50, 100; (a) forward exact ng 8, (b) a heuristic stage then buckets without half-way; 5 rounds, median and spread, 30 min limit. Decides `Q-106`'s rule, stated on the overhead; repeated at L1.8 and L5.2 by L0.8's script. IDs for its chat: `D-570`+, `Q-140`+, `F-250`+. **2026-12-06:** timers in every layer (`99bf42d50` on the prototype, local), plan, analysis and trial done (`speed-measurement.md`); the first server run ran out of memory (buckets without half-way on the full graph, `F-254`): both pricings on ng 8, the buckets with a half-way point (`D-570`), the exact stages capped at 1,000 columns per round and forward without R201 and RC201 at 100 (`D-571`, proposed); **2026-12-07:** the server run done, 240 rounds (`speed-measurement.md` §7): the package's extra time 0.64-1.16 ms per iteration (`F-258`-`F-262`); `Q-106`'s threshold proposed (`D-572`); the same on the code before the column arrays, and both at 10,000 columns per call (`speed-many.toml`, §9): the per-column cost gone, the fixed per-iteration cost unchanged (`F-264`-`F-267`) ; the rule accepted 2026-12-08 (`D-572`) | M | x |

### L1. The package, moved and cut (`D-567`; commits in `implementation.md` §3)

| # | task | size | status |
|---|---|---|---|
| L1.0 | The move: the 19 package files and 12 test files as on the old stack, `pyproject.toml`'s parts | L (moved, reviewed before) | x (`b9086e610`, PR #144) |
| L1.10 | One deletion commit per dropped feature: registry, self-test to the tests, debug checks, the bound, the initialization, `on_converged`, tolerance classes (one float), relaxation params, used columns, the master's rows and options, pricing changes | M | x (to `5f12228d4`) |
| L1.7 | The row mapping: none for now (`D-537`) | - | x |

### L2. The contracts and the loop, rewritten (`D-567`; `implementation.md` §4)

| # | task | size | status |
|---|---|---|---|
| L2.1 | Review the open layer-2 proposals (IDs here `D-550`+, `Q-130`+): tolerances `D-550`, statuses `D-551`, `on_iteration` `D-552`, the result `D-553`, `cg.columns` `D-554`, the master's handling `D-556`, starting columns `D-558`, the integer solve `D-559`, `D-560`; statistics `D-561` | - | x |
| L1.1 | `MasterSolver`: 3 required, the rest optional (`D-527`); `row_bounds` out with the bound (`D-534`) | M | x (PR #144, L2 commit 1) |
| L1.2 | `HighspyMasterSolver`, `GurobipyMasterSolver` cut to it; one `addCols` call per batch, int64 cast once; ids in a numpy array, no dict; gurobipy's `addVar` loop the documented exception (F-234) | M | x (PR #144, L2 commit 2, 3) |
| L1.3 | The model taken as is (`D-531`) | S | x (PR #144, L2 commit 8) |
| L1.4 | `Pricer`, `PricingResult` (`D-528`, `D-562`): `proved`, `columns` a `ColumnArrays` for every pricer (a constructor from numpy arrays for Python pricers) | S | x (PR #144, L2 commit 4, 5) |
| L1.5 | `GraphPricer`, `PricingStage`, callable stages (`D-529`), on L0.5's call; `.solutions` never read (F-233) | M | x (PR #144, L2 commit 4, 6) |
| L1.6 | The column store, numpy arrays (`D-523`); `cg.columns` built when read, node ids from the arrays (`D-566`) | M | x (PR #144, L2 commit 4, 7) |
| L1.9 | The convexity row: kept, optional, its dual as the threshold and the 1 added in numpy by the loop (`D-538`) | S | x (PR #144, L2 commit 4, 7) |
| L2.2 | `ColumnGeneration(model, params)`, `add_pricer`, `run()` and `run()` again; starting columns are the user's own variables (`D-558`) | M | x (PR #144, L2 commit 7) |
| L2.3 | `on_iteration(info) -> bool` (`D-552`), statistics without switches (`D-525`, `D-561`), the log (`log_frequency`) | M | x (PR #144, L2 commit 9, 10) |
| L2.4 | The result: status, `objective` (when the master has it), iterations, statistics (`D-553`); `cg.columns` (`D-554`); `run(solve_integer=True)` when the master has it, `integer_status`, `integer_objective` (`D-559`, `D-560`) | S | x (PR #144, L2 commit 11) |
| L2.5 | The package's per-iteration Python cost measured (statistics off and on), C201_50. **Merged into L5.2 (`D-600`); no switch to toggle (`D-601`)** | S | x |
| L2.6 | The master's handling (`Q-130`): decided, `D-556` | - | x |
| L1.8 | L0.8 again: the package's pricing within the rule of `Q-106` on the replay. **Merged into L5.2 (`D-600`)** | S | x |

The L1.x ids above keep their old numbers, now in L2.

### L3. Features

| # | task | size | status |
|---|---|---|---|
| L3.1 | Several pricers: dropped (`D-576`): `add_pricer` once per pricer already, tested; an example of it comes with the examples | - | x |
| L3.2 | Stabilization as a plug, none provided (`T-2.4`, `D-564`): the `stabilization` callable, `StabilizationContext`, the mispricing retry, the proof at the LP's duals, the 10-mispricing fallback, the docs' Neame example and its test. **2026-12-08:** designed in `stabilization.md`, decided as recommended (`D-580`-`D-588`), commits in `implementation.md` §5. **Code from 2026-12-08** on `feature/column-generation-v2-stabilization` (from `026e175b4`): head `5133ac20e`, PR #150 (draft) | S | x (PR #150) |
| L3.3 | The column pool (`T-2.2`): parked, with column removal (`D-539`) | - | x |

### L4. Docs and the example

| # | task | size | status |
|---|---|---|---|
| L4.1 | The Python VRP example, simplest: a highspy model with its rows and slacks, a graph, `ColumnGeneration(model)`, `add_pricer`, `run()`, print (`examples/python/vrp/column_generation.py`, 180 lines today). **Shaped 2026-12-08: `D-603`, layout `D-604`.** Code from 2026-12-08 on `feature/column-generation-v2-examples` (from #150's `0552f58ef`, `D-611`), `implementation.md` §6: commits `0810e603d`, `d5a4c2d90`, `3bf8f0474`; checked by hand by the user; pushed, PR #152 (draft, into #150's branch; text `examples-pr.md`) | S | x (PR #152; review fixes `D-616`) |
| L4.2 | Vehicle types as the several-pricers example. **Shaped 2026-12-08: `D-605`** (after L4.1, before L5); its own branch and PR on L4.1's (`D-612`); shaped `D-613`, `D-614`, `implementation.md` §7; PR #153 (draft, on #152; text `vehicle-types-pr.md`) | S | x (PR #153; review fixes `D-616`) |
| L4.3 | The docs (`D-576`): the package's section of `docs/advanced/column-generation.md` and its API entry in #144, the hand-written loop kept as "Your own loop"; each later feature PR brings its own docs; the docs test and the rest in L4 (`D-606`), their own PR after L4.2 (`D-612`), shaped `D-615`, `implementation.md` §8; PR #154 (draft, on #153; text `docs-pr.md`) | M | x (PR #154; review fixes `D-616`) |

### L5. The C++ example and the speed gate (`D-533`)

| # | task | size | status |
|---|---|---|---|
| L5.1 | The C++ example and its bindings ported, minus the dropped features (bound, initialization, big-M, debug checks), low review. **Not done (`D-607`): stays on the old stack, the benchmark's reference** | L | x |
| L5.2 | The speed gate, the one speed check (`D-600`, folds L0.8, L1.8, L2.5): the rule `D-572`; **the new package against the old one, by the runner of `D-608`** (its own repository, after L4.1); when met, the C++ example leaves the stack for a side branch | S | - |

### L6. Merge

| # | task | size | status |
|---|---|---|---|
| L6.1 | Each layer a PR (or a few), on the previous one, review and merge order the user's; the stack merged into v2, v2 into `main` (`D-609`) | - | - |
| L6.2 | The old PRs closed (`D-576`, 2026-12-07): #61-#80, #88, #97-#99, #114, #124, #125, #127, #128, #131, #132, #137, branches kept; the benchmark ported later only if still needed after the speed gate | S | x |

## 6. After the merge: candidates (the user, 2026-12-08)

To review one by one once v2 is on `main`; nothing here is decided.

| candidate | state today | note |
|---|---|---|
| The column pool | parked (`D-539`); `main` has the C++ `SolutionPool` and `pricing_pool.py` (`PricingPool`, filtered, shared), used by no loop (`F-04`) | they take `Solution` objects (only `add_from_lp_arrays` takes arrays); removal adds a 4th master method (`D-527`); an example with the pool closes `F-04` |
| Debug checks (`T-2.7`) | dropped "for now" (`D-530`), on the old stack | reduced costs recomputed, dual signs |
| The pricing schedule, budget, parallel (`T-2.1`, `T-2.9`-`T-2.15`) | parked (`D-516`), branch kept | doable with a stage of one's own |
| The Lagrangian bound and its stops | dropped (`D-534`) | maybe a docs recipe on `on_iteration` and `PricerInfo` |
| The horizon-limited stage (`T-2.8`) | an idea | |
| The theory pages (#60, `T-1.8`) | out of date with the package | |
| The header install and `rcspp::rcspp` | on the old stack (`c1f68d0cc`) | a small PR to `main` of its own (`D-607`) |
| `main`'s `examples/cpp` | left alone (`D-607`) | its old CG and benchmark mains; cleaned or replaced later |
| A C++ layer from the Python package | `D-607` | written fast, maybe first on a branch for speed |
| Callbacks overriding master methods (`Q-141`) | waiting for the colleagues' case | |

## 7. Open questions

| ID | question | proposal |
|---|---|---|
| Q-106 | "Clearly as fast": the rule to drop the C++ example | → `D-572`, accepted 2026-12-08. Was: the overhead (total minus LP solves minus search) per iteration, package against C++ bindings, plus whole runs; proposed by L0.9: at most 2 ms per iteration and 5 ms per 1,000 columns of extra time (`D-572`, `speed-measurement.md` §8); the threshold set from L0.9's numbers (the user, 2026-12-06: a small share of a long run can still hide a large overhead gap) |
| Q-107 | The row mapping | → `D-537`: identity only for now |
| Q-108 | The new branch's name (`D-12`) | → `D-563` |
| Q-130 | The master's handling | → `D-556` (and `D-555`, the minimal integer solve) |
| Q-110 | The convexity row | → `D-538`: kept, `convexity_row=k` |
| Q-131 | Starting columns as `(cost, rows)` | → `D-558`: no `add_columns`, the user's own variables |
| Q-132 | `run(solve_integer=True)`'s details | → `D-560` |
| Q-140 | The speed measurement's choices: the C++ layers' master, the bucket setup | → `D-570` |
| Q-109 | The column pool | → `D-539`: parked, with column removal |
| Q-141 | Callbacks overriding a provided master solver's methods (`solve`, `objective`...), the colleagues' wish (2026-12-07) | not now (`implementation.md` §4): subclassing does it and keeps `super()`; keyword arguments of the constructors later if a case needs them; waiting for the colleagues' case |
