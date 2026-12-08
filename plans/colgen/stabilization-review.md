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

## Second opinion (2026-12-08)

The diff read first (`git log -p 026e175b4..5133ac20e`, then the five modules), the review after. Probes in the
session's scratch folder (gone with it), run on `5133ac20e` with `PYTHONPATH=C:/dev/rcspp-dev/python/src`. Suite at
the head: 610 passed, 1 skipped. New IDs `F-286`+.

### Checks run

| check | result |
|---|---|
| `F-274`: a scripted master whose `duals()` refills one buffer, `neame(0.5)`, a 10-step dual ladder | fresh arrays: 10 iterations, 3 mispricings, iteration 2's context `priced_duals [10.0]`, `lp_duals [9.0]`; one buffer: 10 iterations, **0** mispricings, every context's `priced_duals` equal to its `lp_duals` (`[9.0]`/`[9.0]`, `[8.0]`/`[8.0]`...), no warning: stabilization silently off |
| `F-278`: a column with an entry in its convexity row, at `π̃ = [20, 0]`, `π = [10, 0]` | a pricer honouring its threshold: `Optimal`, 0 columns, **with and without** stabilization (it counts the stray entry as the check does, so it never returns the column at `π`); a pricer returning it at any duals: `ValueError` in both (the LP round after the mispricing returns it unchecked) |
| `F-277`: a column on row 5 of a 1-row HiGHS model, stabilized | `IndexError: add_columns: a column enters a row that does not exist` with and without; without the skip it would be numpy's `IndexError` (same type, worse message) |
| `F-284`: the three status paths | hook `True` after a mispricing, last round at `π` and proved: `Optimal` (right); hook `True`, fallback, pricer unproven: `Stopped`; never proving, always stabilized: `NotProven`, 20 mispricings |
| `F-283`: 20 columns x 10 entries, all dropped | `_kept` 42 µs; an empty `ColumnArrays` (the review's fix) 11 µs, still the C++ constructor; `kept.any()` and a shared empty one 0.6 µs |
| mutants, whole suite, a pytest plugin swapping one function | all **610 pass** with: `_kept` keeping the first `k` columns (`F-275`); arcs cut by the entries' starts (`F-275`); the check from the engine's reduced costs, `rc(π̃) - a·(π - π̃)` (`F-276`); `IterationInfo.pricers` from the iteration's first round, `IterationInfo.pricing_seconds` from its last round only (`F-286`); every pricer given read-only duals (`F-287`: nothing breaks, GraphPricer included) |
| a pricer writing into its `duals` argument | the next context's `priced_duals` reads `-99.0`; `IterationInfo.duals` too, and that one already before this PR (copied after pricing) |
| cost to an unstabilized run | not re-timed; read: one read-only view per LP solve, an `is not None` per round and per pricer, `PricerInfo.proved`, `IterationInfo.mispricings`. The review's +0.8 µs per iteration is consistent. The fixes below add nothing to it (`F-274`'s copy only with a stabilization; `F-287` passes the view that exists already) |
| `D-55`, ASCII, the commit messages | clean (as the review) |

### Verdicts on `F-274`-`F-285`

| id | verdict | the fix, in a few lines |
|---|---|---|
| `F-274` | **confirmed, should-fix** (reproduced above; the provided master solvers return fresh arrays, a user's need not) | `_iterate` `:346`: with a stabilization, `np.array(solver.duals(), dtype=np.float64)` (a copy, the loop's own); without, `np.asarray` as now. `StabilizationContext`'s docstring: its arrays stay as they are, keep one without a copy. Test: `ScriptedMasterSolver` subclass refilling one buffer, `neame(0.5)` on a dual ladder; assert iteration 2's `context.priced_duals` is iteration 1's LP duals and `mispricings > 0` (assert through the contexts: `ScriptedPricer.seen_duals` keeps references, which alias too). The PR text's "building it copies nothing" changes |
| `F-275` | **confirmed, should-fix** (two mutants pass) | as proposed: a loop test, three columns with 1, 3, 2 entries, 2, 4, 1 arcs, 3, 5, 2 nodes, all distinct; at `π̃` all three returned; at `π` first the middle one, then (second iteration) the first one does not improve. Assert per kept column `cg.columns`' arcs and nodes and the master's entries |
| `F-276` | **confirmed, nit** (its mutant passes) | in `F-275`'s test, one kept column's `reduced_costs` entry off by +100: assert it is still added (judged by its cost) |
| `F-277` | **confirmed, nit**; the error type is the same either way, only the message differs | keep the skip; test with `ScriptedMasterSolver`: a stabilized round with a column on row `m`, assert the fake's own message, not numpy's "out of bounds" |
| `F-278` | **confirmed in the code, the failing case wrong**: no run found that ends `Optimal` where the unstabilized one raises (table above). What stays: whether a returned column is checked depends on the drop | as proposed, the check moved into `_price` before `_improving`. Test: a column with an entry in its convexity row returned at `π̃`, not improving at `π`: `ValueError` at that round (now: a mispricing, then `Optimal`) |
| `F-279` | **confirmed, should-fix** (the pricer author's contract) | as proposed, in `pricer.py:72-76` |
| `F-280` | **confirmed, nit** | as proposed |
| `F-281` | **confirmed, nit**, lowest value | as proposed: `np.asarray(answer)` in the `try`, kind outside `"iuf"` → the `TypeError`; one more parametrized case each for `["1.5"]` and `[None]` |
| `F-282` | **confirmed, nit** | as proposed |
| `F-283` | **confirmed, nit, another fix**: the proposed empty `ColumnArrays` still costs 11 of the 42 µs | in `_improving`: `if not kept.any(): return _NO_COLUMNS`, one module-level empty `ColumnArrays` (read-only, never recorded: `_add_columns` skips empty batches). Test: a whole batch dropped reaches no `add_columns` (already true) |
| `F-284` | **confirmed, nit** (both paths probed) | as proposed: the rename, and two tests: hook `True` after the fallback with an unproven pricer → `Stopped`; never proving, always stabilized → `NotProven`, 20 mispricings |
| `F-285` | **confirmed, nit, another reason**: "priced" is a full word (`D-12` holds); the clash with `_price` is the point | `dual_sums` |

### New findings

| id | severity | where | finding | failing case | proposed fix |
|---|---|---|---|---|---|
| `F-286` | should-fix (tests) | loop tests, `test_the_hook_sees_each_lp_solve_once_with_its_mispricings`, `test_a_proof_at_stabilized_duals_is_not_optimal` | two documented promises untested: `IterationInfo.pricers` is the **last** round's (in the test both rounds give `new_columns 0` and `proved`), and `IterationInfo.pricing_seconds` sums **every** round | both mutants above pass the suite | in the hook test assert `toy.seen[1].pricers[0].min_reduced_cost is None` (the first round's is -5); in the time-limit test (clock +10 s per call) assert `toy.seen[0].pricing_seconds == 30.0` and the same in `Statistics` |
| `F-287` | nit | `column_generation_loop.py:381-390`, `pricer.py:93` | the pricers get writable arrays that `lp_duals` and `priced_duals` are views of: a pricer that writes into its `duals` changes what the next stabilization sees (and `IterationInfo.duals`, already before this PR). The context's arrays are read-only for the same reason | the probe above: `priced_duals` `-99.0` | pass the read-only views to the pricers (`lp_duals`, or the stabilized array's view already kept as `priced_duals`): no copy, nothing in the suite breaks. `Pricer.price`: "``duals`` is read-only: copy it to change it". Test: a pricer writing into `duals` raises `ValueError` "read-only". A contract change for Python pricers: the user's call |
| `F-288` | nit (style, plain code) | `column_generation_loop.py:642-677` | `_stabilized_duals` only wraps `_checked_duals`, its one caller: two helpers for one step | | one function, `_stabilized_duals`, the check inline |

Everything else in "Checked and sound" I agree with: the reduced cost at `π`, the threshold, `converged` on both
paths, the fallback, the counters, the CSR cut (the constructor makes `path_starts` and `node_starts` one per column
plus one, so `_cut`'s shapes always hold), the docs' guarantees against the code.

### Proposed commits (each with its tests), for the user's choice

1. `fix`: `F-274`, the context's docstring with it
2. `fix`: `F-287`, if taken
3. `test`: `F-275`, `F-276`, `F-277`
4. `fix`: `F-278`
5. `test`: `F-284`, `F-286`
6. `docs`: `F-279`, `F-280`, `F-282`
7. `refactor`: `F-283`, `F-285`, `F-288`
8. `fix`: `F-281`

## Fixes (all findings validated by the user, 2026-12-08, `F-287` included)

On `5133ac20e` in `C:\dev\rcspp-dev`, one commit each, every one reviewed before it was committed; not pushed (the
user force-pushes).

| commit | findings | departure from the fix proposed |
|---|---|---|
| `9d41d11db` | `F-274` | none; the docs' "Stabilization" says it too (the context's arrays never change, keep one without a copy) |
| `b8809000f` | `F-287` | the test also runs without a stabilization (the contract changes for every Python pricer), and the changelog's pricers bullet says it |
| `aecda06ca` | `F-275`, `F-276`, `F-277` | `F-276` folded into `F-275`'s test (a kept column's reduced cost off by +100), no test of its own; the arcs as many as the entries in all, so that arcs cut by the entries' starts are wrong, not an error; every mutant of the second opinion now fails |
| `72543e9b4` | `F-278` | none; the test is the probe's case (a pricer honouring its threshold, the column returned at `π̃` only): `ValueError` where it ended `Optimal` |
| `78d5956a0` | `F-284`, `F-286` | `F-284`'s `Stopped` test is a hook stopping a round at stabilized duals cut by the time limit, not after the fallback: after the fallback the last round is at `π`, so a `converged` ignoring `stabilized` would still pass; mutants for the first round's pricers, the last round's time and that `converged` each fail their test |
| `539427027` | `F-279`, `F-280`, `F-282` | `F-279` worded "never makes the run optimal" (a time limit may still end the run after such a round); `F-282` in the docs' paragraph on the run's times too |
| `0b232b380` | `F-283`, `F-285`, `F-288` | `F-283` returns one shared empty `ColumnArrays` (not a new one: 11 of the 42 µs), no test of its own (the mispricing tests drop whole batches, the branch covered) |
| `9e13d490d` | `F-281` | the message names the dtype (`got list (dtype <U3)`); a ragged list keeps `got list`; integers accepted, tested |

**Rebased and pushed 2026-12-08** (the user's go): onto #144's new head `d48135a33` (#144 rewritten from #143 up),
`git rebase --onto origin/feature/column-generation-v2-package 026e175b4`, no conflict; old head kept as
`backup/stabilization-before-rebase-2026-12-08` in `C:/dev/rcspp-dev`. `git range-diff`: 12 commits identical, the
second differing only in the import block's context (#144's `from __future__ import annotations`). Bindings rebuilt
(#143 changed `graph.cpp`) and `_core*.pyd` copied; 665 passed, 1 skipped (`test_vrp.py:215`), both master solvers;
pre-commit, pyright, `D-55` clean. Python 3.12 (scratch venv, `_core` stubbed): the package imports, the new modules'
annotations resolve; #144's old head fails there with `NameError: highspy`, so the probe tells them apart.
Force-pushed with a lease on `5133ac20e`: head `0552f58ef`; the PR description posted from `stabilization-pr.md`.

| old | new | commit |
|---|---|---|
| `c84b45a61` | `75732c1e9` | a pricer's proof in `PricerInfo` |
| `a4e86403a` | `982bb50ea` | stabilization |
| `34014bf73` | `74cc67e6a` | the duals' checks out of the loop |
| `7f8bf6944` | `139171a9e` | Neame in the docs |
| `5133ac20e` | `718923c43` | the changelog |
| `9d41d11db` | `f2e04620b` | `F-274` |
| `b8809000f` | `5d7033d32` | `F-287` |
| `aecda06ca` | `cdd8198be` | `F-275`-`F-277` |
| `72543e9b4` | `af3140c75` | `F-278` |
| `78d5956a0` | `458af4f4a` | `F-284`, `F-286` |
| `539427027` | `7ab9d0aa8` | `F-279`, `F-280`, `F-282` |
| `0b232b380` | `d9ad05b09` | `F-283`, `F-285`, `F-288` |
| `9e13d490d` | `0552f58ef` | `F-281` |

Copilot's one comment on #150 (`discussion_r4846313977`, on `5133ac20e`) is `F-274`, fixed by `f2e04620b` as it
proposes; not answered yet (the user's call).
