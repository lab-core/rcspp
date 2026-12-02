#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The graph pricer: a :class:`~rcspp.graph.ResourceGraph` as a pricer the loop calls."""

# The pricer reads the graph's buffers and resolves its stages as ResourceGraph.solve does.
# pyright: reportPrivateUsage=false

import operator
from collections.abc import Sequence
from dataclasses import dataclass
from typing import Any, cast

from .._core.graph import Algorithm, AlgorithmParams, SearchDirection, SolveResult
from ..graph import BucketAlgorithmParams, ResourceGraph, _algorithm, _chosen_direction
from .pricer import Pricer, PricingRequest, PricingResult
from .pricing_runner import ScheduleRunner, SearchHost
from .pricing_schedule import (
    PricingElement,
    PricingSearch,
    PricingSequence,
    SearchFunction,
    StageRequest,
)
from .types import FloatArray

# Algorithms that may miss a better path even when they finish: the dives. Greedy and
# DominanceDive with no max_iterations do find the optimum, and say so in their result.
_HEURISTICS = (
    Algorithm.Greedy,
    Algorithm.BoundGuidedGreedy,
    Algorithm.Tabu,
    Algorithm.DominanceDive,
    Algorithm.DominanceTabu,
    Algorithm.DominanceImprovingTabu,
)

# Algorithms whose max_iterations counts episodes, and must be finite.
_EPISODIC = (Algorithm.Tabu, Algorithm.DominanceTabu, Algorithm.DominanceImprovingTabu)


def search_is_exact(leaf: PricingSearch) -> bool:
    """Whether a search of ``leaf`` that is a proof proves: its ``exact``, else its
    algorithm's."""
    if leaf.exact is not None:
        return leaf.exact

    return _algorithm(leaf.algorithm) not in _HEURISTICS


@dataclass(frozen=True, eq=False)
class _ResolvedStage:
    search: SearchFunction
    exact: bool


def copied_params(params: Any) -> Any:
    """A copy of search parameters: their classes have no copy of their own.

    Only the attributes that can be set are copied; a read-only property is computed.
    """
    kind = params.__class__
    copy = kind()

    for name in dir(params):
        if name.startswith("_") or callable(getattr(params, name)):
            continue

        attribute = getattr(kind, name, None)

        if isinstance(attribute, property) and attribute.fset is None:
            continue

        setattr(copy, name, getattr(params, name))

    return copy


def _algorithm_search(
    algorithm: Algorithm, params: Any, direction: SearchDirection
) -> SearchFunction:
    """The search of an algorithm stage: ``solve`` with ``params``, its time limit and its
    number of solutions capped by the request's."""
    timeout_s = params.timeout_s
    max_solutions = params.max_solutions

    def search(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        params.timeout_s = min(timeout_s, request.timeout_s)
        params.max_solutions = (
            max_solutions
            if request.max_columns is None
            else min(max_solutions, request.max_columns)
        )
        return graph.solve(
            algorithm,
            request.upper_bound,
            params,
            request.preprocess,
            request.cost_index,
            direction,
        )

    return search


def _checked_search(search: SearchFunction) -> SearchFunction:
    """The user's search, its result checked: anything else would fail deep inside."""

    def checked(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        searched: object = search(graph, request)

        if not isinstance(searched, SolveResult):  # pyright: ignore[reportUnnecessaryIsInstance]
            raise TypeError(
                f"PricingSearch.search: expected a SolveResult, got {type(searched).__name__}"
            )

        return searched

    return checked


class GraphPricer(Pricer):
    """A pricer over a :class:`~rcspp.graph.ResourceGraph` whose arcs carry master rows.

    Each call writes the reduced costs into the graph (an arc's cost minus the duals of its
    rows, in the cost component ``cost_index``), then runs the stages from the first: it
    stops at the first stage that finds a path below the threshold, or whose search proves
    that none exists, or when the request's time is up: a :class:`PricingSequence` of the
    stages. A call proves that no improving path exists only when an exact stage's search is
    a proof (``SolveResult.proven``: it finished, and dropped no label that could hide a
    path). :attr:`last_stage_index` tells which stage the last call ended with.

    The pricer keeps the graph alive; do not solve the graph elsewhere during a run.

    Args:
        graph: The pricing graph; its first resource is the real cost.
        stages: The stages, from the cheapest to the most exact; one exact ``simple``
            stage by default.
        cost_index: The cost component that holds the reduced costs.
        preprocess: Whether each search reduces the graph first.

    Raises:
        TypeError: When ``graph`` is not a :class:`~rcspp.graph.ResourceGraph`, a stage is not a
            :class:`PricingSearch`, or ``cost_index`` is not an integer.
        ValueError: For a negative ``cost_index``, no stage, a stage whose algorithm or
            direction the graph refuses, or a ``tabu`` stage without a finite
            ``params.max_iterations``.
    """

    def __init__(
        self,
        graph: ResourceGraph,
        stages: Sequence[PricingSearch] | None = None,
        cost_index: int = 0,
        preprocess: bool = True,
    ) -> None:
        if not isinstance(graph, ResourceGraph):  # pyright: ignore[reportUnnecessaryIsInstance]
            raise TypeError("GraphPricer: expected a ResourceGraph")

        try:
            cost_index = operator.index(cost_index)
        except TypeError:
            raise TypeError("GraphPricer: cost_index must be an integer") from None

        if cost_index < 0:
            raise ValueError(f"GraphPricer: cost_index must be non-negative, got {cost_index}")

        given: list[object] = list(stages) if stages is not None else [PricingSearch()]

        if not given:
            raise ValueError("GraphPricer: no stage")

        if not all(isinstance(stage, PricingSearch) for stage in given):
            raise TypeError("GraphPricer: stages must be PricingSearch objects")

        # The graph's internals are not annotated.
        self._internals = cast(Any, graph)

        # The registered resources are known once the graph is built.
        self._internals._flush()
        self._graph = graph
        self._cost_index = cost_index
        self._stages = tuple(cast(list[PricingSearch], given))

        # Each leaf resolved once, by identity: a leaf holds the copy of its params.
        self._resolved: dict[int, tuple[PricingSearch, _ResolvedStage]] = {}

        for stage in self._stages:
            self._resolved_leaf(stage)

        self._last_stage_index: int | None = None
        self._host = SearchHost(
            prepare=self._prepare,
            search=self._search_leaf,
            preprocess=preprocess,
            cost_index=cost_index,
        )
        self._runner = ScheduleRunner(PricingSequence(*self._stages), self, self._host)

    @property
    def graph(self) -> ResourceGraph:
        """The pricing graph."""
        return self._graph

    @property
    def stages(self) -> tuple[PricingSearch, ...]:
        """The stages, from the cheapest to the most exact."""
        return self._stages

    @property
    def last_stage_index(self) -> int | None:
        """The position of the stage the last call ended with; ``None`` before the first
        call."""
        return self._last_stage_index

    def price(self, duals: FloatArray, request: PricingRequest = PricingRequest()) -> PricingResult:
        """Prices the duals: one per master row.

        Args:
            duals: The duals.
            request: The threshold, the time limit and the most columns.

        Returns:
            The paths below the threshold as columns, each with its original cost and
            rows. The status is ``Optimal`` and ``min_reduced_cost_bound`` the best path
            found (the threshold when there is none) only after an exact stage whose
            search is a proof; otherwise ``-inf``, and the status says how the last search stopped:
            ``TimeLimit`` on its time, ``ColumnLimit`` on its number of solutions,
            ``SolverLimit`` for anything else. When the request asks for
            ``search_details``, one :class:`PricingSearchInfo` per stage run.

        Raises:
            RuntimeError: When the graph has no source or no sink.
            IndexError: When the cost index is not a cost component of the graph.
        """
        return self._runner.run(duals, request)

    def cost_scale(self) -> float:
        """The largest absolute arc cost (original costs, not reduced ones)."""
        self._internals._flush()
        graph = self._internals._graph
        return max((abs(graph.get_arc(arc_id).cost) for arc_id in graph.arc_ids()), default=0.0)

    def _prepare(self, duals: FloatArray) -> None:
        """Checks the graph can be searched, and writes the duals' reduced costs into
        it."""
        graph = self._graph

        # A search that cannot start returns nothing, which would read as a proof.
        if not graph.source_node_ids() or not graph.sink_node_ids():
            raise RuntimeError("GraphPricer.price: the graph has no source or no sink")

        # The engine would only warn, and search the costs left from before.
        if self._cost_index >= self._internals._full_registration_order.count("real"):
            raise IndexError(
                "GraphPricer.price: the cost index is not a cost component of the graph"
            )

        graph.update_reduced_costs(duals, self._cost_index)

    def _search_leaf(
        self, stage: int, leaf: PricingSearch, request: StageRequest
    ) -> tuple[SolveResult, bool]:
        """Runs one leaf on the graph: its result, and whether its search is exact."""
        self._last_stage_index = stage
        resolved = self._resolved_leaf(leaf)
        return resolved.search(self._graph, request), resolved.exact

    def _resolved_leaf(self, leaf: PricingSearch) -> _ResolvedStage:
        """The leaf as a search, resolved on its first call."""
        known = self._resolved.get(id(leaf))

        if known is None or known[0] is not leaf:
            known = (leaf, self._resolve(leaf))
            self._resolved[id(leaf)] = known

        return known[1]

    def _resolve(self, stage: PricingSearch) -> _ResolvedStage:
        """The stage as a search: its own, or its algorithm's (as ``ResourceGraph.solve``
        resolves it)."""
        if stage.search is not None:
            return _ResolvedStage(_checked_search(stage.search), bool(stage.exact))

        algorithm = _algorithm(stage.algorithm)
        params = stage.params if stage.params is not None else AlgorithmParams()

        if isinstance(params, BucketAlgorithmParams):
            params = params._to_cpp(self._internals._full_registration_order)

        params = copied_params(params)

        # The tabu searches refuse the default number of iterations: they log an error and
        # search nothing, so the stage would hand every call over to the next one.
        if algorithm in _EPISODIC and params.max_iterations >= AlgorithmParams().max_iterations:
            raise ValueError(
                "GraphPricer: a tabu stage needs a finite params.max_iterations "
                f"({algorithm.name} refuses the default)"
            )

        direction = _chosen_direction(params, stage.direction)
        exact = search_is_exact(stage)
        return _ResolvedStage(_algorithm_search(algorithm, params, direction), exact)


def schedule_runner(schedule: PricingElement, pricer: Pricer) -> ScheduleRunner:
    """The runner of ``schedule`` for ``pricer``; a graph pricer lends its graph to the
    schedule's searches, each resolved here, so that a leaf the graph refuses fails now.

    Raises:
        TypeError: When the schedule has a :class:`PricingSearch` and the pricer is not a
            :class:`GraphPricer`.
        ValueError: When the graph refuses a search's algorithm or direction.
    """
    if not isinstance(pricer, GraphPricer):
        return ScheduleRunner(schedule, pricer, None)

    for leaf in _searches(schedule):
        pricer._resolved_leaf(leaf)

    return ScheduleRunner(schedule, pricer, pricer._host)


def _searches(element: PricingElement) -> list[PricingSearch]:
    """The schedule's searches, depth first."""
    if isinstance(element, PricingSearch):
        return [element]

    return [leaf for child in element.children for leaf in _searches(child)]
