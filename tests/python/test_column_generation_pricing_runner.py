#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The pricing schedule's runner: a schedule run for one pricer, on stand-in
searches."""

from __future__ import annotations

import math
import os
import sys
from dataclasses import dataclass, field
from types import SimpleNamespace
from typing import Any

import numpy as np
import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

from rcspp._core.graph import AlgorithmStatus  # noqa: E402
from rcspp.column_generation import (  # noqa: E402
    ChildColumns,
    Deduplicated,
    FoundColumns,
    MergeRule,
    Pricer,
    PricingDelegate,
    PricingElement,
    PricingLimits,
    PricingRequest,
    PricingResult,
    PricingSearch,
    PricingSearchInfo,
    PricingSequence,
    PricingStatus,
    StageRequest,
    WaitForAll,
)
from rcspp.column_generation.pricing_runner import ScheduleRunner, SearchHost  # noqa: E402
from rcspp.column_generation.types import FloatArray  # noqa: E402

DUALS = np.array([1.0])


def column(cost: float, *nodes: int) -> Any:
    """A column of this reduced cost, along these nodes."""
    return SimpleNamespace(cost=cost, path_node_ids=list(nodes))


def found(*columns: Any, status: AlgorithmStatus = AlgorithmStatus.Complete) -> Any:
    """What a search returns: these paths, and how it ended; a proof when it completed, as
    an exact search with nothing dropped."""
    return SimpleNamespace(
        solutions=list(columns),
        status=status,
        memory_pressure_triggered=False,
        proven=status == AlgorithmStatus.Complete,
        extended_labels=None,
        bidirectional=None,
    )


@dataclass
class Graph:
    """Stands in for a graph pricer: each leaf, by stage, answers what the test gives (a
    heuristic search that found nothing by default), and moves the clock on."""

    answers: dict[int, tuple[Any, bool]] = field(default_factory=dict[int, tuple[Any, bool]])
    seconds: float = 0.0
    clock: list[float] = field(default_factory=lambda: [0.0])
    prepared: int = 0
    requests: list[tuple[int, StageRequest]] = field(default_factory=list[tuple[int, StageRequest]])

    def host(self) -> SearchHost:
        return SearchHost(prepare=self.prepare, search=self.search, preprocess=False, cost_index=2)

    def prepare(self, duals: FloatArray) -> None:
        self.prepared += 1

    def search(self, stage: int, leaf: PricingSearch, request: StageRequest) -> tuple[Any, bool]:
        self.requests.append((stage, request))
        self.clock[0] += self.seconds
        return self.answers.get(stage, (found(), False))


class Scripted(Pricer):
    """A pricer that answers each call with the next result of its script."""

    def __init__(self, *results: PricingResult) -> None:
        self.results = list(results)
        self.requests: list[PricingRequest] = []

    def price(self, duals: FloatArray, request: PricingRequest = PricingRequest()) -> PricingResult:
        self.requests.append(request)
        return self.results.pop(0)


def run(
    schedule: PricingElement,
    graph: Graph | None = None,
    pricer: Pricer | None = None,
    request: PricingRequest = PricingRequest(),
) -> PricingResult:
    runner = ScheduleRunner(
        schedule, pricer or Scripted(), graph.host() if graph is not None else None
    )
    return runner.run(DUALS, request)


@pytest.fixture
def clock(monkeypatch: pytest.MonkeyPatch) -> list[float]:
    """The runner's clock, moved on by the stand-in searches."""
    now = [0.0]
    module = sys.modules[ScheduleRunner.__module__]
    monkeypatch.setattr(module, "time", SimpleNamespace(perf_counter=lambda: now[0]))
    return now


# MARK: Leaves


def test_a_search_asks_the_graph_with_the_call_s_threshold_and_time() -> None:
    graph = Graph(answers={0: (found(column(-2.0), column(1.0)), True)})
    request = PricingRequest(reduced_cost_threshold=-1.0, timeout_s=5.0)
    result = run(PricingSearch(), graph, request=request)

    ((stage, asked),) = graph.requests
    assert stage == 0 and graph.prepared == 1
    assert (asked.upper_bound, asked.timeout_s, asked.max_columns) == (-1.0, 5.0, None)
    assert not asked.preprocess and asked.cost_index == 2

    # Below the threshold only; the best path bounds the proof.
    assert [path.cost for path in result.columns] == [-2.0]
    assert result.status == PricingStatus.Optimal and result.exact_stage
    assert result.min_reduced_cost_bound == -2.0


def test_a_delegate_calls_the_pricer_with_the_call_s_request() -> None:
    details = (
        PricingSearchInfo(stage=3, status=AlgorithmStatus.Complete, new_columns=1, seconds=0.0),
    )
    answer = PricingResult(
        columns=[column(-1.0)],
        status=PricingStatus.Optimal,
        min_reduced_cost_bound=-1.0,
        exact_stage=True,
        search_details=details,
    )
    pricer = Scripted(answer)
    request = PricingRequest(reduced_cost_threshold=-0.5, timeout_s=7.0, search_details=True)
    result = run(PricingDelegate(), pricer=pricer, request=request)

    assert pricer.requests == [request]
    assert result is not answer and result.columns == answer.columns
    assert (result.status, result.min_reduced_cost_bound, result.exact_stage) == (
        PricingStatus.Optimal,
        -1.0,
        True,
    )
    # The pricer's own details, as it gave them.
    assert result.search_details == details


def test_a_schedule_without_a_search_does_not_prepare_the_graph() -> None:
    graph = Graph()
    run(PricingDelegate(), graph, Scripted(PricingResult()))
    assert graph.prepared == 0


# MARK: Sequences


def test_a_sequence_stops_at_the_first_child_with_columns() -> None:
    graph = Graph(answers={1: (found(column(-1.0)), False)})
    result = run(PricingSequence(PricingSearch(), PricingSearch(), PricingSearch()), graph)

    assert [stage for stage, _ in graph.requests] == [0, 1]
    assert len(result.columns) == 1
    assert result.status == PricingStatus.SolverLimit and not result.exact_stage


def test_a_sequence_stops_at_a_proof_whatever_its_stop_rule() -> None:
    graph = Graph(answers={0: (found(), True)})
    sequence = PricingSequence(PricingSearch(), PricingSearch(), stop=WaitForAll())
    result = run(sequence, graph)

    assert [stage for stage, _ in graph.requests] == [0]
    assert result.status == PricingStatus.Optimal and result.exact_stage


def test_a_sequence_runs_until_its_stop_rule_says_so() -> None:
    answers = {stage: (found(column(-1.0 - stage)), False) for stage in range(4)}
    graph = Graph(answers=answers)
    sequence = PricingSequence(*[PricingSearch()] * 4, stop=FoundColumns(children=2))
    result = run(sequence, graph)

    assert [path.cost for path in result.columns] == [-1.0, -2.0]

    graph = Graph(answers=answers)
    result = run(PricingSequence(*[PricingSearch()] * 4, stop=WaitForAll()), graph)
    assert len(result.columns) == 4


def test_a_sequence_answers_with_its_last_child_and_its_best_bound() -> None:
    first = PricingResult(min_reduced_cost_bound=-3.0, status=PricingStatus.SolverLimit)
    second = PricingResult(status=PricingStatus.TimeLimit)
    sequence = PricingSequence(PricingDelegate(), PricingDelegate())
    result = run(sequence, pricer=Scripted(first, second))

    assert result.status == PricingStatus.TimeLimit
    assert result.min_reduced_cost_bound == -3.0


def test_the_leaves_are_named_by_their_place_and_counted_depth_first() -> None:
    graph = Graph()
    schedule = PricingSequence(
        PricingSearch(),
        PricingSequence(PricingDelegate(), PricingSearch()),
        PricingSearch(),
    )
    result = run(schedule, graph, Scripted(PricingResult()), PricingRequest(search_details=True))

    assert [stage for stage, _ in graph.requests] == [0, 2, 3]
    assert [(info.stage, info.path) for info in result.search_details] == [
        (0, "sequence[0].search"),
        (2, "sequence[1].sequence[1].search"),
        (3, "sequence[2].search"),
    ]


# MARK: Merge rules


def test_deduplicated_keeps_one_column_per_path() -> None:
    graph = Graph(
        answers={
            0: (found(column(-1.0, 0, 1), column(-2.0, 0, 2)), False),
            1: (found(column(-1.5, 0, 1), column(-3.0, 0, 3), column(-4.0)), False),
        }
    )
    sequence = PricingSequence(
        PricingSearch(), PricingSearch(), stop=WaitForAll(), merge=[Deduplicated()]
    )
    result = run(sequence, graph)

    # The second child's path 0-1 was the first's; a column without a path is kept.
    assert [path.cost for path in result.columns] == [-1.0, -2.0, -3.0, -4.0]


def test_a_merge_rule_must_keep_one_group_per_child() -> None:
    class Flattened(MergeRule):
        def merge(self, columns: ChildColumns) -> ChildColumns:
            return (tuple(path for group in columns for path in group),)

    sequence = PricingSequence(
        PricingSearch(), PricingSearch(), stop=WaitForAll(), merge=[Flattened()]
    )

    with pytest.raises(ValueError, match="Flattened.merge: expected 2 groups"):
        run(sequence, Graph())


# MARK: Limits


def test_a_child_gets_its_own_limit_capped_by_what_its_parent_has_left(
    clock: list[float],
) -> None:
    graph = Graph(seconds=3.0, clock=clock)
    sequence = PricingSequence(
        PricingSearch(limits=PricingLimits(seconds=4.0)),
        PricingSearch(),
        PricingSearch(limits=PricingLimits(seconds=1.0)),
        limits=PricingLimits(seconds=10.0),
    )
    run(sequence, graph, request=PricingRequest(timeout_s=100.0))

    assert [asked.timeout_s for _, asked in graph.requests] == [4.0, 7.0, 1.0]


def test_a_sequence_out_of_time_runs_no_other_child(clock: list[float]) -> None:
    graph = Graph(seconds=10.0, clock=clock)
    sequence = PricingSequence(PricingSearch(), PricingSearch(), stop=WaitForAll())
    run(sequence, graph, request=PricingRequest(timeout_s=10.0))

    assert len(graph.requests) == 1


def test_a_leaf_returns_at_most_its_columns_the_cheapest() -> None:
    graph = Graph(answers={0: (found(column(-1.0), column(-3.0), column(-2.0)), True)})
    result = run(PricingSearch(limits=PricingLimits(columns=2)), graph)

    assert graph.requests[0][1].max_columns == 2
    assert sorted(path.cost for path in result.columns) == [-3.0, -2.0]

    # The call's own limit, when smaller.
    pricer = Scripted(PricingResult(columns=[column(-1.0), column(-3.0)]))
    leaf = PricingDelegate(limits=PricingLimits(columns=5))
    result = run(leaf, pricer=pricer, request=PricingRequest(max_columns=1))

    assert pricer.requests[0].max_columns == 1
    assert [path.cost for path in result.columns] == [-3.0]


def test_a_call_returns_at_most_its_columns_the_cheapest() -> None:
    answers = {
        stage: (found(column(-1.0 - stage), column(-5.0 - stage)), False) for stage in (0, 1)
    }
    graph = Graph(answers=answers)
    sequence = PricingSequence(PricingSearch(), PricingSearch(), stop=WaitForAll())
    result = run(sequence, graph, request=PricingRequest(max_columns=3))

    assert sorted(path.cost for path in result.columns) == [-6.0, -5.0, -2.0]


def test_a_search_out_of_time_says_so() -> None:
    graph = Graph(answers={0: (found(status=AlgorithmStatus.Timeout), True)})
    result = run(PricingSearch(), graph)

    assert result.status == PricingStatus.TimeLimit
    assert result.min_reduced_cost_bound == -math.inf


# MARK: Refused schedules


def test_a_search_needs_a_graph() -> None:
    with pytest.raises(TypeError, match="needs a GraphPricer"):
        ScheduleRunner(PricingSequence(PricingDelegate(), PricingSearch()), Scripted(), None)


def test_an_element_of_one_s_own_is_refused() -> None:
    class Mine(PricingElement):
        @property
        def children(self) -> tuple[PricingElement, ...]:
            return ()

        @property
        def limits(self) -> PricingLimits:
            return PricingLimits()

    with pytest.raises(TypeError, match="no runner for the pricing element Mine"):
        ScheduleRunner(PricingSequence(Mine()), Scripted(), None)
