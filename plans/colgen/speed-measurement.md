# The precise speed measurement (`refactor.md` L0.9)

2026-12-06. IDs reserved for this chat: `D-570`+, `Q-140`+, `F-250`+. Code on `test/column-generation-column-arrays`
in `C:\dev\rcspp-options` (the prototype, `replay-speed.md` §5, from #137's head `0f66c914`), one commit on top: the
timers (§2). Files: `benchmark-results/colgen/speed-measurement/` (`speed.toml`, `speed_table.py`, the trial),
the server's results in `benchmark-results/colgen/home-server/speed-measurement/`.

Why: a whole run hides the layers' own cost. 3 s of overhead against 10 s is a 3.3x gap, even inside a 30-minute run
whose time is the LP and the search (the user, 2026-12-06). So each layer reports **overhead = total - master -
search** per run and per iteration, and `Q-106`'s rule is stated on it.

## 1. What each layer reported before

| measure | package | C++ bindings | C++ native |
|---|---|---|---|
| run total (`solve_seconds`, the runner's clock around `run()`) | yes | yes | yes |
| master, LP solves only (`relaxation_seconds`, `master_seconds`) | yes, per run and per iteration | yes, the C++ loop's | yes |
| pricing (`pricing_seconds`): search + reading the paths + column add | yes | yes | yes |
| `other_seconds` = total - master - pricing | yes | yes | yes |
| a stage's `seconds` (`pricers` group): search + reading its paths | yes | yes | yes |
| **the engine's own search** | **no** | **no** | **no** |
| **the column add** | **no** | **no** | **no** |

The two layers time the same places (the C++ loop is the package's mirror): no layer could split pricing into the
engine's time and its own.

## 2. The timers added (one commit on the prototype)

| where | package | C++ example (bindings and native) |
|---|---|---|
| search | `PricingResult.search_seconds`: `GraphPricer` times `stage.search` alone (the engine's `graph.solve`), every stage of the call added up | the same field, `GraphPricer` around `strategy_.current().search` |
| column add | the loop times `master.add_column_arrays` / `add_columns` | the loop times `master_.add_columns` |
| run | `Statistics.search_seconds`, `column_add_seconds` | the same, bound |
| iteration | `IterationInfo.search_seconds`, `column_add_seconds` (`None` without timers) | the same (`std::optional`), bound |
| benchmark `result.json` | `search_seconds`, `column_add_seconds`, `overhead_seconds` (null in a replay) | the same, from the runner and from the native program |
| benchmark `iterations.jsonl`, `times` group | `search_seconds`, `column_add_seconds` | the same |

Both are under `StatisticsParams.timers` (on in the benchmark); the search costs two clock reads per stage. Overhead
holds: reading the paths (`column_arrays`), the column add, the loop, `update_reduced_costs`, the master's build and
the start, the iteration hook (the `times` record: one small dict per iteration). Tests: a fake clock for the search
time (package), the iteration sums against the run's, `cpp-native`'s fields; the C++ example's GoogleTest file got
two checks (not built here: `USE_TESTS=OFF`).

## 3. The benchmark plan (`speed.toml`)

| what | value |
|---|---|
| instances | C101, R201, RC201 at 25, 50 and 100 customers (9) |
| pricing | (a) `forward`: exact `simple`, without R201 and RC201 at 100 customers (`F-257`); (b) `tabu-buckets-c`, `-r`, `-rc`: tabu (20 solutions, 1000 iterations), then a bidirectional bucket stage (`bucket_width = 20` on time) whose halves meet at half the depot's closing time on the time (`half_way_point` 618 for C1, 500 for R2, 480 for RC2, `critical_resource_index = 1`); both on ng 8 (`D-570`); every exact stage capped at 1,000 columns per round (`max_solutions`, `D-571`) |
| layers, masters | `package` + `highspy`; `cpp-bindings` + `highs`, `cpp-native` + `highs` (the C++ example's own HiGHS adapter: an all-C++ loop, as a user would copy it; `D-570`) |
| start, integer | artificial; no integer solve |
| rounds, limits | 5; `column_generation.timeout_s = 1800`, the process killed at 2100 s |
| records | `statistics.iterations = ["times"]`; the solution kept (its LP check) |
| size | (9 + 7) x 3 = 48 runs, 240 rounds |

Analysis: `speed_table.py <folder>`: per run, the medians of solve, master, search, column add; the overhead in
total, per iteration (ms) and per 1,000 columns, each median [min-max]; then package / bindings on the overhead, per
iteration and on the total, and bindings / native on the overhead (ratio of medians [extremes' ratios]). It checks
every round: master + search + overhead = solve, search + column add <= pricing, the iterations' sums equal the run's.

## 4. The trial (laptop, C101_25, one round, 2026-12-06)

`benchmark-results/colgen/speed-measurement/trial-C101_25/`, tables in `trial-C101_25-tables.md`; seconds, the
overhead per iteration in ms. Every round adds up (the iterations' sums equal the run's, search + column add within
pricing, overhead >= 0).

| pricing | layer | iterations, columns | solve | master | search | column add | overhead | per iteration |
|---|---|---|---|---|---|---|---|---|
| forward, ng 8 | package | 16, 599 | 0.047 | 0.011 | 0.029 | 0.002 | 0.008 | 0.48 |
| forward, ng 8 | C++ bindings | 16, 599 | 0.043 | 0.010 | 0.031 | 0.000 | 0.002 | 0.11 |
| forward, ng 8 | C++ native | 16, 599 | 0.042 | 0.010 | 0.030 | 0.000 | 0.001 | 0.08 |
| tabu, buckets | package | 40, 861 | 0.224 | 0.024 | 0.185 | 0.006 | 0.015 | 0.38 |
| tabu, buckets | C++ bindings | 40, 861 | 0.213 | 0.021 | 0.188 | 0.001 | 0.003 | 0.08 |
| tabu, buckets | C++ native | 40, 861 | 0.214 | 0.021 | 0.191 | 0.001 | 0.003 | 0.06 |

A second trial on `D-570`'s setup (`trial-25-half-way/`, tables in `trial-25-half-way-tables.md`; the three
25-customer instances, both pricings, every layer, one round, with the `pricers` and `search` records): every round
Optimal and adding up, every bucket stage with `half_way_used` true in all three layers. The package's overhead per
iteration 0.47-0.94 ms against the bindings' 0.13-0.38 (1.8-5.7x), its run 0.95-1.39x the bindings'.

## 5. Findings

| ID | finding |
|---|---|
| F-250 | **No layer timed the engine's search or the column add apart** before L0.9 (§1): `pricing_seconds` mixed the search, the paths' reading and the column add, in all three layers alike |
| F-251 | **The whole run hides the overhead, as the user said:** on the trial the package's run is 1.06-1.11x the bindings', its overhead 4.4-4.8x (0.38-0.48 ms per iteration against 0.08-0.11); one round on a laptop, to be measured on the server |
| F-252 | **Bindings and native differ by ~0.02-0.03 ms per iteration** on the trial (the same C++ loop; the iteration hook's record in Python against C++): the bindings stand for the C++ example as Python users run it |
| F-253 | The benchmark names `forward` `exact` in run names (a single `simple` stage is the default pricing's content): the analysis reads the pricing from `pricing.stages` |
| F-254 | **The bucket stage without a half-way point does not fit 6 GB at 100 customers:** the first server timing run (R201, package, full graph, both searches to their ends) passed 7.5 GB, the kernel killed it at 01:41 UTC 2026-12-07 and its tmux scope with it, ssh lost while it swapped. Hence `D-570`: ng 8, a half-way point, and a memory cap so that one run cannot take the machine down |
| F-255 | **`RC201_25` had no instance file** (`instances/` holds `RC201_12`, `_50`, `_75`): its 30 runs would have crashed; `--check options` does not read the instances. Added on the prototype (`a6a3ba08c`, the first 25 customers, as the other subsets) |
| F-256 | **The bucket stage returns every negative path, also with a half-way point:** R201 (package, ng 8, laptop) added 220,735 columns in one iteration, 864,000 by iteration 21, and outlasted its limit with the machine's memory full. Capped at 1,000 per round: Optimal in 108 iterations, 60,273 columns, 280 s (master 81, search 199, overhead 0.42), 231 MB peak |
| F-257 | **Forward exact does not finish R201 or RC201 at 100 customers:** its first search alone outlasts the limit (R201: 900 s for one iteration; RC201: 2 iterations in 600 s), so those runs would measure only the limit. It finishes C101 (54 iterations, 3 s), R201_50 (41, 146 s) and RC201_50 (44, 11 s); laptop, package, capped |

## 6. The home server

Needs the timer commit there: `test/column-generation-column-arrays` pushed with `99bf42d50` and `a6a3ba08c` (the
user's go; the push from the laptop by the user). Then, over ssh (`server-setup.md` §8's form):

1. Update and build, in `systemd-run --user --scope -p MemoryMax=4500M -p MemorySwapMax=0 tmux new -s speed` (a run
   past the cap is killed alone and recorded as crashed; `F-254`): `git status --short` (clean), `git fetch origin`,
   `git switch test/column-generation-column-arrays` (or `-c ... --track origin/...` the first time), `git pull`,
   `git lfs pull`, `git submodule update --init --recursive`, `cmake --build build-python --parallel 2`.
2. One 100-customer bucket run timed: `timing.toml`, R201, `package`, `tabu-buckets` (the most columns, the slowest
   layer).
3. The plan: `speed.toml`, `--processes 1 --machine home-server`.

**The cut rule** (about a day): the plan's time is ~45 x T (the 100-customer bucket rounds: 3 instances x 3 layers
x 5) plus the rest, T from step 2 (at most 1800 s). T up to ~20 min: the whole plan. Above: the 100-customer instances
at 3 rounds (a second file, `speed-100.toml`, with the 100-customer instances and `repeats = 3`, the first file
without them); T at the limit (1800 s, the run cut): the 100-customer bucket stage dropped, as its
runs would only measure the limit. On the laptop T is 280 s (`F-256`), and R201_50's forward run 146 s: the whole
plan is about 5-6 hours there, so even at 2-3x on the server it fits a day.

## 7. The server's results (2026-12-07)

`benchmark-results/colgen/home-server/speed-measurement/`, every table in `speed-measurement-tables.md` next to it.
Commit `a6a3ba08c`, the home server (Celeron 2950M), one process, `speed.toml` as `D-570` and `D-571` set it: 48 runs
x 5 rounds, all 240 finished and Optimal, the same LP value in the three layers, every round adding up (§3's checks).
Other processes used 3 % of the processor on average (14 % at most); the largest run peaked at 270 MB.

Names: the **time outside LP solves and search** is the whole run time less the LP solves less the labeling search
(the "overhead"); the **package's extra time** is the package's time outside LP solves and search less the C++
example's run from Python (the bindings). Medians over 5 rounds; ratios with the lowest and highest round pair.

| pricing | instance | iterations | whole run time, package (s) | time outside LP solves and search per iteration (ms): package, C++ from Python, C++ native | package's extra time per iteration (ms) | package's extra time per 1,000 columns (ms) | package's extra time, share of its whole run (%) | package's time outside LP solves and search, divided by the C++ example's | package's whole run time, divided by the C++ example's |
|---|---|---|---|---|---|---|---|---|---|
| forward exact | C101_25 | 16 | 0.10 | 1.13, 0.22, 0.14 | 0.90 | 24.2 | 14.24 | 5.06 [4.69-5.19] | 1.24 [1.13-1.25] |
| forward exact | R201_25 | 16 | 2.75 | 1.69, 0.66, 0.56 | 1.03 | 4.7 | 0.60 | 2.58 [2.48-2.80] | 1.01 [0.96-1.06] |
| forward exact | RC201_25 | 28 | 1.13 | 1.29, 0.38, 0.29 | 0.91 | 10.6 | 2.24 | 3.42 [3.23-3.54] | 1.03 [1.01-1.04] |
| forward exact | C101_50 | 26 | 0.36 | 1.42, 0.42, 0.29 | 1.00 | 20.7 | 7.26 | 3.38 [3.29-3.43] | 1.12 [1.09-1.14] |
| forward exact | R201_50 | 41 | 288.05 | 2.21, 1.27, 1.32 | 0.93 | 3.1 | 0.01 | 1.73 [1.56-1.83] | 0.98 [0.96-1.01] |
| forward exact | RC201_50 | 44 | 15.79 | 1.84, 0.91, 0.77 | 0.94 | 5.6 | 0.26 | 2.03 [1.92-2.16] | 0.99 [0.98-1.00] |
| forward exact | C101 | 63 | 2.62 | 2.26, 1.10, 1.00 | 1.16 | 25.8 | 2.79 | 2.05 [1.99-2.08] | 1.04 [1.03-1.04] |
| tabu, then buckets | C101_25 | 37 | 0.67 | 1.00, 0.20, 0.12 | 0.80 | 30.5 | 4.46 | 4.99 [4.78-5.18] | 1.05 [1.02-1.08] |
| tabu, then buckets | R201_25 | 15 | 0.36 | 1.42, 0.45, 0.36 | 0.97 | 5.2 | 4.08 | 3.17 [3.08-3.34] | 1.08 [1.06-1.12] |
| tabu, then buckets | RC201_25 | 27 | 1.07 | 1.31, 0.41, 0.32 | 0.90 | 6.7 | 2.27 | 3.19 [3.07-3.31] | 1.05 [1.02-1.08] |
| tabu, then buckets | C101_50 | 59 | 1.90 | 1.22, 0.34, 0.23 | 0.87 | 33.5 | 2.71 | 3.57 [3.52-3.69] | 1.02 [1.00-1.04] |
| tabu, then buckets | R201_50 | 41 | 7.75 | 2.03, 0.97, 0.87 | 1.06 | 3.3 | 0.56 | 2.08 [1.93-2.17] | 0.99 [0.98-1.01] |
| tabu, then buckets | RC201_50 | 50 | 6.70 | 2.09, 0.95, 0.83 | 1.15 | 3.5 | 0.86 | 2.21 [2.06-2.26] | 1.00 [0.99-1.01] |
| tabu, then buckets | C101 | 161 | 13.63 | 1.91, 0.98, 0.86 | 0.93 | 30.1 | 1.10 | 1.94 [1.93-2.00] | 0.99 [0.98-0.99] |
| tabu, then buckets | R201 | 106 | 269.41 | 4.12, 3.48, 3.12 | 0.64 | 1.1 | 0.03 | 1.18 [1.15-1.26] | 0.98 [0.96-1.00] |
| tabu, then buckets | RC201 | 88 | 176.79 | 4.09, 3.06, 2.92 | 1.04 | 1.9 | 0.05 | 1.34 [1.28-1.39] | 0.97 [0.95-1.00] |

| ID | finding |
|---|---|
| F-258 | **The package's extra time is about 1 ms per iteration, whatever the instance and the pricing:** 0.64-1.16 ms on all 16 runs, 25 to 100 customers, 30 to 560 columns per iteration. Per 1,000 columns it ranges from 1.1 to 33.5 ms, so the cost is per iteration, not per column: the column arrays (`D-562`) carry the columns at the C++ example's cost (the column add, 0.15 s against 0.12 s over R201's 59,534 columns) |
| F-259 | **The user's point holds on ratios, not on time:** the package's time outside LP solves and search is 1.2-5.1x the C++ example's, while its whole run is 0.97-1.24x. The large ratios come from the C++ example's small own time (0.2-0.7 ms per iteration at 25 customers), not from a large package cost: the extra stays ~1 ms per iteration everywhere |
| F-260 | **The extra time is a visible share of the run only when the run is short:** 14 % of C101_25's 0.1 s forward run, 0.6-7.3 % of the runs between 0.3 and 3 s, 1.1 % at most on runs over 5 s, 0.01-0.05 % on the 100-customer bucket runs. The search alone differs between layers by more than the extra time (R201, buckets: 202 against 208 s), so whole runs cannot measure it; the time outside LP solves and search per iteration can (its rounds within about 10 % of each other) |
| F-261 | **The C++ example's own time grows with the columns per iteration:** 0.1-0.7 ms at 25 customers, 2.9-3.5 ms per iteration at R201 and RC201 (560 columns per iteration), in the bindings and natively alike; the package's ~1 ms rides on top |
| F-262 | **Native C++ is not an exact reference for the search:** on the same 16 iterations of R201_25 forward its search takes 2.92 s against 2.55 s from Python (15 % more), and on R201_50 forward and R201 with buckets it takes another path (38 and 120 iterations against 41 and 106) to the same LP value. Its time outside LP solves and search is about 0.1 ms per iteration under the bindings' (-0.05 to 0.36; the iteration record kept in Python). Cause of the slower search not checked (the native program's build is the first suspect) |

## 8. `Q-106`'s threshold (proposal)

Stated on the package's extra time per iteration, in milliseconds, not on a ratio: that is what a user pays per
iteration, and a ratio against the C++ example's tiny own time swings from 1.2 to 5x for the same ~1 ms (`F-259`).

**The package counts as "clearly as fast" as the C++ example when, on every run of `speed.toml` on the home server
(median over 5 rounds), the package's extra time is at most 2 ms per iteration, and on the 100-customer bucket runs
(the most columns) at most 5 ms per 1,000 columns.** Today: 0.64-1.16 ms per iteration, 1.1-1.9 ms per 1,000 columns:
the prototype passes. 2 ms is twice today's worst, room for the new stack's features; at 100 customers an iteration
takes 2.5 s (R201, buckets) to 42 ms (C101, forward), so 2 ms is at most 5 % of an iteration there. The per-column
bound catches a cost that grows with the columns, which the per-iteration bound alone could hide on few-column runs.
Measured again at L1.8 and L5.2 with the same file and `speed_table.py`.
