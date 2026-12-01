#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Runs a pricing schedule for one pricer (private: the package runs it, the user
describes it).

The schedule is frozen; the runner walks it on each call. Each element gets its own limits,
capped by what its parent has left when it starts, and answers with one
:class:`~rcspp.column_generation.PricingResult`. What a call does is in the search details,
one per leaf run, with the leaf's path in the tree.
"""

from __future__ import annotations

import heapq
import time
from collections.abc import Callable
from dataclasses import dataclass, field

from .._core.graph import AlgorithmStatus, Solution, SolveResult
from .pricer import Pricer, PricingRequest, PricingResult, PricingSearchInfo, PricingStatus
from .pricing_schedule import (
    PricingDelegate,
    PricingElement,
    PricingSearch,
    PricingSequence,
    StageRequest,
)
from .types import FloatArray

# The limits a pricing status names; any other early stop is a SolverLimit.
_STOPPED_BY = {
    AlgorithmStatus.Timeout: PricingStatus.TimeLimit,
    AlgorithmStatus.MaxSolutions: PricingStatus.ColumnLimit,
}

# An element's name in a path: its class without "Pricing", in lower case.
_NAMES: dict[type[PricingElement], str] = {
    PricingSearch: "search",
    PricingDelegate: "delegate",
    PricingSequence: "sequence",
}


@dataclass(frozen=True, kw_only=True)
class SearchHost:
    """What the runner needs of a graph pricer to run :class:`PricingSearch` leaves."""

    #: Writes the reduced costs of the duals into the graph, once per call.
    prepare: Callable[[FloatArray], None]
    #: Runs a leaf: ``search(stage, leaf, request)`` returns its result and whether it is exact.
    search: Callable[[int, PricingSearch, StageRequest], tuple[SolveResult, bool]]
    preprocess: bool
    cost_index: int


@dataclass(frozen=True)
class _Node:
    """An element at its place in the tree: its path, and its position among the leaves."""

    element: PricingElement
    path: str
    stage: int
    children: tuple[_Node, ...]


@dataclass(eq=False)
class _Call:
    """One pricing call: its duals, its request and the details of the leaves run."""

    duals: FloatArray
    request: PricingRequest
    details: list[PricingSearchInfo] = field(default_factory=list[PricingSearchInfo])


def proves(result: PricingResult) -> bool:
    """Whether a result proves that no improving column exists: an exact search that
    finished (``Optimal``, or ``Infeasible`` with no path at all), or nothing to price."""
    if result.status == PricingStatus.NotApplicable:
        return True

    return result.exact_stage and result.status in (PricingStatus.Optimal, PricingStatus.Infeasible)


class ScheduleRunner:
    """Runs a schedule for one pricer.

    Args:
        schedule: The schedule.
        pricer: The pricer a :class:`PricingDelegate` calls.
        host: The graph its :class:`PricingSearch` leaves search; ``None`` for a pricer
            without one.

    Raises:
        TypeError: When the schedule holds an element the runner does not know, or a search
            and no host.
    """

    def __init__(self, schedule: PricingElement, pricer: Pricer, host: SearchHost | None) -> None:
        leaves = [0]
        self._root = self._node(schedule, None, 0, leaves)
        self._pricer = pricer
        self._host = host
        self._searches = _has_search(self._root)

        if self._searches and host is None:
            raise TypeError(
                "a pricing schedule with a PricingSearch needs a GraphPricer: "
                "another pricer runs through a PricingDelegate"
            )

    def run(self, duals: FloatArray, request: PricingRequest) -> PricingResult:
        """Runs one pricing call: the schedule's answer, its columns at most
        ``request.max_columns``."""
        if self._host is not None and self._searches:
            self._host.prepare(duals)

        call = _Call(duals, request)
        result = self._run(self._root, call, request.timeout_s)
        result.columns = _cheapest(result.columns, request.max_columns)
        result.search_details = tuple(call.details)
        return result

    def _node(
        self, element: PricingElement, parent: str | None, index: int, leaves: list[int]
    ) -> _Node:
        """The tree of nodes under ``element``; ``leaves`` counts the leaves met so
        far."""
        name = next((name for kind, name in _NAMES.items() if isinstance(element, kind)), None)

        if name is None:
            raise TypeError(f"no runner for the pricing element {type(element).__name__}")

        path = name if parent is None else f"{parent}[{index}].{name}"
        stage = leaves[0]

        if not element.children:
            leaves[0] += 1

        children = tuple(
            self._node(child, path, position, leaves)
            for position, child in enumerate(element.children)
        )
        return _Node(element, path, stage, children)

    def _run(self, node: _Node, call: _Call, available: float) -> PricingResult:
        """Runs ``node`` within ``available`` seconds and its own limit."""
        element = node.element
        seconds = min(element.limits.seconds, available)

        if isinstance(element, PricingSearch):
            return self._search(node, element, call, seconds)

        if isinstance(element, PricingDelegate):
            return self._delegate(element, call, seconds)

        assert isinstance(element, PricingSequence)
        return self._sequence(node, element, call, seconds)

    def _search(
        self, node: _Node, leaf: PricingSearch, call: _Call, seconds: float
    ) -> PricingResult:
        host = self._host
        assert host is not None
        threshold = call.request.reduced_cost_threshold
        max_columns = _smaller(leaf.limits.columns, call.request.max_columns)
        start = time.perf_counter()
        request = StageRequest(
            upper_bound=threshold,
            timeout_s=seconds,
            preprocess=host.preprocess,
            cost_index=host.cost_index,
            max_columns=max_columns,
        )
        searched, exact = host.search(node.stage, leaf, request)
        result = _to_pricing_result(searched, exact, threshold)
        result.columns = _cheapest(result.columns, max_columns)

        if call.request.search_details:
            call.details.append(
                PricingSearchInfo(
                    stage=node.stage,
                    path=node.path,
                    status=searched.status,
                    new_columns=len(result.columns),
                    seconds=time.perf_counter() - start,
                    extended_labels=searched.extended_labels,
                    bidirectional=searched.bidirectional,
                )
            )

        return result

    def _delegate(self, leaf: PricingDelegate, call: _Call, seconds: float) -> PricingResult:
        """Calls the pricer's own ``price``; its search details are its own, as it gave
        them."""
        max_columns = _smaller(leaf.limits.columns, call.request.max_columns)
        request = PricingRequest(
            reduced_cost_threshold=call.request.reduced_cost_threshold,
            timeout_s=seconds,
            search_details=call.request.search_details,
            max_columns=max_columns,
        )
        priced = self._pricer.price(call.duals, request)
        call.details.extend(priced.search_details)

        # A copy: the pricer may keep the result it returned.
        return PricingResult(
            columns=_cheapest(priced.columns, max_columns),
            status=priced.status,
            min_reduced_cost_bound=priced.min_reduced_cost_bound,
            exact_stage=priced.exact_stage,
        )

    def _sequence(
        self, node: _Node, sequence: PricingSequence, call: _Call, seconds: float
    ) -> PricingResult:
        """Runs the children one after another, until one proves, the time is up or the
        stop rule says so."""
        start = time.perf_counter()
        outcomes: list[PricingResult] = []
        last = len(node.children) - 1

        for index, child in enumerate(node.children):
            left = max(0.0, seconds - (time.perf_counter() - start))
            outcomes.append(self._run(child, call, left))

            if index == last:
                break

            if (
                proves(outcomes[-1])
                or time.perf_counter() - start >= seconds
                or sequence.stop.stops(outcomes)
            ):
                break

        return _merged(sequence, outcomes)


def _merged(sequence: PricingSequence, outcomes: list[PricingResult]) -> PricingResult:
    """The sequence's answer: the columns its merge rules keep, the status of the last
    child run (the one that proved, if one did), and the best of the children's bounds
    (each a lower bound on the same pricing problem)."""
    groups = tuple(tuple(outcome.columns) for outcome in outcomes)

    for rule in sequence.merge:
        groups = rule.merge(groups)

        if len(groups) != len(outcomes):
            raise ValueError(
                f"{type(rule).__name__}.merge: expected {len(outcomes)} groups of columns, "
                f"one per child run, got {len(groups)}"
            )

    last = outcomes[-1]
    return PricingResult(
        columns=[column for group in groups for column in group],
        status=last.status,
        min_reduced_cost_bound=max(outcome.min_reduced_cost_bound for outcome in outcomes),
        exact_stage=last.exact_stage,
    )


def _has_search(node: _Node) -> bool:
    return isinstance(node.element, PricingSearch) or any(map(_has_search, node.children))


def _smaller(first: int | None, second: int | None) -> int | None:
    """The smaller of two limits, ``None`` being no limit."""
    if first is None:
        return second

    return first if second is None else min(first, second)


def _cheapest(columns: list[Solution], limit: int | None) -> list[Solution]:
    """At most ``limit`` columns, the cheapest; all of them, in order, when within
    it."""
    if limit is None or len(columns) <= limit:
        return list(columns)

    return heapq.nsmallest(limit, columns, key=lambda column: column.cost)


def _to_pricing_result(searched: SolveResult, exact: bool, threshold: float) -> PricingResult:
    """Keeps the paths below the threshold, and proves only when an exact search
    finished (a complete search that memory pressure did not trim).

    A search that did not prove says which limit stopped it, when it was its time or its
    number of solutions.
    """
    result = PricingResult(
        exact_stage=exact, status=_STOPPED_BY.get(searched.status, PricingStatus.SolverLimit)
    )

    best = threshold

    for solution in searched.solutions:
        best = min(best, solution.cost)

        if solution.cost < threshold:
            result.columns.append(solution)

    finished = (
        searched.status == AlgorithmStatus.Complete and not searched.memory_pressure_triggered
    )

    if exact and finished:
        result.status = PricingStatus.Optimal
        result.min_reduced_cost_bound = best

    return result
