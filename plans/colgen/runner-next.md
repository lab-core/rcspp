# The runner after the first review (`T-1.43`, `T-1.44`): talk of 2026-12-09, work for 2026-12-10

The runner (`runner-design.md`, `T-1.42`) is written and open as a draft PR, `lab-core/rcspp-runner` #1 (branch
`feat/runner`, 8 signed commits, 121 tests, pyright and pre-commit clean, nothing on `main`). The user read the code and
asked for changes before the comparison run. Nothing below is coded yet. `D-628`-`D-630` are the user's answers
(accepted); `D-631` is a proposal for rcspp-2 and stays **proposed**.

## 1. What the user decided

| point | answer |
|---|---|
| names | `spec` becomes `config`, `study` becomes `matrix`; the drivers get an `_api` suffix (`D-628`) |
| the matrix and the batch | not the runner's job: two scripts outside `src/rcspp_runner` (`D-629`) |
| examples | an example run file and an example matrix, a quickstart in the README (`D-630`) |
| the seconds | write them down as a task; the rcspp-2 changes are made tomorrow too (`D-631`, `T-1.44`) |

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
2. rcspp-2: the three statistics changes (`T-1.44`, `D-632`; `I-61` not filed, `D-633`): coded on #144, uncommitted.
3. The runner reads the new statistics (the seconds), and the plan's `F-289` is closed.
4. Then the talk about the comparison run: the 100-customer matrix (the instances are real files in both submodules),
   3 to 5 repeats, the fields that mean the same in both (`runner-design.md` section 8). Open: which commit counts as
   "after" (`8bb398875` may be only part of the v2 stack).
