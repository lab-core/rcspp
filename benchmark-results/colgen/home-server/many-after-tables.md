# The speed measurement's tables

## Where each run's time goes

Medians over the rounds. The time outside the LP solves and the search is the whole run time less the LP
solves less the labeling search: the layer's own work (reading the paths, adding the columns, the loop).
Its per-iteration and per-1,000-column values show the median and, in brackets, the lowest and highest round.

| pricing | instance | layer | rounds | iterations | columns | whole run time (s) | time in LP solves (s) | time in the labeling search (s) | time adding columns to the LP (s) | time outside LP solves and search (s) | time outside LP solves and search, per iteration (ms) | time outside LP solves and search, per 1,000 columns (ms) | time outside LP solves and search, share of the whole run (%) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| tabu, then bidirectional buckets | R201_50 | Python package | 3 | 33 | 64,068 | 14.373 | 8.932 | 5.257 | 0.094 | 0.197 | 5.98 [5.93-6.04] | 3.1 [3.1-3.1] | 1.37 |
| tabu, then bidirectional buckets | R201_50 | C++ example, from Python | 3 | 33 | 64,068 | 14.334 | 8.948 | 5.272 | 0.104 | 0.124 | 3.75 [3.74-3.79] | 1.9 [1.9-2.0] | 0.86 |
| tabu, then bidirectional buckets | R201 | Python package | 3 | 78 | 311,393 | 574.758 | 396.146 | 178.563 | 0.520 | 1.002 | 12.84 [12.81-13.04] | 3.2 [3.2-3.3] | 0.17 |
| tabu, then bidirectional buckets | R201 | C++ example, from Python | 3 | 78 | 311,393 | 585.105 | 400.445 | 183.879 | 0.626 | 0.781 | 10.01 [9.87-10.04] | 2.5 [2.5-2.5] | 0.13 |

## The Python package against the C++ example run from Python

The package's extra time is its time outside the LP solves and the search less the C++ example's (from
Python), both medians; as a share of the C++ example's time, +100 % means the package takes twice as long
there. Whole run ratio: the package's median divided by the C++ example's, then in brackets the lowest and
the highest ratio any two rounds can give.

| pricing | instance | time outside LP solves and search over the whole run (s): package, C++ from Python | package's extra time over the whole run (s) | package's extra time, as a share of the C++ example's time outside LP solves and search (%) | package's extra time, share of its whole run (%) | time outside LP solves and search, per iteration (ms): package, C++ from Python, C++ native | package's extra time per iteration (ms) | package's extra time per 1,000 columns (ms) | package's whole run time, divided by the C++ example's |
|---|---|---|---|---|---|---|---|---|---|
| tabu, then bidirectional buckets | R201_50 | 0.197, 0.124 | 0.073 | +59 | 0.51 | 5.98, 3.75, - | 2.22 | 1.1 | 1.00 [1.00-1.00] |
| tabu, then bidirectional buckets | R201 | 1.002, 0.781 | 0.221 | +28 | 0.04 | 12.84, 10.01, - | 2.83 | 0.7 | 0.98 [0.98-0.99] |

## Fixed per iteration, or per column?

Over every iteration of every round (the first left out: it holds the start), a straight line: the time
outside LP solves and search in an iteration = a fixed time + a time per new column x the iteration's new
columns; the same for the time adding columns to the LP alone. The package's extra is its value less the
C++ example's (from Python). A per-column extra near zero means the package's extra time does not grow
with the columns.

| pricing | instance | iterations fitted | new columns per iteration: median, largest | fixed time per iteration outside LP solves and search (ms): package, C++ from Python | time per new column outside LP solves and search (microseconds): package, C++ from Python | package's extra fixed time per iteration (ms) | package's extra time per new column (microseconds) | of the extra fixed time, adding columns to the LP (ms) | of the extra time per new column, adding columns to the LP (microseconds) |
|---|---|---|---|---|---|---|---|---|---|
| tabu, then bidirectional buckets | R201_50 | 96 | 20, 10000 | 1.45, 0.57 | 2.12, 1.64 | 0.88 | +0.48 | 0.53 | -0.43 |
| tabu, then bidirectional buckets | R201 | 231 | 52, 10000 | 2.26, 1.36 | 2.48, 2.16 | 0.89 | +0.33 | 0.50 | -0.45 |

## Checks

every round adds up
