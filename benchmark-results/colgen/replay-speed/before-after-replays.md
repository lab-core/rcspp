# Replays before and after the one-call column path (same session, 3 rounds, medians, pricing seconds)

"Before": the package's Python from `0f66c914` with the new `_core` (it never calls the new method).

## R201_25

| pricing | graph | package before | package after | after / before | C++ bindings | C++ native | package after / native |
|---|---|---|---|---|---|---|---|
| astar | ng 8 | 1.052 | 1.059 | 1.01 | 1.024 | 1.046 | 1.01 |
| buckets | ng 8 | 0.269 | 0.177 | 0.66 | 0.169 | 0.166 | 1.06 |
| buckets-no-half-way | ng 8 | 2.640 | 1.813 | 0.69 | 1.763 | 1.665 | 1.09 |
| forward | ng 8 | 0.196 | 0.185 | 0.95 | 0.187 | 0.188 | 0.98 |
| pulling-backward | ng 8 | 0.850 | 0.755 | 0.89 | 0.766 | 0.773 | 0.98 |
| astar | none | 1.975 | 2.087 | 1.06 | 2.031 | 1.939 | 1.08 |
| buckets | none | 0.204 | 0.149 | 0.73 | 0.143 | 0.136 | 1.09 |
| buckets-no-half-way | none | 3.401 | 2.381 | 0.70 | 1.967 | 1.959 | 1.22 |
| forward | none | 0.291 | 0.267 | 0.92 | 0.264 | 0.266 | 1.00 |
| pulling-backward | none | 0.353 | 0.334 | 0.95 | 0.333 | 0.333 | 1.00 |

## C101_25

| pricing | graph | package before | package after | after / before | C++ bindings | C++ native | package after / native |
|---|---|---|---|---|---|---|---|
| astar | ng 8 | 0.107 | 0.103 | 0.97 | 0.102 | 0.103 | 1.00 |
| buckets | ng 8 | 0.215 | 0.167 | 0.78 | 0.166 | 0.173 | 0.97 |
| buckets-no-half-way | ng 8 | 0.395 | 0.313 | 0.79 | 0.306 | 0.314 | 0.99 |
| forward | ng 8 | 0.100 | 0.097 | 0.96 | 0.094 | 0.094 | 1.03 |
| pulling-backward | ng 8 | 0.171 | 0.154 | 0.90 | 0.147 | 0.155 | 0.99 |
| astar | none | 0.055 | 0.053 | 0.98 | 0.050 | 0.052 | 1.03 |
| buckets | none | 0.120 | 0.103 | 0.86 | 0.103 | 0.104 | 0.99 |
| buckets-no-half-way | none | 0.196 | 0.158 | 0.81 | 0.153 | 0.155 | 1.02 |
| forward | none | 0.052 | 0.049 | 0.96 | 0.047 | 0.045 | 1.10 |
| pulling-backward | none | 0.105 | 0.094 | 0.89 | 0.091 | 0.093 | 1.01 |
| tabu-first | none | 0.270 | 0.268 | 0.99 | 0.263 | 0.256 | 1.05 |
