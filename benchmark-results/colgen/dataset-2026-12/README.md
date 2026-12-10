# The rcspp-2 dataset (2026-12)

Many runs of rcspp-2 (`70633be2a`) on every Solomon instance and several configurations, to compare later and to
find specific cases (`D-647`, `plans/colgen/runner-next.md` section 7). The runs are on the home server, one at a
time on one core; the folders go to `benchmark-results/colgen/home-server/dataset-2026-12/` (untracked), the matrices
that made them are here.

| tier | what | runs | status |
|---|---|---|---|
| 1 | the census: the base configuration on every instance file, full and shorter | 101 | matrices written, not run |
| 2 | the configurations on about 12 instances (2 for each family, chosen from tier 1) | about 240 | to write after tier 1 |
| 3 | the five chains on every full instance, `ng_size` 8 | about 280 | if the time allows |

`make_matrices.py INSTANCES OUTPUT` writes the matrices (one for each family: the depot's closing time is the
family's, and the half-way point of the bidirectional stage and the bucket width follow from it); the generated files
are kept, as the record of what was run. `C102_50.txt` is a copy of `C102.txt`, byte for byte, and is left out
(the generator says so); `RC201_12.txt` is not the first customers of `RC201` but another small problem (capacity
500), and is kept.

| family | files | depot closes | half-way | bucket width |
|---|---|---|---|---|
| C1 | 20 | 1236 | 618 | 21 |
| C2 | 14 | 3390 | 1695 | 56 |
| R1 | 26 | 230 | 115 | 4 |
| R2 | 16 | 1000 | 500 | 17 |
| RC1 | 14 | 240 | 120 | 4 |
| RC2 | 11 | 960 | 480 | 16 |

## The base configuration

A tabu stage (`max_solutions` 20, `max_iterations` 1000), then the exact bidirectional search with buckets
(`bucket_resource_pos` 1, the time, `critical_resource_index` 1, `max_solutions` 1000); `ng_size` 8, HiGHS on one
thread, a library limit of 600 s (`TimeLimit`, with what the run did recorded), and `record.iterations` with `times`,
`pricers` and `duals`: with the duals of every round the rounds can be replayed offline. No integer solve.

Checked on the laptop on 2026-12-10, rcspp-2: one small instance of each family (`C101_25`, `C201_50`, `R101_5`,
`R101_25`, `R201_25`, `RC101_50`, `RC201_12`) ran Optimal with the base. The five chains of tier 2 (exact forward,
tabu then forward, greedy then tabu then buckets, `dominance_tabu` then buckets, buckets alone) ran Optimal on
`C101_25` with the same LP value, 191.814.

## Tier 1 on the server

On the server, once pass B of the comparison is done (the clone is then updated with `git pull`, which needs the
branch at `17a04aa` or later), with the matrices copied into the runner's clone:

```bash
cd ~/rcspp-runner
git pull
for family in C1 C2 R1 R2 RC1 RC2; do
  .venv-2/bin/python scripts/make_runs.py tier1-$family.yaml --output generated/t1-$family
done
mkdir generated/tier1 && mv generated/t1-*/*.yaml generated/tier1/ && rmdir generated/t1-*
ls generated/tier1 | wc -l        # 101
```

```bash
tmux new -s dataset
systemd-run --user --scope -p MemoryMax=5G -p MemorySwapMax=0 \
  .venv-2/bin/python scripts/run_folder.py generated/tier1 --output runs/dataset --timeout 900 \
  2>&1 | tee ~/dataset-tier1.log
```

Only rcspp-2 runs (the interpreter that starts the batch). The batch runs the files in the order of their names,
the shorter instances of an instance before the full one. To stop and keep the run in progress:
`touch runs/dataset/STOP`; the same command again does what is left (`--repeats` is the total of rounds).

## Choosing tier 2's instances

By a rule, from tier 1: in each family, the instance nearest the median `solve_seconds` among the full instances
that finished, and the slowest one that finished.
