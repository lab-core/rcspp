# feat(column-generation): statistics that split the LP solves from the column adds and give the search time of a run

<!-- markdownlint-disable MD013 -->

## Summary

`Statistics` of a column generation run gives `master_seconds` for the LP solves and the column adds together, `pricing_seconds` for the pricer calls, and no search time for the run; the search of each stage is only reachable through the `on_iteration` hook (`PricerInfo.stages`). That is not enough to tell how much of a run the loop itself costs (the total minus the LP solves minus the search), and the older `MasterProblem`-based API did give it: its statistics have `relaxation_seconds`, `column_add_seconds`, `pricing_seconds` (calls and adds) and `search_seconds`. A script that reads the statistics of both versions of the library has to guess, or leave the figure empty for the new one.

## What exists

- `MasterProblem` API: `total_seconds`, `relaxation_seconds`, `pricing_seconds` (with the column adds), `search_seconds`, `column_add_seconds`.
- `ColumnGeneration(model, params)`: `total_seconds`, `master_seconds` (LP solves and column adds), `pricing_seconds` (the calls alone), `integer_seconds`, `generated_columns`, `mispricings`.
- `total_seconds` includes the integer solve in the new API. On R201_25 with `solve_integer=True`: 0.3716 s against 0.3719 s measured around `run()`, then 0.3476 s against 0.3481 s.

## Proposal

1. `master_seconds` counts the LP solves alone, and a new `column_add_seconds` counts the column adds (two clock reads per add). If `master_seconds` must keep its meaning, keep it and add `column_add_seconds` beside it.
2. A new run-level `search_seconds`, the sum of the stages' search time, available without an `on_iteration` hook.
3. `total_seconds` leaves the integer solve out (it is in `integer_seconds`), or its docstring says it includes it.

## Target

The loop's own cost (`total_seconds - master_seconds - search_seconds`) can be read from the statistics alone, with the same names and meanings as the older API where they exist. LP values, iterations and columns are unchanged.

---

🤖 Generated with [Claude Code](https://claude.com/claude-code)
