# Simplification, layer by layer

The review of each layer of `simplification.md` §5 (`D-526`), with the user, 2026-12-02 to 2026-12-04: what was
proposed, what was decided, what is left. Code facts checked on `97ec7a7e` (#132).

## Layer 1: the master solver

The colleagues' point (2026-12-03): a user can write the master for their own LP solver. Already possible today (a
`MasterSolver` subclass); the smaller interface makes it easier.

Where the loop calls each method today (`column_generation_loop.py`, `master_initialization.py`,
`master_problem.py`), and what it becomes:

| method | what for | after `D-527` |
|---|---|---|
| `add_columns(batch)` | every iteration's new columns, the convexity 1 already added | required |
| `solve_relaxation(params)` | every iteration's LP | required (the solve) |
| `duals()` | every iteration, to the pricers; a pricer's convexity dual sets its threshold | required |
| `objective()` | the LP value, the gap, the bound, the log | optional: without it no value, no bound, no gap stop |
| `primal(ids)` | the result's used columns, artificial columns left at the end | optional: without it no used columns |
| `row_bounds()` | the convexity row's K for the Lagrangian bound; the dual-sign check (the artificial start used it, gone with `D-530`) | optional: without it no early bound |
| `number_of_rows()` | checks only | out (the number of duals gives it) |
| `dual_tolerance()`, `largest_user_cost()`, `restore_user_model()` | the solver's own reduced-cost tolerance; the artificial cost's scale; undoing what the solves changed in the user's model | optional, defaults |
| `add_rows`, `capabilities` | the package creating rows (`max_paths`) | out (`D-521`) |
| `set_option`, `farkas` | options by name; a ray never used | out (`D-520`) |
| `solve_integer` | the restricted master's MIP | on `HighspyMasterSolver` and `GurobipyMasterSolver` only |

The theoretical floor is these 3 required methods (solve, duals, add columns): the loop needs no objective to stop,
only an exact pricing that finds nothing. The 6-required option (with `objective`, `primal`, `row_bounds`) was
proposed for an easier start; the user chose 3 plus optional ones (`D-527`), the loop turning off what needs a
missing one, with a clear message when the user asked for that feature.

## Layer 1: the convexity row (`D-521`)

Optional: without one, a pricer may use any number of paths. Needed for a limited fleet (`Σ λ_p ≤ K`, one row per
vehicle type), for its dual (`rc = c − π·a − μ`: the graph's arcs carry only the user's rows, so the loop passes μ
as the pricing threshold and adds the 1 itself), and for the early bound (`z_RMP + K · min_rc` needs a finite K).
It belongs to the instance: the user builds it in their model, empty, and gives its index to `add_pricer` (`D-522`).

## Layer 1: the pricer and the stages

Decided: the pricer's result (`D-528`): `proved` and the bound, the status for the statistics, `Unknown` by default,
the columns as arrays end to end; the stages (`D-529`):

| piece | decided |
|---|---|
| a stage | a `PricingStage(algorithm, params, direction, exact)` (any engine algorithm, by name or `Algorithm`), or a callable `stage(graph, request) -> SolveResult` (the user's own search: several solves, other parameters...); the callable replaces `PricingStage.search` and the `Search` alias |
| the request | `StageRequest` kept: the threshold, the time left, `preprocess`, `cost_index` |
| a callable's proof | the `SolveResult`'s own `proven`; no `exact` flag needed |
| the sequence | `GraphPricer(graph, stages)` runs them in order and stops at the first that returns columns, proves that none exists, or runs out of time; one exact `simple` stage by default |
| more control | a callable stage controls one step and keeps the sequence (it can run the parked schedule's budget or sequence by hand); a `Pricer` subclass controls everything; no knob ("at least N columns" could be a `PricingStage` field later, if a measurement asks for it) |

Left for later: `PricingStage("tabu")` fails without a finite `max_iterations` (issue #95); a default would make
every algorithm name work alone.

## Layer 2: the loop

Decided (`D-530`): `max_iterations`, `timeout_s`, `statistics` stay; `on_converged` (`run()` again continues from the
columns there), `relaxation` (threads and logs set on the user's model, the time from `timeout_s`), the artificial
start (the user's: starting or artificial columns in their model) and the debug checks out. Open: the gap stops and
the cutoff (`Q-105`).

Still to review (proposals of 2026-12-03, not answered yet):

| item | today | proposal |
|---|---|---|
| building and running | `ColumnGeneration(master, params)`, `run()` | `ColumnGeneration(model, params)` (`D-531`), `add_pricer` (`D-522`), `add_columns` for starting columns, `run()`, `run()` again to continue |
| `on_iteration` | called with an `IterationInfo` | the same, returning `True` stops the run |
| the progress log | `log_frequency` | keep (not discussed) |
| tolerances | `Tolerances`, absolute (default) or relative, a context, names | three plain floats in the params, absolute only |
| `Pricer.cost_scale` | the automatic artificial cost, relative tolerances | out: with the artificial start and relative tolerances gone, nothing uses it |
| statuses (12) | optimal, not proven, infeasible, master infeasible, unbounded, time and iteration limits, 4 early stops, solver error | keep (the 4 early stops follow `Q-105`) |
| the result | `status`, `objective`, `lower_bound`, `iterations`, `statistics` | the same plus `used_columns()` (S6); `objective` `None` without `objective()` (`D-527`) |
| the integer solve (`Q-101`) | `solve_restricted_master_integer(params)` | one call on the loop returning the used columns, when the master has `solve_integer` |
| statistics | `StatisticsParams` (6 switches, timers on), `IterationInfo` | kept (`D-525`); only the field names reviewed |

## The feature list for the colleagues

Every feature with its proposed status: `feature-list.md`, and the page
<https://claude.ai/artifact/JTtrrX8UHnLzqSZdqLt5mW> (private until the user shares it), both generated by
`tools/feature_list/build.py`
(`python build.py ../../feature-list.md`, then publish its `index.html`). To go over with the colleagues before
layer 3.
