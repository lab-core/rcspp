# `T-1.26`: replaying pricing on recorded duals

Designed with the user 2026-11-27 to 2026-11-30. IDs reserved for this chat: `D-500`+, `F-220`+, `I-100`+.
Decisions `D-500`-`D-512` in `decisions.md`; closes `Q-68`. Code in `C:\dev\rcspp-options` (`../rcspp-dev` belongs to
another chat).

## 1. What it is

The pricer alone, run on the duals a column generation run recorded: the same duals for every pricing setup and
every layer, with no master and no tie-breaking between runs. It answers "what does this setup do on these duals",
not "would this setup converge". It replaces the old engine benchmarks' several algorithms on one dual sequence
(`D-260`).

## 2. The dual file (`D-501`)

`python analysis.py duals <run folder> --output <instance>.duals.json` extracts one from a run that recorded the
`duals` group (`statistics.iterations`). A replay reads only dual files.

One JSON object:

| key | holds |
|---|---|
| `format` | the format's version, 1 |
| `instance` | name, digest of the instance file |
| `rows` | number of master rows; the convexity rows' indices |
| `source` | the run's `run.toml` options (layer, master, stages, graph, tolerances), its commit, machine, status |
| `iterations` | per iteration: `iteration`, `objective` (the LP value), `new_columns`, `proved`, `duals` |

`proved` is true only at the last iteration of a run whose status says pricing proved (`Optimal`); every earlier
iteration priced columns or the loop would have stopped. So only the `duals` group is needed.

## 3. A replay run (`D-500`, `D-502`, `D-503`, `D-505`)

- A `[replay]` block on any run of any layer: `duals` (the dual file), `first`, `last`, `every` (which iterations; all
  by default).
- The runner builds the instance, the graph and the pricer as usual, then calls the pricer once per dual vector with
  the request the loop would send (threshold: the convexity dual minus the tolerance; the run's `timeout_s`).
- One pricing setup per run: the run's `pricing.stages`, in order, as `GraphPricer` runs them.
- Refused in a replay: the `master`, `start` and `integer` blocks, `column_generation` options other than `tolerances`
  and `timeout_s`, the `duals` group. A matrix drops refused cells, as it drops a master a layer has not.
- Checked before the first call: the instance's digest and the row count against the dual file's.
- Open loop: the columns found are counted, then dropped. No master, so nothing continues after the last vector.
- `package` and `cpp-bindings`: one Python replay step in the shared runner code. `cpp-native`: a `--replay <file>`
  flag; its runner writes the duals as plain numbers (one line per iteration) to a temporary file, deleted after the
  run (the program writes JSON but has no reader).

## 4. What a replay records (`D-504`)

The same files and fields as any run, each with its replay meaning:

| field | in a replay |
|---|---|
| `iteration` | the source's iteration number |
| `objective` | the source's LP value at that iteration |
| `lower_bound` | the source's LP value + paths allowed × this call's best reduced cost (when the call proved) |
| `new_columns` | the columns the call found |
| `total_columns` | null |
| `times`, `pricers`, `search` groups | as in a loop |
| `result.json` | status `Replayed`, `proven` (the last call proved), totals: pricing seconds, calls, calls that proved, columns; the dual file's name and digest |

## 5. Checks: `analysis.py replay` (`D-506`)

Replays are aligned on the source's iteration. A check applies to a call when its setup's exact stage finished on
that vector (not stopped by a time limit) and its tolerances are the source's.

Against the source (facts from the dual file):

| the source at this iteration | the replay must | when its relaxation is |
|---|---|---|
| proved | find no column | the same or tighter (larger ng, elementary) |
| found columns | find at least one | the same or looser |

Across replays: two exact runs with the same relaxation disagree on whether a column exists; best reduced costs
differ beyond the tolerance (uncapped runs only: a `max_solutions` cap returns the first paths, not the best); a
tighter relaxation gives a lower best reduced cost than a looser one. Paths are never compared (ties).

Output: a table per iteration, the flags, the time per run and its ratio to a reference run.

Relaxation order: none ⊇ ng k ⊇ ng k′ (k < k′) ⊇ elementary, in paths; it holds for the benchmark's nearest-k
neighbourhoods, which are nested (verified in code: `F-220`).

## 6. Done when (`D-507`, supersedes the roadmap row's)

On C101_25 and R201_25, a dual file from one exact `package` run each (`simple` forward, the default start), replayed
on the three layers by `simple`, `pushing`, `pulling`, `astar` (each direction it has), `simple` with buckets, ng 8 and
elementary: `analysis.py replay` flags nothing and gives time per algorithm and per layer. Diversification,
`ImprovingTabu` and Boost join with their tasks (`T-1.34`, `T-1.35`). No repeats inside a run: rounds (`D-508`).

## 7. Tests (`D-509`)

- Faithful, per layer: a short run records `duals` and `columns`; its dual file replayed with the same stages on the
  same layer finds the same columns at every iteration.
- A small committed dual file (C101_25) for the option tests and the all-features files (`D-372`): a few replay runs
  each, checked by `analysis.py replay`'s checks.
- Refusals: a block a replay cannot use, a digest or a row count that differs, the `duals` group.

## 8. Out of scope (`D-510`)

`Q-68`'s literature instances (ESPPRC with fixed duals): an instance plus one dual vector, a later candidate (`I-100`).
Restarting column generation from a run's columns: a direction (re-run from existing columns), not this task.

## 9. Branch and commits (`D-511`)

`feature/column-generation-replay` from #132's head `97ec7a7e`, in `C:\dev\rcspp-options`. Each commit left
uncommitted for the user's review.

| # | commit |
|---|---|
| 1 | the dual file: `analysis.py duals`, the format, `ANALYSIS.md` |
| 2 | the `[replay]` block, its refusals, the Python replay (`package`, `cpp-bindings`), `OPTIONS.md` |
| 3 | the `cpp-native` replay: the program's `--replay`, its runner |
| 4 | tests: faithful per layer, the committed dual file, the all-features runs |
| 5 | `analysis.py replay`: the checks, the table |
| 6 | the changelog |

Names (`D-512`): block `[replay]` with `duals`, `first`, `last`, `every`; `analysis.py duals`, `analysis.py replay`;
`<instance>.duals.json`; status `Replayed`, field `proven`.

## 10. As built

| # | state |
|---|---|
| 6 | `c0da6420`, accepted and pushed 2026-12-01: `CHANGELOG.md`, one entry under the new features. The PR description in `replay-pr.md`, opened as draft PR #137 on #132. Benchmark suite on `c0da6420`: 739 passed, 1 skipped (Gurobi), 7 min 20 s. The example in the replay worktree's `results/replay-example` (git-ignored): R201_25 with 25 vehicles, ng 8, single-customer start, 14 iterations; 61 replays (simple, backward pulling, bidirectional buckets, A*; none, ng 4, 8, 16, elementary; three layers; greedy alone): the 48 that finished raise no flag, ng 8 gives the source's columns on every layer; the 12 elementary replays and greedy time out at 600 s (`F-225`, `F-227`) |
| 5 | `80fff576`, accepted and pushed 2026-12-01; coded: `column_generation_analysis/commands/replay.py` (`analysis.py replay`: replays grouped by the dual file's digest, the file read at `replay.duals` from the current folder, its checks left out with a warning when missing or changed; a call exact when its `pricers` status proves; the checks of §5, against the source only with the source's tolerances, across replays of the same tolerances; best reduced costs within 1e-6, uncapped runs only; output `replay.md` (flags, a row per replay: median pricing seconds, ratio, columns per iteration), `replay-calls.csv`, `replay-times.csv`; exit 1 on a flag; `--reference TEXT`, the replay whose name holds it), `ANALYSIS.md`'s Replay section, a line in `OPTIONS.md`; `tests/test_analysis_replay.py` (27); the all-features rule against the source replaced by `analysis.py replay` over the benchmark (exit 0); analysis tests and the quick all-features file 167 passed, pre-commit and pyright clean. On C101_25, 15 replays (simple and backward pulling, none and ng 8, elementary from 13; three layers): no flag. The column counts are not compared: elementary finds 41 columns where no relaxation finds 6 (dominance keeps more labels) |
| fix | `167ca454`, accepted and pushed 2026-12-01 (`F-226`) |
| 4 | `a0d6dc35`, accepted and pushed 2026-12-01; coded after the fix: `tests/test_benchmark_replay.py` (59: faithful per layer, plain and fleet with ng 8; the committed file alike on every layer; the result; `run.toml` again; `first`/`last`/`every`; the tolerance; refusals of a file not the instance's; the source master's tolerance; the program's refusals; the temporary file removed), `tests/data/C101_25-package-highspy-exact-artificial.duals.json` (its `folder` made relative), replays in both all-features files (quick 21, large 84; elementary from iteration 13, `F-225`) with two rules: a replay agrees with its source, every layer replays alike; benchmark 712 passed, 1 skipped. The fix (its own commit): a call counts as proved, for `proven` and `proved_iterations`, only when it also found no column (`F-226`) |
| 3 | `73737a7d`, accepted and pushed 2026-12-01; the program's `--replay` (one line per iteration: number, LP value, duals), `--replay-dual-tolerance`, `--replay-cost-scale`, a `ReplayModel` without master, its own refusals; `make_stages` and `make_tolerances` shared; the runner writes a temporary file (`mkstemp`, removed in every case), checks with `--check`, shapes the result with `replay.replay_result`; `REPLAY_LAYERS` gone (every layer replays). C101_25 plain and with 25 vehicles and ng 8: the source's columns and the same bounds on all three layers; benchmark 651 passed, 1 skipped; pre-commit clean but `cppcheck` (`F-224`) |
| 2 | `ef532dd9`, accepted 2026-12-01 with `D-515`, pushed: `options/blocks.py` `Replay` (optional block, `selects`), `options/run.py` (a replay `Run` without `master`, `start`, `integer`; `ReplayRefusedError`, dropped by a matrix; `REPLAY_LAYERS` package and cpp-bindings), `replay.py` (the dual file checked: digest, rows, vehicles; source dual tolerance, cost scale, the loop's bound, the calls), `runner.run_replay`, each Python runner's `build_replay`, `iterations.replay_record`, `run_folder.REPLAY_FIELDS`, `OPTIONS.md`'s `replay` section; options tests (18); benchmark 652 passed, 1 skipped (the `cpp-native` Gurobi master), pre-commit and pyright clean. C101_25: a package run's dual file replayed on `package` and `cpp-bindings` finds the source's 599 columns at each of the 16 iterations |
| 1 | `987c48e1`, reviewed by the user, pushed 2026-12-01 (benchmark: 634 passed, 1 skipped for Gurobi): `column_generation_benchmark/dual_file.py` (write, read and check; no pandas, the runners read it), `Instance.digest()` (Solomon: its file's SHA-256, 12 digits), `analysis.py duals` (`--round`; no `--format`: `add_output_arguments(figures=False)`), `ANALYSIS.md`'s Duals section, `tests/test_analysis_duals.py` (21 tests); pre-commit and pyright clean |

Departures: a dual file is named `<run>.duals.json`, not `<instance>.duals.json` (`D-512`): one file per run, and a
run's name starts with its instance. `convexity_rows` is empty without `instance.vehicles` (`F-221`). Checked on real
runs: C101_25 (16 iterations, 26 rows, the last proved) and C101_25 with 25 vehicles (27 rows, convexity row 26).
