# Summary of many-before

- 4 runs, 3 rounds, 1 processes
- 12 / 12 rounds finished (0 failed checks), 0 timeouts, 0 not finished
- last event: finished at 2026-12-07T20:36:56.216+00:00

## Flags

- R201_50-package-highspy-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- R201-package-highspy-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- R201_50-cpp-bindings-highs-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- R201-cpp-bindings-highs-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not

## Records

- source.commit: 27ecbfbf1b0a2dc3bef6d3cb0fc13da28c4fd702
- source.uncommitted_changes: no
- source.branch: test/column-generation-timers-before
- machine.label: home-server
- machine.processor: Intel(R) Celeron(R) CPU 2950M @ 2.00GHz
- versions: python 3.12.16, rcspp 0.0.2.dev1, numpy 2.5.5
- solvers: highspy 1.15.1, highspy_highs 1.15.1, highs 1.15.1

## Results

| run                                                                                                                         | finished | status  | objective | lower_bound | iterations | columns | artificial_columns | integer_status | integer_objective | gap | solution_check | solution_columns |
|-----------------------------------------------------------------------------------------------------------------------------|----------|---------|-----------|-------------|------------|---------|--------------------|----------------|-------------------|-----|----------------|------------------|
| R201_50-package-highspy-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2    | 3 / 3    | Optimal | 794.338   | 794.338     | 33         | 64068   | 50                 | -              | -                 | -   | -              | 6                |
| R201-package-highspy-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2       | 3 / 3    | Optimal | 1140.13   | 1140.13     | 78         | 311393  | 100                | -              | -                 | -   | -              | 42               |
| R201_50-cpp-bindings-highs-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2 | 3 / 3    | Optimal | 794.338   | 794.338     | 33         | 64068   | 50                 | -              | -                 | -   | -              | 6                |
| R201-cpp-bindings-highs-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2    | 3 / 3    | Optimal | 1140.13   | 1140.13     | 78         | 311393  | 100                | -              | -                 | -   | -              | 42               |

## Times

Medians over the finished rounds, in seconds unless said; spread: (max - min) / median.

| run                                                                                                                         | solve_seconds median | min     | max     | spread % | master_seconds | pricing_seconds | other_seconds | search_seconds | column_add_seconds | overhead_seconds | lp_solved_again_seconds | integer_seconds | process_peak_memory MiB | process_processor_seconds | ms / iteration | other CPU % |
|-----------------------------------------------------------------------------------------------------------------------------|----------------------|---------|---------|----------|----------------|-----------------|---------------|----------------|--------------------|------------------|-------------------------|-----------------|-------------------------|---------------------------|----------------|-------------|
| R201_50-package-highspy-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2    | 14.950               | 14.910  | 14.986  | 0.5      | 8.926          | 5.987           | 0.026         | 5.268          | 0.534              | 0.752            | -                       | -               | 195.9                   | 15.650                    | 453.02         | 2           |
| R201-package-highspy-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2       | 579.796              | 579.706 | 587.042 | 1.3      | 395.216        | 185.069         | 0.103         | 181.246        | 2.788              | 3.912            | -                       | -               | 832.9                   | 580.650                   | 7433.28        | 1           |
| R201_50-cpp-bindings-highs-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2 | 14.351               | 14.270  | 14.391  | 0.8      | 8.865          | 5.482           | 0.004         | 5.360          | 0.105              | 0.126            | -                       | -               | 209.8                   | 15.130                    | 434.87         | 1           |
| R201-cpp-bindings-highs-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2    | 579.362              | 578.303 | 580.067 | 0.3      | 394.236        | 185.115         | 0.011         | 184.361        | 0.622              | 0.766            | -                       | -               | 995.4                   | 580.930                   | 7427.71        | 1           |
