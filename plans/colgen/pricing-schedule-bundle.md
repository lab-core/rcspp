# Pricing schedule: step 6, the bundle (`T-2.1`)

Proposed 2026-12-01; **decided the same day (`D-472`-`D-478`)**. Steps 1-5: `pricing-schedule-steps.md`
(`D-460`-`D-471`). The text below keeps its "proposed" wording; the decisions are in `decisions.md`.

## 6.1 The API in one place (the package)

Flat imports from `rcspp.column_generation`, set A names (`D-460`), full words (`D-12`).

| group | names |
|---|---|
| elements | `PricingSearch`, `PricingDelegate` (`Q-89`), `PricingSequence`, `PricingParallel`, `PricingBudget`, `PricingWhile`; base `PricingElement` |
| limits | `PricingLimits(seconds, labels, columns)` |
| stop rules (one protocol for sequences, parallels and the round) | `FoundColumns(children=n)`, `WaitForAll()`, `ColumnsAtLeast(n)` |
| merge rules | `KeepAll()`, `Deduplicated()`, `BestPerChild(k)`, `BestOverall(k)`, `Filtered(predicate)` |
| conditions | `IterationsBelow`, `RunSecondsBelow`, `AbsoluteGapAbove`, `RelativeGapAbove`, `ObjectiveImproving`, `ColumnsLastIterationAbove`, `EveryNthIteration`, `AllOf`, `AnyOf`, `Not` |
| the round | `PricerRound(order, stop, threads, stop_early_while)`; orders `FixedOrder`, `RotatingOrder`, `BySuccess` |
| statuses | `PricingStatus` + `TimeLimit`, `LabelLimit`, `ColumnLimit`, `Stopped`, `Skipped`; `ColumnGenerationStatus.PricingBudgetLimit` |
| entry | `ColumnGeneration(..., pricing_schedule=None, pricing_schedules=None, pricer_round=None)`; `add_pricer(pricer, name=None)` |
| visitors | `explain(column_generation)`: validation, exactness per pricer, reproducibility; `parameters(element)`, `with_parameters(element, values)` |
| one's own | `register_stop_rule`, `register_merge_rule`, `register_condition`, `register_order` (`registry.py`, `D-274`) |

- **One stop protocol** (new): the parallel's, the sequence's and the round's stop rules all read "the outcomes so
  far"; `WaitForAll` is one class, `ColumnsAtLeast` also works in a parallel.
- **`GraphPricer(stages=[...])` stays, as a shorthand:** its `price()` runs `PricingSequence` of those searches;
  `PricingStage` is renamed `PricingSearch` (the package is unreleased: no alias). Today's examples and TOML files
  keep working; the delegate leaf (the default schedule) runs them.
- The tree is frozen; the runner (private) holds the state per pricer and position (`D-461`, `D-467`).

## 6.2 The TOML format

Tables cannot nest freely in TOML 1.0 (`tomllib`: inline tables on one line), so a deep tree inline is unreadable.
**Proposed: named elements, referenced by name.**

```toml
[runs.pricing]
schedule = "main"                    # the default for every pricer
schedules = { truck = "truck_main" } # overrides, by pricer name or index
round = { order = { type = "rotating" }, stop = { type = "columns_at_least", columns = 50 } }

[runs.pricing.elements.main]
type = "sequence"
children = ["tabu", "exact_budget"]

[runs.pricing.elements.tabu]
type = "search"
algorithm = "tabu"
params = { max_iterations = 50 }

[runs.pricing.elements.exact_budget]
type = "budget"
child = "exact"
start = { labels = 1_000_000 }
growth = 10

[runs.pricing.elements.exact]
type = "search"
algorithm = "simple"
```

- One table per element, multi-line; rules and conditions stay inline (shallow).
- Read through the constructors (`D-456`, parse, don't validate): unknown names, cycles and unused elements fail
  while read, with the element's name.
- `stages = [...]` stays valid as the shorthand (a sequence of searches); `stages` and `schedule` together refused.
- Type names: the class without `Pricing`, snake_case (`search`, `delegate`, `sequence`, `parallel`, `budget`,
  `while`); rules by their registered names.
- Python writes the same form back (`to_toml`), naming elements by path when the user gave none (`main.children.1`).

## 6.3 The tuner's view (`T-1.37`, `D-451`)

- The schedule offers: `parameters(element)` → a flat dict, keys `element_name.field` (`exact_budget.growth`,
  `exact_budget.start.labels`), each with its kind (number, integer, category); `with_parameters` returns a new tree.
- The tuner does not edit tree shapes: the user gives a few named shapes (a category), each with its own knobs
  (conditional parameters, which irace, SMAC3 and Optuna handle).
- Ranges (`growth` in [2, 20], log scale) belong to `T-1.37`'s input file, not to the schedule.
- Tuned runs must reproduce: the reproducibility visitor refuses seconds limits and unordered parallels there; label
  limits instead. The objective: time to a proven LP; unproven and failed runs penalized.

## 6.4 The three layers (`D-308`, `Q-82`; the C++ subset below superseded by `D-480`)

| layer | gets |
|---|---|
| package | everything above |
| C++ example layer (`pricing_strategy.hpp` has stages today) | **proposed subset:** search, sequence, budget (restart, per-call and run total), the round (fixed and rotating order, `ColumnsAtLeast`), one thread; no parallel, gates, conditions, merge rules or visitors beyond an exactness warning |
| benchmark | the three runners read the same TOML; `cpp-bindings` and `cpp-native` refuse an element outside the subset by name, so a comparison runs on the shared subset |

Why a subset: the C++ layer is an example to copy (`D-142`); the budget is what its users hit (#49 came from
`examples/cpp/vrp/pricing_budget.hpp`); parallel in C++ needs pools and the stop flag for little teaching value.

## 6.5 Statistics (`T-2.5`)

Per iteration and pricer: the leaves run (by path), each status, a budget's attempts and limits, skipped leaves; per
iteration: the pricers the round did not run. Switched with the existing `pricing` group.

## 6.6 Tasks and PRs (`D-454`, `Q-88`)

On our stack, each PR on the previous one; each feature adds itself to the all-features tests (`D-372`).

| PR | contents | task |
|---|---|---|
| E | engine on `main`: label cap (E1), stop flag (E2), bindings | `T-2.9` (`Q-85`) |
| 1 | the core: search, delegate, sequence, limits, the split statuses, the runner, the default schedule = today, `stages` shorthand, validation and exactness visitors, TOML named elements, the benchmark's package layer | `T-2.1` |
| 2 | the budget: restart, run totals, `PricingBudgetLimit` | `T-2.10` |
| 3 | gates and conditions: `PricingWhile`, `PricingRunState` | `T-2.11` |
| 4 | several pricers: names, per-pricer schedules, `PricerRound`, the budget's flag | `T-2.12` |
| 5 | parallel: pools, clones, merges, `ordered`, the reproducibility visitor; racing stops need E | `T-2.13` |
| 6 | the C++ example layer's subset and its two runners | `T-2.14` |

- Order: the budget first after the core (#49's real failure), parallel last (largest, needs E).
- The tuner's `parameters` visitor: in PR 1 (small), used by `T-1.37`.
- Follow-ups once pamun1's stacks merge (no API change): kept solvers (#120), `mode="resume"` (E3), #83's proof,
  #85/#86's searches as leaf kinds.
- Each PR: the default schedule costs nothing measurable against today's loop (checked on the benchmark).

## 6.7 PR 1's commits (decided 2026-12-01, `D-479`)

Branch `feature/column-generation-pricing-schedule` from #132's head `97ec7a7e3`, in `../rcspp-dev`; a sibling of
the replay branch (`T-1.26`): the second to finish rebases onto the other (`D-373`). Tests in every commit.

| # | commit | contents |
|---|---|---|
| 1 | `refactor(column_generation): a pricing stage is a pricing search` | `PricingStage` → `PricingSearch`, `Search` → `SearchFunction`, `PricingStageInfo` → `PricingSearchInfo`; runners, tests, docs, examples; no behavior change |
| 2 | `feat(column_generation): time and column limits told apart from other limits` | `PricingStatus.TimeLimit` (engine `Timeout`), `ColumnLimit` (`MaxSolutions`); `SolverLimit` for the rest; records and statistics |
| 3 | `feat(column_generation): the pricing schedule's elements` | `PricingElement`, `PricingSearch` with `limits`, `PricingDelegate`, `PricingSequence(first, *rest, stop, merge)`, `PricingLimits(seconds, columns)`, `FoundColumns`, `WaitForAll`, `KeepAll`, `Deduplicated`; frozen, checked in the constructors; nothing runs yet |
| 4 | `feat(column_generation): a pricing schedule runs for one pricer` | the private runner: limits capped by the parent's remainder, one answer per element, search details with the leaf's path; `GraphPricer.price` runs `PricingSequence(stages)` through it (same columns, statuses, details) |
| 5 | `feat(column_generation): the loop prices through a schedule` | `ColumnGenerationParams.pricing_schedule` (default `PricingDelegate()`), the loop runs it per pricer; the proof unchanged; the default checked against today's loop on the benchmark (time and iterations) |
| 6 | `feat(column_generation): checks on a pricing schedule` | validation and exactness visitors, `explain`, the warning on `NotGuaranteed`; `parameters`, `with_parameters` |
| 7 | `feat(column_generation): pricing schedules to and from plain tables` | named elements (`D-473`), `register_stop_rule`, `register_merge_rule`; round trip tested |
| 8 | `feat(benchmark): a pricing schedule in a run's options` | `[runs.pricing] schedule` and `elements`, beside `stages`; the package runner; the C++ runners refuse it by name until `T-2.14`; `OPTIONS.md`; the all-features runs (`D-372`) |
| 9 | `docs(column_generation): the pricing schedule` | the package's docs page; the docs test |

Points decided with the list (`D-479`):

- `pricing_schedule` goes in `ColumnGenerationParams`, beside `tolerances` and `initialization` (components by
  object), not as a `ColumnGeneration` argument as `D-469` wrote; `pricing_schedules` (per pricer) comes with
  `T-2.12`.
- `labels` in `PricingLimits` comes with PR E (the engine cap); PR 1 has seconds and columns. Adding a field later
  changes no API.
- Records keep `stage` (the C++ layers fill it, cross-layer comparisons read it) and add `path` (the leaf in the tree).
- Merge rules in PR 1: `KeepAll`, `Deduplicated`; `BestPerChild`, `BestOverall`, `Filtered` with parallel (PR 5).
- Until `T-2.14`, the C++ layers still answer `SolverLimit` where the package answers `TimeLimit`: the analysis tool's
  comparisons of statuses across layers show it.

As built (2026-12-01; rebased on the replay, #137 `c0da6420f`, the hashes below from before it: now 1 `0bbf54ecd`, 2
`6d370c52c`, 3 `d3cd417e6`, 4 `85aafe34e`, 5 `720e7e0d8`, 6 `1e8369b89`, 7 `8f017b58a`, the fix `71e7c63be`, 8
`f985e9650`, 9 `c3215efbb`; commit 1 renames the replay's `PricingStage` too, commit 8 keeps both sides of the
all-features files and refuses a schedule in a replay, `ReplayRefusedError`): 1 `069dce38e`, 2 `568604e99`, 3
`c60621065`, 4 `52cf00743`, 5 `fc18e5de3`, 6 `0aab8c8c0`, 7 `da6e043e4`, the log test's fix `310224626`, 8 `e9980f75e`;
9 in the working tree; each left for the user's review and commit (the user, 2026-12-01: code left uncommitted from then
on; no quoted annotations, `from __future__ import annotations` instead). 3: rules in `pricing_rules.py`, elements in
`pricing_schedule.py`, `PricingSearch`, `StageRequest` and `SearchFunction` moved there too (the runner needs them
without importing the graph pricer); `children` and `limits` are properties. 4: the runner in `pricing_runner.py`
(`ScheduleRunner`, private), built once per pricer, walks a tree of nodes (path, depth-first leaf index); the graph
pricer gives it a `SearchHost` (prepare, search, preprocess, cost index) and resolves each leaf once, by identity;
`PricingRequest.max_columns` and `StageRequest.max_columns` (the engine's `max_solutions`), the runner keeping the
cheapest when a leaf or a pricer returns more; `PricingSearchInfo.path`; a sequence answers with its last child's status
and its children's best bound; a delegate's details pass through as its pricer gave them. 5: the loop keeps one runner
per pricer (rebuilt for a pricer added or replaced) and asks it for every call; `schedule_runner` in the graph pricer's
module resolves the schedule's searches on its graph, so a schedule a pricer cannot run fails when `ColumnGeneration` is
built; the proof read through the runner's `proves`. The default against commit 2 (the package layer, highspy, C101_25,
R201_25, C101_50, R101_50, RC101_50, exact and tabu-first, 5 alternating repeats): the same iterations, columns and
objective everywhere; median times within -9 % to +10 %, inside the repeats' own spread (about 15 %); the runner costs
about 5 µs per call. 6: `pricing_checks.py` (`Exactness` `Guaranteed`, `NotGuaranteed`, `Unknown`;
`PricingScheduleReport` per pricer with `ScheduleNote`s by path; warnings: a sequence of one child, a child's finite
seconds above its parent's, a graph pricer's own stages with no delegate to run them) and `pricing_parameters.py`
(`parameters` keyed `path.field`: limits, a search's `algorithm` and its `AlgorithmParams` fields, the rules' fields;
`BucketAlgorithmParams` shows none; `with_parameters` rebuilds through the constructors); `explain(column_generation)`
in the loop's module; the loop warns (`PricingScheduleWarning`) when built, on `NotGuaranteed` and on the mistakes,
`Unknown` (a pricer of one's own) silent; a delegate on a graph pricer reads its stages (`delegate.stages[0]`); the
shared path names in `element_name`, `child_path`. 7: `pricing_tables.py` (`D-481`): `schedule_from_tables(elements,
root)`, `schedule_to_tables(schedule, root)`; errors name the element (unknown type, key or name, cycle, an element the
root never reaches, a value its constructor refuses); `algorithm_name` moved to `pricing_schedule.py`, shared with
`parameters`; the rules' names in `registry.py`. 8 (`D-482`): `Pricing` with `stages` or `schedule` + `elements`,
`Pricing.under` for merging, `check_schedule` in `blocks.py`; the package runner passes the schedule as
`ColumnGenerationParams.pricing_schedule`, the graph pricer's stages left at its default; stage records' `path`;
`OPTIONS.md`'s "A pricing schedule"; its benchmark run: 623 passed, 2 fixed and run again (a message; a stage's path
left out of the cross-layer comparison). 9: the docs page's \"A pricing schedule\" (under \"Pricing\"): a runnable block
(a sequence, tabu capped then simple, `Deduplicated`; `explain`), the elements, the rules, the limits, the checks and
warnings, `parameters`, the tables; the docs test checks its printed `Exactness.Guaranteed`. Checks per commit: the
package's column generation tests (two Gurobi tests need `scipy`, missing from the venv: unrelated), the benchmark's
tests (613 passed; new modules need a CMake configure before the build copies them), pyright on the changed files.
`test_the_log_goes_to_the_runs_output[cpp-bindings]` failed on commit 6 as on 7 when run again (it passed in commit 6's
full run): the C++ example's log, written with `std::cout`, missed the test's `capfd`; fixed in a commit of its own
before 8, `310224626` (the user, 2026-12-01), the runner run in a process of its own, its output read. The C++ layer's
old names stay off the retired-names hook until `T-2.14` renames them.
