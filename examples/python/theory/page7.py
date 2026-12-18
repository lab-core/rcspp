"""Page 7, pricing faster: the numbers of docs/theory/pricing-faster.md.

Column generation on the crew scheduling case study (its instance, its master and its pricing
graph), priced exactly, by a heuristic alone, and by a heuristic with an exact call at the end.
Then page 2's pricing graph at pi = 20: the bounds on the cost still to come, the admission rules
and the dives.

The work a solve does is counted in labels taken: ``max_iterations`` caps the labels a labelling
search takes, so the smallest cap at which the solve still ends ``complete`` is the number of labels
it takes.
"""

from __future__ import annotations

from rcspp.graph import AdmissionRule, AlgorithmParams

from . import crew, page4, toy

DIVE_BUDGET = 3  # labels a dominance dive may take per pricing call


def _params(**fields) -> AlgorithmParams:
    p = AlgorithmParams()
    for name, value in fields.items():
        setattr(p, name, value)
    return p


def labels_taken(make_graph, algorithm: str = "simple", preprocess: bool = True, **fields) -> int:
    """The labels a solve takes before it ends complete: the smallest such ``max_iterations``."""

    def complete(cap: int) -> bool:
        result = make_graph().solve(
            algorithm=algorithm,
            upper_bound=-toy.EPSILON,
            params=_params(max_iterations=cap, **fields),
            preprocess=preprocess,
        )
        return result.status_string() == "complete"

    high = 1
    while not complete(high):
        high *= 2
    low = high // 2 + 1 if high > 1 else 1
    while low < high:
        mid = (low + high) // 2
        if complete(mid):
            high = mid
        else:
            low = mid + 1
    return low


def _dive(rg):
    return rg.solve(
        algorithm="dominance_dive",
        upper_bound=-toy.EPSILON,
        params=_params(max_iterations=DIVE_BUDGET),
    )


def column_generation(schedule: str):
    """Crew column generation from the plan START, one column per iteration.

    ``schedule`` is ``"exact"`` (``simple``), ``"dive"`` (a dominance dive of ``DIVE_BUDGET``
    labels, and stop when it finds nothing) or ``"dive, then exact"`` (the dive, and ``simple``
    when the dive finds nothing).
    """
    rg = crew.pricing_graph()
    columns = list(crew.START)
    history = []
    while True:
        value, _, duals = crew.master(columns)
        rg.update_reduced_costs(duals)
        if schedule == "exact":
            calls = [("simple", rg.solve(upper_bound=-toy.EPSILON))]
        else:
            calls = [("dive", _dive(rg))]
            if schedule == "dive, then exact" and not calls[0][1].solutions:
                calls.append(("simple", rg.solve(upper_bound=-toy.EPSILON)))
        pricer, result = calls[-1]
        found = crew.found(result)
        history.append({
            "value": value,
            "duals": duals,
            "pricers": [name for name, _ in calls],
            "best": found[0][0] if found else None,
            "proven": result.proven,
        })
        if not found:
            return history
        columns.append(crew.best(found)[1])


def numbers() -> dict:
    """Compute every number page 7 states."""
    out: dict = {}

    # 7.1: exact pricing, and the bound of page 1, section 1.12, with kappa = K crews
    exact = column_generation("exact")
    out["exact"] = [(it["value"], it["best"]) for it in exact]
    out["bounds"] = [
        it["value"] + crew.CREWS * min(0.0, it["best"] or 0.0) for it in exact
    ]
    out["lp"] = exact[-1]["value"]

    # 7.1: a dive alone stops too early; what exact pricing finds at the duals it stopped at
    dive = column_generation("dive")
    out["dive"] = [(it["value"], it["best"]) for it in dive]
    out["dive_last_proven"] = dive[-1]["proven"]
    rg = crew.pricing_graph()
    rg.update_reduced_costs(dive[-1]["duals"])
    out["exact_at_dive_stop"] = crew.found(rg.solve(upper_bound=-toy.EPSILON))

    # 7.1: the dive while it finds columns, then exact pricing to confirm
    both = column_generation("dive, then exact")
    out["schedule"] = [(it["value"], it["pricers"], it["best"], it["proven"]) for it in both]

    # 7.2: the bound on the cost still to come. On page 2's graph at pi = 20, the cycle 1 -> 3 -> 1
    # survives the feasibility preprocessing (page 4, section 4.6) and is negative
    pi = page4.PI
    out["toy_cycle_1_3_1"] = (toy.distance(1, 3) - pi[1]) + (toy.distance(3, 1) - pi[3])
    out["toy_labels"] = {
        name: labels_taken(page4.graph, **fields)
        for name, fields in (
            ("default", {}),
            ("prune_by_threshold", {"prune_by_threshold": True}),
        )
    }

    # 7.2: on the crew graph, which has no cycle, at the first iteration's duals
    def first_crew_graph():
        g = crew.pricing_graph()
        g.update_reduced_costs(exact[0]["duals"])
        return g

    out["crew_labels"] = {
        (preprocess, name): labels_taken(first_crew_graph, preprocess=preprocess, **fields)
        for preprocess in (False, True)
        for name, fields in (
            ("default", {}),
            ("prune_by_threshold", {"prune_by_threshold": True}),
        )
    }

    # 7.2: the incumbent prune returns fewer columns, at the second iteration's duals
    def second_crew_graph():
        g = crew.pricing_graph()
        g.update_reduced_costs(exact[1]["duals"])
        return g

    out["incumbent_columns"] = {
        (preprocess, name): crew.found(
            second_crew_graph().solve(
                upper_bound=-toy.EPSILON, params=_params(**fields), preprocess=preprocess
            )
        )
        for preprocess in (False, True)
        for name, fields in (
            ("default", {}),
            ("prune_by_threshold", {"prune_by_threshold": True}),
            ("prune_by_incumbent", {"prune_by_incumbent": True}),
        )
    }

    # 7.3: keeping fewer labels, on page 2's graph
    rules = {
        "exact": {},
        "Relaxed, load left out": {
            "admission_rule": AdmissionRule.Relaxed,
            "dominance_ignored_components": {2},
        },
        "Relaxed, time left out": {
            "admission_rule": AdmissionRule.Relaxed,
            "dominance_ignored_components": {1},
        },
        "KBest, k = 1": {"admission_rule": AdmissionRule.KBest, "max_admitted_labels_per_node": 1},
        "KBest, k = 2": {"admission_rule": AdmissionRule.KBest, "max_admitted_labels_per_node": 2},
    }
    out["admission"] = {}
    for name, fields in rules.items():
        result = page4.graph().solve(upper_bound=-toy.EPSILON, params=_params(**fields))
        out["admission"][name] = {
            "labels": labels_taken(page4.graph, **fields),
            "routes": toy.routes(result),
            "proven": result.proven,
            "lost_by": result.proof_lost_by,
        }

    # 7.4: dives with and without dominance, on page 2's graph
    out["dives"] = {}
    for algorithm in ("greedy", "dominance_dive"):
        result = page4.graph().solve(algorithm=algorithm, upper_bound=-toy.EPSILON)
        out["dives"][algorithm] = {
            "labels": labels_taken(page4.graph, algorithm=algorithm),
            "routes": toy.routes(result),
            "proven": result.proven,
        }
    short = page4.graph().solve(
        algorithm="dominance_dive",
        upper_bound=-toy.EPSILON,
        params=_params(max_iterations=DIVE_BUDGET),
    )
    out["short_dive"] = (short.status_string(), short.proven, toy.routes(short))
    return out


def report() -> str:
    """Page 7's numbers, as text."""
    n = numbers()
    lines = ["Page 7: pricing faster (crew scheduling case study; page 2's graph, pi = 20)", ""]
    for i, ((value, best), bound) in enumerate(zip(n["exact"], n["bounds"])):
        lines.append(f"7.1 exact, iteration {i}: z_RMP {value:g}, best {_g(best)}, bound {bound:g}")
    lines.append(f"    LP value: {n['lp']:g}")
    for i, (value, best) in enumerate(n["dive"]):
        lines.append(f"    dive of {DIVE_BUDGET} labels, iteration {i}: z_RMP {value:g}, best {_g(best)}")
    lines.append(
        f"    the dive stops, proven {n['dive_last_proven']}; exact pricing there finds"
        f" {_columns(n['exact_at_dive_stop'])}"
    )
    for i, (value, pricers, best, proven) in enumerate(n["schedule"]):
        lines.append(
            f"    dive, then exact, iteration {i}: z_RMP {value:g}, {' then '.join(pricers)},"
            f" best {_g(best)}, proven {proven}"
        )
    lines.append(f"7.2 page 2's graph: cycle 1→3→1 costs {n['toy_cycle_1_3_1']:g}")
    for name, taken in n["toy_labels"].items():
        lines.append(f"    {name}: {taken} labels")
    for (preprocess, name), taken in n["crew_labels"].items():
        lines.append(f"    crew, iteration 0, preprocess {preprocess}, {name}: {taken} labels")
    for (preprocess, name), found in n["incumbent_columns"].items():
        lines.append(
            f"    crew, iteration 1, preprocess {preprocess}, {name}: {_columns(found)}"
        )
    for name, run in n["admission"].items():
        lines.append(
            f"7.3 {name}: {run['labels']} labels, {_costs(run['routes'])},"
            f" proven {run['proven']} {run['lost_by']}".rstrip()
        )
    for name, run in n["dives"].items():
        lines.append(
            f"7.4 {name}: {run['labels']} labels, {_costs(run['routes'])}, proven {run['proven']}"
        )
    status, proven, found = n["short_dive"]
    lines.append(
        f"    dominance_dive, max_iterations = {DIVE_BUDGET}: {status}, proven {proven},"
        f" {_costs(found)}"
    )
    return "\n".join(lines)


def _g(value) -> str:
    return "none" if value is None else f"{value:g}"


def _costs(found) -> str:
    return ", ".join(f"{cost:g}" for cost, _ in found) or "no route"


def _columns(found) -> str:
    return ", ".join(f"{cost:g} {tasks}" for cost, tasks in found) or "none"
