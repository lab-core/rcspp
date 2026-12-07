# The speed measurement's tables

## Where each run's time goes

Medians over the rounds. The time outside the LP solves and the search is the whole run time less the LP
solves less the labeling search: the layer's own work (reading the paths, adding the columns, the loop).
Its per-iteration and per-1,000-column values show the median and, in brackets, the lowest and highest round.

| pricing | instance | layer | rounds | iterations | columns | whole run time (s) | time in LP solves (s) | time in the labeling search (s) | time adding columns to the LP (s) | time outside LP solves and search (s) | time outside LP solves and search, per iteration (ms) | time outside LP solves and search, per 1,000 columns (ms) | time outside LP solves and search, share of the whole run (%) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| forward exact | C101_25 | Python package | 5 | 16 | 599 | 0.102 | 0.023 | 0.060 | 0.007 | 0.018 | 1.13 [1.09-1.15] | 30.1 [29.1-30.7] | 17.79 |
| forward exact | C101_25 | C++ example, from Python | 5 | 16 | 599 | 0.082 | 0.019 | 0.059 | 0.001 | 0.004 | 0.22 [0.22-0.23] | 6.0 [5.9-6.2] | 4.35 |
| forward exact | C101_25 | C++ example, native | 5 | 16 | 599 | 0.078 | 0.019 | 0.056 | 0.001 | 0.002 | 0.14 [0.14-0.23] | 3.9 [3.8-6.3] | 2.96 |
| forward exact | R201_25 | Python package | 5 | 16 | 3,553 | 2.754 | 0.182 | 2.548 | 0.011 | 0.027 | 1.69 [1.64-1.73] | 7.6 [7.4-7.8] | 0.96 |
| forward exact | R201_25 | C++ example, from Python | 5 | 16 | 3,553 | 2.737 | 0.176 | 2.550 | 0.004 | 0.011 | 0.66 [0.62-0.66] | 3.0 [2.8-3.0] | 0.39 |
| forward exact | R201_25 | C++ example, native | 5 | 16 | 3,553 | 3.106 | 0.175 | 2.921 | 0.004 | 0.009 | 0.56 [0.55-0.60] | 2.5 [2.5-2.7] | 0.29 |
| forward exact | RC201_25 | Python package | 5 | 28 | 2,393 | 1.134 | 0.141 | 0.957 | 0.016 | 0.036 | 1.29 [1.25-1.31] | 15.0 [14.7-15.3] | 3.17 |
| forward exact | RC201_25 | C++ example, from Python | 5 | 28 | 2,393 | 1.100 | 0.131 | 0.959 | 0.003 | 0.011 | 0.38 [0.37-0.39] | 4.4 [4.3-4.5] | 0.95 |
| forward exact | RC201_25 | C++ example, native | 5 | 28 | 2,393 | 1.177 | 0.130 | 1.039 | 0.003 | 0.008 | 0.29 [0.28-0.30] | 3.4 [3.3-3.5] | 0.68 |
| forward exact | C101_50 | Python package | 5 | 26 | 1,259 | 0.359 | 0.055 | 0.266 | 0.013 | 0.037 | 1.42 [1.39-1.43] | 29.4 [28.8-29.6] | 10.29 |
| forward exact | C101_50 | C++ example, from Python | 5 | 26 | 1,259 | 0.319 | 0.048 | 0.260 | 0.002 | 0.011 | 0.42 [0.42-0.42] | 8.7 [8.6-8.7] | 3.43 |
| forward exact | C101_50 | C++ example, native | 5 | 26 | 1,259 | 0.299 | 0.048 | 0.243 | 0.002 | 0.008 | 0.29 [0.29-0.32] | 6.1 [6.0-6.5] | 2.57 |
| forward exact | R201_50 | Python package | 5 | 41 | 12,168 | 288.048 | 3.426 | 284.548 | 0.034 | 0.090 | 2.21 [2.04-2.27] | 7.4 [6.9-7.7] | 0.03 |
| forward exact | R201_50 | C++ example, from Python | 5 | 41 | 12,168 | 293.318 | 3.408 | 289.867 | 0.019 | 0.052 | 1.27 [1.24-1.31] | 4.3 [4.2-4.4] | 0.02 |
| forward exact | R201_50 | C++ example, native | 5 | 38 | 12,131 | 325.717 | 3.226 | 322.440 | 0.018 | 0.050 | 1.32 [1.23-1.34] | 4.1 [3.8-4.2] | 0.02 |
| forward exact | RC201_50 | Python package | 5 | 44 | 7,323 | 15.792 | 1.575 | 14.133 | 0.030 | 0.081 | 1.84 [1.79-1.91] | 11.1 [10.7-11.5] | 0.51 |
| forward exact | RC201_50 | C++ example, from Python | 5 | 44 | 7,323 | 16.029 | 1.567 | 14.429 | 0.011 | 0.040 | 0.91 [0.88-0.93] | 5.5 [5.3-5.6] | 0.25 |
| forward exact | RC201_50 | C++ example, native | 5 | 44 | 7,323 | 17.524 | 1.568 | 15.924 | 0.011 | 0.034 | 0.77 [0.67-0.78] | 4.6 [4.1-4.7] | 0.19 |
| forward exact | C101 | Python package | 5 | 63 | 2,831 | 2.624 | 0.334 | 2.149 | 0.035 | 0.143 | 2.26 [2.20-2.28] | 50.4 [49.0-50.7] | 5.44 |
| forward exact | C101 | C++ example, from Python | 5 | 63 | 2,831 | 2.527 | 0.312 | 2.147 | 0.005 | 0.070 | 1.10 [1.09-1.11] | 24.6 [24.3-24.6] | 2.74 |
| forward exact | C101 | C++ example, native | 5 | 63 | 2,831 | 2.345 | 0.313 | 1.969 | 0.005 | 0.063 | 1.00 [0.99-1.00] | 22.2 [22.0-22.4] | 2.67 |
| tabu, then bidirectional buckets | C101_25 | Python package | 5 | 37 | 973 | 0.666 | 0.053 | 0.575 | 0.018 | 0.037 | 1.00 [0.98-1.02] | 38.2 [37.2-38.7] | 5.56 |
| tabu, then bidirectional buckets | C101_25 | C++ example, from Python | 5 | 37 | 973 | 0.634 | 0.044 | 0.583 | 0.002 | 0.007 | 0.20 [0.20-0.20] | 7.7 [7.5-7.8] | 1.16 |
| tabu, then bidirectional buckets | C101_25 | C++ example, native | 5 | 37 | 973 | 0.606 | 0.045 | 0.557 | 0.002 | 0.004 | 0.12 [0.12-0.12] | 4.6 [4.4-4.7] | 0.73 |
| tabu, then bidirectional buckets | R201_25 | Python package | 5 | 15 | 2,828 | 0.358 | 0.050 | 0.287 | 0.009 | 0.021 | 1.42 [1.41-1.46] | 7.5 [7.5-7.8] | 5.95 |
| tabu, then bidirectional buckets | R201_25 | C++ example, from Python | 5 | 15 | 2,828 | 0.331 | 0.046 | 0.278 | 0.003 | 0.007 | 0.45 [0.44-0.46] | 2.4 [2.3-2.4] | 2.02 |
| tabu, then bidirectional buckets | R201_25 | C++ example, native | 5 | 15 | 2,828 | 0.325 | 0.047 | 0.272 | 0.003 | 0.005 | 0.36 [0.35-0.38] | 1.9 [1.8-2.0] | 1.69 |
| tabu, then bidirectional buckets | RC201_25 | Python package | 5 | 27 | 3,644 | 1.070 | 0.123 | 0.912 | 0.016 | 0.035 | 1.31 [1.28-1.36] | 9.7 [9.5-10.0] | 3.31 |
| tabu, then bidirectional buckets | RC201_25 | C++ example, from Python | 5 | 27 | 3,644 | 1.015 | 0.114 | 0.888 | 0.005 | 0.011 | 0.41 [0.41-0.42] | 3.1 [3.0-3.1] | 1.10 |
| tabu, then bidirectional buckets | RC201_25 | C++ example, native | 5 | 27 | 3,644 | 0.976 | 0.115 | 0.852 | 0.005 | 0.009 | 0.32 [0.32-0.33] | 2.4 [2.4-2.4] | 0.89 |
| tabu, then bidirectional buckets | C101_50 | Python package | 5 | 59 | 1,541 | 1.904 | 0.125 | 1.708 | 0.029 | 0.072 | 1.22 [1.21-1.24] | 46.6 [46.3-47.5] | 3.78 |
| tabu, then bidirectional buckets | C101_50 | C++ example, from Python | 5 | 59 | 1,541 | 1.874 | 0.111 | 1.742 | 0.004 | 0.020 | 0.34 [0.34-0.34] | 13.1 [12.9-13.1] | 1.07 |
| tabu, then bidirectional buckets | C101_50 | C++ example, native | 5 | 59 | 1,541 | 1.768 | 0.112 | 1.643 | 0.003 | 0.014 | 0.23 [0.22-0.23] | 8.8 [8.6-8.9] | 0.77 |
| tabu, then bidirectional buckets | R201_50 | Python package | 5 | 41 | 13,036 | 7.749 | 1.615 | 6.048 | 0.035 | 0.083 | 2.03 [1.98-2.06] | 6.4 [6.2-6.5] | 1.07 |
| tabu, then bidirectional buckets | R201_50 | C++ example, from Python | 5 | 41 | 13,036 | 7.816 | 1.603 | 6.170 | 0.020 | 0.040 | 0.97 [0.95-1.03] | 3.1 [3.0-3.2] | 0.51 |
| tabu, then bidirectional buckets | R201_50 | C++ example, native | 5 | 41 | 13,036 | 7.860 | 1.607 | 6.218 | 0.020 | 0.036 | 0.87 [0.85-0.88] | 2.8 [2.7-2.8] | 0.46 |
| tabu, then bidirectional buckets | RC201_50 | Python package | 5 | 50 | 16,306 | 6.699 | 1.613 | 4.986 | 0.044 | 0.105 | 2.09 [2.00-2.11] | 6.4 [6.1-6.5] | 1.55 |
| tabu, then bidirectional buckets | RC201_50 | C++ example, from Python | 5 | 50 | 16,306 | 6.702 | 1.580 | 5.073 | 0.025 | 0.047 | 0.95 [0.93-0.98] | 2.9 [2.9-3.0] | 0.71 |
| tabu, then bidirectional buckets | RC201_50 | C++ example, native | 5 | 50 | 16,306 | 6.646 | 1.583 | 5.018 | 0.025 | 0.041 | 0.83 [0.83-0.84] | 2.5 [2.5-2.6] | 0.62 |
| tabu, then bidirectional buckets | C101 | Python package | 5 | 161 | 4,964 | 13.633 | 0.726 | 12.602 | 0.096 | 0.308 | 1.91 [1.91-1.94] | 62.0 [61.9-63.1] | 2.26 |
| tabu, then bidirectional buckets | C101 | C++ example, from Python | 5 | 161 | 4,964 | 13.811 | 0.678 | 12.975 | 0.022 | 0.158 | 0.98 [0.97-0.99] | 31.9 [31.6-32.0] | 1.15 |
| tabu, then bidirectional buckets | C101 | C++ example, native | 5 | 161 | 4,964 | 13.114 | 0.674 | 12.304 | 0.019 | 0.139 | 0.86 [0.86-0.88] | 28.0 [27.8-28.4] | 1.06 |
| tabu, then bidirectional buckets | R201 | Python package | 5 | 106 | 59,534 | 269.406 | 66.596 | 202.378 | 0.152 | 0.437 | 4.12 [4.06-4.32] | 7.3 [7.2-7.7] | 0.16 |
| tabu, then bidirectional buckets | R201 | C++ example, from Python | 5 | 106 | 59,534 | 275.164 | 67.262 | 207.542 | 0.118 | 0.369 | 3.48 [3.44-3.51] | 6.2 [6.1-6.3] | 0.13 |
| tabu, then bidirectional buckets | R201 | C++ example, native | 5 | 120 | 64,798 | 306.752 | 77.421 | 228.957 | 0.127 | 0.375 | 3.12 [3.05-3.20] | 5.8 [5.7-5.9] | 0.12 |
| tabu, then bidirectional buckets | RC201 | Python package | 5 | 88 | 49,163 | 176.786 | 44.065 | 132.247 | 0.113 | 0.360 | 4.09 [3.95-4.21] | 7.3 [7.1-7.5] | 0.20 |
| tabu, then bidirectional buckets | RC201 | C++ example, from Python | 5 | 88 | 49,163 | 181.334 | 44.446 | 136.615 | 0.091 | 0.269 | 3.06 [3.03-3.08] | 5.5 [5.4-5.5] | 0.15 |
| tabu, then bidirectional buckets | RC201 | C++ example, native | 5 | 88 | 49,163 | 186.012 | 44.979 | 140.664 | 0.090 | 0.257 | 2.92 [2.78-3.03] | 5.2 [5.0-5.4] | 0.14 |

## The Python package against the C++ example run from Python

The package's extra time is its time outside the LP solves and the search less the C++ example's (from
Python), both medians; as a share of the C++ example's time, +100 % means the package takes twice as long
there. Whole run ratio: the package's median divided by the C++ example's, then in brackets the lowest and
the highest ratio any two rounds can give.

| pricing | instance | time outside LP solves and search over the whole run (s): package, C++ from Python | package's extra time over the whole run (s) | package's extra time, as a share of the C++ example's time outside LP solves and search (%) | package's extra time, share of its whole run (%) | time outside LP solves and search, per iteration (ms): package, C++ from Python, C++ native | package's extra time per iteration (ms) | package's extra time per 1,000 columns (ms) | package's whole run time, divided by the C++ example's |
|---|---|---|---|---|---|---|---|---|---|
| forward exact | C101_25 | 0.018, 0.004 | 0.014 | +406 | 14.24 | 1.13, 0.22, 0.14 | 0.90 | 24.2 | 1.24 [1.13-1.25] |
| forward exact | R201_25 | 0.027, 0.011 | 0.017 | +158 | 0.60 | 1.69, 0.66, 0.56 | 1.03 | 4.7 | 1.01 [0.96-1.06] |
| forward exact | RC201_25 | 0.036, 0.011 | 0.025 | +242 | 2.24 | 1.29, 0.38, 0.29 | 0.91 | 10.6 | 1.03 [1.01-1.04] |
| forward exact | C101_50 | 0.037, 0.011 | 0.026 | +238 | 7.26 | 1.42, 0.42, 0.29 | 1.00 | 20.7 | 1.12 [1.09-1.14] |
| forward exact | R201_50 | 0.090, 0.052 | 0.038 | +73 | 0.01 | 2.21, 1.27, 1.32 | 0.93 | 3.1 | 0.98 [0.96-1.01] |
| forward exact | RC201_50 | 0.081, 0.040 | 0.041 | +103 | 0.26 | 1.84, 0.91, 0.77 | 0.94 | 5.6 | 0.99 [0.98-1.00] |
| forward exact | C101 | 0.143, 0.070 | 0.073 | +105 | 2.79 | 2.26, 1.10, 1.00 | 1.16 | 25.8 | 1.04 [1.03-1.04] |
| tabu, then bidirectional buckets | C101_25 | 0.037, 0.007 | 0.030 | +399 | 4.46 | 1.00, 0.20, 0.12 | 0.80 | 30.5 | 1.05 [1.02-1.08] |
| tabu, then bidirectional buckets | R201_25 | 0.021, 0.007 | 0.015 | +217 | 4.08 | 1.42, 0.45, 0.36 | 0.97 | 5.2 | 1.08 [1.06-1.12] |
| tabu, then bidirectional buckets | RC201_25 | 0.035, 0.011 | 0.024 | +219 | 2.27 | 1.31, 0.41, 0.32 | 0.90 | 6.7 | 1.05 [1.02-1.08] |
| tabu, then bidirectional buckets | C101_50 | 0.072, 0.020 | 0.052 | +257 | 2.71 | 1.22, 0.34, 0.23 | 0.87 | 33.5 | 1.02 [1.00-1.04] |
| tabu, then bidirectional buckets | R201_50 | 0.083, 0.040 | 0.043 | +108 | 0.56 | 2.03, 0.97, 0.87 | 1.06 | 3.3 | 0.99 [0.98-1.01] |
| tabu, then bidirectional buckets | RC201_50 | 0.105, 0.047 | 0.057 | +121 | 0.86 | 2.09, 0.95, 0.83 | 1.15 | 3.5 | 1.00 [0.99-1.01] |
| tabu, then bidirectional buckets | C101 | 0.308, 0.158 | 0.149 | +94 | 1.10 | 1.91, 0.98, 0.86 | 0.93 | 30.1 | 0.99 [0.98-0.99] |
| tabu, then bidirectional buckets | R201 | 0.437, 0.369 | 0.068 | +18 | 0.03 | 4.12, 3.48, 3.12 | 0.64 | 1.1 | 0.98 [0.96-1.00] |
| tabu, then bidirectional buckets | RC201 | 0.360, 0.269 | 0.091 | +34 | 0.05 | 4.09, 3.06, 2.92 | 1.04 | 1.9 | 0.97 [0.95-1.00] |

## Fixed per iteration, or per column?

Over every iteration of every round (the first left out: it holds the start), a straight line: the time
outside LP solves and search in an iteration = a fixed time + a time per new column x the iteration's new
columns; the same for the time adding columns to the LP alone. The package's extra is its value less the
C++ example's (from Python). A per-column extra near zero means the package's extra time does not grow
with the columns.

| pricing | instance | iterations fitted | new columns per iteration: median, largest | fixed time per iteration outside LP solves and search (ms): package, C++ from Python | time per new column outside LP solves and search (microseconds): package, C++ from Python | package's extra fixed time per iteration (ms) | package's extra time per new column (microseconds) | of the extra fixed time, adding columns to the LP (ms) | of the extra time per new column, adding columns to the LP (microseconds) |
|---|---|---|---|---|---|---|---|---|---|
| forward exact | C101_25 | 75 | 28, 113 | 0.80, 0.15 | 3.38, 1.72 | 0.66 | +1.65 | 0.36 | +1.30 |
| forward exact | R201_25 | 75 | 34, 1000 | 0.95, 0.24 | 2.10, 1.48 | 0.71 | +0.62 | 0.44 | -0.21 |
| forward exact | RC201_25 | 135 | 24, 535 | 0.98, 0.23 | 2.13, 1.51 | 0.74 | +0.61 | 0.44 | -0.02 |
| forward exact | C101_50 | 125 | 24, 217 | 1.05, 0.33 | 2.16, 1.41 | 0.72 | +0.75 | 0.42 | +0.38 |
| forward exact | R201_50 | 200 | 76, 1000 | 1.25, 0.55 | 2.53, 2.54 | 0.70 | -0.01 | 0.45 | -0.25 |
| forward exact | RC201_50 | 215 | 62, 1000 | 1.32, 0.52 | 2.15, 2.00 | 0.80 | +0.16 | 0.47 | -0.21 |
| forward exact | C101 | 310 | 32, 235 | 1.74, 0.99 | 1.79, 1.20 | 0.75 | +0.59 | 0.45 | +0.15 |
| tabu, then bidirectional buckets | C101_25 | 180 | 7, 440 | 0.88, 0.17 | 1.29, 1.10 | 0.71 | +0.19 | 0.42 | -0.11 |
| tabu, then bidirectional buckets | R201_25 | 70 | 20, 1000 | 0.91, 0.20 | 1.59, 1.23 | 0.71 | +0.36 | 0.40 | -0.18 |
| tabu, then bidirectional buckets | RC201_25 | 130 | 8, 1000 | 0.96, 0.22 | 1.67, 1.41 | 0.75 | +0.26 | 0.43 | -0.36 |
| tabu, then bidirectional buckets | C101_50 | 290 | 10, 854 | 1.06, 0.31 | 1.28, 1.21 | 0.76 | +0.07 | 0.44 | -0.34 |
| tabu, then bidirectional buckets | R201_50 | 200 | 20, 1000 | 1.18, 0.38 | 1.96, 1.90 | 0.80 | +0.06 | 0.46 | -0.40 |
| tabu, then bidirectional buckets | RC201_50 | 245 | 20, 1000 | 1.19, 0.39 | 2.11, 1.72 | 0.81 | +0.38 | 0.46 | -0.26 |
| tabu, then bidirectional buckets | C101 | 800 | 6, 1000 | 1.73, 0.94 | 1.53, 1.16 | 0.78 | +0.37 | 0.47 | -0.24 |
| tabu, then bidirectional buckets | R201 | 525 | 1000, 1000 | 1.88, 1.08 | 3.55, 4.26 | 0.80 | -0.72 | 0.45 | -0.25 |
| tabu, then bidirectional buckets | RC201 | 435 | 1000, 1000 | 1.88, 1.06 | 3.29, 3.50 | 0.81 | -0.21 | 0.45 | -0.35 |

## Checks

every round adds up
