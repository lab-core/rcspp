# The dataset's tier 1: results

Tier 1 of `D-647` ran on the home server on 2026-12-10/11 with the matrices of
`benchmark-results/colgen/dataset-2026-12/` (steps in `dataset-server.md`): the base configuration (a tabu stage, then
the exact bidirectional search with buckets; `ng_size` 8, HiGHS, one thread, library limit 600 s) on the 101 instance
files, rcspp-2 `70633be2a`, runner `a582cca`, one round. **101 runs, all finished: 78 `Optimal`, 23 `TimeLimit`; none
killed, crashed or refused.** The folders are in `benchmark-results/colgen/home-server/dataset-2026-12/dataset/`; the
tables are by `tier1_table.py` (matrices' folder), its output in `home-server/dataset-2026-12/tier1-table.txt` (one line
per run, the families, the stages, the time-limit runs, tier 2's rule).

## The run

- **Provenance (`F-294`):** every run has source `70633be2a` (stamp matches the install), runner `a582cca` with
  `uncommitted_changes` true and one digest on all 101 (probably the copied matrices; not checked), exit code 0, on the
  server's Celeron 2950M (2 cores, 8 GB). 22:20 on 2026-12-10 to 03:04 on 2026-12-11: **4.7 h**, against the 17 h worst
  case. The limit overshoots by at most 1.04 s; the parts of the time add up to `solve_seconds` within 0.33 s; no
  artificial column; the largest peak memory 672 MB (`C206`), far below the 5 GB cap.
- **Noise:** ten runs saw a 1 s sample of other processes' CPU above 10% (57% at most); the means are 1% or less,
  but for two runs of 0.0 s with two samples. No run looks disturbed. The values of `C101_25` (191.81) and
  `R201_25` (461.30) are the earlier ones.

## What finished

| family | files | Optimal | full (100) | full Optimal | solve hours | hours in time-limit runs |
|---|---|---|---|---|---|---|
| C1 | 20 | 20 | 9 | 9 | 0.12 | 0 |
| C2 | 14 | 8 | 8 | 3 (C201, C205, C206) | 1.41 | 1.0 (71%) |
| R1 | 26 | 26 | 12 | 12 | 0.13 | 0 |
| R2 | 16 | 6 | 11 | 1 (R201) | 1.75 | 1.7 (95%) |
| RC1 | 14 | 14 | 8 | 8 | 0.08 | 0 |
| RC2 | 11 | 4 | 8 | 1 (RC201) | 1.22 | 1.2 (96%) |

- The series 1 families are solved entirely (100 customers in 4 to 170 s); of the series 2 only the first instance of
  R2 and RC2 finishes at 100 customers, and in C2 `C201`, `C205`, `C206`. The 23 time-limit runs take 81% of the time.
- Growth by 25 customers: about x3 on `C101` (0.7, 2.1, 6.2, 13 s at 25, 50, 75, 100), x5 to x10 on `R201` (0.5, 5.3,
  45, 209 s). The slowest finished run is `C206`, 587.5 s, 12 s under the limit.
- The objective of a `TimeLimit` run is the restricted master's value, not a bound (`lower_bound` null): not comparable.

## Where the time goes (`F-296`, `F-297`)

- **The search takes 92 to 99% of the time in every family but C2**, where HiGHS takes 26% (48 to 60% on `C201`,
  `C205`, `C206`, with 97,000 to 164,000 columns that are never removed; the pool is parked, `D-539`). The library's own
  overhead is 1.4 to 3.1 ms an iteration on the full finished runs; the column adds total at most 0.33 s a run.
- **The stages:** tabu 942 s in 5,320 calls (33,000 columns), exact 14,437 s in 2,361 calls (1.87 million columns).
  Tabu is `Truncated` in 79% of its calls and gives nothing in 45% of them (511 s, 3% of all the time). On series 1 it
  carries the first 10 to 38 iterations; the exact stage's first call is at iteration 10 to 38 and takes over.

## The 23 time-limit runs (`F-295`)

| group | runs | what happened |
|---|---|---|
| the first exact call takes the whole budget | R203-R209, R211, RC204, RC207, RC208 (11) | tabu is dry after 15 to 27 iterations (about 1,300 columns), the exact call then runs 590 to 598 s and times out: 16 to 28 iterations in all |
| one long call, after a few | R210 (436 s then 157 s), RC206 (81 s then 516 s), RC203, C204, C203, R202, RC202, RC205 | cut off inside a long exact call after 22 to 59 iterations |
| the tail | C202, C203_75, C207, C208 | 132 to 200 iterations with short calls; `C202` shows LP 591.56, `C201`'s value, and its last call timed out after 0.2 s (probably converged, the proof missing); `C202` spends 265 s of 600 in HiGHS |

`max_solutions` 1000 may cap what the exact stage returns, not its search (`Complete` calls return exactly 1,000
columns, `Timeout` calls also return 1,000 after 590 s): inferred from the records, not checked in the engine (`F-298`).

## Tier 2's rule (`F-299`, `Q-162`)

The rule of the dataset's README (in each family the full instance nearest the median `solve_seconds` among those that
finished, and the slowest) gives:

| family | finished at 100 | nearest the median | slowest |
|---|---|---|---|
| C1 | 9 | C108 (18.8 s) | C104 (169.7 s) |
| C2 | 3 | C205 (244.2 s) | C206 (587.5 s) |
| R1 | 12 | a tie: R103 (17.6 s) or R111 (32.4 s), median 25.0 | R112 (104.7 s) |
| R2 | 1 | R201 (209.0 s) | R201 |
| RC1 | 8 | a tie: RC106 (12.4 s) or RC103 (26.5 s), median 19.4 | RC104 (90.6 s) |
| RC2 | 1 | RC201 (144.6 s) | RC201 |

- **About 10 instances, not 12:** R2 and RC2 give one each.
- **The tie is built in:** with an even number of finished runs the median is the mean of the two middle ones, so both
  are exactly as far from it; a tie-break is needed (the slower of the two is proposed).
- **No instance that the base fails on is chosen**, which is where the other chains matter most; near misses (`C202`,
  `R202`, `RC202`) and one first-call case (`R205`) are proposed, each costing up to 600 s a configuration, and
  compared by LP value and iterations at the limit, not by `solve_seconds`.

## The long runs (`D-648`, started 2026-12-11, running)

The 23 time-limit runs again with a longer library limit, from copies of their run files in the server's
`generated/long-a` and `generated/long-b`, into `runs/dataset-long` (`dataset-server.md` step 9). `--retry-timeouts`
does not apply: a run at its library limit is `finished`, the batch's retry flag is for runs it killed, and a run file
with another limit has another config digest. **A** the 11 runs that did many iterations and ended in the tail or in one
long call (C202, C203, C203_75, C204, C207, C208, R202, RC202, RC203, RC205, RC206) at 4 h (kill at 14,700 s); **B** the
12 others (R203-R211, RC204, RC207, RC208) at 1 h (kill at 3,900 s), one after the other, the 5 GB cap kept. The worst
case is 44 h plus 12 h, the expected one much shorter (A's tail runs should end within 1 to 2 h); `STOP` in
`runs/dataset-long` ends the batch after the run in progress. **Why not 4 h for all:** 23 x 4 h is 92 h, more than the
weekend, and the first-call group may not finish one call in 4 h; whether memory grows with the labels is unknown
(at the rate of `R205`, 5 GB would be reached in about 2 h). **The results are not in yet:** they come back as in
step 8, into `home-server/dataset-2026-12/dataset-long/`, and are analysed by the same script.
Tier 2 stays at 600 s (`Q-162`).
