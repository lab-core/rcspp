# Stabilization: the review of PR #150 (`T-2.4`, `refactor.md` L3.2)

Read 2026-12-08: `feature/column-generation-v2-stabilization` at `5133ac20e`, five commits on #144's `026e175b4`, in
`C:\dev\rcspp-dev` (nothing changed there). Judged against `stabilization.md` (`D-580`-`D-588`, §10) and the math,
not the PR text (`stabilization-pr.md`): each of its claims checked below. IDs `F-274`+. **Nothing fixed yet:** the
fixes wait for the user's read.

## Checks run

| check | result |
|---|---|
| `pytest tests/python` (HiGHS and Gurobi) | 610 passed, 1 skipped (`test_vrp.py:215`, mip/Gurobi on Windows: unrelated) |
| `coverage --branch`, the loop module | 100 % lines and branches; coverage.py counts a compound `if` as one branch (`F-277`) |
| `pyright` on the four changed modules | 0 errors; black and flake8 not in the venv: the PR's pre-commit claim not re-run |
| `_improving` / `_kept` against a naive per-column slice | 3,000 random batches (0-7 columns, empty columns, with and without paths, a convexity row or none), 1,698 with some dropped: rows, values, costs, reduced costs, arcs, nodes all match |
| `_kept` calls in the real runs | end to end (Neame): 6, all dropping the whole batch; all-features: 14, all whole; loop tests: 10 partial, all on fakes |
| an unstabilized run's cost, A/B `026e175b4` vs `5133ac20e` | the loop's own time per iteration, scripted master (500 rows) and pricer, best of 7 x 3,000 iterations: bare 4.1-4.3 → 5.0-5.2 µs, with a hook 8.7-9.0 → 10.5-10.9 µs |
| probes (scratch, outside the repo) | a master solver reusing its dual buffer (`F-274`); hook stop after timed-out mispricings: `Stopped`; a pricer that never proves, always stabilized: fallback, warning, `NotProven`; odd answers (`F-281`) |
| `D-55`, ASCII | no plan word in the diff or the commit messages; every added line ASCII |

## Findings

Severity: **should-fix** (wrong behaviour or a test that cannot catch a plausible bug), **nit** (small).

| id | severity | where | finding | failing case | proposed fix |
|---|---|---|---|---|---|
| `F-274` | should-fix | `column_generation_loop.py:346`, `:352`, `:390` | `priced_duals` after a round at the LP's duals is a read-only **view** of the master solver's array, kept to the next iteration; `lp_duals` too, if the callable keeps it. Nothing in `MasterSolver.duals`'s contract promises a fresh array (the loop already copies `IterationInfo.duals` for that reason). A master solver that fills one buffer in place makes the next context's `priced_duals` equal the new `lp_duals` | a `ScriptedMasterSolver` whose `duals()` returns one buffer, filled in place, with `neame(0.5)`: iteration 2's context reads `priced_duals` `[5.0]` (should be `[10.0]`); every round priced at `π`, 0 mispricings against 6 with fresh arrays; no error, stabilization silently off | when a stabilization is set, read the duals as a copy (`np.array(solver.duals(), dtype=np.float64)`, `m` floats per LP solve, nothing for unstabilized runs); a loop test with that buffer master |
| `F-275` | should-fix | `tests/python/column_generation_fakes.py:54`, loop tests `# MARK: Stabilization` | `_kept`'s arcs and nodes are never really tested: `make_columns` gives every path the nodes `0, 1` and the arc `0`, every partial-drop test drops the **last** column, and the real runs never drop part of a batch (checks above). A `_cut` keeping a prefix (`starts[: k + 1]`), or cutting arcs by `starts`, passes every test | three columns with distinct rows, arcs and nodes of different lengths, the middle one not improving at `π`: the kept columns' `path_arc_ids`, `path_node_ids` and the master's entries come from the wrong columns, and no test fails | a loop test: three such columns, the middle dropped, then the first; assert `cg.columns`' paths and the master's entries per column. (The code is right: the random check above) |
| `F-276` | nit | loop tests | the check's source untested: in every stabilized test the fake's `reduced_costs` equal `cost - a·π̃`, so a check rebuilt from the engine's reduced costs (`rc(π̃) - a·(π - π̃)`, `D-580`, `stabilization.md` §1's rejected way) passes | a pricer whose `reduced_costs` hold another cost component: kept or dropped by the wrong number, no test fails | in the `F-275` test, give one column a `reduced_costs` entry that disagrees with its cost, and assert it is judged by its cost |
| `F-277` | nit | `column_generation_loop.py:689` | the skip for a row out of the master's range is never taken (0 times in the whole suite); branch coverage counts the `if` as taken by `count == 0` | an implementation without the skip raises `IndexError` from `lp_duals[row_indices]`, not the master solver's message, and no test fails | a stabilized-round test with a column on row `m`: assert the master solver's own `ValueError` |
| `F-278` | nit | `column_generation_loop.py:545` before `:573` | in a stabilized round the check runs before `_add_columns`' refusal of a column with an entry in its convexity row: such a column has its convexity dual counted twice, and when it is dropped the pricer's error is never raised. Whether a broken pricer is caught depends on the duals | a pricer returning a column with an entry on its convexity row, improving at `π̃` but not at `π`: the run ends `Optimal`, silently; at `π` it would raise `ValueError` | move the convexity-entry check from `_add_columns` into `_price`, before `_improving` (same `O(nnz)`, run once per call) |
| `F-279` | should-fix | `pricer.py:72-76` | `PricingResult.proved`'s docstring still says "when no pricer returns a column, the run is optimal only if every pricer proved it": with a stabilization, a pricer may return columns that are all dropped, and only a round at the LP's duals proves | a pricer author reads that a proof at any duals ends the run | "when no column is added at the LP's duals, the run is optimal only if every pricer proved it; a round at stabilized duals proves nothing about the LP (`ColumnGenerationParams.stabilization`)" |
| `F-280` | nit | `docs/advanced/column-generation.md:251` | the Neame snippet imports `ColumnGenerationParams` only and uses `ColumnGeneration` | the snippet pasted alone: `NameError` | `from rcspp.column_generation import ColumnGeneration, ColumnGenerationParams` (as the PR text has it) |
| `F-281` | nit | `column_generation_loop.py:661` | `np.array(answer, dtype=np.float64)` accepts more than "an array of floats": strings (`["1.5"]` → 1.5), booleans, complex (imaginary part dropped with a `ComplexWarning`); `[None]` becomes NaN and is refused as "must be finite" | `return ["1.5"]` is priced; `[None]` gets a misleading message | `np.asarray(answer)` first, refuse a dtype kind outside `"iuf"` with the `TypeError`, then copy as float64 |
| `F-282` | nit | `statistics.py` (`total_seconds`), `params.py` (`stabilization`) | `on_iteration`'s doc says its time is in `total_seconds` only; the stabilization's doc does not, and `Statistics.total_seconds` lists "the loop's own work, the hook and the log", not the callable (`D-584`: its time is the loop's) | a user looking for the callable's time | one clause in each: "the stabilization's time counts in `total_seconds` only" |
| `F-283` | nit | `column_generation_loop.py:702` | a batch dropped whole goes through `_kept`, which builds an empty `ColumnArrays` through the C++ constructor (every `_kept` call of the real runs was one) | none: a few µs per mispricing | `if not kept.any():` return an empty `ColumnArrays` (as `pricer.py:59`) |
| `F-284` | nit | loop tests `:765` | `test_a_proof_at_stabilized_duals_is_not_optimal` is the time-limit-during-mispricings test; the PR text lists those as two covered items. Untested status paths: the hook returning `True` on an iteration that ended in mispricings (`Stopped`, probed), a pricer without proof under a stabilization (`NotProven` after the fallback, probed) | a `converged` that ignores `stabilized` on the hook's path passes every test | rename it `..._time_limit_during_mispricings`; two short tests for the probed paths |
| `F-285` | nit | `column_generation_loop.py:695` | `priced` in `_improving` (each column's `a·π`) reuses the word `_price` gives a `PricingResult`; full words (`D-12`) | | `dual_sums` or `covered_duals` |

## Checked and sound

- **Reduced cost at the LP's duals** (`:680-702`): `c_j - Σ a_ij π_i - π_{r_k}`, from `costs`, by `bincount` (an empty
  column gives 0, not a neighbour's sum), the same `tolerance` as the threshold (`D-550`); random check above.
- **Threshold at the priced duals** (`:523-526`): `π̃_{r_k} - tolerance`, each pricer from the one vector; tested
  (`test_the_threshold_is_at_the_duals_priced_with_their_convexity_dual`).
- **Optimal** only when the last round was at `π` (`stabilized is None`: `None`, equal by value, or the fallback),
  added nothing and every pricer proved (`:409`), on the hook's path too (`:430-436`). The termination argument of
  `stabilization.md` §1 holds: at most 11 rounds per LP solve, each LP solve adds a column with `rc(π) < -tolerance`.
- **Every status:** `TimeLimit` during mispricings (time checked after each one, `:400`; tested); `Stopped` by the hook
  after mispricings (probed); `NotProven` for a pricer without proof (probed: 10 mispricings, the fallback, its
  warning); `IterationLimit`, a failed LP solve and an exception in the callable unchanged or propagated.
- **Fallback:** the 11th round at `π` without calling the callable, the counter per LP solve, the warning once per
  `run()` (`warned` is local), the callable called again next iteration; tested.
- **Counters and times:** mispricing rounds add nothing, so the iteration's columns are its last round's;
  `Statistics.mispricings` is the sum of `IterationInfo.mispricings`; `PricerInfo.new_columns` after the check;
  `pricing_seconds` every round's, `master_seconds` the adds only.
- **CSR slicing** (`_kept`, `_cut`): rows, values, arcs, nodes per kept column (random check). A pricer's
  `ColumnArrays` built without paths has all-zero `path_starts` and `node_starts` (`graph.cpp` `read_ids`), so its
  cut keeps empty paths (tested). Negative rows are refused by the constructor, so `lp_duals[row_indices]` cannot
  wrap.
- **What the callable sees or changes:** the context frozen, its arrays read-only views (no copy), the answer copied
  (tested); a second `run()` starts the context afresh (tested). Only gap: `F-274`.
- **Unstabilized cost:** +0.8 µs per iteration bare, +1.9 µs with a hook (the read-only view, `PricerInfo.proved`,
  `IterationInfo.mispricings`): under 0.3 % of the ~0.7 ms per iteration of the real runs (`F-258`). Behaviour the
  same; the `ColumnArrays` type check now comes before `_pricer_info`, which used to fail with `AttributeError`.
- **Docs and changelog** against the code: every guarantee in "Stabilization" matches the loop; Neame's update is
  the standard one, the Wentges sentence right (its center is the best Lagrangian bound's duals). The API page's
  `automodule` exports `StabilizationContext` through `__all__`.
- **The PR text's claims:** all hold but the test list's double count (`F-284`).
- **Style:** `# MARK: Stabilization` short; blank lines after blocks; ASCII; `D-55` clean. `cast(object, ...)` before
  `isinstance` repeats `:150`'s existing pattern.
