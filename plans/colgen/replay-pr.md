<!-- markdownlint-disable -->
<!-- The PR description, paste-ready: the first line is the title, the rest the body. -->

feat(benchmark): replays of a run's duals, on every layer, checked by analysis.py replay

# Replays of a run's duals in the column generation benchmark

Comparing two pricing setups through whole column generation runs mixes two things: what the pricer does on a given set of duals, and where the master goes with the columns it gets back. A replay keeps only the first. A run records its duals once. They go into a dual file, and any number of runs then price exactly those duals, on any layer, with no master. Each run gets one call per recorded iteration, with the request the loop would have sent. `analysis.py replay` then checks the replays against their source and against each other, using what the route relaxations guarantee, and gives the pricing time of each setup.

Base: `feature/column-generation-analysis` (#132).

## How it is used

```sh
# 1. a run that records its duals (statistics.iterations = ["duals", ...])
python benchmark.py source.toml --build <build> --output results/source
# 2. its duals, iteration after iteration, into a dual file
python analysis.py duals results/source --output results/duals
# 3. runs with [replay] duals = "results/duals/<run>.duals.json", any layer, any pricing
python benchmark.py replays.toml --build <build> --output results/replays
# 4. the checks and the times
python analysis.py replay results/replays --reference package-exact-ng8 --output-folder results/analysis
```

## What changes

**The dual file** (`analysis.py duals`)

- `<run>.duals.json` holds, for each iteration: the duals, the LP value, the number of columns found, and whether pricing proved that no improving column was left. It also holds the instance's digest (for Solomon files, the file's SHA-256), the master's rows and convexity rows, and the source run's options and records. It is a file to keep or share. The committed `tests/data/C101_25-package-highspy-exact-artificial.duals.json` is one example.

**The `[replay]` block** (`duals`, the file; `first`, `last`, `every`, the iterations it keeps)

- A replay builds the run's instance, graph and pricer as usual. Before the first call, it checks the dual file against the instance: the digest, the number of rows and the fleet size.
- It then calls the pricer once per kept dual vector, with the request the loop would have sent. The threshold is the convexity dual minus the loop's reduced-cost tolerance, never below the source master's dual tolerance. Each call gets the run's `timeout_s`. The columns found are counted, then dropped.
- It records `iterations.jsonl` and `result.json` like any run, with the status `Replayed`.
  - In `iterations.jsonl`, `objective` is the source's LP value. `lower_bound` is the bound a proving call gives.
  - In `result.json`, `proven` holds when the last call proved. The result also gives the pricing seconds, the calls, the calls that proved and the columns, plus the dual file's name and digest.
- A call counts as proved only when it is exact and finds no column, the same rule as the dual file's own `proved` field.
- A replay has no master, start or integer solve.
  - It refuses those blocks.
  - It refuses the `column_generation` options other than `tolerances` and `timeout_s`.
  - It refuses the `duals` and `master_values` groups.
  - A matrix drops the points it refuses, as it drops a master a layer lacks.
- The `package` and `cpp-bindings` runners share one replay step in Python.
- The `cpp-native` program takes `--replay <file>`, a file of plain numbers with one line per iteration (its number, the LP value, the duals). It also takes `--replay-dual-tolerance` and `--replay-cost-scale`, which its runner reads from the dual file. The runner writes that file to a temporary path, checks the flags with `--check` before touching the run's folder, and removes the file in every case.

**The checks** (`analysis.py replay`)

- Replays are grouped by dual file and aligned on the source's iterations. A call is exact when its pricer's status proves (`Optimal`, `Infeasible`, `NotApplicable`). Route relaxations are ordered none, then ng by size, then elementary; the benchmark's nearest-neighbour sets are nested, so each one allows a subset of the routes the looser ones allow.
- Against the source, with the source's tolerances:
  - where the source proved no column was left, a replay with the same or a tighter relaxation finds none;
  - where the source found columns, an exact call with the same or a looser relaxation finds at least one.
- Across replays with the same tolerances:
  - where an exact call proves no column is left, a replay with the same or a tighter relaxation finds none;
  - for uncapped exact calls, the best reduced cost is the same with the same relaxation (within 1e-6), and never lower with a tighter one.
- Column counts and paths are never compared: dominance and ties make them differ between correct setups.
- The output is `replay.md`, with the flags, then one row per replay: its rounds, its median pricing seconds, its ratio to the `--reference` replay, and the columns found at each iteration, below the source's own row. The same data is in `replay-calls.csv` and `replay-times.csv`. The exit code is 1 when a check flags a call and 2 on an error. A replay that did not finish (for example a timeout) is reported as a warning and left out.

**Docs**

- `benchmarks/column_generation/OPTIONS.md` (`replay`) and `ANALYSIS.md` (Duals, Replay).
- `CHANGELOG.md` (one entry under the new features).

## Tests

- **The dual file:** `test_analysis_duals.py` (21 tests). It covers writing, reading and checking the file, and its refusals.
- **The block's options:** 18 tests in `test_benchmark_options.py`.
- **Replays:** `test_benchmark_replay.py` (59 tests).
  - On every layer, a run's own duals give its columns back at every iteration with the same bounds, both plain and with a fleet and ng-routes.
  - The result's fields; a replay run again from its `run.toml`; `first`, `last` and `every`; a larger tolerance.
  - The refusals:
    - a dual file of another instance or fleet;
    - a selection that keeps no iteration;
    - another format, a file that is not a dual file, a missing file;
    - the program's own refusals.
  - The temporary file is removed in every case.
  - The committed dual file gives the same columns and bounds on all three layers.
- **The checks:** `test_analysis_replay.py` (27 tests) builds replay folders by hand and covers:
  - each flag;
  - relaxations, tolerances, capped calls and timeouts;
  - the reference and the output files.
- **All features:** both all-features files replay the committed dual file. The quick file has 21 replays and the large file 84; their elementary replays start at iteration 13. Their test runs `analysis.py replay` over the benchmark and expects exit code 0.
- **Suite results:**
  - The benchmark's suite passed at the tests commit (712 passed, 1 skipped for the `cpp-native` Gurobi master).
  - The analysis tests and the quick all-features file passed after the checks commit (167 passed).
  - pre-commit and Pyright are clean on the changed files. `cppcheck` was skipped because it is not installed on the machine.
- **By hand, C101_25:** 15 replays (simple and backward pulling; no relaxation, ng 8 and elementary; three layers). No flag.
- **By hand, R201_25 with 25 vehicles:** the source is one exact `package` run with ng 8 and the single-customer start (14 iterations, the last one proving). It was replayed 61 times: simple, backward pulling, bidirectional buckets and A*, each with no relaxation, ng 4, ng 8, ng 16 and elementary, on the three layers, plus a greedy search.
  - The 48 replays that finished raise no flag.
  - Every ng 8 replay of the simple algorithm and A* finds the source's column counts at every iteration, on every layer. Each algorithm and relaxation finds the same counts on the three layers.
  - At the source's last iteration, no relaxation still finds 43 columns and ng 4 finds 16, while ng 8 and ng 16 find none.
  - ng 16 costs 17 to 200 times the time of ng 8.

## Not in this PR

- **Elementary replays of whole sequences are too slow on 25 customers.** C101_25 from the big-M start ran past 10 minutes, and R201_25 from the single-customer start timed out at 600 s in the first round on every layer and algorithm. The all-features files start elementary replays at iteration 13.
- **The greedy search, capped at 50 solutions, timed out on R201_25.** It takes milliseconds while 50 improving paths exist and seconds after that (14 s, 18 s and 32 s for iterations 6 to 8). Iteration 9 did not finish in the remaining 570 s. This is the heuristic's behaviour when fewer improving paths are left than its cap; this PR does not change it.
- **Bidirectional buckets returns far more columns than the other algorithms,** for example 338,890 at R201_25's first iteration against 2,127 for the simple algorithm, with the same relaxation. A replay counts them and drops them; the checks do not compare counts.
- **Replays of the diversification strategies, `ImprovingTabu` and Boost** come with their own tasks.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
