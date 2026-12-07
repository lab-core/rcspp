"""The precise speed measurement's tables (speed-measurement.md), from a benchmark folder of speed.toml.

    python speed_table.py <benchmark folder> [--output tables.md]

Per run (instance, pricing, layer), over its rounds: the medians of the run's times, then its overhead
(solve less LP solves less search) in total, per iteration and per 1,000 columns, each as median [min-max];
then the package against the C++ bindings. Checks every round: master + search + overhead = solve, the
iterations' times adding up to the run's. Standard library only.
"""

import argparse
import csv
import json
import statistics
import sys
from collections import defaultdict
from pathlib import Path

LAYERS = ("package", "cpp-bindings", "cpp-native")
INSTANCES = ("C101_25", "R201_25", "RC201_25", "C101_50", "R201_50", "RC201_50", "C101", "R201", "RC201")


# MARK: Reading


def pricing_name(stages: str) -> str:
    return "tabu-buckets" if "tabu" in stages else "forward"


def number(value: str) -> float | None:
    return None if value in ("", "None") else float(value)


def iteration_sums(folder: Path) -> dict[str, float] | None:
    """The iterations' times added up, and the time between the first iteration's start and the last's
    end as the loop saw it; None without the file."""
    path = folder / "iterations.jsonl"

    if not path.exists():
        return None

    lines = [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines() if line.strip()]
    sums = {"relaxation": 0.0, "search": 0.0, "column_add": 0.0, "pricing": 0.0}

    for line in lines:
        sums["relaxation"] += line["relaxation_seconds"] or 0.0
        sums["search"] += line["search_seconds"] or 0.0
        sums["column_add"] += line["column_add_seconds"] or 0.0
        sums["pricing"] += line["pricing_seconds"] or 0.0

    sums["elapsed"] = lines[-1]["elapsed_seconds"] if lines else 0.0
    sums["lines"] = len(lines)
    return sums


def read_rounds(folder: Path) -> tuple[dict[tuple[str, str, str], list[dict]], list[str]]:
    """Every finished round, by (instance, pricing, layer); and what is wrong with any round."""
    runs: dict[tuple[str, str, str], list[dict]] = defaultdict(list)
    problems: list[str] = []

    with (folder / "runs.csv").open(encoding="utf-8", newline="") as file:
        for row in csv.DictReader(file):
            name = f"{row['run']} round {row['round']}"

            if row["outcome"] != "finished":
                problems.append(f"{name}: {row['outcome']}")
                continue

            found = {
                "status": row["status"],
                "objective": number(row["objective"]),
                "iterations": int(row["iterations"]),
                "columns": int(row["columns"]),
                **{key: number(row[f"{key}_seconds"]) for key in ("solve", "master", "pricing", "search")},
                "column_add": number(row["column_add_seconds"]),
                "overhead": number(row["overhead_seconds"]),
            }
            problems += check(name, found, iteration_sums(folder / row["folder"]))
            runs[(row["instance.name"], pricing_name(row["pricing.stages"]), row["layer"])].append(found)

    return runs, problems


def check(name: str, found: dict, sums: dict[str, float] | None) -> list[str]:
    """Whether the parts add up: master + search + overhead = solve; search and column add within
    pricing; the iterations' times sum to the run's."""
    problems = []
    tolerance = 1e-6 + 1e-9 * found["solve"]

    if abs(found["master"] + found["search"] + found["overhead"] - found["solve"]) > tolerance:
        problems.append(f"{name}: master + search + overhead != solve")

    if found["search"] + found["column_add"] > found["pricing"] + tolerance:
        problems.append(f"{name}: search + column add > pricing")

    if found["overhead"] < 0.0:
        problems.append(f"{name}: negative overhead")

    if sums is not None:
        for key, total in (("relaxation", "master"), ("search", "search"), ("column_add", "column_add")):
            if abs(sums[key] - found[total]) > 1e-6 + 1e-6 * found[total]:
                problems.append(f"{name}: iterations' {key} {sums[key]:.6f} != run's {found[total]:.6f}")

        if sums["lines"] != found["iterations"]:
            problems.append(f"{name}: {sums['lines']} iteration lines for {found['iterations']} iterations")

    return problems


# MARK: Tables


def spread(values: list[float], digits: int) -> str:
    median = statistics.median(values)

    if len(values) == 1:
        return f"{median:.{digits}f}"

    return f"{median:.{digits}f} [{min(values):.{digits}f}-{max(values):.{digits}f}]"


def per_iteration_ms(found: dict) -> float:
    return 1000.0 * found["overhead"] / max(1, found["iterations"])


def per_thousand_columns(found: dict) -> float:
    return 1000.0 * found["overhead"] / max(1, found["columns"])


def ratio(package: list[float], bindings: list[float]) -> str:
    """The ratio of the medians, and the extremes' ratios as its spread."""
    if not package or not bindings or min(bindings) <= 0.0:
        return "-"

    middle = statistics.median(package) / statistics.median(bindings)
    return f"{middle:.2f} [{min(package) / max(bindings):.2f}-{max(package) / min(bindings):.2f}]"


def tables(runs: dict[tuple[str, str, str], list[dict]]) -> str:
    keys = sorted(
        runs,
        key=lambda key: (key[1], INSTANCES.index(key[0]) if key[0] in INSTANCES else 99, LAYERS.index(key[2])),
    )
    out = ["# The speed measurement's tables", "", "## Times per run (medians over the rounds; seconds)", ""]
    out.append(
        "| pricing | instance | layer | rounds | status | iterations | columns | solve | master | search "
        "| column add | overhead | overhead / iteration (ms) | overhead / 1,000 columns (s) |"
    )
    out.append("|" + "---|" * 14)

    for key in keys:
        instance, pricing, layer = key
        found = runs[key]
        median = {name: statistics.median(item[name] for item in found)
                  for name in ("solve", "master", "search", "column_add")}
        statuses = "/".join(sorted({item["status"] for item in found}))
        out.append(
            f"| {pricing} | {instance} | {layer} | {len(found)} | {statuses} "
            f"| {statistics.median(item['iterations'] for item in found):.0f} "
            f"| {statistics.median(item['columns'] for item in found):,.0f} "
            f"| {median['solve']:.3f} | {median['master']:.3f} | {median['search']:.3f} "
            f"| {median['column_add']:.3f} | {spread([item['overhead'] for item in found], 3)} "
            f"| {spread([per_iteration_ms(item) for item in found], 2)} "
            f"| {spread([per_thousand_columns(item) for item in found], 4)} |"
        )

    out += ["", "## The package against the C++ bindings (and the bindings against native)", ""]
    out.append(
        "| pricing | instance | overhead / iteration (ms): package, bindings, native | package / bindings: "
        "overhead | per iteration | solve | bindings / native: overhead |"
    )
    out.append("|" + "---|" * 7)

    for pricing in ("forward", "tabu-buckets"):
        for instance in INSTANCES:
            found = {layer: runs.get((instance, pricing, layer), []) for layer in LAYERS}

            if not found["package"] or not found["cpp-bindings"]:
                continue

            def values(layer: str, measure) -> list[float]:
                return [measure(item) for item in found[layer]]

            per_iteration = ", ".join(
                f"{statistics.median(values(layer, per_iteration_ms)):.2f}" if found[layer] else "-"
                for layer in LAYERS
            )
            overhead = lambda item: item["overhead"]  # noqa: E731
            solve = lambda item: item["solve"]  # noqa: E731
            out.append(
                f"| {pricing} | {instance} | {per_iteration} "
                f"| {ratio(values('package', overhead), values('cpp-bindings', overhead))} "
                f"| {ratio(values('package', per_iteration_ms), values('cpp-bindings', per_iteration_ms))} "
                f"| {ratio(values('package', solve), values('cpp-bindings', solve))} "
                f"| {ratio(values('cpp-bindings', overhead), values('cpp-native', overhead))} |"
            )

    return "\n".join(out) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("folder", type=Path)
    parser.add_argument("--output", type=Path)
    parsed = parser.parse_args()
    runs, problems = read_rounds(parsed.folder)
    text = tables(runs)
    text += "\n## Checks\n\n" + ("\n".join(f"- {problem}" for problem in problems) or "every round adds up") + "\n"

    if parsed.output:
        parsed.output.write_text(text, encoding="utf-8")

    print(text)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
