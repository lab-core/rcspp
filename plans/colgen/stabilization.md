# Stabilization (`refactor.md` L3.2, `T-2.4`): the design

From `D-564` (a plug, none provided), on #144 as the review fixes leave it (`D-577`: a stage proves when its
search's `SolveResult.proven` does). Code read at #144's head `6d16f489b` (`column_generation_loop.py`,
`pricer.py`, `graph_pricer.py`, `statistics.py`, `params.py`, `docs/advanced/column-generation.md`). IDs for this
chat: `D-580`+, `Q-150`+, `F-270`+. Status: **decided as recommended on every point** (the user, 2026-12-08:
`D-580`-`D-588`); the commits in `implementation.md` §5; code waits for #144's review fixes.

The prototype (scratch, outside the repo): a hand-written stabilized loop over `HighspyMasterSolver` and
`GraphPricer`, the check and the filter as in §1, Neame smoothing (§8).

| finding | |
|---|---|
| `F-270` | At the LP's duals, the formula of §1 and the engine's `reduced_costs` (minus the convexity dual) differ by at most 9.1e-13 (12-customer instances, costs ~500): a column at the threshold can fall on either side |
| `F-271` | Uncapped exact pricing returns every negative path at once: random 6-10-customer instances converge in 2 iterations, the only mispricings at iteration 2, smoothing toward the big-M duals of iteration 1 |
| `F-272` | With `max_solutions = 3`, 8-12 customers, Neame α 0.5 and 0.8: 4-13 mispricings a run, 19-87 columns rejected at the LP's duals, the LP value the same as unstabilized on all 20 runs |
| `F-273` | The docs' 3-customer example with `max_solutions = 1`: 4 iterations unstabilized; Neame α 0.5 (and 0.8): 4 iterations, 3 mispricings, 3 columns rejected, LP 37.5 both, proved |

## 1. The math

Rows `i = 0..m-1`; `π` the LP's duals (`lp_duals`), `π̃` the duals priced (`priced_duals`). Column `j` of pricer
`k`: cost `c_j`, entries `(i, a_ij)` from its `ColumnArrays` (the convexity row never among them: the loop refuses
it), pricer `k`'s convexity row `r_k` (if any).

- **Reduced cost:** `rc_j(π) = c_j - Σ_i a_ij π_i - π_{r_k}` (the last term 0 without a convexity row).
- **At the LP's duals, in numpy over the CSR arrays** (`O(nnz)`, no loop over columns, `D-536`):

  ```python
  owners = np.repeat(np.arange(len(columns)), np.diff(columns.starts))
  priced = np.bincount(owners, weights=columns.values * lp_duals[columns.row_indices], minlength=len(columns))
  reduced_costs = columns.costs - priced - (lp_duals[convexity_row] if convexity_row is not None else 0.0)
  kept = reduced_costs < -tolerance
  ```

  `bincount`, not `np.add.reduceat` (wrong on an empty column, a path without rows). From `costs`, what the
  master pays, not from the engine's `reduced_costs` (its cost component, `cost_index`, need not be the column's
  cost): **rejected** `rc_j(π̃) - a_j·(π - π̃) - (π - π̃)_{r_k}` from the engine's number, same cost, but it
  trusts the pricer where the master's own definition is what decides the LP.
- **The threshold at `π̃`:** pricer `k` gets `π̃_{r_k} - tolerance` (its convexity dual **at the priced duals**),
  since its reduced costs are written at `π̃`; it returns the columns with `c_j - a_j·π̃ < π̃_{r_k} - tolerance`,
  i.e. `rc_j(π̃) < -tolerance`. The loop keeps those with `rc_j(π) < -tolerance`, the same `tolerance`
  (`max(reduced_cost_tolerance, dual_tolerance())`, `D-550`).
- **Why only a round at `π` proves:** the restricted LP is optimal with `(x, π)`; the full master is optimal iff
  `π` is dual feasible for every column, `rc_j(π) >= -tolerance` for all `j` (the user's own variables are in the
  LP already). A round at `π` that finds nothing and proves (`D-577`) certifies exactly that. A round at `π̃ ≠ π`
  that proves certifies `π̃`, not `π`: it gives a Lagrangian bound `L(π̃) <= z*`, and only `L(π̃) >= z_LP - ε`
  would close the run; `L(π̃)` needs every variable's part, the user's own and the rows' sides included, which
  the loop does not know (`D-558`, `D-534`). A user who has the bound stops with `on_iteration` (`Stopped`).
- **Termination (amends `D-564`'s wording, `R-1`):** every iteration adds at least one column with
  `rc_j(π) < -tolerance`, and `tolerance >= dual_tolerance()` (`D-550`), so it is not in the LP already (the LP
  solver would not call `π` optimal); paths are finite, and each iteration prices at most 11 rounds (§6). So the
  loop **always ends**; the callable decides only how fast.

## 2. The exact round

| point | recommendation | reason | rejected |
|---|---|---|---|
| exact round | a round **at `π`** (§4: by value) where **no pricer returns a column and every pricer proved** (`PricingResult.proved`, `D-577`), whoever chose `π`: the loop, `None`, the fallback, or the callable | the proof is a property of the duals priced, not of who chose them | "only when the callable was not asked": a callable that returns `π` would never let a run end `Optimal` |
| the loop prices at `π` itself | no callable; the callable returns `None` or `π`; the 11th round of an iteration (§6) | | pricing at `π` after every stabilized round that found nothing: doubles the rounds near the end |
| a round at `π` | no check: every column it returns is added, as today | the check could drop a column the engine kept (`F-270`), and a round at `π` that adds nothing but returned columns would be neither a proof nor progress; unstabilized runs pay nothing and behave as in #144 | the check on every round |
| a stabilized round, some columns rejected | the kept ones added, the rest dropped; the iteration goes on to the LP solve | `D-564`: a column not negative at `π` does not move the LP now; keeping it for later is the pool (`D-539`, parked) | adding them all (a bigger LP for nothing now) |
| a stabilized round, all rejected | a **mispricing**: no LP solve, the callable called again with `mispricings + 1` | the LP and `π` are unchanged | re-solving |
| a stabilized round that finds nothing (proved or not) | a mispricing too | nothing to add; its proof is about `π̃` (§1) | |

## 3. Several pricers

| point | recommendation | reason | rejected |
|---|---|---|---|
| duals priced | **one vector for all pricers** each round; every pricer priced again in a mispricing round | a dual vector is per master row and the pricers share the rows; one `π̃` is one Lagrangian bound | per pricer (a list of vectors): more to learn, no method needs it; pricing only some pricers is a pricing-schedule feature (`D-516`) |
| convexity dual | `π̃_{r_k}` in pricer `k`'s threshold, `π_{r_k}` in the check (§1) | each where its reduced costs are computed | `π_{r_k}` in the threshold: the pricer would compare a `π̃` reduced cost with a `π` dual |

## 4. `StabilizationContext` and the answer

In `statistics.py` ("what a run measures and what its hooks see"), frozen, keyword-only, exported:

| field | type | meaning |
|---|---|---|
| `iteration` | `int` | the LP solve, from 1 in this run (as `IterationInfo.iteration`) |
| `lp_duals` | `FloatArray` | `π`, read-only (a view with `writeable=False`: no copy, an in-place change raises) |
| `lp_objective` | `float` | the LP's value |
| `mispricings` | `int` | mispricings so far in this iteration (they are in a row: §6) |
| `priced_duals` | `FloatArray \| None` | the duals of **the last round**, this iteration's or the one before, read-only; `None` before the run's first round |
| `pricers` | `tuple[PricerInfo, ...]` | what each pricer did in that round (`PricerInfo`, `D-561`, plus `proved`, below); `()` before the first round |

- **`PricerInfo.proved: bool`** added (the proof is not in `PricingStatus`, `pricer.py:16`); also useful to the
  hook (why `NotProven`). `min_reduced_cost` stays "of the columns it returned, its convexity dual included", at
  the duals priced: with `proved`, a Lagrangian bound's term. `new_columns` becomes "columns **added**" (after the
  check), so the pricers' sum stays `IterationInfo.new_columns`.
- **The last round, not the iteration's first:** `priced_duals` and `pricers` then describe the same round; Neame
  needs no state (a mispricing round's `π̃` is already nearer `π`, so smoothing again moves geometrically to it);
  a method with a fixed center keeps it in its closure. **Rejected:** the previous iteration's last round
  (fixed during mispricings): the pricers' results would then belong to other duals than the latest.
- **The answer:** `None`, or anything `np.asarray(answer, dtype=np.float64)` takes, copied once
  (`np.array(..., copy=True)`, `m` floats: the user may change their array later), then checked: one dimension,
  `len == len(lp_duals)`, all finite. Errors, raised from `run()` (the model as after any exception):
  `TypeError("ColumnGenerationParams.stabilization: expected None or an array of floats, got <type>")`,
  `ValueError("ColumnGenerationParams.stabilization: expected one dual per row (<m>), got shape <shape>")`,
  `ValueError("ColumnGenerationParams.stabilization: the duals must be finite")`.
- **`π` itself:** a round is at the LP's duals when its duals **equal `π` by value** (`np.array_equal`, `O(m)`),
  `None`, `lp_duals` itself, or `0 * center + 1 * lp_duals` alike. **Rejected:** by identity (`is`), which a
  smoothing with α = 0 misses.
- **The callable's type:** `Callable[[StabilizationContext], ArrayLike | None] | None`; an exception in it ends
  the run and propagates (as `on_iteration`, `D-552`).

## 5. Counts and times

| point | recommendation | reason | rejected |
|---|---|---|---|
| iterations | still LP solves; a mispricing round is not one | `D-553`'s meaning; `max_iterations` unchanged | rounds as iterations |
| `on_iteration` and the log | once per LP solve, after the iteration's last round | the hook sees each LP once (`D-552`) | once per round: the same LP several times |
| `IterationInfo` | gains **`mispricings: int`** (this iteration's); `pricers` the last round's; `duals` stays `π`; `pricing_seconds` every round's | the rounds' outcome in one number | `priced_duals` in `IterationInfo` (the callable sees them; a user who plots them stores them there) |
| `Statistics` | gains **`mispricings: int = 0`** (the run's total), after `generated_columns` | `D-561`'s style: a count, the same word | `mispriced_rounds`, `stabilization_seconds` (the callable's time is the loop's, in `total_seconds` only, as the hook's) |
| times | each round's pricers get the run's time left (`timeout_s` from the run's start, as today); the check is the loop's work; `master_seconds` unchanged (no LP solve) | no budget per round to learn | a time share per round |
| time limit | checked again before each mispricing round: time up ends the run `TimeLimit`, after the iteration's hook and log line | a run cannot spin in rounds past its limit | |
| log line | `mispricings N` appended to the iteration line when `N > 0`, and to the last line when the total is | unstabilized logs unchanged | always printed |

## 6. The fallback

| point | recommendation | reason | rejected |
|---|---|---|---|
| the limit | a constant, `_MAX_MISPRICINGS = 10`, in the loop's module | a safety net, not a knob: the callable already decides when to return `None` | a param (one more option to learn for a broken callable's case) |
| what it does | after 10 mispricings in this iteration, the 11th round prices at `π` without calling the callable | `D-564` | |
| the counter | reset at each LP solve | mispricings are "in a row" within an iteration by construction | per run (one bad iteration would disable later ones) |
| the warning | `logger.warning`, once per run: `"iteration %d: 10 mispricings in a row, pricing at the LP's duals; the stabilization should return None sooner"` | the package's logger (`rcspp.column_generation`), shown without a handler (Python's last resort) | `warnings.warn` (the package logs everything else); once per iteration (floods) |
| after it | the callable is called again from the next iteration | the next LP may suit it | disabling it for the run |

## 7. Interactions

| case | behaviour |
|---|---|
| `on_iteration` returns `True` | stops after the iteration's last round, `Stopped`, as today |
| time limit | §5; a round cut short is judged on what it returned |
| iteration limit | counts LP solves, unchanged |
| `run()` again | the loop starts afresh: `iteration` from 1, `priced_duals` `None`, `pricers` `()`; **the callable keeps whatever state it holds** (the docs say so: build a new one per run, or reset on `priced_duals is None`) |
| integer solve | unaffected (after the loop) |
| a pricer without a proof | at `π`: `NotProven` when nothing is found, as today; at `π̃`: a mispricing, as any round that adds nothing |
| a heuristic first stage | at `π̃` it may keep finding columns `π` rejects, so the exact stage never runs: each mispricing moves `π̃` toward `π`, and the fallback ends it (the docs say so) |
| a convexity row out of range, a bad dual vector from the master | checked before the first round, as today |
| Ctrl-C | unchanged |

## 8. The Neame example and its test

```python
def neame(alpha):
    """Neame's smoothing: price at alpha * the duals priced last + (1 - alpha) * the LP's."""

    def stabilization(context):
        # The run's first round, and after a few mispricings: the LP's own duals.
        if context.priced_duals is None or context.mispricings >= 3:
            return None

        return alpha * context.priced_duals + (1.0 - alpha) * context.lp_duals

    return stabilization
```

- **Wentges is not Neame with another α:** its center is the duals with the best Lagrangian bound so far, not the
  last ones priced, and the bound needs the rows' sides and the convexity bounds from the user's model (§1). One
  sentence in the docs; a user writes it in their callable with their model's numbers.
- **The test** (`test_column_generation_end_to_end.py`, both master solvers through `make_model`): the docs' 3
  customers, `PricingStage("simple", params)` with `params.max_solutions = 1` (`F-273`); unstabilized, then with
  `neame(0.5)`: both `Optimal`, the same LP value (37.5); `statistics.mispricings >= 1` and equal to the sum of
  the hook's `IterationInfo.mispricings`. Not an exact count: it would break on a change of the engine's order.
- **The all-features test (`D-372`):** its run gets `stabilization=neame(0.5)`, two pricers, one vector; the LP
  check stays as is.
- **The loop's own tests** (`test_column_generation_loop.py`, `ScriptedPricer`, `ScriptedMasterSolver`): the
  threshold at `π̃` with the convexity dual; some rejected (only the kept ones reach `add_columns`); all
  rejected is a mispricing, no LP solve, `mispricings` counted up in the context; a proof at `π̃` is not
  `Optimal`; `π` returned by value is an exact round; the fallback at 10 and its one warning (`caplog`); the
  context's read-only arrays; the three error messages; `run()` again resets the context; the time limit during
  mispricings; the hook once per LP solve; `PricerInfo.proved`.

## 9. The commits

Branch `feature/column-generation-v2-stabilization` from #144's head once the review fixes are in; its PR into
`feature/column-generation-v2-package` (#144's branch), as the stack's next layer (`D-576`). Each commit with its
tests and docs; the changelog in the last one.

| # | commit | contents |
|---|---|---|
| 1 | `feat(column_generation): a pricer's proof in PricerInfo` | `PricerInfo.proved`; the statistics test; one line in "Following a run" |
| 2 | `feat(column_generation): stabilization, the duals to price chosen by a callable` | `ColumnGenerationParams.stabilization`, `StabilizationContext`, the rounds in `_iterate`, the threshold at `π̃`, the check and the filter (`ColumnArrays` from numpy arrays, only when a column is rejected), the fallback and its warning, `IterationInfo.mispricings`, `Statistics.mispricings`, the log; `PricerInfo.new_columns` as added; the loop's tests (§8); the docs' "Stabilization" section (contract, guarantees, ending, state across runs); the API page picks the class up (`automodule`) |
| 3 | `docs(column_generation): Neame's smoothing as an example of stabilization` | the docs' example and the Wentges sentence; the end-to-end test; the all-features run |
| 4 | `docs: the changelog for stabilization` | `CHANGELOG.md` |

## R. Where `D-564` looks wrong

| # | point | recommendation |
|---|---|---|
| R-1 | "termination otherwise the callable's job" | the loop always ends (§1): the docs say the callable decides how fast, not whether |
| R-2 | "each pricer's best reduced cost and proof" | through `PricerInfo` with a new `proved` (§4), not new fields: one type to learn |

## 10. As built (`feature/column-generation-v2-stabilization`, from `026e175b4`)

| commit | head | departures from the design |
|---|---|---|
| 1 | `c84b45a61` | none: `PricerInfo.proved` required, after `status` |
| 2 | `a4e86403a` | `StabilizationContext` in its own `stabilization.py`, not `statistics.py` (the user, 2026-12-08: not a statistic); the fallback's limit kept a constant (`D-585`), the docs say why it is not an option; a column row out of the master's range skips the check, so the master solver's own message refuses it; `PricerInfo` built whenever a stabilization is set (the context needs it), not only for the hook and log; the iteration line ends `mispricings N`, the last line `, mispricings N`; the `ColumnArrays` type check uses `cast(object, ...)` (black split the pyright comment) |
| 2b | `34014bf73` | `refactor(column_generation)`: `_check_duals` (the duals' shape, the convexity rows' range) out of `_iterate` (the user asked for a smaller `_iterate`, 2026-12-08); `_ask_stabilization` not extracted: its six arguments cost as many lines as the context it would hide |
| 3 | `7f8bf6944` | `neame` defined once in the end-to-end test file (a copy of the docs'), imported by the all-features test; the end-to-end test with the fleet row (3 vehicles) as the docs: `F-273` again on both solvers, 4 iterations, 3 mispricings all at the last iteration (Neame's own `mispricings >= 3` cut), with or without the fleet row, α 0.5 or 0.8; the docs' example run with `neame(0.5)`: LP 37.5, integer 44, 3 mispricings |
| 4 | `5133ac20e` | the stabilization a sub-bullet of the package's one changelog entry (the package is unreleased), and the "What it gives" bullet names the mispricings and `PricerInfo.proved` |

Pushed 2026-12-08; PR #150, draft, into `feature/column-generation-v2-package`; its text in `stabilization-pr.md`.
