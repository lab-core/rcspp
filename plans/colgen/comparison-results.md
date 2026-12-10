# The runner comparison, results: rcspp-1 `a6a3ba08c` against rcspp-2 `70633be2a`

Run on the home server on 2026-12-10 with the matrices of `benchmark-results/colgen/comparison-2026-12/` (steps in
`comparison-server.md`): 17 cases, each with both versions, five rounds, one run at a time on one core; **170 runs,
all finished `Optimal`**. The folders are in `benchmark-results/colgen/home-server/comparison-2026-12/pass-b/` (the
rounds `r1` to `r5`; the first round is the one of pass A, byte for byte: the archive holds it once). The tables are
by `analyze.py` in the same folder as the matrices. Medians over the five rounds.

## What the runs say

- **The two versions take the same path.** In every case the ten runs (five of each version) have the same status,
  iterations, columns and LP value, and the same config digest: nothing differs, to the last digit.
- **The seconds agree, by the rule `max(5 %, 0.25 s)` of `D-572` on the medians of `solve_seconds`, in all 17 cases.**
  The largest gaps in seconds: `R201` buckets (rcspp-2 1.75 s faster of 251 s), `RC201` buckets (0.64 s faster of
  141 s), `R201_50` forward (0.42 s faster of 51 s); the largest in the other direction: `RC201_50` forward (rcspp-2
  0.10 s slower of 11.6 s, 0.8 %), `C201_50` forward (0.00 s). rcspp-2 is faster in 70 of the 85 pairs of a round.
- **The first look was noise.** In round 1 `R201_50` forward gave 53.6 s on rcspp-2 against 50.2 s on rcspp-1
  (+6.8 %, outside the rule). Over the five rounds rcspp-1 gives 50.1 to 53.9 s and rcspp-2 49.7 to 53.6 s (a spread
  of 7 to 8 % of the median in both), the medians 50.7 and 50.3 s: the largest value of each version is one run in
  five. A comparison of single runs of this case cannot tell 5 % apart.
- **The search is the same.** The medians of `search_seconds` agree within 2.5 % in every case (`R201_50` forward:
  49.15 s and 48.77 s; `R201` buckets 181.9 s and 180.3 s), and the master's within 0.01 s on the cases under 2 s and
  within 1 % above (`R201` buckets 68.6 s and 68.8 s): the engine and the LP are the same code on the same columns
  (`F-293`'s result, now at the server's noise).
- **What differs is small and in rcspp-2's favour.** The adds and the overhead are about half as long (adds 0.010 s
  against 0.005 s on `C101_25` forward; overhead 0.384 s against 0.216 s on `R201` buckets). That is the 1 to 5 % by
  which rcspp-2 is faster on the cases of 0.1 to 3.5 s (faster in all five rounds in 9 of the 17 cases), and under
  0.3 % of the long ones.
- **Noise.** The spread (max minus min over the median) of the five rounds is 0.5 to 4.2 % on 16 cases and 7 to 8 % on
  `R201_50` forward, in both versions; the machine was quiet: other processes took under 2.2 % of the CPU, in the
  median, in every case.

## Outside the loop

- **Peak memory** is within 8 % up to 50 customers (70 to 118 MB), and 15 to 18 % higher on rcspp-2 on the large cases:
  `R201` buckets 296 against 254 MB, `RC201` buckets 240 against 206 MB (60,133 and 45,729 columns). It is the whole
  process, so the runner counts in it; not looked at further.
- **The time between the library call and the end of the run** (`wall_seconds` less `call_seconds`) is 5 times longer
  with rcspp-1 on the large cases: 3.38 s against 0.65 s on `R201` buckets, 2.47 s against 0.52 s on `RC201` buckets,
  and it grows with the columns. It is the runner's driver (reading the solution out of the master and writing it),
  not the library's loop, which `solve_seconds` does not include; not looked at further.

## What it settles, and what it does not

- Same iterations, same columns, same LP value, and seconds equal within the noise for the exact and the bucket
  pricings on one instance each of C1, R2 and RC2 at 25, 50 and 100 customers (the 100-customer forward search of R2
  and RC2 is not in the set: it does not finish), and on `C201_50` forward: **the new stack is as fast as the old
  package on these 17 cases** by the rule of `D-572`. Whether that rule stands as it is, is not decided here.
- Not covered: the first columns (`artificial`, rcspp-1 only, and not in the runner), the integer solve, the C2 bucket
  pricing, the R1 and RC1 families, other instances of the families, Gurobi; the dataset on rcspp-2 (`D-647`) is for
  the wider set.
