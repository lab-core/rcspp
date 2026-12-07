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
