<!-- markdownlint-disable -->
<!-- The PR description, paste-ready: the first line is the title, the rest the body. -->

feat(column_generation): a pricing schedule, how each pricing call runs

# A pricing schedule for column generation

Until now, a graph pricer ran its stages one after another and stopped at the first that found a column. That is one way of pricing among many: run every heuristic and keep the columns of all of them, give each search its own time or column cap, keep only distinct columns, call a pricer of one's own. This PR makes that choice a component: a pricing schedule, a frozen tree of elements that says how each pricing call runs. The default schedule calls the pricer as before, so existing code and benchmark files run unchanged, with the same columns and the same iterations.

This is the core of the schedule (`T-2.1`, PR 1 of 6). Growing limits, parallel elements, gates on the run's state and several pricers per round come in the next PRs.

Base: `feature/column-generation-replay` (#137).

## How it is used

```python
from rcspp.column_generation import (
    ColumnGeneration, ColumnGenerationParams, Deduplicated, PricingLimits, PricingSearch, PricingSequence, explain,
)

schedule = PricingSequence(
    PricingSearch("tabu", tabu_params, limits=PricingLimits(seconds=1.0, columns=20)),
    PricingSearch("simple"),
    merge=[Deduplicated()],
)
loop = ColumnGeneration(master, ColumnGenerationParams(pricing_schedule=schedule))
explain(loop)[0].exactness  # Exactness.Guaranteed: an exact search nothing can cut ends every call that finds nothing
result = loop.run()
```

In the benchmark (the package layer):

```toml
[pricing.tabu-then-exact]
schedule = "main"

[pricing.tabu-then-exact.elements.main]
type = "sequence"
children = ["tabu", "exact"]
merge = [{ type = "deduplicated" }]

[pricing.tabu-then-exact.elements.tabu]
type = "search"
algorithm = "tabu"
params = { max_iterations = 20 }
limits = { seconds = 1, columns = 20 }

[pricing.tabu-then-exact.elements.exact]
type = "search"
algorithm = "simple"
```

## What changes

**Names and statuses** (commits 1, 2)

- `PricingStage` is renamed `PricingSearch`, `Search` `SearchFunction`, `PricingStageInfo` `PricingSearchInfo`, with no alias (the package is unreleased). The C++ example keeps its names until it gets the schedule.
- A search stopped by its time limit ends `PricingStatus.TimeLimit`, by its column limit `ColumnLimit`; `SolverLimit` is left for the engine's other limits. The C++ layers still answer `SolverLimit` for both, which `analysis.py`'s comparisons across layers show.

**The elements** (commit 3, `pricing_schedule.py`, `pricing_rules.py`)

- `PricingSearch`: a leaf, one search of the graph pricer's graph. `PricingDelegate`: a leaf, the pricer's own `price()`; the default schedule. `PricingSequence(first, *rest, stop=, merge=)`: runs its children one after another, on the same duals.
- Stop rules: `FoundColumns(children=n)` (the default, `n = 1`), `WaitForAll()`. Merge rules, applied in order: `KeepAll()` (the default), `Deduplicated()` (one column per path).
- `PricingLimits(seconds, columns)` on every element; `columns` on leaves only (a leaf keeps its cheapest columns). Every element checks its arguments when built; the tree is frozen and can be shared between pricers.

**The runner** (commits 4, 5, `pricing_runner.py`, private)

- Built once per pricer. It caps each element's limits by what its parent has left, stops a sequence on a proof, on its time or on its stop rule, merges the children's columns, and answers with the last child's status and the children's best bound. Each search's details carry its `path` in the tree (`sequence[1].search`).
- `GraphPricer.price` runs its stages through the same runner, as `PricingSequence(*stages)`: one code path.
- The loop runs `ColumnGenerationParams.pricing_schedule` (default `PricingDelegate()`) for every pricer; a schedule a pricer cannot run (an unknown algorithm on its graph) fails when `ColumnGeneration` is built. The proof is unchanged: only an exact search that finished and found nothing proves.
- Checked against the loop before the schedule (the package layer, highspy; C101_25, R201_25, C101_50, R101_50, RC101_50; exact and tabu-first pricing; 5 alternating repeats): the same iterations, columns and objective everywhere. Median times within -9 % to +10 %, inside the repeats' own spread (about 15 %); the runner costs about 5 µs per call.

**The checks** (commit 6, `pricing_checks.py`, `pricing_parameters.py`)

- When `ColumnGeneration` is built, each pricer's schedule is checked with its pricer. `explain(loop)` gives one report per pricer: `Exactness.Guaranteed`, `NotGuaranteed` (heuristic searches only, or a seconds limit that can cut the exact search) or `Unknown` (it depends on a pricer or a stop rule of one's own), with the reasons by path.
- The loop warns (`PricingScheduleWarning`) on `NotGuaranteed`, and on what looks like a mistake: a sequence of one child, a child's seconds limit above its parent's, a graph pricer's own stages that no delegate runs. **A run with heuristic searches only now warns when built**; it still runs.
- `parameters(schedule)` lists the schedule's numbers and choices for a tuner, keyed `path.field` (limits, a search's algorithm and `AlgorithmParams` fields, the rules' fields); `with_parameters(schedule, values)` returns a new schedule, rebuilt through the constructors.

**Plain tables** (commit 7, `pricing_tables.py`)

- `schedule_from_tables(elements, root)` reads a schedule from one table per element, by name, as a TOML or JSON file holds them; errors name the element (unknown type, key or name, a cycle, an element the root never reaches, a refused value). `schedule_to_tables(schedule)` writes the same form back.
- Stop and merge rules have names in the registry: `register_stop_rule`, `register_merge_rule`, `make_stop_rule`, `make_merge_rule`, `stop_rule_names`, `merge_rule_names`.

**The benchmark** (commit 8)

- `[pricing]` takes `stages` or `schedule` + `elements`; over another place's pricing, one form replaces the other, and both in one place are refused. A schedule's tabu and greedy searches are checked as stages are. The C++ layers, and a replay, refuse a schedule for now.
- Each stage's iteration record gains `path` (null on the C++ layers).
- `OPTIONS.md`: "A pricing schedule".

**A test fix** (`test(benchmark)`): the run's log test read the C++ example's `std::cout` through `capfd`, which missed it when the library had first written before the test; the runner now runs in a process of its own. It failed on the base too, alone or after the package layer's test.

**Docs** (commit 9): "A pricing schedule" in `docs/advanced/column-generation.md`, its example run by the docs test; `CHANGELOG.md`.

## Tests

- **The package:** `test_column_generation_pricing_runner.py` (17 tests: limits, stops, merges, bounds, paths, the cheapest columns), `test_column_generation_pricing_checks.py` (14: exactness, warnings, the loop's warning, `explain`, `parameters`, `with_parameters`), `test_column_generation_pricing_tables.py` (29: reading, refusals, writing, round trips, shared elements, rules of one's own), and the loop's and the graph pricer's tests for the schedule. The column generation tests: 463 passed; two Gurobi tests need `scipy`, missing on this machine.
- **The benchmark:** 10 option tests (forms, names, matrices, dotted keys, run files, refusals), a runner test (a schedule of tabu then simple gives the same run as the same two stages, and records both paths), the records' `path`. Both all-features files run two schedules on the package, and their test checks that every recorded stage names its leaf. The benchmark's full suite passes on the branch's head, rebased on #137: 752 passed, 1 skipped (the `cpp-native` Gurobi master, no licence on this machine), in 16 min 44 s. A replay refuses a schedule (a replay calls the graph pricer with its stages); a test covers it.
- The VRP examples' tests pass with `PricingScheduleWarning` as an error: no example warns.
- pre-commit and Pyright are clean on the changed files.

## Not in this PR

- **Limits that grow** (`T-2.10`): they will join `PricingLimits` as a `Growth` sub-object, with run totals in `run_limits`, rather than a separate budget element.
- **Parallel elements, gates on the run's state, several pricers per round, a label cap in the engine:** the next PRs.
- **The C++ layers** run no schedule yet; they refuse one by name, and their statuses stay `SolverLimit`.
- **`BucketAlgorithmParams`** has no plain table and no tuner parameters yet; a search with buckets is written in code or as a benchmark stage.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
