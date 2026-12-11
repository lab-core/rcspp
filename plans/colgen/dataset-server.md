# The dataset's tier 1 on the home server: steps

Runs the 101 files of `benchmark-results/colgen/dataset-2026-12/` (tier 1 of `D-647`: the base configuration on every
Solomon instance file, rcspp-2 only) on the home server, in the runner's clone made for the comparison
(`comparison-server.md`: `~/rcspp-runner`, its two environments, `tmux`, `systemd-run`). Every command runs on the
server, in its ssh session, from the clone, unless the step says the desktop. Paste the output back after the steps
marked so.

The runs are one at a time on one core, in the order of the file names (the shorter instances of an instance before
the full one, the families in the order C1, C2, R1, R2, RC1, RC2). Each is cut at 600 s by the library (status
`TimeLimit`: the run is finished, with what it did recorded) and killed at 900 s by the batch if it hangs. The worst
case is 101 times 600 s, about 17 hours; the real total is not known (pass B's biggest run, `R201` forward and buckets
on 100 customers, took 250 s). The first families give the scale.

| step | what                                   | status      |
| ---- | -------------------------------------- | ----------- |
| 1    | nothing else is running                | done        |
| 2    | update the clone                       | done        |
| 3    | the instances are real files           | done        |
| 4    | the matrices                           | done        |
| 5    | the dry run, and one small run         | done        |
| 6    | tier 1                                 | done (2026-12-10/11, 4.7 h) |
| 7    | the progress, stop and resume          |             |
| 8    | the results back to the desktop        | done (`dataset-results.md`) |
| 9    | the long runs of the 23 time-limit runs | started 2026-12-11 |

## 1. Nothing else is running

```bash
tmux ls                       # no batch going (pass B ended)
uptime                        # load near 0
df -h ~                       # the runs keep the duals of every round: expect tens of MB, up to a few hundred
free -h
ls ~/rcspp-runner/runs/       # comparison, smoke: they stay where they are
```

Pass B's folders stay in `runs/comparison`: the dataset goes to its own folder, `runs/dataset`.

## 2. Update the clone

Only now: a `git pull` while a batch runs would change the files that its next run starts.

```bash
cd ~/rcspp-runner
git status --short            # no modified file (the matrices copied earlier show as untracked: fine)
git pull
git log --oneline -1          # the commit that adds `--dry-run` (after 754d37d)
.venv-2/bin/python scripts/run_folder.py --help | grep dry-run     # the option is there
git submodule status          # rcspp-2 70633be2a and rcspp-1 a6a3ba08c: unchanged by the pull
grep '"commit"' .venv-2/rcspp-commit.json     # 70633be2a...
```

If the submodules changed, the environments no longer hold what the clone says: run
`.venv-2/bin/python scripts/write_stamp.py --help` and `scripts/setup_venvs.py` again before going on (paste the output
first). The run folders are named after the commit the stamp holds, so tier 1's are `...-70633be2a-r1`.

## 3. The instances are real files

The shorter instances come from rcspp-2's folder and are git LFS files; a pointer instead of a file stops a run with
`is an LFS pointer`. All of them at once:

```bash
git -C external/rcspp-2 lfs pull
grep -l '^version https://git-lfs' external/rcspp-2/instances/*.txt | head      # nothing
ls external/rcspp-2/instances/*.txt | wc -l                                      # 105
```

The folder holds 105 files: the 56 full instances, 46 shorter ones, and `toy.txt`, `C102_test.txt` and
`C102_0_test.txt`, which are not dataset instances; tier 1 runs 101 of them (`C102_50.txt` is a copy of `C102.txt`
and is left out). Only the first command matters: it prints nothing when every file is real. The batch itself also
resolves every instance before its first run (step 5's dry run), so this step is the one that tells why.

## 4. The matrices

From the desktop, into the clone's root:

```sh
scp c:/dev/rcspp/benchmark-results/colgen/dataset-2026-12/tier1-*.yaml leo@<server>:rcspp-runner/
```

On the server, the run files, one folder for the six matrices:

```bash
cd ~/rcspp-runner
for family in C1 C2 R1 R2 RC1 RC2; do
  .venv-2/bin/python scripts/make_runs.py tier1-$family.yaml --output generated/t1-$family
done
mkdir generated/tier1 && mv generated/t1-*/*.yaml generated/tier1/ && rmdir generated/t1-*
ls generated/tier1 | wc -l    # 101
ls generated/tier1 | head -3  # instance-C101_10__pricing.stages-base.yaml, _25, _50 (by name, not by size)
```

Each `make_runs.py` checks its run files as `run_file.py` does and writes nothing if one is not valid: an error here is
a bad matrix or a missing instance, and is read before anything runs. Per family: C1 20, C2 14, R1 26, R2 16, RC1 14,
RC2 11.

## 5. The dry run, and one small run

The dry run does every check of the batch (the run files, the interpreter, every instance resolved to a real file, the
stamps, the run folders already there) and prints what would be run, without running anything. Any missing instance or
unpulled LFS pointer is listed, all at once, and the exit code is 2:

```bash
.venv-2/bin/python scripts/run_folder.py generated/tier1 --output runs/dataset --dry-run | head -3
# 101 to run, 0 already done, 0 skipped
#   would run [1/101] instance-C101_10__pricing.stages-base.yaml with .../.venv-2/bin/python, repeat 1
```

Then one small run, for the rest (the file, the folder, the result):

```bash
.venv-2/bin/python scripts/run_file.py generated/tier1/instance-C101_5__pricing.stages-base.yaml --output runs/try
ls runs/try/*/                # run.yaml metadata.json iterations.jsonl solution.json log.txt result.json
grep -o '"status": "[A-Za-z]*"' runs/try/*/result.json     # Optimal
rm -r runs/try
```

## 6. Tier 1

In `tmux`, with the memory cap (without `systemd-run`, drop its line; `free -h` then tells the story):

```bash
tmux new -s dataset
cd ~/rcspp-runner
systemd-run --user --scope -p MemoryMax=5G -p MemorySwapMax=0 \
  .venv-2/bin/python scripts/run_folder.py generated/tier1 --output runs/dataset --timeout 900 \
  2>&1 | tee ~/dataset-tier1.log
```

Only rcspp-2 runs: the interpreter that starts the batch is the only one (no `--python`). It checks as the dry run
did, and prints
`101 to run, 0 already done, 0 skipped`, then `[i/101]` for each run, and ends with how many finished and which did
not. Leave the window with `Ctrl-b d`, come back with `tmux attach -t dataset`. Leave the machine alone and **do not
`git pull`** while it runs.

## 7. The progress, stop and resume

The progress, from a second ssh session (outcomes, the statuses of the finished runs, the time they took, and the ten
slowest):

```bash
.venv-2/bin/python - runs/dataset <<'EOF'
import json
import sys
from collections import Counter
from pathlib import Path

root = Path(sys.argv[1])
outcomes = Counter()
statuses = Counter()
done = []

for folder in sorted(p for p in root.iterdir() if p.is_dir() and p.name != "retried"):
    metadata = folder / "metadata.json"
    outcome = json.loads(metadata.read_text())["outcome"] if metadata.exists() else "no metadata"
    outcomes[outcome] += 1

    if (folder / "result.json").exists():
        r = json.loads((folder / "result.json").read_text())
        statuses[r["status"]] += 1
        done.append((r["solve_seconds"], folder.name, r["status"], r["iterations"], r["columns"]))

print("outcomes:", dict(outcomes))
print("statuses of the finished:", dict(statuses))
print(f"solve_seconds of the finished: {sum(d[0] for d in done) / 3600:.2f} h in all")

for seconds, name, status, iterations, columns in sorted(done, reverse=True)[:10]:
    print(f"{seconds:9.1f} s  {status:10}  {iterations:5} it  {columns:7} col  {name}")
EOF
```

`running` is the run in progress; `killed` a run that went on past 900 s; `crashed` a run that raised (a library error,
or the memory cap: the log of the folder says which). A `TimeLimit` among the statuses is not a defect: it says which
instances the base cannot solve in 600 s, and tier 2 is chosen among the ones that finished.

- **Stop and keep the run in progress:** `touch runs/dataset/STOP`. The batch finishes the run it is on, removes the
  file and exits with 1. A `STOP` present at the start stops it before the first run.
- **Go on:** the same command as step 6. It prints how many are done and skipped, and runs what is left. A run that
  stopped with the batch (interrupted, or left going by a dead batch) is run again, its old folder moved to
  `runs/dataset/retried/`; a killed run is skipped unless `--retry-timeouts` is added, a crashed one unless
  `--retry-crashes`.
- **Ctrl-C** ends the run in progress at once; that run is run again on resuming.
- **The ssh session dies:** `tmux` keeps the batch. If the machine itself restarted, start `tmux` and step 6 again.

## 8. The results back

When the batch says `101 of 101 runs finished` (or says which did not):

```bash
tar czf ~/dataset-tier1.tgz -C ~/rcspp-runner/runs dataset
cp ~/dataset-tier1.log ~/rcspp-runner/runs/dataset-tier1.log
ls -lh ~/dataset-tier1.tgz
```

```sh
scp leo@<server>:dataset-tier1.tgz .
mkdir -p c:/dev/rcspp/benchmark-results/colgen/home-server/dataset-2026-12
tar xzf dataset-tier1.tgz -C c:/dev/rcspp/benchmark-results/colgen/home-server/dataset-2026-12
```

(`home-server/` of the plan repo holds the results; the matrices are in `benchmark-results/colgen/dataset-2026-12/`.)
Then the analysis: the `solve_seconds` by instance and family, the instances that did not finish, and the choice of
tier 2's instances by the rule in the dataset's README (in each family, the full instance nearest the median
`solve_seconds` among those that finished, and the slowest one that finished).

## 9. The long runs (`D-648`)

The 23 runs of tier 1 that ended `TimeLimit` again with a longer library limit, in a folder of their own. Not
`--retry-timeouts`: a run at its library limit is `finished`, the flag is for runs the batch killed, and a run file with
another limit has another config digest (the batch would stop on it). So: copies of the 23 run files with
`limits.timeout_s` changed, and `runs/dataset-long` as the output. A holds the 11 that did many iterations (4 h, kill
at 14,700 s), B the 12 whose first exact call took the whole 600 s (1 h, kill at 3,900 s); the cap of 5 GB stays.

```bash
cd ~/rcspp-runner
mkdir -p generated/long-a generated/long-b
for n in C202 C203 C203_75 C204 C207 C208 R202 RC202 RC203 RC205 RC206; do
  cp generated/tier1/instance-${n}__pricing.stages-base.yaml generated/long-a/
done
for n in R203 R204 R205 R206 R207 R208 R209 R210 R211 RC204 RC207 RC208; do
  cp generated/tier1/instance-${n}__pricing.stages-base.yaml generated/long-b/
done
sed -i 's/^  timeout_s: 600$/  timeout_s: 14400/' generated/long-a/*.yaml
sed -i 's/^  timeout_s: 600$/  timeout_s: 3600/'  generated/long-b/*.yaml
grep -c 'timeout_s: 14400' generated/long-a/*.yaml | grep -vc ':1$'    # 0
grep -c 'timeout_s: 3600'  generated/long-b/*.yaml | grep -vc ':1$'    # 0

tmux new -s long
systemd-run --user --scope -p MemoryMax=5G -p MemorySwapMax=0 \
  .venv-2/bin/python scripts/run_folder.py generated/long-a --output runs/dataset-long --timeout 14700 \
  2>&1 | tee ~/dataset-long-a.log
# when it ends:
systemd-run --user --scope -p MemoryMax=5G -p MemorySwapMax=0 \
  .venv-2/bin/python scripts/run_folder.py generated/long-b --output runs/dataset-long --timeout 3900 \
  2>&1 | tee ~/dataset-long-b.log
```

Started by the user on 2026-12-11 (the `sed` lines were not checked against a generated file first). `touch
runs/dataset-long/STOP` ends a batch after the run in progress; the same command goes on. The worst case is 44 h (A)
and 12 h (B). Memory is the risk: a run that reaches the cap ends `crashed`, and the label count of the first exact
calls grew with their time. When both end, step 8 with `runs/dataset-long` (the logs too), into
`benchmark-results/colgen/home-server/dataset-2026-12/dataset-long/`.

## Things that can go wrong

- **`is an LFS pointer`** on a run: step 3 was skipped, or a submodule was updated since. Pull LFS in the submodule.
  Then resume. A run that left a `refused` folder is skipped by the batch, always: move that folder out of
  `runs/dataset/` and the batch runs it.
- **Out of memory.** The cap kills the run alone (`crashed`, exit -9 in the batch's list). A bucket stage that returns
  every negative path is what grows: the base caps its exact stage at 1000 columns a round. Note which instance it
  was; do not raise the cap to make it pass.
- **A run killed at 900 s** while the library's limit is 600 s: something went on past the limit. Note the instance: it
  is a finding.
- **The load.** The website and the metrics script run alongside; each run's load is in its `metadata.json`.
- **A full disk.** `df -h ~` shows it; the duals of the long runs are the large files.
