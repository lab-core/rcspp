# Summary of many-after

- 4 runs, 3 rounds, 1 processes
- 12 / 12 rounds finished (0 failed checks), 0 timeouts, 0 not finished
- last event: finished at 2026-12-07T21:43:15.109+00:00

## Flags

- R201_50-package-highspy-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- R201-package-highspy-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- R201_50-cpp-bindings-highs-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not
- R201-cpp-bindings-highs-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2: records each iteration: its times do not compare with runs that do not

## Records

- source.commit: a6a3ba08c9131a058be7dfd908de059678ab103e
- source.uncommitted_changes: no
- source.branch: test/column-generation-column-arrays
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
| R201_50-package-highspy-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2    | 14.373               | 14.357  | 14.388  | 0.2      | 8.932          | 5.430           | 0.026         | 5.257          | 0.094              | 0.197            | -                       | -               | 193.8                   | 18.430                    | 435.54         | 2           |
| R201-package-highspy-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2       | 574.758              | 574.756 | 576.266 | 0.3      | 396.146        | 179.462         | 0.103         | 178.563        | 0.520              | 1.002            | -                       | -               | 902.0                   | 597.080                   | 7368.70        | 1           |
| R201_50-cpp-bindings-highs-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2 | 14.334               | 14.328  | 14.368  | 0.3      | 8.948          | 5.391           | 0.004         | 5.272          | 0.104              | 0.124            | -                       | -               | 206.2                   | 15.100                    | 434.37         | 2           |
| R201-cpp-bindings-highs-tabu-buckets-r-artificial-graph_220e4d-column_generation_c4ce17-integer_4af6c6-statistics_dc24f2    | 585.105              | 584.229 | 585.904 | 0.3      | 400.445        | 184.649         | 0.011         | 183.879        | 0.626              | 0.781            | -                       | -               | 995.8                   | 586.600                   | 7501.34        | 1           |
