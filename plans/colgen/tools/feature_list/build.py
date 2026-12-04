"""The column generation feature list: one data table, written as the plan's markdown and as a page."""

import html
import json
import pathlib
import sys

KEEP, SIMPLER, PLANNED, DECIDE, REMOVE, PARKED, IDEA = (
    "Keep",
    "Keep, simplified",
    "Planned",
    "To decide",
    "Remove",
    "Parked",
    "Idea or direction",
)
STATUSES = [KEEP, SIMPLER, PLANNED, DECIDE, REMOVE, PARKED, IDEA]

# (area, [(feature, what it does, where it lives, status, note)])
AREAS = [
    ("The loop", [
        ("Column generation loop", "Solve the master LP, price its duals, add the columns found, repeat until no improving column is left", "package", KEEP, ""),
        ("Several pricers", "One pricer per block (a vehicle type, a crew base), each adding its own columns", "package", KEEP, ""),
        ("Convexity row per pricer", "A row limiting how many of a pricer's paths the solution uses (a fleet size); its dual enters the pricing threshold", "package", SIMPLER, "The user builds the row in their model and gives its index; the package no longer creates it"),
        ("Starting columns", "Columns given by the user before the run", "package", SIMPLER, "Given as plain cost and rows, without the engine's private types"),
        ("Artificial start", "One costly column per row so the first LP is feasible, cost chosen automatically", "package", REMOVE, "The user adds starting or artificial columns themselves"),
        ("Iteration and time limits", "Stop after a number of iterations or seconds", "package", KEEP, ""),
        ("Continuing a run", "Run again from the columns already there, after changing the graph (e.g. growing ng neighbourhoods)", "package", KEEP, "Replaces the after-convergence hook"),
        ("After-convergence hook", "A callback deciding to stop or continue each time the run converges", "package", REMOVE, "Running again does the same"),
        ("Per-iteration callback", "Called after every iteration with its measurements; can stop the run", "package", KEEP, ""),
        ("Progress log", "A log line every N iterations and at the end", "package", DECIDE, ""),
        ("Tolerances", "Reduced-cost, feasibility and gap tolerances: absolute or relative to the costs, or a custom class", "package", DECIDE, "Proposal: plain numbers, absolute only"),
        ("Ctrl-C", "Interrupts pricing and LP solves cleanly", "package", KEEP, ""),
        ("Run statuses", "Optimal, not proven, infeasible, master infeasible, unbounded, time and iteration limits, early stops, solver error", "package", KEEP, ""),
        ("Result", "LP value, lower bound, iterations, statistics", "package", KEEP, ""),
        ("Used columns with their paths", "The columns of the solution, their values, costs and paths, in one call", "package", PLANNED, "Today: read by id through the master solver"),
        ("Integer solve of the restricted master", "A MIP over the columns generated: a heuristic integer solution", "package", DECIDE, "Proposal: keep, one call"),
        ("Statistics", "Times (LP solves, each pricer, each stage), label counts, duals, master values and added columns, per iteration", "package", KEEP, "The base of every measurement"),
        ("Debug checks", "Recompute reduced costs, check dual signs and the LP value; off by default", "package, C++ example", REMOVE, "For now"),
        ("Names for components", "Tolerances, starts and algorithms chosen by name", "package", REMOVE, "Moves to the benchmark"),
    ]),
    ("The master solver", [
        ("HiGHS master", "Column generation over the user's own highspy model", "package", KEEP, ""),
        ("Gurobi master", "Column generation over the user's own gurobipy model", "package", KEEP, ""),
        ("Model passed directly", "Give the highspy or gurobipy model; the matching master is chosen from its type", "package", PLANNED, ""),
        ("A user's own master", "Any LP solver, by implementing the master solver interface", "package", SIMPLER, "3 required methods (add columns, solve, duals) instead of about 15; the rest optional"),
        ("HiGHS cycling retry", "Solves again when HiGHS cycles on a warm start", "package", KEEP, "Internal"),
        ("Columns in arrays", "Columns stored and sent as numpy arrays, one call per batch, no Python loop per column", "package, bindings", PLANNED, ""),
        ("Solver options through the package", "Set a solver option by name", "package", REMOVE, "Set on the model directly"),
        ("Rows added by the package", "The package appends rows to the master", "package", REMOVE, "Rows are the user's"),
        ("Farkas ray", "Infeasibility ray of the master", "package", REMOVE, "Never used"),
        ("Master self-test", "Checks a master implementation against known LPs", "package", REMOVE, "Stays in the tests"),
    ]),
    ("Pricing", [
        ("Graph pricer", "Prices a resource graph with the engine", "package", KEEP, ""),
        ("Stages", "Searches tried in order (heuristics, then exact); stop at the first that returns columns, proves none exists, or runs out of time", "package", KEEP, ""),
        ("Any engine algorithm in a stage", "By name, with its parameters and direction (forward, backward, bidirectional)", "package", KEEP, ""),
        ("A user's own stage", "A function running the engine its own way and returning its search result", "package", SIMPLER, "Was a field of a stage; now a stage itself"),
        ("A user's own pricer", "Any pricing written in Python", "package", KEEP, ""),
        ("Proof and bound from a pricer", "Whether no improving column exists, and a bound on the best reduced cost", "package", SIMPLER, "One flag and the bound; the status kept for statistics"),
        ("Label buckets, half-way point, preprocessing", "Engine options set through a stage's parameters", "engine, package", KEEP, ""),
        ("Telling a pricer its graph changed", "A hook for branch-and-price", "package", REMOVE, "Never called by the loop"),
        ("Pricing schedule", "Budgets, sequences, parallel searches and gates as one configurable tree", "package (closed PR)", PARKED, "Doable with a user's own stage"),
        ("Escalating pricing budget", "Grow the search's limits until it proves", "engine PR (draft)", PARKED, "Doable with a user's own stage"),
        ("Parallel pricing", "Several searches or pricers at once", "design", PARKED, ""),
        ("Horizon-limited heuristic stage", "Search with the time horizon capped, then widen", "idea", IDEA, ""),
        ("Boost's shortest-path algorithm", "A reference algorithm in the benchmark", "idea", PARKED, ""),
    ]),
    ("Bounds and early stops", [
        ("Lagrangian lower bound", "A lower bound at every iteration, from the pricers' bounds and the convexity rows", "package", KEEP, ""),
        ("Gap stops", "Stop when the LP value minus the bound is small, absolute or relative", "package", DECIDE, "Or left to the user through the callback"),
        ("Cutoff", "Stop when the bound reaches the cost of a known solution", "package", DECIDE, "Or left to the user through the callback"),
        ("Integer-objective stop", "Stop when the rounded-up bound reaches the rounded-up LP value", "package", DECIDE, "Or left to the user through the callback"),
    ]),
    ("Features to come", [
        ("Stabilization", "Dual smoothing with an automatic parameter, fewer iterations on hard instances", "package", PLANNED, "Next"),
        ("Column pool", "Keep columns aside, price them first, remove unused ones", "package", PLANNED, ""),
        ("Branch-and-price", "Branching on arcs, column bounds per node", "design constraints only", IDEA, ""),
        ("SCIP pricer, SoPlex master", "Our pricer inside SCIP; SoPlex as a master", "design constraints only", IDEA, ""),
        ("Robust cuts", "Cuts added to the master during the run", "design constraints only", IDEA, ""),
    ]),
    ("Examples and docs", [
        ("Python VRP example", "VRPTW on Solomon instances: HiGHS or Gurobi, time limit, columns per pricing, integer solve", "examples", SIMPLER, "Rewritten on the simpler API"),
        ("Several vehicle types example", "One pricer per vehicle type, each with its fleet", "examples", KEEP, ""),
        ("Docs page", "A first run on three customers, reading the solution, the building blocks", "docs", SIMPLER, "The first example in about 20 lines"),
        ("Your own pricing loop", "Docs section: a budget or a sequence written as a stage", "docs", PLANNED, ""),
        ("C++ column generation code", "Master, loop, graph pricer, stages, statistics, tolerances; HiGHS and Gurobi C++ masters", "C++ example", KEEP, "Frozen: a speed reference, no new features"),
        ("C++ VRP program", "VRPTW in C++: ng or elementary routes, integer solve, time limit", "C++ example", KEEP, "Frozen"),
        ("Python bindings of the C++ code", "The C++ code driven from Python", "C++ example", REMOVE, "About 3,500 lines"),
    ]),
    ("Benchmark", [
        ("Three layers", "Python package, C++ code through Python, native C++", "benchmark", SIMPLER, "Python package only"),
        ("Input files", "Run and benchmark files: matrix of options, presets, named pricing setups, dotted names, command-line overrides, run names with fingerprints", "benchmark", DECIDE, "Simplify; TOML or YAML"),
        ("Instances", "Solomon VRPTW, with an optional fleet row", "benchmark", KEEP, ""),
        ("Master options", "HiGHS or Gurobi, with solver parameters", "benchmark", KEEP, ""),
        ("Pricing options", "Stages, label buckets, bidirectional search, preprocessing", "benchmark", KEEP, ""),
        ("Starts", "Artificial with a cost factor, or one route per customer", "benchmark", DECIDE, "The artificial start leaves the package"),
        ("Route relaxations", "None, ng-routes with a size, elementary", "benchmark", KEEP, ""),
        ("Run options", "Limits, gap stops, threads, integer solve", "benchmark", KEEP, "Follow the package"),
        ("Repeats and summary", "Each run repeated; median and spread of every time", "benchmark", KEEP, ""),
        ("Output files", "Run record, result, solution, per-iteration data, build record", "benchmark", KEEP, "Verbose outputs stay"),
        ("Drawing from results alone", "The graph saved with the results; nodes placed from positions or from distances", "benchmark, analysis", PLANNED, ""),
        ("Speed comparison", "Package against native C++ on the same instances, one table", "benchmark", PLANNED, "A short script"),
        ("Replay of recorded duals", "Price a run's dual sequence again with other algorithms, on every layer", "benchmark (draft PR)", PARKED, "With the analysis tool"),
        ("All-features test files", "Every option in one benchmark run, checked", "benchmark", DECIDE, ""),
        ("Tuner", "irace, SMAC or Optuna over the benchmark", "idea", PARKED, ""),
        ("Regression results online", "Results over commits on GitHub Pages", "idea", PARKED, ""),
    ]),
    ("Analysis tool", [
        ("compare", "Two runs, one checked against a reference", "analysis", KEEP, "As is, maybe on its own branch"),
        ("convergence", "LP value and bound, iteration after iteration", "analysis", KEEP, "As is"),
        ("draw", "An instance, the LP's arc flows, the integer routes and their time windows", "analysis", KEEP, "As is"),
        ("duals", "A run's duals written to a file", "analysis", KEEP, "As is"),
        ("replay", "Replays checked against their source, with their times", "analysis", KEEP, "As is"),
        ("sweep", "One option swept: results against its values", "analysis", KEEP, "As is"),
        ("Dual plots", "Duals per iteration, drawn", "a script", IDEA, "A candidate command"),
    ]),
]


def markdown() -> str:
    lines = [
        "# Column generation: every feature and its status (2026-12-03)",
        "",
        "For the colleagues' review; generated with the page (`simplification.md` §5).\nStatuses: "
        + ", ".join(STATUSES) + ".",
        "",
    ]
    for area, rows in AREAS:
        lines += [f"## {area}", "", "| feature | what it does | where | status | note |", "|---|---|---|---|---|"]
        lines += [f"| {f} | {w} | {p} | {s} | {n} |" for f, w, p, s, n in rows]
        lines.append("")
    return "\n".join(lines)


def page(template: str) -> str:
    data = [{"area": a, "rows": [dict(zip(("f", "w", "p", "s", "n"), r)) for r in rows]} for a, rows in AREAS]
    return template.replace("/*DATA*/", json.dumps({"statuses": STATUSES, "areas": data}))


here = pathlib.Path(__file__).parent
pathlib.Path(sys.argv[1]).write_text(markdown() + "\n", encoding="utf-8")
(here / "index.html").write_text(page((here / "template.html").read_text(encoding="utf-8")), encoding="utf-8")
print(sum(len(r) for _, r in AREAS), "features")
