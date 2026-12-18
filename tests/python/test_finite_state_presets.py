#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Rules on sequences from Python: the four finite-state presets of ``rcspp.presets``.

Each preset against trying every path of small random graphs, the rule computed here from its
definition (each arc a role, ``count``, ``reset``, ...; its value the role's letter, since
letters that act alike are one); forward, backward and bidirectional; the letters returned; the
total-cost graph; the refusals.
"""

import os
import random
import sys

import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

from test_penalties import (  # noqa: E402
    _allows,
    _bidirectional,
    _every_path,
    _py_cost,
    _random_dag,
)

from rcspp import presets  # noqa: E402
from rcspp.graph import ResourceGraph  # noqa: E402
from rcspp.penalty import LinearPenalty, PiecewiseLinearPenalty, QuadraticPenalty  # noqa: E402
from rcspp.presets import PeriodLetters, RunLetters, SequenceLetters  # noqa: E402

# Sides a count may take: hard, linear, limited, piecewise, quadratic with a limit (a quadratic
# excess without one is refused: a machine would need a state per count).
SIDES = [
    None,
    LinearPenalty(2.0),
    LinearPenalty(1.5, up_to=2),
    PiecewiseLinearPenalty([(1.0, 1), (4.0, None)]),
    QuadraticPenalty(0.5, 0.0, up_to=3),
]

# -- The rules, from their definitions --------------------------------------------


def _grow(above, maximum, count):
    """What growing a count to *count* costs (the excess's increment), or None if
    refused."""
    if maximum is None or count <= maximum:
        return 0.0
    excess = count - maximum
    if not _allows(above, excess):
        return None
    return _py_cost(above, excess) - _py_cost(above, excess - 1)


def _short(below, minimum, count):
    """What a count of *count* pays for its shortfall, or None if refused."""
    if not _allows(below, minimum - count):
        return None
    return _py_cost(below, minimum - count)


def _bounded_runs(roles, rule):
    minimum, maximum, below, above, enforce, initial = rule
    length, exempt, total = initial, not enforce, 0.0
    for role in roles:
        if role == "count":
            length += 1
            paid = _grow(above, maximum, length)
        elif role == "reset":
            paid = 0.0 if length == 0 or exempt else _short(below, minimum, length)
            length, exempt = 0, False
        else:
            paid = 0.0
        if paid is None:
            return None
        total += paid
    return total


def _period_count(roles, rule):
    minimum, maximum, below, above = rule[:4]
    count, counted, total = 0, False, 0.0
    for role in roles:
        paid = 0.0
        if role == "work" and not counted:
            count, counted = count + 1, True
            paid = _grow(above, maximum, count)
        elif role == "close":
            counted = False
        elif role == "end":
            paid = _short(below, minimum, count)
            count, counted = 0, False
        if paid is None:
            return None
        total += paid
    return total


def _period_runs(roles, rule):
    minimum, maximum, below, above, enforce, initial = rule
    length, worked, exempt, total = initial, False, not enforce, 0.0
    for role in roles:
        paid = 0.0
        if role == "work" and not worked:
            length, worked = length + 1, True
            paid = _grow(above, maximum, length)
        elif role == "close" and worked:
            worked = False
        elif role in ("close", "end"):
            paid = 0.0 if length == 0 or exempt else _short(below, minimum, length)
            length, worked, exempt = 0, False, False
        if paid is None:
            return None
        total += paid
    return total


def _forbidden_sequence(roles, rule):
    elements, penalty = rule
    seen, occurrences, total = [], 0, 0.0
    for role in roles:
        if role == "keep":
            continue
        seen.append(role)
        tail = seen[-len(elements) :]
        if len(tail) == len(elements) and all(s in e for s, e in zip(tail, elements)):
            occurrences += 1
            paid = _grow(penalty, 0, occurrences)
            if paid is None:
                return None
            total += paid
    return total


# -- The presets, by name: roles, a random rule, the reference, the registration ----------


def _random_count_rule(rng, runs):
    minimum = rng.randint(0, 3)
    maximum = rng.choice([None, minimum, minimum + 1])
    below, above = rng.choice(SIDES), rng.choice(SIDES)
    enforce = rng.random() < 0.6 if runs else True
    initial = rng.randint(0, 2) if runs else 0
    return minimum, maximum, below, above, enforce, initial


def _register_count(add, runs):
    def register(rg, rule, **options):
        minimum, maximum, below, above, enforce, initial = rule
        extra = dict(enforce_minimum_at_start=enforce, initial_length=initial) if runs else {}
        return add(rg, maximum, minimum, below=below, above=above, **extra, **options)

    return register


def _random_sequence_rule(rng):
    length = rng.randint(1, 3)
    elements = [set(rng.sample(range(3), rng.randint(1, 2))) for _ in range(length)]
    return elements, rng.choice(SIDES)


def _register_sequence(rg, rule, **options):
    elements, penalty = rule
    return presets.add_forbidden_sequence_resource(rg, elements, 3, penalty, **options)


PRESETS = {
    "bounded_runs": (
        ["count", "count", "count", "reset", "reset", "keep"],
        lambda rng: _random_count_rule(rng, True),
        _bounded_runs,
        _register_count(presets.add_bounded_runs_resource, True),
    ),
    "period_count": (
        ["work", "work", "work", "close", "close", "end", "keep"],
        lambda rng: _random_count_rule(rng, False),
        _period_count,
        _register_count(presets.add_period_count_resource, False),
    ),
    "period_runs": (
        ["work", "work", "work", "close", "close", "end", "keep"],
        lambda rng: _random_count_rule(rng, True),
        _period_runs,
        _register_count(presets.add_period_runs_resource, True),
    ),
    "forbidden_sequence": (
        [0, 1, 2, "keep"],
        _random_sequence_rule,
        _forbidden_sequence,
        _register_sequence,
    ),
}


def _letter(letters, role):
    """The letter of *role*: a field of the letters, or a symbol of a sequence's."""
    if isinstance(role, int):
        return letters.symbols[role]
    return getattr(letters, role)


def _random_case(name, seed):
    """A random DAG whose arcs are ``(origin, destination, cost, clock, role)``, a rule.

    Cheap arcs, and roles drawn with weights, so that the rule decides the best path
    often.
    """
    roles, random_rule, _, _ = PRESETS[name]
    rng = random.Random(f"{name}-{seed}")
    n_nodes, sinks, pairs = _random_dag(rng)
    arcs = [(o, d, float(rng.randint(1, 3)), 1.0, rng.choice(roles)) for o, d in pairs]
    return n_nodes, sinks, arcs, random_rule(rng)


def _costs(name, arcs, sinks, rule):
    """Each feasible path's cost, ``{tuple(path): cost}``."""
    reference = PRESETS[name][2]
    costs = {}
    for path in _every_path(arcs, sinks):
        paid = reference([arc[4] for arc in path], rule)
        if paid is not None:
            costs[tuple(path)] = sum(arc[2] for arc in path) + paid
    return costs


def _solve_case(name, case, direction="forward", algorithm="simple", preprocess=True, **options):
    """Build *case*'s graph (the cost, a clock, the rule with *options*) and solve it.

    Returns the solutions as ``(cost, path)``, the path in the case's arcs, and the
    letters.
    """
    n_nodes, sinks, arcs, rule = case
    rg = ResourceGraph()
    presets.add_cost_resource(rg)
    presets.add_capacity_resource(rg, "real", 1000.0)  # a clock, for the half-way point
    letters = PRESETS[name][3](rg, rule, **options)
    for node_id in range(n_nodes):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id in sinks))
    by_id = {}
    for o, d, cost, clock, role in arcs:
        by_id[rg.add_arc((cost, clock, _letter(letters, role)), o, d, cost=cost)] = (
            o,
            d,
            cost,
            clock,
            role,
        )
    params = _bidirectional(2.0, 1) if direction == "bidirectional" else None
    result = rg.solve(
        algorithm=algorithm, preprocess=preprocess, direction=direction, params=params
    )
    solutions = [(s.cost, tuple(by_id[a] for a in s.path_arc_ids)) for s in result.solutions]
    return solutions, letters, rg


def _binding_cases(name, count):
    """The first *count* random cases whose rule matters: it changes the best cost, or
    leaves no feasible path where there are paths."""
    cases, seed = [], 0
    while len(cases) < count:
        case = _random_case(name, seed)
        _, sinks, arcs, rule = case
        paths = _every_path(arcs, sinks)
        if paths:
            costs = _costs(name, arcs, sinks, rule)
            cheapest = min(sum(arc[2] for arc in path) for path in paths)
            if not costs or min(costs.values()) > cheapest + 1e-9:
                cases.append(case)
        seed += 1
    return cases


N_CASES = 16
CASES = {name: _binding_cases(name, N_CASES) for name in PRESETS}

RUNS = [("forward", a, p, {}) for a in ("simple", "pushing", "pulling") for p in (True, False)]
RUNS += [
    ("forward", "simple", True, {"corrected_dominance": True}),
    ("backward", "simple", True, {"sources": [0]}),
    ("bidirectional", "simple", True, {"sources": [0]}),
    ("bidirectional", "simple", True, {"sources": [0], "corrected_dominance": True}),
]


@pytest.mark.parametrize("index", range(N_CASES))
@pytest.mark.parametrize("name", list(PRESETS))
def test_preset_matches_every_path(name, index):
    """Forward (Simple, Pushing, Pulling; preprocessing on and off; the corrected
    dominance), backward and bidirectional (given the source): the best cost, and each
    solution's cost its path's, penalties included."""
    case = CASES[name][index]
    _, sinks, arcs, _ = case
    costs = _costs(name, arcs, sinks, case[3])
    best = min(costs.values(), default=None)
    for direction, algorithm, preprocess, options in RUNS:
        solutions, _, rg = _solve_case(name, case, direction, algorithm, preprocess, **options)
        where = (direction, algorithm, preprocess, options)
        assert rg._registered_order[-1] == "finite_state"
        if best is None:
            assert not solutions, where
            continue
        assert min(cost for cost, _ in solutions) == pytest.approx(best), where
        for cost, path in solutions:
            assert cost == pytest.approx(costs[path]), where


@pytest.mark.parametrize("name", list(PRESETS))
def test_letters_left_with_the_corrected_dominance(name):
    """With the letters a path may still read (at most one per arc left), the same
    answers."""
    for case in CASES[name][:6]:
        n_nodes, sinks, arcs, rule = case
        best = min(_costs(name, arcs, sinks, rule).values(), default=None)
        left = {node_id: n_nodes - 1 - node_id for node_id in range(n_nodes)}
        solutions, _, _ = _solve_case(name, case, corrected_dominance=True, letters_left=left)
        assert min((cost for cost, _ in solutions), default=None) == pytest.approx(best)


def test_a_machine_without_sources_is_forward_only():
    case = CASES["bounded_runs"][0]
    for direction in ("backward", "bidirectional"):
        with pytest.raises(RuntimeError):
            _solve_case("bounded_runs", case, direction)


# -- The letters, the graph ------------------------------------------------------------------


def _graph():
    rg = ResourceGraph()
    presets.add_cost_resource(rg)
    return rg


def test_the_presets_return_their_letters():
    runs = presets.add_bounded_runs_resource(_graph(), 3, 1, above=LinearPenalty(2.0))
    assert isinstance(runs, RunLetters)
    assert len({runs.count, runs.reset, runs.keep}) == 3
    for add in (presets.add_period_count_resource, presets.add_period_runs_resource):
        periods = add(_graph(), 2, 1)
        assert isinstance(periods, PeriodLetters)
        assert len(set(periods)) == 4
    sequence = presets.add_forbidden_sequence_resource(_graph(), [{0}, {1, 2}], 4)
    assert isinstance(sequence, SequenceLetters)
    assert len(sequence.symbols) == 4
    assert sequence.keep not in sequence.symbols
    assert all(isinstance(letter, int) for letter in [*sequence.symbols, sequence.keep])


def test_letters_that_act_alike_are_one():
    """No bounds: the machine has one state, and every letter is the same one."""
    runs = presets.add_bounded_runs_resource(_graph())
    assert runs.count == runs.reset == runs.keep


def test_the_builders_machines():
    from rcspp import _core

    hard, _ = _core.resource._make_bounded_runs(0, None, 3, None, True, 0)
    soft, _ = _core.resource._make_bounded_runs(
        0, None, 3, LinearPenalty(2.0)._make("int"), True, 0
    )
    assert not hard.has_penalties()
    assert soft.has_penalties()
    assert hard.n_states() == 4  # runs of 0 to 3 days
    assert hard.n_letters() == 3


def test_a_rule_makes_a_total_cost_graph_even_when_hard():
    rg = _graph()
    letters = presets.add_bounded_runs_resource(rg, 2)
    for node_id in range(4):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id == 3))
    rg.add_arc((1.0, letters.count), 0, 1, cost=1.0)
    rg.add_arc((1.0, letters.count), 1, 2, cost=1.0)
    rg.add_arc((1.0, letters.count), 2, 3, cost=1.0)  # a third day in a row: refused
    rg.add_arc((5.0, letters.reset), 1, 3, cost=5.0)
    solutions = rg.solve().solutions
    assert type(rg._graph).__name__.startswith("_tc_")
    assert "finite_state" in rg._graph_canonical
    assert [s.cost for s in solutions] == [6.0]


def test_two_rules_and_a_soft_window_keep_their_values():
    """Two machines of one type and a penalised time, in registration order: each arc's
    values go to them in that order."""
    rg = _graph()
    at_most_one = presets.add_bounded_runs_resource(rg, 1, above=LinearPenalty(10.0))
    presets.add_window_resource(rg, "real", {2: (0.0, 1.0)}, late=LinearPenalty(100.0))
    at_most_two = presets.add_bounded_runs_resource(rg, 2, above=LinearPenalty(1.0))
    for node_id in range(3):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id == 2))
    c1, c2 = at_most_one.count, at_most_two.count
    k1, k2 = at_most_one.keep, at_most_two.keep
    rg.add_arc((1.0, c1, 0.5, k2), 0, 1, cost=1.0)
    rg.add_arc((1.0, c1, 0.5, c2), 1, 2, cost=1.0)  # 0-1-2: 2 + 10 (two days of the first)
    rg.add_arc((4.0, k1, 2.0, c2), 0, 2, cost=4.0)  # 0-2: 4 + 100 (one unit late)
    solutions = rg.solve().solutions
    assert rg._registered_order == ("real", "finite_state", "penalized_real")
    assert min(s.cost for s in solutions) == pytest.approx(12.0)


def _one_path(add, roles, **rule):
    """The cost of the one path whose arcs (cost 1 each) take *roles*, under the rule
    *add* registers; None if the rule refuses it."""
    rg = _graph()
    letters = add(rg, **rule)
    for node_id in range(len(roles) + 1):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id == len(roles)))
    for node_id, role in enumerate(roles):
        rg.add_arc((1.0, getattr(letters, role)), node_id, node_id + 1, cost=1.0)
    return min((s.cost for s in rg.solve().solutions), default=None)


@pytest.mark.parametrize(
    "add, one_run, two_runs",
    [
        (
            presets.add_bounded_runs_resource,
            ["count", "reset"],
            ["count", "reset", "count", "reset"],
        ),
        (
            presets.add_period_runs_resource,
            ["work", "close", "close"],
            ["work", "close", "close", "work", "close", "close"],
        ),
    ],
)
def test_the_first_run_may_be_exempt_from_the_minimum(add, one_run, two_runs):
    """A first run of 1 (or 2, after a history of 1) ends short of a minimum of 3: it
    pays 5 per unit short, unless it is exempt; a second run as short pays all the
    same."""
    rule = dict(minimum=3, below=LinearPenalty(5.0))
    n = len(one_run)
    assert _one_path(add, one_run, **rule) == pytest.approx(n + 10.0)
    assert _one_path(add, one_run, **rule, initial_length=1) == pytest.approx(n + 5.0)
    assert _one_path(add, one_run, **rule, enforce_minimum_at_start=False) == pytest.approx(n)
    exempt_first = _one_path(add, two_runs, **rule, enforce_minimum_at_start=False)
    assert exempt_first == pytest.approx(len(two_runs) + 10.0)


def test_clone_of_a_graph_with_a_rule():
    case = CASES["period_runs"][0]
    _, sinks, arcs, rule = case
    best = min(_costs("period_runs", arcs, sinks, rule).values(), default=None)
    _, _, rg = _solve_case("period_runs", case)
    solutions = rg.clone().solve().solutions
    assert min((s.cost for s in solutions), default=None) == pytest.approx(best)


# -- The refusals -----------------------------------------------------------------------------


def test_the_presets_refuse_like_the_builders():
    with pytest.raises(ValueError, match="lower <= upper"):
        presets.add_bounded_runs_resource(_graph(), 2, 3)
    with pytest.raises(ValueError, match="lower <= upper"):
        presets.add_period_count_resource(_graph(), 1, -1)
    with pytest.raises(ValueError, match="initial length"):
        presets.add_period_runs_resource(_graph(), 2, initial_length=-1)
    with pytest.raises(ValueError, match="up_to"):
        presets.add_bounded_runs_resource(_graph(), 2, above=QuadraticPenalty(1.0))
    with pytest.raises(ValueError, match="1 to 30"):
        presets.add_forbidden_sequence_resource(_graph(), [], 2)
    with pytest.raises(ValueError, match="out of"):
        presets.add_forbidden_sequence_resource(_graph(), [{0}, {2}], 2)
    with pytest.raises(ValueError, match="alphabet"):
        presets.add_forbidden_sequence_resource(_graph(), [{0}], 0)
    with pytest.raises(TypeError):
        presets.add_bounded_runs_resource(_graph(), 2, above=2.0)
    with pytest.raises(TypeError):
        presets.add_forbidden_sequence_resource(_graph(), [{0}], 1, 5.0)


def test_letters_left_need_the_corrected_dominance():
    with pytest.raises(ValueError, match="corrected_dominance"):
        presets.add_period_count_resource(_graph(), 2, letters_left={0: 3})
    with pytest.raises(ValueError, match="negative"):
        presets.add_period_count_resource(
            _graph(), 2, corrected_dominance=True, letters_left={0: -1}
        )


def test_rules_need_the_cost_first_and_an_unbuilt_graph():
    with pytest.raises(ValueError):
        presets.add_bounded_runs_resource(ResourceGraph(), 2)
    _, _, rg = _solve_case("bounded_runs", CASES["bounded_runs"][0])
    with pytest.raises(RuntimeError):
        presets.add_bounded_runs_resource(rg, 2)


def test_a_refused_registration_leaves_the_graph_unbuilt():
    """A C++ refusal while the graph is built raises, and leaves no graph with part of the
    model in it: the next use raises that the graph could not be built."""
    rg = _graph()

    def refuse(cpp_graph):
        raise ValueError("refused")

    rg._add_registrar("finite_state", refuse, "test")
    rg.add_node(0, source=True)
    rg.add_node(1, sink=True)
    rg.add_arc((1.0, 0), 0, 1, cost=1.0)
    with pytest.raises(ValueError, match="refused"):
        rg.solve()
    assert rg._graph is None
    with pytest.raises(RuntimeError, match="could not be built"):
        rg.solve()
    assert rg._graph is None
