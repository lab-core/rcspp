"""The precise speed measurement's tables (speed-measurement.md), from a benchmark folder of speed.toml.

    python speed_table.py <benchmark folder> [--output tables.md]

Per run (instance, pricing, layer), over its rounds: where the time goes, then the time outside the LP solves
and the search (the whole run less LP solves less search) in total, per iteration and per 1,000 columns;
then the package against the C++ example run from Python. Checks every round: master + search + overhead = solve, the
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

LAYER_NAMES = {
    "package": "Python package",
    "cpp-bindings": "C++ example, from Python",
    "cpp-native": "C++ example, native",
}
PRICING_NAMES = {"forward": "forward exact", "tabu-buckets": "tabu, then bidirectional buckets"}


def spread(values: list[float], digits: int) -> str:
    median = statistics.median(values)

    if len(values) == 1:
        return f"{median:.{digits}f}"

    return f"{median:.{digits}f} [{min(values):.{digits}f}-{max(values):.{digits}f}]"


def outside_per_iteration_ms(found: dict) -> float:
    return 1000.0 * found["overhead"] / max(1, found["iterations"])


def outside_per_thousand_columns_ms(found: dict) -> float:
    return 1000.0 * 1000.0 * found["overhead"] / max(1, found["columns"])


def outside_share(found: dict) -> float:
    return 100.0 * found["overhead"] / found["solve"]


def median_of(found: list[dict], measure) -> float:
    return statistics.median(measure(item) for item in found)


def ratio(numerator: list[float], denominator: list[float]) -> str:
    """The ratio of the medians, and the extremes' ratios as its spread."""
    if not numerator or not denominator or min(denominator) <= 0.0:
        return "-"

    middle = statistics.median(numerator) / statistics.median(denominator)
    low = min(numerator) / max(denominator)
    high = max(numerator) / min(denominator)
    return f"{middle:.2f} [{low:.2f}-{high:.2f}]"


def ordered_keys(runs: dict[tuple[str, str, str], list[dict]]) -> list[tuple[str, str, str]]:
    def order(key: tuple[str, str, str]) -> tuple:
        instance, pricing, layer = key
        return (pricing, INSTANCES.index(instance) if instance in INSTANCES else 99, LAYERS.index(layer))

    return sorted(runs, key=order)


def time_table(runs: dict[tuple[str, str, str], list[dict]]) -> list[str]:
    out = [
        "## Where each run's time goes",
        "",
        "Medians over the rounds. The time outside the LP solves and the search is the whole run time less the LP",
        "solves less the labeling search: the layer's own work (reading the paths, adding the columns, the loop).",
        "Its per-iteration and per-1,000-column values show the median and, in brackets, the lowest and highest round.",
        "",
        "| pricing | instance | layer | rounds | iterations | columns | whole run time (s) | time in LP solves (s) "
        "| time in the labeling search (s) | time adding columns to the LP (s) "
        "| time outside LP solves and search (s) | time outside LP solves and search, per iteration (ms) "
        "| time outside LP solves and search, per 1,000 columns (ms) "
        "| time outside LP solves and search, share of the whole run (%) |",
        "|" + "---|" * 14,
    ]

    for key in ordered_keys(runs):
        instance, pricing, layer = key
        found = runs[key]
        out.append(
            f"| {PRICING_NAMES[pricing]} | {instance} | {LAYER_NAMES[layer]} | {len(found)} "
            f"| {median_of(found, lambda item: item['iterations']):.0f} "
            f"| {median_of(found, lambda item: item['columns']):,.0f} "
            f"| {median_of(found, lambda item: item['solve']):.3f} "
            f"| {median_of(found, lambda item: item['master']):.3f} "
            f"| {median_of(found, lambda item: item['search']):.3f} "
            f"| {median_of(found, lambda item: item['column_add']):.3f} "
            f"| {median_of(found, lambda item: item['overhead']):.3f} "
            f"| {spread([outside_per_iteration_ms(item) for item in found], 2)} "
            f"| {spread([outside_per_thousand_columns_ms(item) for item in found], 1)} "
            f"| {median_of(found, outside_share):.2f} |"
        )

    return out


def comparison_table(runs: dict[tuple[str, str, str], list[dict]]) -> list[str]:
    out = [
        "## The Python package against the C++ example run from Python",
        "",
        "The package's extra time is its time outside the LP solves and the search less the C++ example's (from",
        "Python), both medians. Ratios: the package's median divided by the C++ example's, then in brackets the",
        "lowest and the highest ratio any two rounds can give.",
        "",
        "| pricing | instance | time outside LP solves and search, per iteration (ms): package, C++ from Python, "
        "C++ native | package's extra time per iteration (ms) | package's extra time per 1,000 columns (ms) "
        "| package's extra time, share of its whole run (%) "
        "| package's time outside LP solves and search, divided by the C++ example's "
        "| package's whole run time, divided by the C++ example's |",
        "|" + "---|" * 8,
    ]

    for pricing in PRICING_NAMES:
        for instance in INSTANCES:
            found = {layer: runs.get((instance, pricing, layer), []) for layer in LAYERS}
            package, bindings = found["package"], found["cpp-bindings"]

            if not package or not bindings:
                continue

            per_iteration = ", ".join(
                f"{median_of(found[layer], outside_per_iteration_ms):.2f}" if found[layer] else "-"
                for layer in LAYERS
            )
            extra_per_iteration = median_of(package, outside_per_iteration_ms) - median_of(
                bindings, outside_per_iteration_ms
            )
            extra_per_columns = median_of(package, outside_per_thousand_columns_ms) - median_of(
                bindings, outside_per_thousand_columns_ms
            )
            extra_seconds = median_of(package, lambda item: item["overhead"]) - median_of(
                bindings, lambda item: item["overhead"]
            )
            extra_share = 100.0 * extra_seconds / median_of(package, lambda item: item["solve"])
            out.append(
                f"| {PRICING_NAMES[pricing]} | {instance} | {per_iteration} | {extra_per_iteration:.2f} "
                f"| {extra_per_columns:.1f} | {extra_share:.2f} "
                f"| {ratio([item['overhead'] for item in package], [item['overhead'] for item in bindings])} "
                f"| {ratio([item['solve'] for item in package], [item['solve'] for item in bindings])} |"
            )

    return out


def tables(runs: dict[tuple[str, str, str], list[dict]]) -> str:
    out = ["# The speed measurement's tables", ""]
    out += time_table(runs)
    out.append("")
    out += comparison_table(runs)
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
