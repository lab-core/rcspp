# The speed measurement's tables

## Where each run's time goes

Medians over the rounds. The time outside the LP solves and the search is the whole run time less the LP
solves less the labeling search: the layer's own work (reading the paths, adding the columns, the loop).
Its per-iteration and per-1,000-column values show the median and, in brackets, the lowest and highest round.

| pricing | instance | layer | rounds | iterations | columns | whole run time (s) | time in LP solves (s) | time in the labeling search (s) | time adding columns to the LP (s) | time outside LP solves and search (s) | time outside LP solves and search, per iteration (ms) | time outside LP solves and search, per 1,000 columns (ms) | time outside LP solves and search, share of the whole run (%) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| forward exact | C101_25 | Python package | 5 | 16 | 599 | 0.104 | 0.023 | 0.059 | 0.010 | 0.021 | 1.33 [1.33-1.35] | 35.6 [35.5-36.2] | 20.55 |
| forward exact | C101_25 | C++ example, from Python | 5 | 16 | 599 | 0.081 | 0.019 | 0.058 | 0.001 | 0.004 | 0.22 [0.22-0.22] | 5.9 [5.9-5.9] | 4.35 |
| forward exact | C101_25 | C++ example, native | 5 | 16 | 599 | 0.078 | 0.019 | 0.057 | 0.001 | 0.002 | 0.15 [0.14-0.15] | 3.9 [3.8-4.0] | 2.95 |
| forward exact | R201_25 | Python package | 5 | 16 | 3,553 | 2.755 | 0.182 | 2.516 | 0.032 | 0.055 | 3.42 [3.39-3.46] | 15.4 [15.3-15.6] | 2.00 |
| forward exact | R201_25 | C++ example, from Python | 5 | 16 | 3,553 | 2.771 | 0.173 | 2.588 | 0.004 | 0.010 | 0.65 [0.64-0.68] | 2.9 [2.9-3.1] | 0.38 |
| forward exact | R201_25 | C++ example, native | 5 | 16 | 3,553 | 3.059 | 0.176 | 2.875 | 0.004 | 0.009 | 0.58 [0.55-0.59] | 2.6 [2.5-2.7] | 0.31 |
| forward exact | RC201_25 | Python package | 5 | 28 | 2,393 | 1.165 | 0.140 | 0.971 | 0.029 | 0.053 | 1.90 [1.89-1.94] | 22.3 [22.1-22.7] | 4.56 |
| forward exact | RC201_25 | C++ example, from Python | 5 | 28 | 2,393 | 1.099 | 0.129 | 0.958 | 0.003 | 0.011 | 0.39 [0.38-0.39] | 4.5 [4.4-4.6] | 0.98 |
| forward exact | RC201_25 | C++ example, native | 5 | 28 | 2,393 | 1.184 | 0.131 | 1.045 | 0.003 | 0.008 | 0.29 [0.28-0.30] | 3.4 [3.3-3.5] | 0.69 |
| forward exact | C101_50 | Python package | 5 | 26 | 1,259 | 0.362 | 0.055 | 0.261 | 0.020 | 0.046 | 1.75 [1.74-1.83] | 36.1 [35.9-37.7] | 12.54 |
| forward exact | C101_50 | C++ example, from Python | 5 | 26 | 1,259 | 0.318 | 0.048 | 0.259 | 0.002 | 0.011 | 0.42 [0.42-0.43] | 8.7 [8.6-8.9] | 3.45 |
| forward exact | C101_50 | C++ example, native | 5 | 26 | 1,259 | 0.303 | 0.048 | 0.247 | 0.002 | 0.008 | 0.29 [0.29-0.30] | 6.1 [5.9-6.1] | 2.52 |
| forward exact | R201_50 | Python package | 5 | 41 | 12,168 | 290.095 | 3.459 | 286.427 | 0.115 | 0.203 | 4.94 [4.88-5.09] | 16.7 [16.4-17.1] | 0.07 |
| forward exact | R201_50 | C++ example, from Python | 5 | 41 | 12,168 | 286.453 | 3.362 | 283.046 | 0.019 | 0.054 | 1.31 [1.23-1.36] | 4.4 [4.2-4.6] | 0.02 |
| forward exact | R201_50 | C++ example, native | 5 | 38 | 12,131 | 330.200 | 3.224 | 326.934 | 0.018 | 0.048 | 1.26 [1.20-1.28] | 3.9 [3.8-4.0] | 0.01 |
| forward exact | RC201_50 | Python package | 5 | 44 | 7,323 | 16.202 | 1.583 | 14.470 | 0.082 | 0.150 | 3.40 [3.34-3.47] | 20.4 [20.1-20.8] | 0.93 |
| forward exact | RC201_50 | C++ example, from Python | 5 | 44 | 7,323 | 16.005 | 1.542 | 14.430 | 0.011 | 0.040 | 0.91 [0.86-0.96] | 5.5 [5.2-5.8] | 0.25 |
| forward exact | RC201_50 | C++ example, native | 5 | 44 | 7,323 | 18.019 | 1.567 | 16.421 | 0.011 | 0.032 | 0.73 [0.71-0.76] | 4.4 [4.2-4.6] | 0.18 |
| forward exact | C101 | Python package | 5 | 63 | 2,831 | 2.683 | 0.335 | 2.185 | 0.058 | 0.163 | 2.58 [2.48-2.63] | 57.5 [55.2-58.6] | 6.07 |
| forward exact | C101 | C++ example, from Python | 5 | 63 | 2,831 | 2.530 | 0.311 | 2.149 | 0.005 | 0.069 | 1.09 [1.05-1.12] | 24.4 [23.4-24.8] | 2.74 |
| forward exact | C101 | C++ example, native | 5 | 63 | 2,831 | 2.367 | 0.314 | 1.989 | 0.005 | 0.064 | 1.01 [1.01-1.04] | 22.4 [22.4-23.1] | 2.68 |
| tabu, then bidirectional buckets | C101_25 | Python package | 5 | 37 | 973 | 0.669 | 0.053 | 0.575 | 0.021 | 0.042 | 1.13 [1.11-1.16] | 42.8 [42.1-44.0] | 6.25 |
| tabu, then bidirectional buckets | C101_25 | C++ example, from Python | 5 | 37 | 973 | 0.637 | 0.045 | 0.586 | 0.002 | 0.007 | 0.20 [0.20-0.20] | 7.5 [7.4-7.7] | 1.16 |
| tabu, then bidirectional buckets | C101_25 | C++ example, native | 5 | 37 | 973 | 0.607 | 0.044 | 0.558 | 0.002 | 0.004 | 0.12 [0.12-0.12] | 4.5 [4.4-4.6] | 0.72 |
| tabu, then bidirectional buckets | R201_25 | Python package | 5 | 15 | 2,828 | 0.375 | 0.051 | 0.280 | 0.026 | 0.044 | 2.93 [2.81-2.95] | 15.5 [14.9-15.6] | 11.65 |
| tabu, then bidirectional buckets | R201_25 | C++ example, from Python | 5 | 15 | 2,828 | 0.334 | 0.046 | 0.281 | 0.003 | 0.007 | 0.45 [0.43-0.45] | 2.4 [2.3-2.4] | 2.01 |
| tabu, then bidirectional buckets | R201_25 | C++ example, native | 5 | 15 | 2,828 | 0.322 | 0.047 | 0.271 | 0.003 | 0.005 | 0.36 [0.35-0.37] | 1.9 [1.9-1.9] | 1.68 |
| tabu, then bidirectional buckets | RC201_25 | Python package | 5 | 27 | 3,644 | 1.087 | 0.122 | 0.902 | 0.036 | 0.063 | 2.32 [2.28-2.35] | 17.2 [16.9-17.4] | 5.73 |
| tabu, then bidirectional buckets | RC201_25 | C++ example, from Python | 5 | 27 | 3,644 | 1.012 | 0.114 | 0.887 | 0.005 | 0.011 | 0.41 [0.40-0.41] | 3.0 [3.0-3.1] | 1.08 |
| tabu, then bidirectional buckets | RC201_25 | C++ example, native | 5 | 27 | 3,644 | 0.983 | 0.116 | 0.859 | 0.005 | 0.009 | 0.33 [0.31-0.33] | 2.4 [2.3-2.4] | 0.89 |
| tabu, then bidirectional buckets | C101_50 | Python package | 5 | 59 | 1,541 | 1.936 | 0.125 | 1.732 | 0.036 | 0.079 | 1.34 [1.33-1.37] | 51.4 [51.0-52.3] | 4.10 |
| tabu, then bidirectional buckets | C101_50 | C++ example, from Python | 5 | 59 | 1,541 | 1.871 | 0.111 | 1.740 | 0.004 | 0.020 | 0.34 [0.34-0.35] | 13.1 [13.1-13.4] | 1.08 |
| tabu, then bidirectional buckets | C101_50 | C++ example, native | 5 | 59 | 1,541 | 1.776 | 0.112 | 1.650 | 0.004 | 0.014 | 0.23 [0.23-0.23] | 8.9 [8.7-9.0] | 0.77 |
| tabu, then bidirectional buckets | R201_50 | Python package | 5 | 41 | 13,036 | 7.978 | 1.621 | 6.160 | 0.117 | 0.195 | 4.76 [4.67-4.96] | 15.0 [14.7-15.6] | 2.45 |
| tabu, then bidirectional buckets | R201_50 | C++ example, from Python | 5 | 41 | 13,036 | 7.826 | 1.583 | 6.203 | 0.020 | 0.039 | 0.95 [0.95-0.97] | 3.0 [3.0-3.1] | 0.50 |
| tabu, then bidirectional buckets | R201_50 | C++ example, native | 5 | 41 | 13,036 | 7.872 | 1.608 | 6.227 | 0.020 | 0.036 | 0.87 [0.85-0.89] | 2.7 [2.7-2.8] | 0.45 |
| tabu, then bidirectional buckets | RC201_50 | Python package | 5 | 50 | 16,306 | 6.920 | 1.617 | 5.060 | 0.145 | 0.241 | 4.81 [4.75-4.89] | 14.7 [14.6-15.0] | 3.48 |
| tabu, then bidirectional buckets | RC201_50 | C++ example, from Python | 5 | 50 | 16,306 | 6.706 | 1.563 | 5.095 | 0.025 | 0.047 | 0.94 [0.93-0.96] | 2.9 [2.8-2.9] | 0.70 |
| tabu, then bidirectional buckets | RC201_50 | C++ example, native | 5 | 50 | 16,306 | 6.656 | 1.585 | 5.019 | 0.025 | 0.042 | 0.83 [0.82-0.85] | 2.6 [2.5-2.6] | 0.63 |
| tabu, then bidirectional buckets | C101 | Python package | 5 | 161 | 4,964 | 14.111 | 0.726 | 13.040 | 0.123 | 0.342 | 2.13 [2.10-2.13] | 68.9 [68.2-69.1] | 2.43 |
| tabu, then bidirectional buckets | C101 | C++ example, from Python | 5 | 161 | 4,964 | 13.900 | 0.678 | 13.063 | 0.023 | 0.157 | 0.98 [0.97-0.98] | 31.7 [31.4-31.8] | 1.13 |
| tabu, then bidirectional buckets | C101 | C++ example, native | 5 | 161 | 4,964 | 13.210 | 0.679 | 12.395 | 0.020 | 0.142 | 0.88 [0.87-0.89] | 28.5 [28.2-28.8] | 1.07 |
| tabu, then bidirectional buckets | R201 | Python package | 5 | 106 | 59,534 | 276.442 | 66.999 | 208.353 | 0.543 | 1.016 | 9.59 [9.37-10.01] | 17.1 [16.7-17.8] | 0.37 |
| tabu, then bidirectional buckets | R201 | C++ example, from Python | 5 | 106 | 59,534 | 275.402 | 66.109 | 208.927 | 0.119 | 0.366 | 3.46 [3.19-3.54] | 6.2 [5.7-6.3] | 0.13 |
| tabu, then bidirectional buckets | R201 | C++ example, native | 5 | 120 | 64,798 | 308.249 | 76.646 | 231.303 | 0.131 | 0.363 | 3.03 [2.98-3.37] | 5.6 [5.5-6.2] | 0.12 |
| tabu, then bidirectional buckets | RC201 | Python package | 5 | 88 | 49,163 | 180.521 | 44.018 | 135.675 | 0.444 | 0.829 | 9.42 [9.16-9.58] | 16.9 [16.4-17.1] | 0.46 |
| tabu, then bidirectional buckets | RC201 | C++ example, from Python | 5 | 88 | 49,163 | 182.739 | 43.783 | 138.731 | 0.092 | 0.265 | 3.01 [3.00-3.06] | 5.4 [5.4-5.5] | 0.14 |
| tabu, then bidirectional buckets | RC201 | C++ example, native | 5 | 88 | 49,163 | 184.783 | 44.576 | 139.944 | 0.089 | 0.261 | 2.96 [2.87-3.00] | 5.3 [5.1-5.4] | 0.14 |

## The Python package against the C++ example run from Python

The package's extra time is its time outside the LP solves and the search less the C++ example's (from
Python), both medians; as a share of the C++ example's time, +100 % means the package takes twice as long
there. Whole run ratio: the package's median divided by the C++ example's, then in brackets the lowest and
the highest ratio any two rounds can give.

| pricing | instance | time outside LP solves and search over the whole run (s): package, C++ from Python | package's extra time over the whole run (s) | package's extra time, as a share of the C++ example's time outside LP solves and search (%) | package's extra time, share of its whole run (%) | time outside LP solves and search, per iteration (ms): package, C++ from Python, C++ native | package's extra time per iteration (ms) | package's extra time per 1,000 columns (ms) | package's whole run time, divided by the C++ example's |
|---|---|---|---|---|---|---|---|---|---|
| forward exact | C101_25 | 0.021, 0.004 | 0.018 | +504 | 17.17 | 1.33, 0.22, 0.15 | 1.11 | 29.7 | 1.28 [1.27-1.32] |
| forward exact | R201_25 | 0.055, 0.010 | 0.044 | +423 | 1.60 | 3.42, 0.65, 0.58 | 2.76 | 12.4 | 0.99 [0.95-1.05] |
| forward exact | RC201_25 | 0.053, 0.011 | 0.042 | +394 | 3.65 | 1.90, 0.39, 0.29 | 1.52 | 17.7 | 1.06 [1.06-1.09] |
| forward exact | C101_50 | 0.046, 0.011 | 0.035 | +313 | 9.53 | 1.75, 0.42, 0.29 | 1.33 | 27.4 | 1.14 [1.11-1.20] |
| forward exact | R201_50 | 0.203, 0.054 | 0.149 | +277 | 0.05 | 4.94, 1.31, 1.26 | 3.63 | 12.2 | 1.01 [0.98-1.05] |
| forward exact | RC201_50 | 0.150, 0.040 | 0.110 | +272 | 0.68 | 3.40, 0.91, 0.73 | 2.49 | 15.0 | 1.01 [0.98-1.06] |
| forward exact | C101 | 0.163, 0.069 | 0.094 | +136 | 3.50 | 2.58, 1.09, 1.01 | 1.49 | 33.1 | 1.06 [1.03-1.07] |
| tabu, then bidirectional buckets | C101_25 | 0.042, 0.007 | 0.034 | +471 | 5.14 | 1.13, 0.20, 0.12 | 0.93 | 35.3 | 1.05 [1.04-1.08] |
| tabu, then bidirectional buckets | R201_25 | 0.044, 0.007 | 0.037 | +556 | 9.93 | 2.93, 0.45, 0.36 | 2.48 | 13.2 | 1.12 [1.10-1.15] |
| tabu, then bidirectional buckets | RC201_25 | 0.063, 0.011 | 0.052 | +469 | 4.76 | 2.32, 0.41, 0.33 | 1.92 | 14.2 | 1.07 [1.05-1.09] |
| tabu, then bidirectional buckets | C101_50 | 0.079, 0.020 | 0.059 | +293 | 3.05 | 1.34, 0.34, 0.23 | 1.00 | 38.3 | 1.03 [1.01-1.05] |
| tabu, then bidirectional buckets | R201_50 | 0.195, 0.039 | 0.156 | +401 | 1.96 | 4.76, 0.95, 0.87 | 3.81 | 12.0 | 1.02 [1.01-1.03] |
| tabu, then bidirectional buckets | RC201_50 | 0.241, 0.047 | 0.193 | +410 | 2.79 | 4.81, 0.94, 0.83 | 3.87 | 11.9 | 1.03 [1.03-1.04] |
| tabu, then bidirectional buckets | C101 | 0.342, 0.157 | 0.185 | +118 | 1.31 | 2.13, 0.98, 0.88 | 1.15 | 37.3 | 1.02 [1.01-1.02] |
| tabu, then bidirectional buckets | R201 | 1.016, 0.366 | 0.650 | +177 | 0.24 | 9.59, 3.46, 3.03 | 6.13 | 10.9 | 1.00 [0.98-1.02] |
| tabu, then bidirectional buckets | RC201 | 0.829, 0.265 | 0.563 | +212 | 0.31 | 9.42, 3.01, 2.96 | 6.40 | 11.5 | 0.99 [0.97-1.00] |

## Fixed per iteration, or per column?

Over every iteration of every round (the first left out: it holds the start), a straight line: the time
outside LP solves and search in an iteration = a fixed time + a time per new column x the iteration's new
columns; the same for the time adding columns to the LP alone. The package's extra is its value less the
C++ example's (from Python). A per-column extra near zero means the package's extra time does not grow
with the columns.

| pricing | instance | iterations fitted | new columns per iteration: median, largest | fixed time per iteration outside LP solves and search (ms): package, C++ from Python | time per new column outside LP solves and search (microseconds): package, C++ from Python | package's extra fixed time per iteration (ms) | package's extra time per new column (microseconds) | of the extra fixed time, adding columns to the LP (ms) | of the extra time per new column, adding columns to the LP (microseconds) |
|---|---|---|---|---|---|---|---|---|---|
| forward exact | C101_25 | 75 | 28, 113 | 0.72, 0.15 | 11.87, 1.62 | 0.57 | +10.24 | 0.32 | +7.40 |
| forward exact | R201_25 | 75 | 34, 1000 | 0.91, 0.23 | 10.49, 1.67 | 0.68 | +8.82 | 0.43 | +5.91 |
| forward exact | RC201_25 | 135 | 24, 535 | 0.92, 0.23 | 10.57, 1.70 | 0.69 | +8.88 | 0.42 | +5.98 |
| forward exact | C101_50 | 125 | 24, 217 | 1.00, 0.33 | 10.41, 1.36 | 0.67 | +9.05 | 0.41 | +6.00 |
| forward exact | R201_50 | 200 | 76, 1000 | 1.38, 0.48 | 11.53, 2.86 | 0.90 | +8.67 | 0.62 | +5.85 |
| forward exact | RC201_50 | 215 | 62, 1000 | 1.47, 0.52 | 10.25, 2.08 | 0.95 | +8.17 | 0.69 | +5.48 |
| forward exact | C101 | 310 | 32, 235 | 1.76, 1.00 | 9.91, 1.13 | 0.76 | +8.78 | 0.58 | +5.32 |
| tabu, then bidirectional buckets | C101_25 | 180 | 7, 440 | 0.79, 0.16 | 9.72, 1.10 | 0.63 | +8.62 | 0.37 | +5.65 |
| tabu, then bidirectional buckets | R201_25 | 70 | 20, 1000 | 0.85, 0.20 | 9.72, 1.22 | 0.65 | +8.49 | 0.38 | +5.72 |
| tabu, then bidirectional buckets | RC201_25 | 130 | 8, 1000 | 0.88, 0.21 | 9.73, 1.39 | 0.67 | +8.34 | 0.39 | +5.58 |
| tabu, then bidirectional buckets | C101_50 | 290 | 10, 854 | 0.99, 0.30 | 9.07, 1.10 | 0.68 | +7.97 | 0.41 | +5.27 |
| tabu, then bidirectional buckets | R201_50 | 200 | 20, 1000 | 1.08, 0.38 | 11.02, 1.77 | 0.70 | +9.25 | 0.42 | +6.15 |
| tabu, then bidirectional buckets | RC201_50 | 245 | 20, 1000 | 1.12, 0.39 | 10.76, 1.70 | 0.73 | +9.05 | 0.44 | +5.96 |
| tabu, then bidirectional buckets | C101 | 800 | 6, 1000 | 1.67, 0.94 | 9.89, 1.18 | 0.73 | +8.71 | 0.44 | +5.92 |
| tabu, then bidirectional buckets | R201 | 525 | 1000, 1000 | 1.80, 1.10 | 13.51, 4.05 | 0.70 | +9.46 | 0.45 | +6.44 |
| tabu, then bidirectional buckets | RC201 | 435 | 1000, 1000 | 1.78, 1.07 | 13.02, 3.43 | 0.70 | +9.59 | 0.46 | +6.31 |

## Checks

every round adds up
