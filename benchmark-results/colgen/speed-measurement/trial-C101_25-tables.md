# The speed measurement's tables

## Times per run (medians over the rounds; seconds)

| pricing | instance | layer | rounds | status | iterations | columns | solve | master | search | column add | overhead | overhead / iteration (ms) | overhead / 1,000 columns (s) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| forward | C101_25 | package | 1 | Optimal | 16 | 599 | 0.047 | 0.011 | 0.029 | 0.002 | 0.008 | 0.48 | 0.0127 |
| forward | C101_25 | cpp-bindings | 1 | Optimal | 16 | 599 | 0.043 | 0.010 | 0.031 | 0.000 | 0.002 | 0.11 | 0.0029 |
| forward | C101_25 | cpp-native | 1 | Optimal | 16 | 599 | 0.042 | 0.010 | 0.030 | 0.000 | 0.001 | 0.08 | 0.0021 |
| tabu-buckets | C101_25 | package | 1 | Optimal | 40 | 861 | 0.224 | 0.024 | 0.185 | 0.006 | 0.015 | 0.38 | 0.0176 |
| tabu-buckets | C101_25 | cpp-bindings | 1 | Optimal | 40 | 861 | 0.213 | 0.021 | 0.188 | 0.001 | 0.003 | 0.08 | 0.0037 |
| tabu-buckets | C101_25 | cpp-native | 1 | Optimal | 40 | 861 | 0.214 | 0.021 | 0.191 | 0.001 | 0.003 | 0.06 | 0.0030 |

## The package against the C++ bindings (and the bindings against native)

| pricing | instance | overhead / iteration (ms): package, bindings, native | package / bindings: overhead | per iteration | solve | bindings / native: overhead |
|---|---|---|---|---|---|---|
| forward | C101_25 | 0.48, 0.11, 0.08 | 4.38 [4.38-4.38] | 4.38 [4.38-4.38] | 1.11 [1.11-1.11] | 1.38 [1.38-1.38] |
| tabu-buckets | C101_25 | 0.38, 0.08, 0.06 | 4.78 [4.78-4.78] | 4.78 [4.78-4.78] | 1.06 [1.06-1.06] | 1.22 [1.22-1.22] |

## Checks

every round adds up
