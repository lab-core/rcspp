# Summary of speed-trial

- 6 runs, 1 rounds, 1 processes
- 6 / 6 rounds finished (0 failed checks), 0 timeouts, 0 not finished
- last event: finished at 2026-12-07T00:44:06.071+00:00

## Flags

- C101_25-package-highspy-exact-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- C101_25-cpp-bindings-highs-exact-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- C101_25-cpp-native-highs-exact-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- C101_25-package-highspy-tabu-buckets-artificial-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- C101_25-cpp-bindings-highs-tabu-buckets-artificial-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- C101_25-cpp-native-highs-tabu-buckets-artificial-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not

## Records

- source.commit: ec039165e41c097c5cedb1528c4923210f609060
- source.uncommitted_changes: yes
- source.branch: test/column-generation-column-arrays
- machine.label: -
- machine.processor: 11th Gen Intel(R) Core(TM) i7-1165G7 @ 2.80GHz
- versions: python 3.14.0, rcspp 0.0.2.dev1, numpy 2.5.3
- solvers: highspy 1.15.1, highspy_highs 1.15.1, highs 1.15.1

## Results

| run                                                                                                                | finished | status  | objective | lower_bound | iterations | columns | artificial_columns | integer_status | integer_objective | gap | solution_check | solution_columns |
|--------------------------------------------------------------------------------------------------------------------|----------|---------|-----------|-------------|------------|---------|--------------------|----------------|-------------------|-----|----------------|------------------|
| C101_25-package-highspy-exact-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2    | 1 / 1    | Optimal | 191.814   | 191.814     | 16         | 599     | 25                 | -              | -                 | -   | -              | 3                |
| C101_25-cpp-bindings-highs-exact-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2 | 1 / 1    | Optimal | 191.814   | 191.814     | 16         | 599     | 25                 | -              | -                 | -   | -              | 3                |
| C101_25-cpp-native-highs-exact-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2   | 1 / 1    | Optimal | 191.814   | 191.814     | 16         | 599     | 25                 | -              | -                 | -   | -              | 3                |
| C101_25-package-highspy-tabu-buckets-artificial-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2          | 1 / 1    | Optimal | 191.814   | 191.814     | 40         | 861     | 25                 | -              | -                 | -   | -              | 3                |
| C101_25-cpp-bindings-highs-tabu-buckets-artificial-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2       | 1 / 1    | Optimal | 191.814   | 191.814     | 40         | 861     | 25                 | -              | -                 | -   | -              | 3                |
| C101_25-cpp-native-highs-tabu-buckets-artificial-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2         | 1 / 1    | Optimal | 191.814   | 191.814     | 40         | 861     | 25                 | -              | -                 | -   | -              | 3                |

## Times

Medians over the finished rounds, in seconds unless said; spread: (max - min) / median.

| run                                                                                                                | solve_seconds median | min   | max   | spread % | master_seconds | pricing_seconds | other_seconds | search_seconds | column_add_seconds | overhead_seconds | lp_solved_again_seconds | integer_seconds | process_peak_memory MiB | process_processor_seconds | ms / iteration | other CPU % |
|--------------------------------------------------------------------------------------------------------------------|----------------------|-------|-------|----------|----------------|-----------------|---------------|----------------|--------------------|------------------|-------------------------|-----------------|-------------------------|---------------------------|----------------|-------------|
| C101_25-package-highspy-exact-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2    | 0.047                | 0.047 | 0.047 | 0.0      | 0.011          | 0.032           | 0.004         | 0.029          | 0.002              | 0.008            | -                       | -               | 64.1                    | 0.500                     | 2.95           | 14          |
| C101_25-cpp-bindings-highs-exact-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2 | 0.043                | 0.043 | 0.043 | 0.0      | 0.010          | 0.031           | 0.001         | 0.031          | 0.000              | 0.002            | -                       | -               | 60.1                    | 0.375                     | 2.67           | 16          |
| C101_25-cpp-native-highs-exact-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2   | 0.042                | 0.042 | 0.042 | 0.0      | 0.010          | 0.031           | 0.001         | 0.030          | 0.000              | 0.001            | -                       | -               | 11.4                    | 0.047                     | 2.59           | 23          |
| C101_25-package-highspy-tabu-buckets-artificial-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2          | 0.224                | 0.224 | 0.224 | 0.0      | 0.024          | 0.194           | 0.006         | 0.185          | 0.006              | 0.015            | -                       | -               | 64.1                    | 0.641                     | 5.61           | 17          |
| C101_25-cpp-bindings-highs-tabu-buckets-artificial-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2       | 0.213                | 0.213 | 0.213 | 0.0      | 0.021          | 0.189           | 0.002         | 0.188          | 0.001              | 0.003            | -                       | -               | 60.0                    | 0.656                     | 5.32           | 13          |
| C101_25-cpp-native-highs-tabu-buckets-artificial-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2         | 0.214                | 0.214 | 0.214 | 0.0      | 0.021          | 0.192           | 0.001         | 0.191          | 0.001              | 0.003            | -                       | -               | 11.7                    | 0.203                     | 5.36           | 20          |
