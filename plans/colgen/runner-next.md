# The runner after the first review (`T-1.43`, `T-1.44`): talk of 2026-12-09, work for 2026-12-10

The runner (`runner-design.md`, `T-1.42`) is written and open as a draft PR, `lab-core/rcspp-runner` #1 (branch
`feat/runner`, 8 signed commits, 121 tests, pyright and pre-commit clean, nothing on `main`). The user read the code and
asked for changes before the comparison run. `D-628`-`D-630` are the user's answers (accepted). **Sections 1-4 are
coded (2026-12-10): 7 commits on `feat/runner`, section 7.** Section 5 (`T-1.44`) was decided and coded in another
chat (`D-632`-`D-634`).

## 1. What the user decided

| point | answer |
|---|---|
| names | `spec` becomes `config`, `study` becomes `matrix`; the drivers get an `_api` suffix (`D-628`) |
| the matrix and the batch | not the runner's job: two scripts outside `src/rcspp_runner` (`D-629`) |
| examples | an example run file and an example matrix, a quickstart in the README (`D-630`) |
| the seconds | write them down as a task; the rcspp-2 changes are made tomorrow too (`D-631`, then `D-632`-`D-634`, `T-1.44`) |
| where the output goes | `--output` on the three commands that write (`D-635`, 2026-12-10, section 7) |
| where the commands are | every command a script in `scripts/`, no `__main__.py` (`D-636`, section 7) |
| the parsers | one `make_parser()` per script (`D-637`, section 7) |

## 2. The renames (`D-628`)

| now | becomes | why |
|---|---|---|
| `spec.py`, `Spec`, `read_spec`, `parse_spec`, `spec_digest`, `SpecError` | `config.py`, `RunConfig`, `read_config`, `parse_config`, `config_digest`, `ConfigError` | the word people know; "options" collides with `master.options` |
| the record key `spec_digest` (metadata) | `config_digest` | one name for one thing |
| `study.py`, `study` command, `studies/`, `points/` | `matrix` (a script, section 3), `matrices/` or `examples/`, `generated/<matrix>/` | a base plus axes plus `exclude` is a CI-style matrix; "points" no longer fits |
| `drivers/master_problem.py` | `drivers/master_problem_api.py` | named by the API it drives |
| `drivers/model.py` | `drivers/model_api.py` | same |

The file stays "a run file" in the docs. `v1`/`v2` names were proposed and dropped: they would tie a module to the
submodule numbers, and a later rcspp can share an API.

The driver docstrings must say why there are two (the user's request): the runner exists to run one file on the
reference before the v2 stack (`external/rcspp-1`, `MasterProblem`, tag `colgen-reference-2026-12`) and on the stack
(`external/rcspp-2`, `ColumnGeneration(model, params)` over the user's own model). The two APIs differ in who owns the
LP, so each has its own driver; `load_driver` picks by the API the environment has, and a later rcspp that keeps an
API needs no new driver.

## 3. Where the matrix and the batch go (`D-629`)

The runner runs one file. Orchestration is two scripts in `scripts/`, which import the runner's loader to validate:

- `scripts/make_runs.py MATRIX`: the code of `study.py` moved, writing `generated/<matrix>/<name>.yaml`; it refuses an
  existing folder as now. The `study` subcommand leaves `__main__.py` (the package keeps `stamp` and `run`).
- `scripts/run_folder.py FOLDER [--repeats N] [--python PATH ...]`: runs each `.yml` and `.yaml` of a folder, N times,
  one subprocess per run. Order: repeats outermost, then files, then interpreters innermost, so the runs of one file
  on each version are close in time. A crash does not stop the batch; the exit code is 1 if any run did not finish.
  The run folders are the runner's own (`runs/`, `-r<k>`).

The tests of the moved code load the scripts by path; the check that every committed example is valid replaces the
check on `studies/`.

## 4. Examples and the quickstart (`D-630`)

- `examples/run.yaml`: every key, commented, valid. `examples/matrix.yaml`: today's `studies/ng-and-pricing.yaml`.
- A "Quickstart" section at the top of `README.md`: one run, a matrix, a batch with repeats, what a run folder holds.

## 5. The seconds (`D-632`, `T-1.44`, `F-292`; `I-61` not filed, `D-633`)

`F-289` restated: rcspp-1's statistics give the LP solves (`relaxation_seconds`), the column adds
(`column_add_seconds`), the pricing calls with the adds (`pricing_seconds`) and the engine's search of the run
(`search_seconds`); its overhead is `total - LP - search`. rcspp-2's `Statistics` has `master_seconds` (LP and adds
together), `pricing_seconds` (the calls alone), `integer_seconds`, `total_seconds`, `generated_columns`, `mispricings`:
no split of the master, and no search of the run (the runner sums each stage's seconds from `on_iteration`, so it is
null without the hook).

- **F-292** (probe, 2026-12-09, rcspp-2 `8bb398875`, R201_25, `solve_integer`): `total_seconds` already exists in both
  versions and, in rcspp-2, includes the integer solve: 0.3716 s against 0.3719 s measured around `run()`, then 0.3476
  against 0.3481. The runner's own clock agrees to under a millisecond. rcspp-1's total was not checked.
- **D-631 (proposed, replaced by D-632, accepted 2026-12-10)**, three changes to rcspp-2's statistics:
  `master_seconds` means the LP solves alone, with a new `column_add_seconds` (rcspp-1's pair); a run-level
  `search_seconds`, no hook needed; `total_seconds` excludes the integer solve. No extra clock read: the loop already
  timed each add (`_add_columns`) and each stage already carries its `seconds`. On PR #144 (`D-634`).
- **The code (2026-12-10, commit `bbfd63dd5` on #144, pushed; the stack rebased on it, `D-634`):** `Statistics` gets
  `column_add_seconds` and `search_seconds` (the sum of the pricers' stages' `seconds`, so 0 from a pricer without
  stages; it also holds the stage's extraction of its columns, which rcspp-1's engine-only figure does not);
  `master_seconds` is the LP solve with the objective and duals read; `total_seconds` is the loop's, `integer_seconds`
  beside it (`total + integer` is the whole call); `IterationInfo` gets `column_add_seconds`; the log lines show the
  adds and the search; docs page, changelog, tests (the integer test now checks `total + integer <= wall`, a graph
  pricer's `search_seconds` against its stages). 231 package tests pass, pre-commit clean. The venv's `rcspp` is an
  installed copy, not the worktree's source: test with a `PYTHONPATH` overlay of `python/src/rcspp` plus the venv's
  `_core`. **Heads after the rebase:** #144 `bbfd63dd5`, #150 `5b9dfb239`, #152 `676611e55`, #153 `30660b820`,
  #154 `70633be2a`; the runner's `rcspp-2` pin (`8bb398875`) moves to #154's `70633be2a`.
  The fields, with the same names as rcspp-1 where they exist: `total_seconds`, `master_seconds`,
  `column_add_seconds`, `pricing_seconds`, `search_seconds`, `integer_seconds` (and `generated_columns`,
  `mispricings`); the loop's overhead is `total_seconds - master_seconds - search_seconds`.
- **What the runner does after**: reads `total_seconds` of the library instead of timing the call itself (its own wall
  clock stays in the metadata as a separate figure), and fills `master_seconds`, `column_add_seconds`,
  `search_seconds` and `overhead_seconds` from rcspp-2 directly. `master_and_add_seconds` stays, as a sum. `F-289`
  closes when the overhead can be read from both.

## 6. Tomorrow, in this order

1. The runner: `config` rename, the driver renames and docstrings, `study.py` to `scripts/make_runs.py`, then
   `scripts/run_folder.py`, the examples and the quickstart; one commit each, on `feat/runner` (the draft PR).
   **Done (2026-12-10), with three additions the user asked for: section 7.**
2. rcspp-2: the three statistics changes (`T-1.44`, `D-632`; `I-61` not filed, `D-633`): coded on #144, uncommitted.
3. The runner reads the new statistics (the seconds), and the plan's `F-289` is closed.
4. Then the talk about the comparison run: the 100-customer matrix (the instances are real files in both submodules),
   3 to 5 repeats, the fields that mean the same in both (`runner-design.md` section 8). Open: which commit counts as
   "after" (`8bb398875` may be only part of the v2 stack).

## 7. As built: the runner (2026-12-10, `feat/runner`, `T-1.43`)

Seven commits on `510310e`, in the user's review order, each left uncommitted until approved; the user pushed them
(`origin/feat/runner` at `24959da`, seen 2026-12-10), the eighth (`026a579`, below) was pushed later. 140 tests (121
before), 142 at the eighth, pyright and pre-commit clean.

| commit | what |
|---|---|
| `0e498e9` | `spec` to `config` everywhere: files, classes (`RunConfig`, `GraphConfig`, ...), functions, and the record's keys `config` and `config_digest` (the whole `spec` key, not only the digest) |
| `ed4fbc2` | the drivers `model_api.py` and `master_problem_api.py`; the package docstring says why there are two (who owns the LP) and that `load_driver` picks by API, in API terms: no plan words, the repository is public |
| `c236fd7` | `study.py` to `scripts/make_runs.py`, `Study` to `Matrix`, "point" to "run", `generated/<matrix>/`, `studies/ng-and-pricing.yaml` to `examples/matrix.yaml`, `--output` (`D-635`) |
| `e243ca0` | `scripts/run_folder.py` (order, failures, Ctrl-C), `--output` on `run` and the batch (`D-635`) |
| `6c96c03` | `run` and `stamp` out of `__main__.py` into `run_file.py` and `write_stamp.py` (`D-636`) |
| `5931331` | `make_parser()` in all five scripts, `positive_int`, blank lines and `# MARK:` separators added to `setup_venvs.py` (`D-637`) |
| `24959da` | `examples/run.yaml` (every key, run on both versions: Optimal, 191.8136, 50 iterations each), `tests/test_examples.py`, the README's quickstart, `AGENT.md`'s layout |

What differs from sections 2-4:

- **`__main__.py` is gone**, not trimmed to `stamp` and `run` (section 3's last sentence on the `study` subcommand):
  `D-636`. A script is run as `python scripts/run_file.py FILE`; `run_folder.py` runs `run_file.py` beside it.
- **The matrix example is `examples/matrix.yaml`**, no `matrices/` folder; its test is in `tests/test_examples.py`, with
  one that keeps `examples/run.yaml` complete (its keys must equal the config's fields, so a new key fails the test
  until the example shows it).
- **The batch** takes `--python` once per interpreter (`action="append"`), runs each by the full path `shutil.which`
  gives (a relative path with slashes does not start on Windows: found by the first real run), refuses before running
  when the folder has no run file or an interpreter is missing (exit 2), and on Ctrl-C waits for the run in progress
  (it writes its interrupted record) and stops; that path is tested with a fake, not with a real Ctrl-C.
- **Not exercised:** `setup_venvs.py`'s call to `write_stamp.py` (a rebuild of both environments); `write_stamp.py`
  itself was run on both submodules and wrote the same commit and dirty flag as before.

### Step 3: the new statistics (`026a579`, 2026-12-10)

The `rcspp-2` submodule moves to PR #154's head, `70633be2a` (`.venv-2` rebuilt on it: only that venv, by `pip
uninstall rcspp`, `pip install external/rcspp-2[highspy]` and `scripts/write_stamp.py`, not the whole setup script, which
would also recompile rcspp-1), and the drivers read the library's seconds. The pin and the driver are one commit: with
the pin alone, the newer driver would have read `master_seconds` (now the LP alone) as `master_and_add_seconds`, with
no test failing.

| result field | from rcspp-2 |
|---|---|
| `master_seconds`, `column_add_seconds` | the same names |
| `master_and_add_seconds` | their sum |
| `pricer_call_seconds` | `pricing_seconds` |
| `pricing_seconds` (the old meaning: calls and adds) | `pricing_seconds + column_add_seconds` |
| `search_seconds` | `search_seconds`, no hook needed |
| `solve_seconds` | `total_seconds` (rcspp-1's too: both drivers read the library's) |
| `overhead_seconds` (empty before) | `total_seconds - master_seconds - search_seconds` |
| `other_seconds` | `total_seconds - master_seconds - (pricing_seconds + column_add_seconds)` |

The iteration lines' times follow the same mapping. The runner's own wall clock around the library call is
`metadata.call_seconds` (the name agreed with the user; the integer solve included when asked), beside `wall_seconds`.
`tests/test_drivers.py` checks the relations above in both versions; 142 tests.

- **F-293 (2026-12-10; closes `F-289`):** the overhead and the search can now be read from both versions with the same
  names. Is rcspp-2's `search_seconds` the same quantity as rcspp-1's (a graph pricer's stage also counts extracting its
  columns in rcspp-2)? 3 files (`R201_25`, `RC201_25`, `C201_50`, `ng_size` 8, no integer solve) x 3 repeats x both
  versions on the laptop, the same iterations: the search is 99.5% of the pricers' calls on both, and the two versions'
  medians agree within a few percent in both directions (`C201_50` 1.25 s against 1.22 s, `RC201_25` 0.224 against
  0.225, `R201_25` 0.196 against 0.246, rcspp-2 first); the adds are about half as long on rcspp-2 (0.0016 against
  0.0027 s on `R201_25`) and so is the overhead. No systematic gap shows at this noise; the laptop is not the timing
  reference, so the home server's run settles it.

### Steps 4-5: bucket stages, the batch's timeout and the matrices (`9bbb874`, `414bc3e`, 2026-12-10)

The user asked what else the runner did not support for the comparison. Two things were added, one was refused, one
was found:

| point | answer |
|---|---|
| bucket stages (`D-638`, `9bbb874`) | the stage keys `bucket_width`, `bucket_resource_pos`, `sort_resource_pos` select `BucketAlgorithmParams`; `examples/run.yaml`'s second stage is bucketed |
| a hung run (`D-639`, `414bc3e`) | `run_folder.py --timeout SECONDS` |
| a comparison reader | not written (`D-640`): analysed by hand |
| the artificial start | not in rcspp-2, so the runner only has `single-customer`: the old comparison's iteration counts (artificial start) are not comparable with these |

- **Bucket stages:** resource positions are 0 cost, 1 time, 2 load; the exact stages of the comparison return at most
  1000 columns a round (`max_solutions`), as a bucket stage otherwise returns every negative path and the machine runs
  out of memory (`F-256`); the bidirectional halves meet at half the depot's closing time (C1 618, R2 500, RC2 480;
  C201 would be 1695, no bucket pricing is planned for it).
- **The matrices** `comparison.yaml` (17 runs, 34 with both versions: 10 instances, pricings forward, buckets-c, -r,
  -rc, minus the pairs that do not belong) and `smoke.yaml` (8 runs) are in
  `benchmark-results/colgen/comparison-2026-12/`, with what was checked (`D-640`). The steps on the home server are in
  `comparison-server.md`. 34 runs in the first pass, not 36: C201_50 has the forward pricing only (its depot closes at
  3390).
- **Rehearsal on the laptop (Windows):** the smoke matrix, 8 runs x 2 versions: 16 of 16 finished, iterations, columns
  and LP value equal on all pairs, 52 s.
- **Not exercised on Linux:** the runner never ran there (`bin/python`, `resource.getrusage` for the peak memory, the
  kill): the server's smoke run tests it.

### Steps 6-8: rounds, resume and the stop file (`b6ad917`, `bf5d0df`, `17a04aa`, 2026-12-10)

Asked for while the comparison ran on the home server (smoke and pass A done, pass B going): the server can run a week,
so the batch must survive a stop. The user spotted that "first free `k`" breaks a resume (`D-644`).

| commit | what |
|---|---|
| `b6ad917` | `run_file.py --round K` (`D-644`); `positive_int` moved from `run_folder.py` to `run_file.py` and imported |
| `bf5d0df` | `run_folder.py` skips the rounds that are done, runs again what a stopped batch left, `--retry-timeouts`, `--retry-crashes`, `retried/`, the killed marker, the three refusals before anything runs (`D-645`); the plan is printed first (`N to run, M already done, K skipped`) |
| `17a04aa` | the `STOP` file (`D-646`); 178 tests, pyright and pre-commit clean |

- **Checked with real runs (laptop, both versions):** 1 repeat, then `--repeats 2` ran only round 2; a deleted
  `result.json` made only that run run again, its old folder in `retried/`; a `STOP` touched during a 24-run batch left
  4 folders and removed the file; the batch after it printed `0 to run, 8 already done`.
- **`--repeats` is the total now:** the server's pass B, started with the old batch as `--repeats 4`, numbers the new
  runs `r2` to `r5` by the old rule; the new batch reads those folders the same way (same names), so a later
  `--repeats 5` is a no-op once they are done. Do not update the server's clone while pass B runs: each run starts the
  script from the clone's files.
- **Not done, not wanted (`D-646`):** a `make_runs.py` that writes into a non-empty folder, a separate pause.
- **Marking a kill needs the folder:** that is why the round is named by the batch: it knows the folder of the run it
  killed (the open point of the earlier talk).

### The runner's documents (`754d37d`, 2026-12-10)

Three documents in the runner's `docs/`, asked for by the user while pass B ran: `usage.md` (the commands, their
options, recipes, the exit codes, and the resume and stop behaviour), `run-file.md` (every key of a run file) and
`output.md` (the run folder, the outcomes, every result field, the three clocks, the version differences, the
metadata, and a Python reader). `tests/test_docs.py` keeps them in step with the code (184 tests in all): every script
and option is in `usage.md`, every run file key and algorithm name in `run-file.md`, every key a real run writes in
`output.md`, the Python blocks of `output.md` run against two real runs, the relative links resolve. The example
matrix shows an `exclude`. Pushed with the PR #1, whose description was rewritten (the old one described the
`python -m rcspp_runner` commands). No mention of this plan in the runner (`D-55`).

### The comparison, result (pass B done, 2026-12-10; `comparison-results.md`)

The 17 cases, both versions, five rounds: 170 runs, all `Optimal`. Same status, iterations, columns and LP value in every
case; the medians of `solve_seconds` within `max(5 %, 0.25 s)` in all 17 cases, rcspp-2 faster in 70 of 85 pairs
(the adds and the overhead are about half as long); the first look's `R201_50` forward gap (+6.8 %) was noise (the
five rounds give 50.1-53.9 s and 49.7-53.6 s). The peak memory is 15-18 % higher on rcspp-2 on the two 100-customer
bucket cases, and the time outside the library call 5 times longer with rcspp-1 on them (the driver). The speed rule
(`D-572`) is not changed.

### The next dataset (`D-647`, accepted 2026-12-10)

The user asked for a larger set of runs on rcspp-2 (all instances, many configurations, for later comparisons and more
specific cases); the server can run a week. All 56 Solomon instances of 100 customers are in
`external/rcspp-2/instances/` (plus 46 shorter files, 5 to 75 customers; `RC201_25` only in rcspp-1's folder;
44 are the first customers of the full instance, `C102_50` is a copy of `C102`, byte for byte, and `RC201_12` is
another small problem, with capacity 500). The design is `D-647`; the matrices are in
`benchmark-results/colgen/dataset-2026-12/`, the steps on the server in `dataset-server.md`.

- **Tiers:** 1 the census (the base on the 101 distinct instance files), 2 the configurations on about 12 instances
  chosen from tier 1 (the instance nearest the median time of its family and the slowest that finished), 3 the
  chains on every full instance. The worst case at a 600 s limit is about 103 hours for 620 runs, the average far
  lower; tier 1 gives it.
- **The families** share the depot's closing time, so each has one matrix: half-way 618 C1, 1695 C2, 115 R1, 500 R2,
  120 RC1, 480 RC2; the bucket width a thirtieth of it (21, 56, 4, 17, 4, 16), where the comparison's 20 would give R1
  six buckets.
- **The library's limit reaches into a pricing call:** `R201_50` forward with `timeout_s: 8` stopped at 8.01 s with the
  status `TimeLimit`, the run `finished`, its three iterations recorded; so the batch's kill is a margin (900 s), not
  the limit (`D-639`'s reason corrected).
- **Checked on the laptop:** the tier 1 base ran Optimal on one small instance of each family (so the bucket stage works
  with half-way 115, 120 and 1695, not run before); the five chains of tier 2 ran Optimal on `C101_25` (LP 191.814). On
  `C201_50` the base took 173 iterations and 23 s, against 44 iterations and 4.9 s for the exact forward search: the
  base is not the best everywhere, which is what the dataset is for.
- **Not supported by the runner:** the artificial start, stabilization, column management beyond `max_solutions`, Gurobi
  on the server (the setup installs HiGHS only).

**Tier 1 ran (2026-12-10/11, `dataset-results.md`):** 78 of 101 Optimal, 23 TimeLimit, none killed or crashed; the 23
are run again with longer limits (`D-648`, `dataset-server.md` step 9). **Left for `T-1.43`:** the long runs' results,
tier 2's instances (`Q-162`), tier 3 (the comparison is analysed, `comparison-results.md`; "after" is `70633be2a`, the
head of #154, which holds the whole stack with the statistics); whether the speed rule (`D-572`) stands is not decided
by the comparison's numbers. The runner's `main` still pins `8bb398875` for rcspp-2, which the force-push left on no
remote branch (its copies: local `backup/colgen-statistics-2026-12-10/*` in `../rcspp-dev`): move `main`'s pin by
getting the draft PR merged, or by a small PR of its own (the user's call).
