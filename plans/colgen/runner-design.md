# The runner (`T-1.42`): design talk of 2026-12-09

Repository `lab-core/rcspp-runner` (`D-617`-`D-621`). Decisions `D-622`-`D-627`, all **proposed** (`D-627` shrunk the
same day, section 8): the user has not answered yet. Code facts checked 2026-12-09 in `external/rcspp-1` (`a6a3ba08c`)
and `external/rcspp-2` (`8bb398875`).

## 1. The two versions (what the design must live with)

| | rcspp-1 | rcspp-2 |
|---|---|---|
| the loop | `MasterProblem(master_solver)`, `ConvexityRow`, `master.add_pricer`, `ColumnGeneration(master, params)` | `ColumnGeneration(model, params)` over the user's own `highspy` / `gurobipy` model, `cg.add_pricer` |
| start | `ArtificialColumns` or `NoInitialization` + `master.add_columns` | the user's own variables in the model (`D-558`) |
| tolerances | `Tolerances` objects (`AbsoluteTolerances` 1e-9, ...) | one float `reduced_cost_tolerance` 1e-9; the loop takes the larger of it and the solver's |
| iteration info | `lower_bound`, `relaxation_seconds`, `search_seconds`, `column_add_seconds`, groups by `StatisticsParams` | `master_seconds` (LP solves, reads and column adds together), `pricing_seconds`, `PricerInfo.proved`, always built for the hook |
| result | status, objective, `lower_bound`, iterations | status, objective, iterations, statistics (`D-553`) |
| same in both | `rcspp.graph`, `AlgorithmParams` (30 fields, equal), `rcspp.presets`, highspy 1.16.1 | |

- **F-289:** rcspp-2 has no LP-only time and no per-run search time. `D-572`'s overhead (total - LP - search) cannot be
  read from its statistics. What exists: each stage's own `seconds` in `PricerInfo.stages` (the search, summed by the
  hook) and `master_seconds` (LP and column adds together). The rule is to restate on total - master (with adds) -
  search at the speed gate; not decided here.
- pyright runs in `.venv-2` only: the names only rcspp-1 has (`MasterProblem`, ...) do not exist there. A driver for
  rcspp-1 reaches them through the module object, typed `Any`.
- pytest is in `.venv-2` only: the integration test starts each venv's interpreter as a subprocess on `C101_5`.

## 2. The YAML (`D-622`)

One file, one run; the same bytes run in either venv. The file names no version: the venv decides, the record holds
the commit. Typed frozen dataclasses (`kw_only`), ruamel.yaml in safe mode (YAML 1.2), unknown and duplicate keys
refused with the key's path (`pricing.stages[1].algoritm`). Defaults live in the dataclasses; the record stores the
expanded spec.

```yaml
name: c101-25-exact          # label only, the folder name; default: the file's stem
instance: C101_25            # a name, or a path (section 6)
graph: {ng_size: 8}          # 0: no ng-routes
master: {solver: highspy, threads: 1, options: {}}     # options passed to the solver as they are
pricing:
  stages:                    # a stage: `algorithm` + the engine's AlgorithmParams fields by name
    - {algorithm: simple}
start: single-customer       # the only value for now
limits: {max_iterations: null, timeout_s: null}        # null: none
reduced_cost_tolerance: 1.0e-9
solve_integer: false
record: {iterations: [], solution: true, process: true, log_frequency: 10}
```

- The vocabulary is what both versions honour. A key one version cannot honour (a later `stabilization`, or
  `start: artificial`) makes that version's driver stop with the commit named; never ignored.
- `record.iterations`: `false`, or the extra groups of each line (`times`, `pricers`, `duals`); the core line is
  always written (section 4). Default `[]`: a reader of two runs needs the core.
- `spec_digest`: sha256 over the canonical JSON of the expanded spec without `name`. Equal digest = the same question.

## 3. The old record formats (`D-623`)

Rule: a field keeps its old name and its old meaning where a version can give it, and is `null` where it cannot (never
absent); a new quantity gets a new name. So one reader reads the 240 old rounds and the new runs.

| old file | now | note |
|---|---|---|
| `result.json` | kept, flat | status, objective, lower_bound, iterations, columns, artificial_columns, master_seconds, pricing_seconds, other_seconds, search_seconds, column_add_seconds, overhead_seconds, solve_seconds, integer_status, integer_objective, integer_seconds, gap, process_peak_memory_bytes, process_processor_seconds, solution_columns; written last and whole |
| `iterations.jsonl` | kept | core: iteration, objective, lower_bound, new_columns, total_columns, elapsed_seconds; groups `times`, `pricers` (stages with `extended_labels`), `duals`; flushed per line |
| `solution.json` | kept | `lp`: objective, columns (id, value, cost, path, rows), artificial_columns, duals; `lp: null` with `lp_missing` |
| `metadata.json` | kept, trimmed | `source` (commit, uncommitted_changes, changes_digest), `versions`, `machine`, `load` (same keys), start, end, wall_seconds, exit_code, outcome |
| `run.toml` | `run.yaml` | the file, copied as is (`D-608`) |
| `log.txt` | kept | the `rcspp.column_generation` and engine loggers, the runner's errors |

- Dropped: `command.txt` (the file is the command), `code` (build paths, CMake options: the venv replaces them),
  `benchmark` (processes; threads are in the spec), `lp_solved_again_seconds`, `solution_check` (comes back with the
  integer solve in a study), the groups `master_values` and `columns`, the dual file and replay (`D-532`), the
  benchmark's `benchmark.toml`, `summary.*`, `status.txt`, `STOP`.
- rcspp-2's `master_seconds` (LP and adds together) is not the old `master_seconds` (LP only): it is written as the new
  `master_and_add_seconds` (rcspp-1: relaxation + column add); the old `master_seconds` stays null there.
  `search_seconds` is the sum of the stages' seconds in both (the hook sums them; rcspp-1 also has it itself).
  `other_seconds` as before.
- `lower_bound` is null from rcspp-2 (`D-534`).

## 4. The record (`D-625`)

```text
runs/<name>-<commit9>-r<k>/      k: the next free number, so repeats never overwrite
  run.yaml  metadata.json  iterations.jsonl  solution.json  log.txt  result.json (last)
```

- `metadata.json` adds: `spec_digest`, `spec` (expanded), `instance` (path, sha256), `runner` (this repository's commit
  and dirty digest, by git at run time), `source` (section 5), `machine.hostname` (`D-617`: recorded; the repository
  is public and `runs/` is ignored), `argv`.
- `outcome`: `finished`, `crashed` (the traceback in `log.txt`, a `result.json` with status `Error`), `interrupted`.
  The runner writes it itself (`try`/`finally`); no benchmark process around it.
- The load is sampled by a thread (psutil, 1 s): other processes' CPU mean and max, memory, frequency, battery. psutil
  is the runner's dependency, in both venvs.
- Two drivers, `master_problem` (rcspp-1) and `model` (rcspp-2), chosen once by `hasattr(rcspp.column_generation,
  "MasterProblem")`; each builds master, pricer, start, params and the hook, runs, and returns the same plain dict.
  Instance and graph code is shared (the VRP example's `instance.py` and `graph.py`, ported, `D-603`).
- The hook is always set (the core line needs it) and costs microseconds per iteration; `iterations: false` removes it
  for a pure timing run.

## 5. The commit and the digest (`D-626`)

- The install is a copy of the submodule's tree at build time, so git at run time describes the tree, not the code
  that ran. The runner reads `sys.prefix/rcspp-commit.json` and checks that `rcspp.__file__` lies under `sys.prefix`.
- The stamp gains, written by setup right after the install: `dirty` and `dirty_digest` (tracked diff plus the
  contents of untracked, not ignored files: the build copies them; the old digest left them out) and
  `install_digest`: sha256 over the installed `rcspp` package's files (sorted relative path and bytes, the compiled
  `_core` included).
- At run time the runner recomputes `install_digest` (10 MB, tens of ms) and records `stamp_matches_install`. False
  means the install changed after setup: a reader should not trust it. A missing stamp gives `commit: null`; the run
  goes on.
- Record keys: `source.commit`, `source.uncommitted_changes`, `source.changes_digest` (the old names),
  `source.install_digest`, `source.stamp_matches_install`. The setup calls `python -m rcspp_runner stamp` of each
  venv, so the digest code is written once, in the runner.

## 6. The instance

`instance: C101_25` finds the first real file `C101_25.txt` in `external/rcspp-N/instances/` (an LFS pointer, which
starts with `version https://git-lfs`, is skipped: only one submodule has its files); a value with a separator or an
extension is a path. The record keeps the file's path and sha256; a reader can tell two runs read the same file.

## 7. The generator (`D-624`)

`python -m rcspp_runner study studies/<study>.yaml` writes `runs/<study>/points/<point>.yaml`, one run file per point,
and nothing else. The study file is committed (it is the description); the points are derived and ignored.

```yaml
base: {instance: C101_25, pricing: {stages: [{algorithm: simple}]}}    # or `base: path/to/run.yaml`
axes:                        # the product; a key is dotted, a value is anything
  instance: [C101_25, R201_25, RC201_25]
  graph.ng_size: [0, 8]
  pricing:                   # a mapping: its keys are the labels
    exact: {stages: [{algorithm: simple}]}
    tabu-first: {stages: [{algorithm: tabu, max_solutions: 20}, {algorithm: simple}]}
exclude: [{instance: RC201_25, graph.ng_size: 0}]
```

- A point is named `instance-C101_25__graph.ng_size-8__pricing-exact`; each is validated by the runner's loader;
  the count is printed; an existing `runs/<study>/points/` is refused, never mixed.
- No `zip`, no `[[runs]]`-like extras (a hand-written file in the folder is a run too), no repeats or rounds, no
  execution: the order and the loop over the venvs are a later step, when a study needs them.

## 8. Comparing two versions (`D-627`)

Not a command of the runner. The repository is a runner: one file in, one run folder out, in the environment it is
started from; the two venvs only let the same file run on either version without a rebuild. A comparison is a reader
of two run folders, a script written when the first study needs it, outside `src/rcspp_runner`. The record already
holds what it needs (`spec_digest`, `instance`, `versions`, `machine.hostname`, `source`, the iteration lines).

What that reader would check, for the first study (equal iterations and LP values):

| step | rule |
|---|---|
| comparable | both finished; equal `spec_digest`, `instance` digest, python, numpy, highspy and HiGHS versions, `machine.hostname`; commits not null and `stamp_matches_install` true; `iterations.jsonl` in both |
| warnings | same commit twice; either dirty (the digest shown); other-CPU load mean above 20 % |
| gate | both `Optimal`; final objective equal to 1e-6 relative (`D-139`) |
| iterations | `iterations` equal; per iteration `new_columns` and `total_columns` equal, `objective` to 1e-6 relative; the first failing iteration printed with both lines |
| informative | max relative LP difference, `integer_objective`, the times side by side (no verdict: the speed rule is a later step, `F-289`) |

Equal iterations are not guaranteed by the two loops (rcspp-2 takes the larger of its tolerance and the solver's,
rcspp-1 uses its own): a first divergence is a finding about the packages, not a fault of the check.
