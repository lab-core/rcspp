"""Data files for slides.tex (the package's own time, after the column arrays), from the home server's run.

    python make_data.py        then        latexmk -pdf slides.tex

Reads ../../home-server/speed-measurement (runs.csv and each round's iterations.jsonl). Writes after.tex
(the table's rows), per_iteration.dat (the bars), scatter-package.dat, scatter-cpp.dat and fit.tex (the
per-column plot and its lines), fit_rows.tex (the backup table). Standard library only.
"""

import csv
import json
import statistics
from collections import defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent
RESULTS = HERE.parent.parent / "home-server" / "speed-measurement"
INSTANCES = ("C101_25", "R201_25", "RC201_25", "C101_50", "R201_50", "RC201_50", "C101", "R201", "RC201")
PRICINGS = ("forward", "tabu-buckets")
PRICING_NAMES = {"forward": "forward", "tabu-buckets": "tabu + buckets"}
SCATTER = ("R201_50", "forward")
EOL = " \\\\\n"


def tex(name: str) -> str:
    return name.replace("_", r"\_")


# MARK: Reading

rounds: dict[tuple[str, str, str], list[dict]] = defaultdict(list)

with (RESULTS / "runs.csv").open(encoding="utf-8", newline="") as file:
    for row in csv.DictReader(file):
        pricing = "tabu-buckets" if "tabu" in row["pricing.stages"] else "forward"
        rounds[(row["instance.name"], pricing, row["layer"])].append(
            {
                "iterations": int(row["iterations"]),
                "solve": float(row["solve_seconds"]),
                "outside": float(row["overhead_seconds"]),
                "folder": RESULTS / row["folder"],
            }
        )


def median(found: list[dict], name: str) -> float:
    return statistics.median(item[name] for item in found)


def per_iteration_ms(found: list[dict]) -> float:
    return statistics.median(1000.0 * item["outside"] / item["iterations"] for item in found)


def iteration_points(found: list[dict]) -> list[tuple[int, float]]:
    """Every iteration but the first of every round: its new columns, its time outside LP solves and search
    (ms)."""
    points = []

    for item in found:
        lines = [json.loads(line) for line in (item["folder"] / "iterations.jsonl").read_text().splitlines()]

        for before, line in zip(lines, lines[1:]):
            seconds = line["elapsed_seconds"] - before["elapsed_seconds"]
            outside = seconds - line["relaxation_seconds"] - line["search_seconds"]
            points.append((line["new_columns"], 1000.0 * outside))

    return points


def fit(points: list[tuple[int, float]]) -> tuple[float, float]:
    """Fixed time (ms) and time per new column (microseconds) of the straight line through the points."""
    slope, intercept = statistics.linear_regression([p[0] for p in points], [p[1] for p in points])
    return intercept, 1000.0 * slope


# MARK: Writing

after_rows = []
bars = ["index,label,package,cpp,native"]  # comma-separated: the labels hold TeX
fit_rows = []
index = 0

for pricing in PRICINGS:
    for instance in INSTANCES:
        package = rounds.get((instance, pricing, "package"))
        cpp = rounds.get((instance, pricing, "cpp-bindings"))
        native = rounds.get((instance, pricing, "cpp-native"))

        if not package or not cpp:
            continue

        iterations = median(package, "iterations")
        extra = median(package, "outside") - median(cpp, "outside")
        extra_iteration = per_iteration_ms(package) - per_iteration_ms(cpp)
        after_rows.append(
            f"{PRICING_NAMES[pricing]} & {tex(instance)} & {iterations:.0f} "
            f"& {median(cpp, 'solve'):.2f} & {median(package, 'solve'):.2f} "
            f"& {extra_iteration:.2f} & {1000.0 * extra:.0f} "
            f"& {100.0 * extra / median(cpp, 'outside'):+.0f}\\,\\% "
            f"& {100.0 * extra / median(cpp, 'solve'):+.2f}\\,\\%" + EOL
        )
        bars.append(
            f"{index},{tex(instance)},{per_iteration_ms(package):.3f},{per_iteration_ms(cpp):.3f},"
            f"{per_iteration_ms(native) if native else float('nan'):.3f}"
        )
        index += 1
        package_points, cpp_points = iteration_points(package), iteration_points(cpp)
        package_fixed, package_column = fit(package_points)
        cpp_fixed, cpp_column = fit(cpp_points)
        columns = [p[0] for p in package_points]
        fit_rows.append(
            f"{PRICING_NAMES[pricing]} & {tex(instance)} & {statistics.median(columns):.0f}, {max(columns)} "
            f"& {package_fixed - cpp_fixed:.2f} & {package_column - cpp_column:+.2f} "
            f"& {cpp_column:.2f}" + EOL
        )

        if (instance, pricing) == SCATTER:
            for name, points in (("package", package_points), ("cpp", cpp_points)):
                lines = ["columns ms"] + [f"{c} {ms:.4f}" for c, ms in points]
                (HERE / f"scatter-{name}.dat").write_text("\n".join(lines) + "\n")

            (HERE / "fit.tex").write_text(
                f"\\def\\packagefixed{{{package_fixed:.4f}}}\\def\\packagecolumn{{{package_column / 1000.0:.6f}}}\n"
                f"\\def\\cppfixed{{{cpp_fixed:.4f}}}\\def\\cppcolumn{{{cpp_column / 1000.0:.6f}}}\n"
            )
            print("scatter", instance, pricing, "package", round(package_fixed, 3), round(package_column, 2),
                  "cpp", round(cpp_fixed, 3), round(cpp_column, 2), "points", len(package_points))

(HERE / "after.tex").write_text("".join(after_rows))
(HERE / "per_iteration.dat").write_text("\n".join(bars) + "\n")
(HERE / "fit_rows.tex").write_text("".join(fit_rows))
print("rows", len(after_rows))
