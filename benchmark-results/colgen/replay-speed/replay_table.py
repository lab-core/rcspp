"""Median pricing seconds per (pricing, graph, layer) of a replay benchmark folder, as a markdown table.

python replay_table.py <benchmark folder> [<second folder, for a before/after table>]
"""

import json
import re
import statistics
import sys
from collections import defaultdict
from pathlib import Path

LAYERS = ["package", "cpp-bindings", "cpp-native"]


def read(folder: Path) -> dict[tuple[str, str, str], list[float]]:
    times: dict[tuple[str, str, str], list[float]] = defaultdict(list)

    for run in sorted((folder / "runs").iterdir()):
        result = run / "result.json"

        if not result.exists():
            continue

        name = run.name
        layer = next(layer for layer in LAYERS if f"-{layer}-" in name)
        pricing = re.search(rf"-{layer}-([a-z-]+?)-(graph|statistics)", name).group(1)
        graph = "ng 8" if "-graph_" in name else "none"
        times[(pricing, graph, layer)].append(json.loads(result.read_text())["pricing_seconds"])

    return times


def median(values: list[float]) -> float:
    return statistics.median(values) if values else float("nan")


def main() -> None:
    before = read(Path(sys.argv[1]))
    after = read(Path(sys.argv[2])) if len(sys.argv) > 2 else None
    keys = sorted({(pricing, graph) for pricing, graph, _ in before}, key=lambda k: (k[1], k[0]))

    if after is None:
        print("| pricing | graph | package | C++ bindings | C++ native | package / native | rounds |")
        print("|---|---|---|---|---|---|---|")

        for pricing, graph in keys:
            cells = [median(before[(pricing, graph, layer)]) for layer in LAYERS]
            spread = " ".join(
                f"{min(before[(pricing, graph, layer)]):.2f}-{max(before[(pricing, graph, layer)]):.2f}"
                for layer in LAYERS
            )
            print(
                f"| {pricing} | {graph} | {cells[0]:.3f} | {cells[1]:.3f} | {cells[2]:.3f} | "
                f"{cells[0] / cells[2]:.2f} | {spread} |"
            )

        return

    print(
        "| pricing | graph | package before | package after | after / before | C++ bindings | C++ native "
        "| package after / native |"
    )
    print("|---|---|---|---|---|---|---|---|")

    for pricing, graph in keys:
        old = median(before[(pricing, graph, "package")])
        new = median(after[(pricing, graph, "package")])
        bindings = median(after[(pricing, graph, "cpp-bindings")])
        native = median(after[(pricing, graph, "cpp-native")])
        print(
            f"| {pricing} | {graph} | {old:.3f} | {new:.3f} | {new / old:.2f} | {bindings:.3f} | "
            f"{native:.3f} | {new / native:.2f} |"
        )


if __name__ == "__main__":
    main()
