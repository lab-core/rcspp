"""Page 4, algorithms and preprocessing: the numbers of docs/theory/algorithms-and-preprocessing.md.

Everything runs on page 2's pricing graph (time windows, capacity 11), at duals pi = 20 unless
stated otherwise.
"""

from __future__ import annotations

from rcspp.graph import AlgorithmParams

from . import toy

PI = {1: 20.0, 2: 20.0, 3: 20.0}
PI_TRUNCATED = {1: 12.0, 2: 12.5, 3: 0.0}


def graph(duals=PI):
    """Page 2's pricing graph, priced at ``duals``."""
    return toy.priced(toy.pricing_graph(windows=True), duals)


def _params(**params) -> AlgorithmParams:
    """``AlgorithmParams`` with the given fields set."""
    p = AlgorithmParams()
    for name, value in params.items():
        setattr(p, name, value)
    return p


def solve(duals=PI, algorithm: str = "simple", **params):
    """Solve page 2's graph with ``upper_bound=-1e-9`` and the given ``AlgorithmParams`` fields."""
    return graph(duals).solve(
        algorithm=algorithm, upper_bound=-toy.EPSILON, params=_params(**params)
    )


def numbers() -> dict:
    """Compute every number page 4 states."""
    out: dict = {}

    # 4.2: the four exact labelling algorithms agree
    out["exact"] = {}
    for algorithm in ("simple", "pushing", "pulling", "astar"):
        result = solve(algorithm=algorithm)
        out["exact"][algorithm] = (result.status_string(), toy.routes(result))

    # 4.2 note: the cycle 1 → 2 → 1 at page 1's final duals
    out["cycle_at_final_duals"] = (4 - 11.5) + (4 - 12.5)

    # 4.3: trading exactness for speed
    out["truncation"] = {
        "default": toy.routes(solve()),
        "max_extended_labels_per_node = 1": toy.routes(solve(max_extended_labels_per_node=1)),
        "max_extended_labels_per_node = 1, max_phases = 3": toy.routes(
            solve(max_extended_labels_per_node=1, max_phases=3)
        ),
    }
    # 4.3: why one label per node misses both routes, and what the other algorithms keep
    out["quota_without_arc"] = {
        f"0→{j}": toy.routes(
            toy.priced(toy.pricing_graph(windows=True, removed_arcs=[(0, j)]), PI).solve(
                upper_bound=-toy.EPSILON, params=_params(max_extended_labels_per_node=1)
            )
        )
        for j in (2, 3)
    }
    out["quota_k1"] = {
        algorithm: toy.routes(solve(algorithm=algorithm, max_extended_labels_per_node=1))
        for algorithm in ("pushing", "pulling")
    }

    # 4.3 and 4.5: settings that stop early or drop labels, with the status each reports
    early_stops = {
        "pushing, max_solutions = 1": solve(algorithm="pushing", max_solutions=1),
        "pushing, max_solutions = 1, return_dominated_solutions = True": solve(
            algorithm="pushing", max_solutions=1, return_dominated_solutions=True
        ),
        "simple, max_extended_labels_per_node = 1, max_phases = 3, max_solutions = 1": solve(
            max_extended_labels_per_node=1, max_phases=3, max_solutions=1
        ),
        "simple, prune_by_incumbent = True": solve(prune_by_incumbent=True),
        "simple, max_iterations = 1": solve(max_iterations=1),
    }
    out["early_stops"] = {
        setting: (result.status_string(), toy.routes(result))
        for setting, result in early_stops.items()
    }

    # 4.4: the dive algorithms
    out["greedy"] = toy.routes(solve(algorithm="greedy", max_solutions=1))
    out["tabu"] = toy.routes(solve(algorithm="tabu", max_iterations=5))

    # 4.5: a truncated search reports truncated, not complete, and is not a proof
    exact = solve(PI_TRUNCATED)
    truncated = solve(PI_TRUNCATED, max_extended_labels_per_node=1)
    out["truncated_status"] = {
        "exact": (exact.status_string(), exact.proven, toy.routes(exact)),
        "truncated": (truncated.status_string(), truncated.proven, toy.routes(truncated)),
    }
    # 4.5: a dive that runs out of options (the toy graph is small enough to need no stopping rule)
    dive = solve(algorithm="greedy")
    out["dive_status"] = (dive.status_string(), dive.proven)

    # 4.6: feasibility preprocessing removes two arcs, which stay removed after the solve
    rg = graph()
    before = rg.number_of_arcs()
    rg.solve(upper_bound=-toy.EPSILON)
    removed = rg._graph.removed_arc_ids()  # the wrapper has no public accessor for these
    out["feasibility_removed"] = sorted(_arc_name(*toy.arcs()[arc_id]) for arc_id in removed)
    out["arcs_before_and_after"] = (before, rg.number_of_arcs())

    # 4.6: the shortest-path bound, on the distances without duals, for routes of length <= 24
    out["shortest_path_bound"] = {
        "1→3": _through(1, 3),
        "1→2": _through(1, 2),
    }
    return out


def _arc_name(i: int, j: int) -> str:
    return f"{i}→{'0′' if j == toy.SINK else j}"


def _through(u: int, v: int) -> float:
    """The cheapest route through arc u → v: from(u) + c + to(v), on the distances alone."""
    return toy.distance(0, u) + toy.distance(u, v) + toy.distance(v, toy.SINK)


def report() -> str:
    """Page 4's numbers, as text."""
    n = numbers()
    lines = ["Page 4: algorithms and preprocessing (page 2's graph, pi = 20)", ""]
    for algorithm, (status, found) in n["exact"].items():
        lines.append(f"4.2 {algorithm}: {status}, {_costs(found)}")
    lines.append(f"    1→2→1 at page 1's final duals: {n['cycle_at_final_duals']:g}")
    for setting, found in n["truncation"].items():
        lines.append(f"4.3 simple, {setting}: {_costs(found) or 'no route'}")
    for arc, found in n["quota_without_arc"].items():
        lines.append(f"    simple, max_extended_labels_per_node = 1, without {arc}: {_costs(found)}")
    for algorithm, found in n["quota_k1"].items():
        lines.append(f"    {algorithm}, max_extended_labels_per_node = 1: {_costs(found)}")
    for setting, (status, found) in n["early_stops"].items():
        lines.append(f"4.3 {setting}: {status}, {_costs(found) or 'no route'}")
    lines.append(f"4.4 greedy, max_solutions = 1: {_costs(n['greedy'])}")
    lines.append(
        "    tabu, max_iterations = 5: "
        + ", ".join(f"{cost:g} via {_route(path)}" for cost, path in n["tabu"])
    )
    for name, (status, proven, found) in n["truncated_status"].items():
        lines.append(
            f"4.5 pi = (12, 12.5, 0), {name}: {status}, proven {proven},"
            f" {_costs(found) or 'no route'}"
        )
    status, proven = n["dive_status"]
    lines.append(f"    greedy with no stopping rule: {status}, proven {proven}")
    lines.append(
        f"4.6 feasibility preprocessing removed {', '.join(n['feasibility_removed'])};"
        f" live arcs before and after the solve: {n['arcs_before_and_after']}"
    )
    lines.append(
        "    cheapest route through each arc, without duals: "
        + ", ".join(f"{arc}: {cost:g}" for arc, cost in n["shortest_path_bound"].items())
    )
    return "\n".join(lines)


def _costs(found) -> str:
    return ", ".join(f"{cost:g}" for cost, _ in found)


def _route(path) -> str:
    return "→".join("0′" if n == toy.SINK else str(n) for n in path)
