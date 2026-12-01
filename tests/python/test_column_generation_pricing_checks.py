#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Checks on a pricing schedule (exactness, mistakes) and its parameters for a tuner."""

from __future__ import annotations

import os
import sys
import warnings
from collections.abc import Sequence
from dataclasses import dataclass

import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from column_generation_fakes import ScriptedMasterSolver, ScriptedPricer  # noqa: E402

from rcspp._core.graph import AlgorithmParams  # noqa: E402
from rcspp.column_generation import (  # noqa: E402
    ColumnGeneration,
    ColumnGenerationParams,
    Exactness,
    FoundColumns,
    GraphPricer,
    KeepAll,
    MasterProblem,
    Parameter,
    ParameterKind,
    Pricer,
    PricingDelegate,
    PricingElement,
    PricingLimits,
    PricingResult,
    PricingScheduleWarning,
    PricingSearch,
    PricingSequence,
    RowSense,
    ScheduleNote,
    StopRule,
    explain,
    parameters,
    with_parameters,
)
from rcspp.column_generation.pricing_checks import check_schedule  # noqa: E402
from rcspp.graph import ResourceGraph  # noqa: E402
from rcspp.resource import (  # noqa: E402
    AdditionExtensionFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)


def graph() -> ResourceGraph:
    """One path from the source 0 to the sink 1."""
    built = ResourceGraph()
    built.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    built.add_node(0, source=True)
    built.add_node(1, sink=True)
    built.add_arc(1.0, 0, 1, cost=1.0, rows=[(0, 1.0)])
    return built


def graph_pricer(*stages: PricingSearch) -> GraphPricer:
    return GraphPricer(graph(), list(stages) or None)


def exactness(
    schedule: PricingElement, pricer: Pricer | None = None
) -> tuple[Exactness, list[str]]:
    report = check_schedule(schedule, pricer or graph_pricer(), 0)
    return report.exactness, [str(reason) for reason in report.reasons]


@dataclass(frozen=True)
class Never(StopRule):
    """A stop rule of one's own."""

    def stops(self, outcomes: Sequence[PricingResult]) -> bool:
        return False


GREEDY = PricingSearch("greedy")
EXACT = PricingSearch()


# MARK: Exactness


def test_an_exact_search_proves_and_a_heuristic_one_does_not() -> None:
    assert exactness(EXACT) == (Exactness.Guaranteed, [])
    assert exactness(GREEDY) == (
        Exactness.NotGuaranteed,
        ["search: a heuristic search never proves"],
    )

    # Said exact, a search of one's own proves.
    assert exactness(PricingSearch("greedy", exact=True))[0] == Exactness.Guaranteed


def test_a_seconds_limit_on_the_exact_search_or_above_it_can_cut_the_proof() -> None:
    cut = "an exact search that a seconds limit (its own or a parent's) can cut"
    limited = PricingSearch(limits=PricingLimits(seconds=1.0))
    assert exactness(limited) == (Exactness.NotGuaranteed, [f"search: {cut}"])

    sequence = PricingSequence(GREEDY, EXACT, limits=PricingLimits(seconds=1.0))
    assert exactness(sequence)[1] == [
        "sequence[0].search: a heuristic search never proves",
        f"sequence[1].search: {cut}",
    ]

    # A columns limit cannot: with nothing to find, the search finds nothing.
    assert exactness(PricingSearch(limits=PricingLimits(columns=1)))[0] == Exactness.Guaranteed


def test_a_sequence_proves_when_one_child_does() -> None:
    assert exactness(PricingSequence(GREEDY, EXACT))[0] == Exactness.Guaranteed
    assert exactness(PricingSequence(GREEDY, GREEDY))[0] == Exactness.NotGuaranteed

    # A stop rule of one's own may skip the exact child, unless it comes first.
    assert exactness(PricingSequence(GREEDY, EXACT, stop=Never())) == (
        Exactness.Unknown,
        [
            "sequence[0].search: a heuristic search never proves",
            "sequence: a stop rule of one's own may skip it",
        ],
    )
    assert exactness(PricingSequence(EXACT, GREEDY, stop=Never()))[0] == Exactness.Guaranteed


def test_a_delegate_proves_as_the_graph_pricer_s_stages_do() -> None:
    assert exactness(PricingDelegate())[0] == Exactness.Guaranteed
    assert exactness(PricingDelegate(), graph_pricer(GREEDY)) == (
        Exactness.NotGuaranteed,
        ["delegate.stages[0]: a heuristic search never proves"],
    )
    limited = PricingDelegate(limits=PricingLimits(seconds=5.0))
    assert exactness(limited)[0] == Exactness.NotGuaranteed


def test_a_pricer_of_one_s_own_decides_its_proof() -> None:
    assert exactness(PricingDelegate(), ScriptedPricer()) == (
        Exactness.Unknown,
        ["delegate: a pricer of one's own: whether it proves is its own"],
    )


# MARK: Mistakes


def warned(schedule: PricingElement, pricer: Pricer | None = None) -> list[str]:
    report = check_schedule(schedule, pricer or graph_pricer(), 0)
    return [str(note) for note in report.warnings]


def test_a_sound_schedule_has_no_warning() -> None:
    assert warned(PricingDelegate()) == []
    assert warned(PricingSequence(GREEDY, EXACT, limits=PricingLimits(seconds=9.0))) == []


def test_a_sequence_of_one_child_warns() -> None:
    assert warned(PricingSequence(EXACT)) == [
        "sequence: a sequence of one child runs as the child alone"
    ]


def test_a_child_s_seconds_above_its_parent_s_warn() -> None:
    sequence = PricingSequence(
        PricingSearch(limits=PricingLimits(seconds=10.0)),
        EXACT,
        limits=PricingLimits(seconds=2.0),
    )
    assert warned(sequence) == [
        "sequence[0].search: its seconds limit, 10.0, is above its parent's, 2.0: the parent's "
        "caps it"
    ]


def test_a_graph_pricer_s_own_stages_unused_warn() -> None:
    expected = (
        "search: the graph pricer's own stages never run: the schedule has no PricingDelegate, "
        "which runs them"
    )
    assert warned(EXACT, graph_pricer(GREEDY, EXACT)) == [expected]

    # Its default stage is not its own choice.
    assert warned(EXACT, graph_pricer()) == []


# MARK: In the loop


def master_with(*pricers: Pricer) -> MasterProblem:
    master = MasterProblem(ScriptedMasterSolver())
    master.add_rows(1, RowSense.GreaterEqual, 1.0)

    for pricer in pricers:
        master.add_pricer(pricer)

    return master


def test_the_loop_warns_when_a_schedule_may_not_prove() -> None:
    master = master_with(graph_pricer(), graph_pricer(GREEDY))

    with pytest.warns(PricingScheduleWarning) as caught:
        loop = ColumnGeneration(master)

    (warning,) = caught
    assert str(warning.message) == (
        "ColumnGeneration: pricer 1's pricing schedule may end the run unproven "
        "(delegate.stages[0]: a heuristic search never proves)"
    )
    # It points at the line that built the loop.
    assert warning.filename == __file__

    first, second = explain(loop)
    assert (first.pricer, first.exactness) == (0, Exactness.Guaranteed)
    assert (second.pricer, second.exactness) == (1, Exactness.NotGuaranteed)
    assert second.reasons == (
        ScheduleNote("delegate.stages[0]", "a heuristic search never proves"),
    )


def test_the_loop_warns_on_a_mistake_and_is_quiet_otherwise() -> None:
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        ColumnGeneration(master_with(graph_pricer(), ScriptedPricer()))

    params = ColumnGenerationParams(pricing_schedule=PricingSequence(EXACT))

    with pytest.warns(PricingScheduleWarning, match="sequence of one child"):
        ColumnGeneration(master_with(graph_pricer()), params)


# MARK: Parameters


def test_the_parameters_of_a_schedule() -> None:
    tabu = AlgorithmParams()
    tabu.max_iterations = 50
    schedule = PricingSequence(
        PricingSearch("tabu", tabu),
        PricingDelegate(limits=PricingLimits(columns=10)),
        stop=FoundColumns(children=2),
    )
    found = parameters(schedule)

    assert found["sequence.limits.seconds"] == Parameter(
        value=float("inf"), kind=ParameterKind.Number
    )
    assert "sequence.limits.columns" not in found
    assert found["sequence.stop.children"] == Parameter(value=2, kind=ParameterKind.Integer)
    assert found["sequence[0].search.algorithm"].value == "tabu"
    assert found["sequence[0].search.algorithm"].kind == ParameterKind.Category
    assert "simple" in found["sequence[0].search.algorithm"].choices
    assert found["sequence[0].search.params.max_iterations"] == Parameter(
        value=50, kind=ParameterKind.Integer
    )
    assert found["sequence[0].search.params.tabu_random_noise"].kind == ParameterKind.Flag
    assert found["sequence[1].delegate.limits.columns"] == Parameter(
        value=10, kind=ParameterKind.Integer
    )

    # A search without params has none of theirs; a search of one's own no algorithm.
    assert not any(".params." in key for key in parameters(EXACT))
    own = PricingSearch(search=lambda graph, request: graph.solve("simple"), exact=True)
    assert "search.algorithm" not in parameters(own)


def test_with_parameters_builds_a_new_schedule() -> None:
    tabu = AlgorithmParams()
    tabu.max_iterations = 50
    schedule = PricingSequence(PricingSearch("tabu", tabu), EXACT, merge=[KeepAll()])
    changed = with_parameters(
        schedule,
        {
            "sequence.limits.seconds": 30.0,
            "sequence.stop.children": 2,
            "sequence[0].search.params.max_iterations": 500,
            "sequence[1].search.algorithm": "pulling",
            "sequence[1].search.limits.columns": 5,
        },
    )

    assert isinstance(changed, PricingSequence)
    assert changed.limits.seconds == 30.0 and changed.stop == FoundColumns(children=2)
    first, second = changed.children
    assert isinstance(first, PricingSearch) and isinstance(second, PricingSearch)
    assert first.params is not None and first.params.max_iterations == 500
    assert second.algorithm == "pulling" and second.limits.columns == 5

    # The schedule given, and its params, are left as they were.
    assert schedule.limits.seconds == float("inf") and tabu.max_iterations == 50
    assert with_parameters(schedule, {}) == schedule


def test_with_parameters_refuses_unknown_keys_and_wrong_values() -> None:
    with pytest.raises(KeyError, match="no such parameters: search.limits.labels"):
        with_parameters(EXACT, {"search.limits.labels": 10})

    with pytest.raises(ValueError, match="seconds must be at least 0"):
        with_parameters(EXACT, {"search.limits.seconds": -1.0})

    with pytest.raises(ValueError, match="children must be at least 1"):
        with_parameters(PricingSequence(GREEDY, EXACT), {"sequence.stop.children": 0})
