# The runner comparison on the home server: steps

Runs the matrices of `benchmark-results/colgen/comparison-2026-12/` (see its README) on the home server
(`server-setup.md`: Ubuntu 24.04, `leo`, 2 cores, 7.7 GiB, `uv` and `git-lfs` in `~/.local/bin`, `tmux`). Rcspp-1
`a6a3ba08c` against rcspp-2 `70633be2a`, one run file at a time, both interpreters, repeats outermost
(`runner-next.md` section 7). Every command runs on the server, in its ssh session, from the runner's clone. Paste
the output back after each step.

The old server clone (`~/rcspp`, the benchmark) is not touched: the runner has its own clone, `~/rcspp-runner`, and
its own two environments. Its timings compare with each other (same machine, same load), not with the desktop's.

| step | what                               | status                                                       |
| ---- | ---------------------------------- | ------------------------------------------------------------ |
| 0    | on the desktop: push `feat/runner` | done                                                         |
| 1    | the checks                         | done                                                         |
| 2    | Python 3.14                        | done                                                         |
| 3    | clone                              | done                                                         |
| 4    | the two environments               | done (the instances needed a `git lfs pull`, see step 4)     |
| 5    | the matrices                       | done                                                         |
| 6    | the smoke run                      | done 2026-12-10: 16 of 16, all pairs equal                   |
| 7    | pass A: one repeat                 | done 2026-12-10: 34 of 34, all pairs equal                   |
| 8    | pass B: more repeats               | done 2026-12-10: 136 more runs, 170 in all, all Optimal      |
| 9    | the results back to the desktop    | done: smoke, pass A and pass B in `home-server/comparison-2026-12/` |

## 0. On the desktop

The server clones the branch, so the two last commits must be on the remote first:

```sh
git -C c:/dev/rcspp-runner push
```

## 1. The checks

```bash
uname -m                      # x86_64
df -h ~                       # two builds, two environments, the instances: about 4 GB; the last time 15 GB were free
free -h                       # 7.7 GiB, 4 GiB swap
which tmux git git-lfs uv g++ # all present (step 1 of server-setup.md); g++ 13.3 does C++23
systemd-run --user --scope -p MemoryMax=1G true && echo "memory cap works"
uptime                        # load near 0: nothing else is running
```

If `systemd-run --user` fails (no user session over ssh), the cap of step 6 is left out; watch `free -h` instead.

## 2. Python 3.14

The setup script needs 3.14; `uv` installs it beside the others, nothing global:

```bash
uv python install 3.14
uv python find 3.14           # the interpreter's path, used in step 4
```

## 3. Clone

```bash
cd ~
git clone --branch feat/runner https://github.com/lab-core/rcspp-runner.git
cd ~/rcspp-runner
git log --oneline -1          # 414bc3e feat(scripts): kill a run that is still going after a timeout
git lfs install --local
```

The submodules are not initialised here: the setup script does it, and pulls the Solomon instances of
`external/rcspp-2` only (git LFS).

## 4. The two environments

The slow step: each environment compiles rcspp from source (pybind11, C++23, HiGHS). One compile job at a time, as the
heavy template files run a 7.7 GiB machine short of memory with two; and `cmake<4`, as the benchmark's CI:

```bash
cd ~/rcspp-runner
echo "cmake<4" > ~/cmake-constraint.txt
tmux new -s setup
export CMAKE_BUILD_PARALLEL_LEVEL=1 PIP_CONSTRAINT=$HOME/cmake-constraint.txt
"$(uv python find 3.14)" scripts/setup_venvs.py 2>&1 | tee ~/setup-venvs.log
```

Leave the tmux window with `Ctrl-b d` and come back with `tmux attach -t setup`. Expect more than half an hour on this
CPU (no measure of it yet: note it here). It ends with a report; two lines matter:

```text
.venv-1: rcspp a6a3ba08c...
.venv-2: rcspp 70633be2a...
```

and no "both environments report the same rcspp commit" warning. If it stops on an out-of-memory kill, run it again:
it resumes, and `--recreate` is not needed. If CMake fails with a policy or version error, the constraint was not
honoured: paste the log.

Then the stamps and the tests, which also check the new environments on Linux for the first time (peak memory through
`resource.getrusage`, `bin/python`):

```bash
cat .venv-1/rcspp-commit.json .venv-2/rcspp-commit.json | grep '"commit"'
.venv-2/bin/python -m pytest -q
```

The instances are git LFS files, and the setup pulls those of `external/rcspp-2` only. Check that they are real files
(a pointer starts with `version https://git-lfs`), and pull `external/rcspp-1`'s too: `RC201_25` exists only there, and
a run that names an instance finds the first real file among the submodules, so the two versions read the same one.
The first run on the server stopped with `error: instance 'C101_25': ... is an LFS pointer, run git lfs pull there`:

```bash
head -c 40 external/rcspp-2/instances/C101_25.txt; echo      # the instance's title line, not "version https://..."
git -C external/rcspp-2 lfs pull
git -C external/rcspp-1 lfs pull
```

## 5. The matrices

From the desktop, into the clone's root (the runner's own repository does not hold them):

```sh
scp c:/dev/rcspp/benchmark-results/colgen/comparison-2026-12/*.yaml leo@<server>:rcspp-runner/
```

On the server, the run files:

```bash
cd ~/rcspp-runner
.venv-2/bin/python scripts/make_runs.py smoke.yaml --output generated/smoke        # 8 files
.venv-2/bin/python scripts/make_runs.py comparison.yaml --output generated/comparison   # 17 files
ls generated/smoke | wc -l; ls generated/comparison | wc -l
```

## 6. The smoke run

16 runs: 8 files, two versions, two repeats. The laptop took 52 s for them; here, expect minutes, not seconds.
`--timeout 600` kills a run that hangs (none should: these are the small cases):

```bash
tmux new -s runs
cd ~/rcspp-runner
systemd-run --user --scope -p MemoryMax=5G -p MemorySwapMax=0 \
  .venv-2/bin/python scripts/run_folder.py generated/smoke --output runs/smoke --repeats 2 --timeout 600 \
  --python .venv-1/bin/python --python .venv-2/bin/python 2>&1 | tee ~/smoke.log
```

(Without the cap, drop the `systemd-run` line.) It ends with `16 of 16 runs finished`. Then the pairs: each file with
both versions must give the same iterations, columns and LP value (this snippet prints `same` or `DIFF` per pair and
lists the runs without a result):

```bash
.venv-2/bin/python - runs/smoke <<'EOF'
import json
import re
import sys
from collections import defaultdict
from pathlib import Path

seen = defaultdict(dict)
unfinished = []

for folder in sorted(Path(sys.argv[1]).iterdir()):
    name, commit, repeat = re.fullmatch(r"(.*)-([0-9a-f]{9}|nocommit)(?:-dirty)?-(r\d+)", folder.name).groups()

    if not (folder / "result.json").exists():
        unfinished.append(folder.name)
        continue

    r = json.loads((folder / "result.json").read_text())
    seen[(name, repeat)][commit] = (r["iterations"], r["columns"], round(r["objective"], 6), round(r["solve_seconds"], 2))

for key, by_commit in sorted(seen.items()):
    values = list(by_commit.values())
    same = len(values) == 2 and all(v[:3] == values[0][:3] for v in values)
    print(("same " if same else "DIFF ") + " ".join(key), values)

print(len(seen), "pairs;", len(unfinished), "runs without a result:", unfinished)
EOF
```

The tuples are (iterations, columns, objective, `solve_seconds`). Expected: 8 `same` lines for each repeat, none
without a result. The total of the `solve_seconds` of one repeat times the slowdown against the laptop is the scale of
pass A.

**Go / no-go for pass A**: 16 of 16 finished, all pairs `same`, no memory trouble in `free -h` or `dmesg | tail`.

## 7. Pass A: one repeat of the comparison

34 runs. No reliable estimate: the old comparison used another start and the laptop's numbers do not carry over, so
take the smoke's scale, and expect the 100-customer buckets runs and C201_50 (its master is the heavy part) to be the
longest. Each run is killed at 2100 s at most (its own limit is 1800 s), so the worst case is bounded:

```bash
tmux attach -t runs      # or: tmux new -s runs
systemd-run --user --scope -p MemoryMax=5G -p MemorySwapMax=0 \
  .venv-2/bin/python scripts/run_folder.py generated/comparison --output runs/comparison --repeats 1 --timeout 2100 \
  --python .venv-1/bin/python --python .venv-2/bin/python 2>&1 | tee ~/comparison-a.log
```

Check with the snippet of step 6 on `runs/comparison`. A run killed or at its own limit is not a defect: it says which
cases the machine cannot do. Decide pass B from what A took.

## 8. Pass B: more repeats

What was run (the batch before `b6ad917`, where `--repeats 4` means four more, numbered on from `-r2`), in `tmux`:

```bash
systemd-run --user --scope -p MemoryMax=5G -p MemorySwapMax=0 \
  .venv-2/bin/python scripts/run_folder.py generated/comparison --output runs/comparison --repeats 4 --timeout 2100 \
  --python .venv-1/bin/python --python .venv-2/bin/python 2>&1 | tee ~/comparison-b.log
```

Leave the machine alone (no other jobs) and note its load: every run records it in `metadata.json` (`load`). **Do not
`git pull` the runner's clone while it runs:** each run starts `run_file.py` from the clone's files.

### With the newer batch (`b6ad917`, `bf5d0df`, `D-644`-`D-646`)

After pass B, `git pull` in the clone (the branch `feat/runner`), and use the batch as a resume:

- `--repeats N` is the total: the rounds `r1` to `rN`. A round with a `result.json` is skipped, so the same command
  again does what is left; the old folders (`...-r1` to `...-r5`) are read as they are.
- A run that stopped with the batch (interrupted, or left going) is run again, its old folder moved to
  `runs/comparison/retried/`; one killed by `--timeout` or that crashed is skipped unless `--retry-timeouts` or
  `--retry-crashes` is given. The batch prints `N to run, M already done, K skipped` before it starts.
- To stop and keep the run in progress: `touch runs/comparison/STOP` (the batch removes it and exits). Start the same
  command again to go on. Ctrl-C ends the run in progress at once, and that run is run again.

```bash
touch runs/comparison/STOP
```

## 9. The results back

```bash
tar czf ~/comparison-runs.tgz -C ~/rcspp-runner/runs comparison smoke
```

```sh
scp leo@<server>:comparison-runs.tgz .
mkdir -p c:/dev/rcspp/benchmark-results/colgen/home-server/comparison-2026-12
tar xzf comparison-runs.tgz -C c:/dev/rcspp/benchmark-results/colgen/home-server/comparison-2026-12
```

(`home-server/` holds the results, committed once analysed.) The analysis is by hand: per instance and pricing, the
iterations, columns and LP value on both versions (must be equal), then `solve_seconds` split into `master_seconds`,
`search_seconds`, `column_add_seconds` and `overhead_seconds`, and `call_seconds` against `wall_seconds` in
`metadata.json`.

## Things that can go wrong

- **Linux was never run by this runner.** `bin/python` paths, `resource.getrusage` for the peak memory (kilobytes on
  Linux, bytes on macOS) and the process kill are untested here: the smoke is also the test of those. A peak memory
  that is 1000 times too small or large is that unit.
- **The build runs out of memory** (step 4): `CMAKE_BUILD_PARALLEL_LEVEL=1` is set; if it still dies, the 4 GiB swap
  is what is left.
- **A run killed by the cap** (`MemoryMax`): `run_folder.py` reports an `exit` code (probably -9) for it; that case
  needs less memory per round (`max_solutions`) and is not comparable to the others until it does.
- **The load**: the website and the metrics script run alongside; the load of each run is in its metadata.
- **The commits**: the run folders are named after the commit they ran (`a6a3ba08c`, `70633be2a`), and the stamps
  (`rcspp-commit.json`) say what each environment holds. A `-dirty` in a folder name means the submodule had changes
  that the stamp records: say so before comparing.
