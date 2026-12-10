# The comparison of rcspp-1 and rcspp-2 (2026-12)

The two matrices of the runner comparison, kept here because the runner repository does not hold them (`D-640`).
Steps on the home server: `plans/colgen/comparison-server.md`.

| file | what | runs |
|---|---|---|
| `comparison.yaml` | 10 instances x 4 pricings, less the pairs that do not belong (see its header) | 17, 34 with both versions |
| `smoke.yaml` | its four smallest instances, to rehearse on a new machine | 8, 16 with both versions |

Versions: rcspp-1 `a6a3ba08c` (the old package) against rcspp-2 `70633be2a` (the new stack), runner `feat/runner` at
`414bc3e`. Both start with `single-customer` columns: rcspp-2 has no artificial start, so the iteration counts here
are not those of `speed-measurement.md`.

Checked once, 2026-12-10, by generating both files with `scripts/make_runs.py`:

- 17 and 8 run files; every run of `smoke.yaml` is, byte for byte, a run of `comparison.yaml`;
- every exact stage has `max_solutions: 1000` (a bucket stage without a cap returns every negative path and runs the
  machine out of memory); the tabu stages have their own cap of 20;
- the 9 bucket stages meet at half the depot's closing time: 618 (C1), 500 (R2), 480 (RC2), each read from its instance;
- a rehearsal of `smoke.yaml` on the Windows laptop: 16 of 16 runs finished, the two versions equal in iterations,
  columns and LP value on all 8 pairs, 52 s in all.

The results are not stored here: they go to `benchmark-results/colgen/home-server/` (untracked), and the analysis, done
by hand, to `plans/colgen/`.
