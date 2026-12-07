# The speed measurement's tables

## Times per run (medians over the rounds; seconds)

| pricing | instance | layer | rounds | status | iterations | columns | solve | master | search | column add | overhead | overhead / iteration (ms) | overhead / 1,000 columns (s) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| forward | C101_25 | package | 1 | Optimal | 16 | 599 | 0.067 | 0.021 | 0.031 | 0.003 | 0.015 | 0.94 | 0.0250 |
| forward | C101_25 | cpp-bindings | 1 | Optimal | 16 | 599 | 0.048 | 0.017 | 0.029 | 0.000 | 0.003 | 0.17 | 0.0044 |
| forward | C101_25 | cpp-native | 1 | Optimal | 16 | 599 | 0.060 | 0.021 | 0.036 | 0.000 | 0.003 | 0.19 | 0.0052 |
| forward | R201_25 | package | 1 | Optimal | 20 | 3,391 | 0.694 | 0.084 | 0.596 | 0.005 | 0.014 | 0.68 | 0.0040 |
| forward | R201_25 | cpp-bindings | 1 | Optimal | 20 | 3,391 | 0.645 | 0.081 | 0.556 | 0.002 | 0.008 | 0.38 | 0.0022 |
| forward | R201_25 | cpp-native | 1 | Optimal | 20 | 3,391 | 0.660 | 0.081 | 0.573 | 0.003 | 0.006 | 0.30 | 0.0018 |
| forward | RC201_25 | package | 1 | Optimal | 28 | 2,393 | 0.378 | 0.063 | 0.297 | 0.008 | 0.018 | 0.64 | 0.0075 |
| forward | RC201_25 | cpp-bindings | 1 | Optimal | 28 | 2,393 | 0.398 | 0.072 | 0.317 | 0.002 | 0.010 | 0.34 | 0.0040 |
| forward | RC201_25 | cpp-native | 1 | Optimal | 28 | 2,393 | 0.370 | 0.063 | 0.301 | 0.002 | 0.005 | 0.19 | 0.0022 |
| tabu-buckets | C101_25 | package | 1 | Optimal | 39 | 985 | 0.319 | 0.027 | 0.274 | 0.007 | 0.018 | 0.47 | 0.0187 |
| tabu-buckets | C101_25 | cpp-bindings | 1 | Optimal | 39 | 985 | 0.304 | 0.024 | 0.275 | 0.001 | 0.005 | 0.13 | 0.0051 |
| tabu-buckets | C101_25 | cpp-native | 1 | Optimal | 39 | 985 | 0.299 | 0.023 | 0.272 | 0.001 | 0.003 | 0.09 | 0.0035 |
| tabu-buckets | R201_25 | package | 1 | Optimal | 18 | 2,760 | 0.180 | 0.029 | 0.139 | 0.004 | 0.012 | 0.66 | 0.0043 |
| tabu-buckets | R201_25 | cpp-bindings | 1 | Optimal | 18 | 2,760 | 0.184 | 0.029 | 0.149 | 0.002 | 0.006 | 0.31 | 0.0020 |
| tabu-buckets | R201_25 | cpp-native | 1 | Optimal | 18 | 2,760 | 0.180 | 0.029 | 0.146 | 0.002 | 0.004 | 0.24 | 0.0016 |
| tabu-buckets | RC201_25 | package | 1 | Optimal | 23 | 3,433 | 0.360 | 0.044 | 0.300 | 0.006 | 0.016 | 0.68 | 0.0046 |
| tabu-buckets | RC201_25 | cpp-bindings | 1 | Optimal | 23 | 3,433 | 0.344 | 0.042 | 0.296 | 0.002 | 0.006 | 0.27 | 0.0018 |
| tabu-buckets | RC201_25 | cpp-native | 1 | Optimal | 23 | 3,433 | 0.346 | 0.044 | 0.299 | 0.002 | 0.004 | 0.18 | 0.0012 |

## The package against the C++ bindings (and the bindings against native)

| pricing | instance | overhead / iteration (ms): package, bindings, native | package / bindings: overhead | per iteration | solve | bindings / native: overhead |
|---|---|---|---|---|---|---|
| forward | C101_25 | 0.94, 0.17, 0.19 | 5.65 [5.65-5.65] | 5.65 [5.65-5.65] | 1.39 [1.39-1.39] | 0.85 [0.85-0.85] |
| forward | R201_25 | 0.68, 0.38, 0.30 | 1.80 [1.80-1.80] | 1.80 [1.80-1.80] | 1.08 [1.08-1.08] | 1.27 [1.27-1.27] |
| forward | RC201_25 | 0.64, 0.34, 0.19 | 1.87 [1.87-1.87] | 1.87 [1.87-1.87] | 0.95 [0.95-0.95] | 1.79 [1.79-1.79] |
| tabu-buckets | C101_25 | 0.47, 0.13, 0.09 | 3.65 [3.65-3.65] | 3.65 [3.65-3.65] | 1.05 [1.05-1.05] | 1.45 [1.45-1.45] |
| tabu-buckets | R201_25 | 0.66, 0.31, 0.24 | 2.14 [2.14-2.14] | 2.14 [2.14-2.14] | 0.98 [0.98-0.98] | 1.28 [1.28-1.28] |
| tabu-buckets | RC201_25 | 0.68, 0.27, 0.18 | 2.48 [2.48-2.48] | 2.48 [2.48-2.48] | 1.05 [1.05-1.05] | 1.54 [1.54-1.54] |

## Checks

every round adds up
