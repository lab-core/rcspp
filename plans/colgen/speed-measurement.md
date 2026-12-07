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
example's run from Python (the bindings), both medians over 5 rounds. Read the extra time twice: against the C++
example's time outside LP solves and search (how much slower the package is there; +100 % is twice as long), then
against the package's whole run (what it costs in the end). The per-iteration and per-column values, the native
layer and the round spreads: `speed-measurement-tables.md`.

| pricing | instance | iterations | whole run time, package (s) | time outside LP solves and search over the whole run (s): package, C++ from Python | package's extra time over the whole run (s) | package's extra time, as a share of the C++ example's time outside LP solves and search (%) | package's extra time, share of its whole run (%) | package's extra time per iteration (ms) |
|---|---|---|---|---|---|---|---|---|
| forward exact | C101_25 | 16 | 0.10 | 0.018, 0.004 | 0.014 | +406 | 14.24 | 0.90 |
| forward exact | R201_25 | 16 | 2.75 | 0.027, 0.011 | 0.017 | +158 | 0.60 | 1.03 |
| forward exact | RC201_25 | 28 | 1.13 | 0.036, 0.011 | 0.025 | +242 | 2.24 | 0.91 |
| forward exact | C101_50 | 26 | 0.36 | 0.037, 0.011 | 0.026 | +238 | 7.26 | 1.00 |
| forward exact | R201_50 | 41 | 288.05 | 0.090, 0.052 | 0.038 | +73 | 0.01 | 0.93 |
| forward exact | RC201_50 | 44 | 15.79 | 0.081, 0.040 | 0.041 | +103 | 0.26 | 0.94 |
| forward exact | C101 | 63 | 2.62 | 0.143, 0.070 | 0.073 | +105 | 2.79 | 1.16 |
| tabu, then buckets | C101_25 | 37 | 0.67 | 0.037, 0.007 | 0.030 | +399 | 4.46 | 0.80 |
| tabu, then buckets | R201_25 | 15 | 0.36 | 0.021, 0.007 | 0.015 | +217 | 4.08 | 0.97 |
| tabu, then buckets | RC201_25 | 27 | 1.07 | 0.035, 0.011 | 0.024 | +219 | 2.27 | 0.90 |
| tabu, then buckets | C101_50 | 59 | 1.90 | 0.072, 0.020 | 0.052 | +257 | 2.71 | 0.87 |
| tabu, then buckets | R201_50 | 41 | 7.75 | 0.083, 0.040 | 0.043 | +108 | 0.56 | 1.06 |
| tabu, then buckets | RC201_50 | 50 | 6.70 | 0.105, 0.047 | 0.057 | +121 | 0.86 | 1.15 |
| tabu, then buckets | C101 | 161 | 13.63 | 0.308, 0.158 | 0.149 | +94 | 1.10 | 0.93 |
| tabu, then buckets | R201 | 106 | 269.41 | 0.437, 0.369 | 0.068 | +18 | 0.03 | 0.64 |
| tabu, then buckets | RC201 | 88 | 176.79 | 0.360, 0.269 | 0.091 | +34 | 0.05 | 1.04 |

Fixed per iteration, or per column? Over every iteration of every round (the first left out: it holds the start), a
straight line: the time outside LP solves and search in an iteration = a fixed time + a time per new column x its new
columns. The package's extra is its value less the C++ example's (from Python); the adding of columns to the LP alone
in the last two columns. All columns in `speed-measurement-tables.md`.

| pricing | instance | new columns per iteration: median, largest | package's extra fixed time per iteration (ms) | package's extra time per new column (microseconds) | of the extra fixed time, adding columns to the LP (ms) | of the extra time per new column, adding columns to the LP (microseconds) |
|---|---|---|---|---|---|---|
| forward exact | C101_25 | 28, 113 | 0.66 | +1.65 | 0.36 | +1.30 |
| forward exact | R201_25 | 34, 1000 | 0.71 | +0.62 | 0.44 | -0.21 |
| forward exact | RC201_25 | 24, 535 | 0.74 | +0.61 | 0.44 | -0.02 |
| forward exact | C101_50 | 24, 217 | 0.72 | +0.75 | 0.42 | +0.38 |
| forward exact | R201_50 | 76, 1000 | 0.70 | -0.01 | 0.45 | -0.25 |
| forward exact | RC201_50 | 62, 1000 | 0.80 | +0.16 | 0.47 | -0.21 |
| forward exact | C101 | 32, 235 | 0.75 | +0.59 | 0.45 | +0.15 |
| tabu, then buckets | C101_25 | 7, 440 | 0.71 | +0.19 | 0.42 | -0.11 |
| tabu, then buckets | R201_25 | 20, 1000 | 0.71 | +0.36 | 0.40 | -0.18 |
| tabu, then buckets | RC201_25 | 8, 1000 | 0.75 | +0.26 | 0.43 | -0.36 |
| tabu, then buckets | C101_50 | 10, 854 | 0.76 | +0.07 | 0.44 | -0.34 |
| tabu, then buckets | R201_50 | 20, 1000 | 0.80 | +0.06 | 0.46 | -0.40 |
| tabu, then buckets | RC201_50 | 20, 1000 | 0.81 | +0.38 | 0.46 | -0.26 |
| tabu, then buckets | C101 | 6, 1000 | 0.78 | +0.37 | 0.47 | -0.24 |
| tabu, then buckets | R201 | 1000, 1000 | 0.80 | -0.72 | 0.45 | -0.25 |
| tabu, then buckets | RC201 | 1000, 1000 | 0.81 | -0.21 | 0.45 | -0.35 |

| ID | finding |
|---|---|
| F-258 | **The package's extra time is about 1 ms per iteration, whatever the instance and the pricing:** 0.64-1.16 ms on all 16 runs, 25 to 100 customers, 30 to 560 columns per iteration. Per 1,000 columns it ranges from 1.1 to 33.5 ms, so the cost is per iteration, not per column: the column arrays (`D-562`) carry the columns at the C++ example's cost (the column add, 0.15 s against 0.12 s over R201's 59,534 columns) |
| F-259 | **Outside the LP solves and the search the package is much slower, and it sums up to little:** there its time is +18 % to +406 % of the C++ example's (+73 % to +121 % at 50 customers, +18 % to +105 % at 100), while its extra time is at most 1.1 % of the whole run beyond 5 s and its whole run 0.97-1.24x the C++ example's. The large ratios come from the C++ example's small own time (0.2-0.7 ms per iteration at 25 customers), not from a large package cost: the extra stays ~1 ms per iteration everywhere |
| F-260 | **The extra time is a visible share of the run only when the run is short:** 14 % of C101_25's 0.1 s forward run, 0.6-7.3 % of the runs between 0.3 and 3 s, 1.1 % at most on runs over 5 s, 0.01-0.05 % on the 100-customer bucket runs. The search alone differs between layers by more than the extra time (R201, buckets: 202 against 208 s), so whole runs cannot measure it; the time outside LP solves and search per iteration can (its rounds within about 10 % of each other) |
| F-261 | **The C++ example's own time grows with the columns per iteration:** 0.1-0.7 ms at 25 customers, 2.9-3.5 ms per iteration at R201 and RC201 (560 columns per iteration), in the bindings and natively alike; the package's ~1 ms rides on top |
| F-262 | **Native C++ is not an exact reference for the search:** on the same 16 iterations of R201_25 forward its search takes 2.92 s against 2.55 s from Python (15 % more), and on R201_50 forward and R201 with buckets it takes another path (38 and 120 iterations against 41 and 106) to the same LP value. Its time outside LP solves and search is about 0.1 ms per iteration under the bindings' (-0.05 to 0.36; the iteration record kept in Python). Cause of the slower search not checked (the native program's build is the first suspect) |
| F-263 | **The package's extra time is fixed per iteration, not per column (fitted on every iteration, §7's second table):** a fixed 0.66-0.81 ms per iteration over the C++ example on all 16 runs, of which 0.36-0.47 ms is the one call adding the columns to the LP (highspy against the C++ adapter); per new column the package's extra is -0.72 to +0.75 microseconds on 15 runs (+1.65 on C101_25 forward, 113 columns at most, a loose fit), against a total of 1.1-4.3 microseconds per column in the C++ example itself. The cleanest case, R201_50 forward (76 columns per iteration in the middle, up to 1,000): +0.70 ms fixed, -0.01 microseconds per column. Adding the columns costs the package less per column than the C++ adapter (-0.02 to -0.40 microseconds on 13 runs). On R201 and RC201 with buckets almost every iteration has 1,000 columns, so their per-column values rest on few iterations |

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
