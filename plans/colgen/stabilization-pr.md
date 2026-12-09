<!-- markdownlint-disable -->
<!-- The PR description, as posted on #150: the first line is the title, the rest the body. -->

feat(column_generation): dual stabilization, the duals to price chosen by a callable

Dual stabilization for the column generation package, on top of #144. The loop accepts a function of the user's that chooses the duals to price before each round of pricing. No method is provided: Neame's smoothing takes a few lines, and the docs show it. Read it commit by commit: each one passes the tests on its own.

## What a user writes

```python
from rcspp.column_generation import ColumnGeneration, ColumnGenerationParams


def neame(alpha):
    def stabilization(context):
        # The run's first round, and after a few mispricings: the LP's own duals.
        if context.priced_duals is None or context.mispricings >= 3:
            return None

        return alpha * context.priced_duals + (1.0 - alpha) * context.lp_duals

    return stabilization


cg = ColumnGeneration(model, ColumnGenerationParams(stabilization=neame(0.5)))
```

The function gets a `StabilizationContext`: the iteration, the LP's duals and value, the mispricings so far at this iteration, the duals of the last round priced, and what each pricer did in that round. Its arrays are read-only and never change afterwards, so a function may keep one from round to round. With a stabilization, the loop copies the LP's duals once per LP solve, since a master solver may fill the same array at each solve; without one, nothing is copied. The function returns one dual per row (any array of integers or floats, which the loop copies and checks), or `None` for the LP's own duals.

## What the loop guarantees

- **Each pricer prices the duals returned**, with its threshold's convexity dual taken from them, since its reduced costs are computed there.
- **Only the columns that improve at the LP's duals are added.** The check is computed in numpy over the CSR arrays, from the costs the master pays, not from the pricer's reduced costs. When every column passes, the pricer's `ColumnArrays` goes to the master as it is.
- **A round that adds no column is a mispricing.** The LP is not solved again; the function is called again with the same LP and `mispricings` one higher.
- **Only a round at the LP's duals proves the LP optimal.** Those duals can come from `None`, from the same values, or from the fallback below. A proof at other duals is a proof about those, not about the LP's. A round at the LP's duals is not checked, so an unstabilized run behaves exactly as before.
- **The run always ends.** After 10 mispricings in a row, the loop prices the LP's duals itself and warns once per run on the package's logger. This limit is a constant, not an option: the function already decides when to return `None`, and a method needing more than 10 rounds should move toward the LP's duals faster.
- **An iteration is still an LP solve.** `max_iterations`, `on_iteration` and the log count LP solves. The hook sees each LP once, after its last round, with that round's pricers. A time limit reached during mispricings ends the run `TimeLimit`.

## New in the results

- `PricerInfo.proved`: whether the pricer's call proved that no column below its threshold is missing. It is useful on its own, for example to see why a run ends `NotProven`.
- `IterationInfo.mispricings` and `Statistics.mispricings`. The log shows them when there are some.
- A pricer gets its duals read-only, as the function does: one that wrote into them would change what the next round sees. A Python pricer that needs to change them copies them.
- `PricerInfo.new_columns` now counts the columns added, after the check, so the pricers' sum is still `IterationInfo.new_columns`.

## Commits

1. `e65097dfd` a pricer's proof in `PricerInfo`
2. `c02cee3d4` stabilization: `ColumnGenerationParams.stabilization`, `StabilizationContext` (its own module, exported), the rounds, the check, the fallback, the counts, the log, the loop's tests and the docs' "Stabilization" section
3. `7128e023d` the duals' checks out of the loop (`_check_duals`), to shorten `_iterate`
4. `4b869745e` Neame's smoothing in the docs, and why Wentges' needs the user's own numbers; an end-to-end test; the all-features test runs with it
5. `0b99ede88` the changelog
6. `2866f5ada` the duals a stabilization sees are the loop's own, whatever the master solver does with its array
7. `a0596567c` the pricers get the duals read-only, so that what they price is what the next stabilization sees
8. `4657ed279` tests: a partial drop keeps each column whole
9. `0484968ad` a column on its convexity row is refused before any drop, so a broken pricer is caught whatever the duals
10. `92140495a` tests: the statuses of a stabilized run and its last round
11. `5ed8ebd20` docs: a proof at stabilized duals in `PricingResult.proved`, the stabilization's time in `total_seconds`, the docs' example's import
12. `3a106e4f1` the stabilized check, plainer and lighter: a batch dropped whole costs no new arrays
13. `221ee5da2` the function's answer must be numbers: strings, booleans and complex numbers are refused

## Tests

- **The loop's tests** (scripted master solver and pricers) cover:
  - the threshold at the priced duals, with the convexity dual;
  - some columns dropped, and only the kept ones reaching `add_columns`, each with its own entries, arcs and nodes, whichever is dropped, judged by its cost;
  - a row out of range at a stabilized round refused by the master solver;
  - a column on its convexity row refused at a stabilized round, though it would be dropped;
  - columns without paths or without rows going through the check;
  - a mispricing without an LP solve, and the context counting up;
  - a proof at other duals not ending the run `Optimal`, a hook stopping such a round included (`Stopped`);
  - a pricer that never proves ending `NotProven` after the fallback;
  - the LP's duals returned by value making an exact round;
  - the fallback at 10 and its single warning;
  - the read-only context and the returned duals copied;
  - the context's duals kept when the master solver fills one array at each solve;
  - a pricer unable to write into its duals, with and without a stabilization;
  - the error messages, answers that are not numbers included, and integer duals accepted;
  - a second run starting the context afresh;
  - the time limit during mispricings;
  - the hook and the log once per LP solve, with the last round's pricers and every round's pricing time.
- **End to end**, on both master solvers: the docs' 3-customer example, one column per pricing call, gives `Optimal` and 37.5 with and without Neame's smoothing. The smoothed run counts its mispricings, and they match the hook's.
- **The all-features test** runs with `neame(0.5)`, so its two pricers share one vector of duals. The LP still matches every route enumerated.
- The whole Python suite passes locally on both master solvers. pre-commit and pyright are clean, and the loop module has 100% line coverage.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
