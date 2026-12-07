# The speed measurement's tables

## Where each run's time goes

Medians over the rounds. The time outside the LP solves and the search is the whole run time less the LP
solves less the labeling search: the layer's own work (reading the paths, adding the columns, the loop).
Its per-iteration and per-1,000-column values show the median and, in brackets, the lowest and highest round.

| pricing | instance | layer | rounds | iterations | columns | whole run time (s) | time in LP solves (s) | time in the labeling search (s) | time adding columns to the LP (s) | time outside LP solves and search (s) | time outside LP solves and search, per iteration (ms) | time outside LP solves and search, per 1,000 columns (ms) | time outside LP solves and search, share of the whole run (%) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| tabu, then bidirectional buckets | R201_50 | Python package | 3 | 33 | 64,068 | 14.950 | 8.926 | 5.268 | 0.534 | 0.752 | 22.80 [22.35-23.86] | 11.7 [11.5-12.3] | 5.03 |
| tabu, then bidirectional buckets | R201_50 | C++ example, from Python | 3 | 33 | 64,068 | 14.351 | 8.865 | 5.360 | 0.105 | 0.126 | 3.81 [3.80-3.84] | 2.0 [2.0-2.0] | 0.88 |
| tabu, then bidirectional buckets | R201 | Python package | 3 | 78 | 311,393 | 579.796 | 395.216 | 181.246 | 2.788 | 3.912 | 50.16 [50.14-50.34] | 12.6 [12.6-12.6] | 0.67 |
| tabu, then bidirectional buckets | R201 | C++ example, from Python | 3 | 78 | 311,393 | 579.362 | 394.236 | 184.361 | 0.622 | 0.766 | 9.82 [9.81-10.07] | 2.5 [2.5-2.5] | 0.13 |

## The Python package against the C++ example run from Python

The package's extra time is its time outside the LP solves and the search less the C++ example's (from
Python), both medians; as a share of the C++ example's time, +100 % means the package takes twice as long
there. Whole run ratio: the package's median divided by the C++ example's, then in brackets the lowest and
the highest ratio any two rounds can give.

| pricing | instance | time outside LP solves and search over the whole run (s): package, C++ from Python | package's extra time over the whole run (s) | package's extra time, as a share of the C++ example's time outside LP solves and search (%) | package's extra time, share of its whole run (%) | time outside LP solves and search, per iteration (ms): package, C++ from Python, C++ native | package's extra time per iteration (ms) | package's extra time per 1,000 columns (ms) | package's whole run time, divided by the C++ example's |
|---|---|---|---|---|---|---|---|---|---|
| tabu, then bidirectional buckets | R201_50 | 0.752, 0.126 | 0.627 | +499 | 4.19 | 22.80, 3.81, - | 18.99 | 9.8 | 1.04 [1.04-1.05] |
| tabu, then bidirectional buckets | R201 | 3.912, 0.766 | 3.146 | +411 | 0.54 | 50.16, 9.82, - | 40.33 | 10.1 | 1.00 [1.00-1.02] |

## Fixed per iteration, or per column?

Over every iteration of every round (the first left out: it holds the start), a straight line: the time
outside LP solves and search in an iteration = a fixed time + a time per new column x the iteration's new
columns; the same for the time adding columns to the LP alone. The package's extra is its value less the
C++ example's (from Python). A per-column extra near zero means the package's extra time does not grow
with the columns.

| pricing | instance | iterations fitted | new columns per iteration: median, largest | fixed time per iteration outside LP solves and search (ms): package, C++ from Python | time per new column outside LP solves and search (microseconds): package, C++ from Python | package's extra fixed time per iteration (ms) | package's extra time per new column (microseconds) | of the extra fixed time, adding columns to the LP (ms) | of the extra time per new column, adding columns to the LP (microseconds) |
|---|---|---|---|---|---|---|---|---|---|
| tabu, then bidirectional buckets | R201_50 | 96 | 20, 10000 | 1.39, 0.59 | 10.91, 1.66 | 0.80 | +9.24 | 0.40 | +6.49 |
| tabu, then bidirectional buckets | R201 | 231 | 52, 10000 | 2.11, 1.33 | 11.87, 2.15 | 0.78 | +9.72 | 0.37 | +6.86 |

## Checks

every round adds up
