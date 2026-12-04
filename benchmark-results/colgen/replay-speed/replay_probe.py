"""Where the package's replay spends its time: each step of GraphPricer.price timed apart.

Run from benchmarks/column_generation of the replay worktree:

    python replay_probe.py <run folder of a package replay> [--rounds 3] [--profile out.prof]

Steps per call (summed over the dual file's vectors, median of the rounds):
    reduced_costs   graph.update_reduced_costs(duals)
    search          the stage's search: graph.solve, the C++ search and the SolveResult's return
    read_solutions  searched.solutions: the vector of solutions copied into Python objects
    filter          the loop of _to_pricing_result over them (cost, threshold, best)
    to_columns      what MasterProblem.add_columns does with them: to_arrays() each, concatenate
    column_arrays   searched.column_arrays(threshold): the one-call replacement, when built
    price           GraphPricer.price as the replay calls it (the steps above but to_columns)
"""

import argparse
import cProfile
import statistics
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path.cwd()))
sys.path.insert(0, str(Path.cwd() / "runners"))

import numpy as np  # noqa: E402

import package_runner  # noqa: E402
from column_generation_benchmark import runner  # noqa: E402

STEPS = ["reduced_costs", "search", "read_solutions", "filter", "to_columns", "column_arrays", "free", "price"]


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("run_folder")
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--profile")
    parser.add_argument("--build", default="build-python")
    arguments = parser.parse_args()

    parsed = runner.parse_arguments(
        package_runner.__doc__, ["--file", str(Path(arguments.run_folder) / "run.toml"), "--build", arguments.build]
    )
    run, _ = runner.read_run(parsed, "package")
    _, source, price, tolerance = package_runner.build_replay(run)

    from rcspp.column_generation import PricingRequest  # after read_run: the build's rcspp

    # The pricer the replay's closure holds.
    graph_pricer = next(
        cell.cell_contents for cell in price.__closure__ if type(cell.cell_contents).__name__ == "GraphPricer"
    )
    graph = graph_pricer.graph
    stage = graph_pricer._resolved_stages[-1]
    convexity = source.dual_file.convexity_rows[0]
    vectors = [
        (np.array(item.duals, dtype=np.float64), item.duals[convexity] - tolerance) for item in source.iterations
    ]
    def one_round() -> dict[str, float]:
        seconds = dict.fromkeys(STEPS, 0.0)
        found = 0

        for duals, threshold in vectors:
            started = time.perf_counter()
            graph.update_reduced_costs(duals, 0)
            seconds["reduced_costs"] += time.perf_counter() - started

            started = time.perf_counter()
            searched = stage.search(
                graph, package_runner_stage_request(graph_pricer, threshold)
            )
            seconds["search"] += time.perf_counter() - started

            started = time.perf_counter()
            solutions = searched.solutions
            seconds["read_solutions"] += time.perf_counter() - started

            started = time.perf_counter()
            best = threshold
            kept = []

            for solution in solutions:
                best = min(best, solution.cost)

                if solution.cost < threshold:
                    kept.append(solution)

            seconds["filter"] += time.perf_counter() - started
            found += len(kept)

            started = time.perf_counter()

            if kept:
                parts = [solution.column.to_arrays() for solution in kept]
                np.concatenate([rows for _, rows, _ in parts])
                np.concatenate([values for _, _, values in parts])

            seconds["to_columns"] += time.perf_counter() - started

            if hasattr(searched, "column_arrays"):
                started = time.perf_counter()
                arrays = searched.column_arrays(threshold)
                seconds["column_arrays"] += time.perf_counter() - started
                assert len(arrays) == len(kept), (len(arrays), len(kept))

            # The search's result and the copies freed, as price frees them at its end.
            del solutions, kept
            started = time.perf_counter()
            del searched
            seconds["free"] += time.perf_counter() - started

            started = time.perf_counter()
            graph_pricer.price(duals, PricingRequest(reduced_cost_threshold=threshold))
            seconds["price"] += time.perf_counter() - started

        seconds["columns"] = found
        return seconds

    rounds = [one_round() for _ in range(arguments.rounds)]
    print(f"{run.name}: {len(vectors)} calls, {rounds[0]['columns']} columns per round")

    for step in STEPS:
        values = [one[step] for one in rounds]
        print(f"  {step:15s} {statistics.median(values):8.3f} s   ({min(values):.3f}-{max(values):.3f})")

    if arguments.profile:
        profiler = cProfile.Profile()
        profiler.enable()

        for duals, threshold in vectors:
            graph_pricer.price(duals, PricingRequest(reduced_cost_threshold=threshold))

        profiler.disable()
        profiler.dump_stats(arguments.profile)


def package_runner_stage_request(graph_pricer, threshold):
    from rcspp.column_generation.graph_pricer import StageRequest

    return StageRequest(upper_bound=threshold, preprocess=graph_pricer._preprocess, cost_index=0)


if __name__ == "__main__":
    main()
