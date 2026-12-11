"""The tables of dataset-results.md: the runs of tier 1 (one folder of run folders).

    python tier1_table.py RUNS

RUNS is the folder of run folders (home-server/dataset-2026-12/dataset). It checks that every run has the same
source commit and runner commit and ended with exit code 0, then prints one line per run, a summary by family,
how the time splits between the LP, the search and the rest, the stages (tabu and exact), how the runs that
reached the time limit ended, and the choice of tier 2's instances by the README's rule.
"""

import json
import re
import statistics
import sys
from collections import Counter
from pathlib import Path

FAMILIES = ["C1", "C2", "R1", "R2", "RC1", "RC2"]
PARTS = ["search_seconds", "master_seconds", "column_add_seconds", "overhead_seconds"]


def read_runs(root):
    runs = []

    for folder in sorted(root.iterdir()):
        metadata = json.loads((folder / "metadata.json").read_text())
        result = json.loads((folder / "result.json").read_text())
        iterations = [
            json.loads(line) for line in (folder / "iterations.jsonl").read_text().splitlines()
        ]
        instance = metadata["config"]["instance"]
        match = re.fullmatch(r"([A-Z]+)(\d)(\d\d)(?:_(\d+))?", instance)
        runs.append(
            {
                "instance": instance,
                "family": match.group(1) + match.group(2),
                "size": int(match.group(4) or 100),
                "metadata": metadata,
                "result": result,
                "iterations": iterations,
            }
        )

    return runs


def stage_calls(run):
    """Every (stage, status, new columns, seconds) of the run's pricing calls, in order."""
    for iteration in run["iterations"]:
        for pricer in iteration["pricers"]:
            for stage in pricer["stages"]:
                yield stage["stage"], stage["status"], stage["new_columns"], stage["seconds"]


def print_provenance(runs):
    print("runs", len(runs), "statuses", dict(Counter(run["result"]["status"] for run in runs)))
    print("source commits", {run["metadata"]["source"]["commit"][:9] for run in runs})
    print("runner commits", {run["metadata"]["runner"]["commit"][:7] for run in runs})
    print("exit codes", dict(Counter(run["metadata"]["exit_code"] for run in runs)))
    print(
        "start",
        min(run["metadata"]["start"] for run in runs),
        "end",
        max(run["metadata"]["end"] for run in runs),
    )
    print(
        "solve_seconds in all: %.2f h"
        % (sum(run["result"]["solve_seconds"] for run in runs) / 3600)
    )
    limited = [
        run["result"]["solve_seconds"] - 600
        for run in runs
        if run["result"]["status"] == "TimeLimit"
    ]
    print("largest overshoot of the 600 s limit: %.2f s" % max(limited))
    print(
        "peak memory, largest: %.0f MB"
        % (max(run["result"]["process_peak_memory_bytes"] for run in runs) / 2**20)
    )


def print_runs(runs):
    print()
    print(
        "instance   size  status    iter    columns  solve  search  master    add  overhead  MB  objective"
    )

    for run in sorted(runs, key=lambda r: (r["family"], r["instance"].split("_")[0], r["size"])):
        r = run["result"]
        print(
            f"{run['instance']:10}{run['size']:5}  {r['status']:9}{r['iterations']:5}{r['columns']:11}"
            f"{r['solve_seconds']:7.1f}{r['search_seconds']:8.1f}{r['master_seconds']:8.1f}{r['column_add_seconds']:7.2f}"
            f"{r['overhead_seconds']:9.2f}{r['process_peak_memory_bytes'] / 2**20:5.0f}{r['objective']:11.2f}"
        )


def print_families(runs):
    print()
    print(
        "family  files  optimal  full  full optimal  hours  share in time-limit runs  search  master  add  overhead"
    )

    for family in FAMILIES:
        mine = [run for run in runs if run["family"] == family]
        full = [run for run in mine if run["size"] == 100]
        seconds = sum(run["result"]["solve_seconds"] for run in mine)
        limit_seconds = sum(
            run["result"]["solve_seconds"] for run in mine if run["result"]["status"] == "TimeLimit"
        )
        parts = [sum(run["result"][key] for run in mine) / seconds for key in PARTS]
        print(
            f"{family:6}{len(mine):7}{sum(r['result']['status'] == 'Optimal' for r in mine):9}{len(full):6}"
            f"{sum(r['result']['status'] == 'Optimal' for r in full):14}{seconds / 3600:7.2f}{limit_seconds / seconds:26.2f}"
            f"{parts[0]:8.3f}{parts[1]:8.3f}{parts[2]:6.3f}{parts[3]:10.3f}"
        )


def print_stages(runs):
    calls = [call for run in runs for call in stage_calls(run)]
    tabu = [call for call in calls if call[0] == 0]
    exact = [call for call in calls if call[0] == 1]
    empty = [call for call in tabu if call[2] == 0]
    print()
    print(
        "tabu: %d calls, %.0f s, %d columns; %d calls gave none, %.0f s"
        % (
            len(tabu),
            sum(c[3] for c in tabu),
            sum(c[2] for c in tabu),
            len(empty),
            sum(c[3] for c in empty),
        )
    )
    print("tabu statuses", dict(Counter(call[1] for call in tabu)))
    print(
        "exact: %d calls, %.0f s, %d columns"
        % (len(exact), sum(c[3] for c in exact), sum(c[2] for c in exact))
    )
    print("exact statuses", dict(Counter(call[1] for call in exact)))


def print_time_limit_runs(runs):
    print()
    print("runs at the time limit: iterations, exact calls, the first exact call, the last stage")

    for run in runs:
        if run["result"]["status"] != "TimeLimit":
            continue

        exact = [call for call in stage_calls(run) if call[0] == 1]
        last = exact[-1]
        print(
            f"{run['instance']:9}{run['result']['iterations']:5} it {len(exact):4} exact calls, first {exact[0][3]:6.1f} s"
            f" {exact[0][1]:9}, last {last[1]:9} {last[2]:5} columns {last[3]:6.1f} s"
        )


def print_tier_two(runs):
    print()
    print(
        "tier 2's rule: the full instance nearest the median solve_seconds among those that finished, and the slowest"
    )

    for family in FAMILIES:
        done = [
            r
            for r in runs
            if r["family"] == family and r["size"] == 100 and r["result"]["status"] == "Optimal"
        ]
        seconds = {r["instance"]: r["result"]["solve_seconds"] for r in done}
        median = statistics.median(seconds.values())
        nearest = sorted(seconds, key=lambda name: (abs(seconds[name] - median), name))[:2]
        slowest = max(seconds, key=seconds.get)
        print(
            f"{family:4}finished {len(done):2}  median {median:7.2f}  nearest "
            + ", ".join(
                f"{name} {seconds[name]:.2f} (distance {abs(seconds[name] - median):.2f})"
                for name in nearest
            )
            + f"  slowest {slowest} {seconds[slowest]:.1f}"
        )


def main():
    runs = read_runs(Path(sys.argv[1]))
    print_provenance(runs)
    print_families(runs)
    print_stages(runs)
    print_time_limit_runs(runs)
    print_tier_two(runs)
    print_runs(runs)


main()
