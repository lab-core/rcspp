#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The graph pricer: a :class:`~rcspp.graph.ResourceGraph` as a pricer the loop calls."""

# The pricer reads the graph's buffers and resolves its stages as ResourceGraph.solve does.
# pyright: reportPrivateUsage=false

import math
import operator
import time
from collections.abc import Callable, Sequence
from dataclasses import dataclass
from typing import Any, TypeAlias, cast

from .._core.graph import Algorithm, AlgorithmParams, SearchDirection, SolveResult
from ..graph import BucketAlgorithmParams, ResourceGraph, _algorithm, _chosen_direction
from .pricer import Pricer, PricingRequest, PricingResult, PricingStageInfo, PricingStatus
from .types import FloatArray

# Algorithms whose max_iterations counts episodes, and must be finite.
_EPISODIC = (Algorithm.Tabu, Algorithm.DominanceTabu, Algorithm.DominanceImprovingTabu)


@dataclass(frozen=True, kw_only=True)
class StageRequest:
    """What a pricing stage is asked to search."""

    #: Keep only the paths whose cost (the reduced cost) is below this.
    upper_bound: float = 0.0
    #: Wall-clock limit in seconds; caps the stage's own limit.
    timeout_s: float = math.inf
    #: Whether the graph is reduced before the search.
    preprocess: bool = True
    #: The cost component that holds the reduced costs.
    cost_index: int = 0


# A stage as a function: ``search(graph, request)`` searches ``graph`` as ``request`` asks.
# Like any stage, it proves when the result it returns does (``SolveResult.proven``), which
# the engine sets: return a result for the graph as the pricer gave it.
_Search: TypeAlias = Callable[[ResourceGraph, StageRequest], SolveResult]


@dataclass(frozen=True)
class PricingStage:
    """One way of searching the pricing graph: an algorithm, with the arguments of
    :meth:`ResourceGraph.solve <rcspp.graph.ResourceGraph.solve>`.

    Args:
        algorithm: The algorithm, a name (``"simple"``, ``"greedy"``...) or an ``Algorithm``.
        params: Its :class:`AlgorithmParams` or :class:`BucketAlgorithmParams`; ``None``
            for the defaults. Copied when the pricer is built: changing them afterwards
            changes nothing. The time limit of a pricing call caps ``params.timeout_s``.
            A tabu stage (``tabu``, ``dominance_tabu``, ``dominance_improving_tabu``) needs a
            finite ``max_iterations``, which the defaults are not.
        direction: ``"forward"``, ``"backward"`` or ``"bidirectional"``; ``None`` as in
            ``solve``.
    """

    algorithm: str | Algorithm = "simple"
    params: AlgorithmParams | BucketAlgorithmParams | None = None
    direction: str | SearchDirection | None = None


def _copied(params: Any) -> Any:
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


def _algorithm_search(algorithm: Algorithm, params: Any, direction: SearchDirection) -> _Search:
    """The search of an algorithm stage: ``solve`` with ``params``, its time limit capped by
    the request's."""
    timeout_s = params.timeout_s

    def search(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        params.timeout_s = min(timeout_s, request.timeout_s)
        return graph.solve(
            algorithm,
            request.upper_bound,
            params,
            request.preprocess,
            request.cost_index,
            direction,
        )

    return search


def _checked_search(search: _Search) -> _Search:
    """The user's stage, its result checked: anything else would fail deep inside."""

    def checked(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        searched: object = search(graph, request)

        if not isinstance(searched, SolveResult):  # pyright: ignore[reportUnnecessaryIsInstance]
            raise TypeError(
                f"GraphPricer: a stage returned {type(searched).__name__}, not a SolveResult"
            )

        return searched

    return checked


class GraphPricer(Pricer):
    """A pricer over a :class:`~rcspp.graph.ResourceGraph` whose arcs carry master rows.

    Each call writes the reduced costs into the graph (an arc's cost minus the duals of its
    rows, in the cost component ``cost_index``), then runs the stages from the first: it
    stops at the first stage that finds a path below the threshold, or whose search proves
    that none exists, or when the request's time is up. :attr:`last_stage_index` tells which
    stage the last call ended with.

    A stage proves that no path below the threshold exists beyond those it returned when
    its search says so (``SolveResult.proven``), which the engine sets for every algorithm:
    a search is a proof when it finished and dropped no label that could hide a path. A
    heuristic is one only when it ran out of paths to try: a dive that tried every path is
    a proof, one cut short by its budget is not, and neither is a tabu search once it has
    made an arc tabu.

    A stage is a :class:`PricingStage`, or a function of the user's, e.g. several calls of
    ``solve``: ``stage(graph, request)`` searches ``graph`` as the :class:`StageRequest`
    asks, honoring every field, and returns a :class:`SolveResult`, whose ``proven`` is the
    stage's proof. Return a result for the graph as the pricer gave it: a search on a graph
    changed by the function proves nothing about the pricer's. To decide the proof yourself,
    write a :class:`Pricer` subclass: its :attr:`PricingResult.proved` is yours to set.

    The pricer keeps the graph alive; do not solve the graph elsewhere during a run.

    Args:
        graph: The pricing graph; its first resource is the real cost.
        stages: The stages, from the cheapest to the most exact; one ``simple`` stage by
            default.
        cost_index: The cost component that holds the reduced costs.
        preprocess: Whether each search reduces the graph first.

    Raises:
        TypeError: When ``graph`` is not a :class:`~rcspp.graph.ResourceGraph`, a stage is
            neither a :class:`PricingStage` nor callable, or ``cost_index`` is not an
            integer.
        ValueError: For a negative ``cost_index``, no stage, a stage whose algorithm or
            direction the graph refuses, or a ``tabu`` stage without a finite
            ``params.max_iterations``.
    """

    def __init__(
        self,
        graph: ResourceGraph,
        stages: Sequence[PricingStage | _Search] | None = None,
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

        given: list[object] = list(stages) if stages is not None else [PricingStage()]

        if not given:
            raise ValueError("GraphPricer: no stage")

        if not all(isinstance(stage, PricingStage) or callable(stage) for stage in given):
            raise TypeError("GraphPricer: a stage must be a PricingStage or a function")

        # The graph's internals are not annotated.
        self._internals = cast(Any, graph)

        # The registered resources are known once the graph is built.
        self._internals._flush()
        self._graph = graph
        self._cost_index = cost_index
        self._preprocess = preprocess
        self._stages = tuple(cast(list[PricingStage | _Search], given))
        self._searches = [self._resolved(stage) for stage in self._stages]
        self._last_stage_index: int | None = None

    @property
    def graph(self) -> ResourceGraph:
        """The pricing graph."""
        return self._graph

    @property
    def stages(self) -> tuple[PricingStage | _Search, ...]:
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
            request: The threshold and the time limit.

        Returns:
            The paths below the threshold as columns, each with its original cost, rows and
            path. ``proved`` when the last stage's search is a proof, the status then
            ``Optimal``, and ``SolverLimit`` otherwise. One :class:`PricingStageInfo` per
            stage run.

        Raises:
            RuntimeError: When the graph has no source or no sink.
            IndexError: When the cost index is not a cost component of the graph.
        """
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

        start = time.perf_counter()
        *first, last = self._searches
        stage_infos: list[PricingStageInfo] = []

        for index, search in enumerate(first):
            self._last_stage_index = index
            result = self._search(index, search, request, start, stage_infos)

            out_of_time = time.perf_counter() - start >= request.timeout_s

            if len(result.columns) > 0 or result.proved or out_of_time:
                result.stages = tuple(stage_infos)
                return result

        self._last_stage_index = len(first)
        result = self._search(len(first), last, request, start, stage_infos)
        result.stages = tuple(stage_infos)
        return result

    def _search(
        self,
        index: int,
        search: _Search,
        request: PricingRequest,
        start: float,
        stage_infos: list[PricingStageInfo],
    ) -> PricingResult:
        """Runs one stage within what is left of the request's time; adds what it did to
        ``stage_infos``."""
        stage_start = time.perf_counter()
        stage_request = StageRequest(
            upper_bound=request.reduced_cost_threshold,
            timeout_s=max(0.0, request.timeout_s - (stage_start - start)),
            preprocess=self._preprocess,
            cost_index=self._cost_index,
        )
        searched = search(self._graph, stage_request)
        result = _to_pricing_result(searched, request.reduced_cost_threshold)

        stage_infos.append(
            PricingStageInfo(
                stage=index,
                status=searched.status,
                new_columns=len(result.columns),
                seconds=time.perf_counter() - stage_start,
                extended_labels=searched.extended_labels,
                bidirectional=searched.bidirectional,
            )
        )
        return result

    def _resolved(self, stage: PricingStage | _Search) -> _Search:
        """The stage as a search: the user's function, or its algorithm's (as
        ``ResourceGraph.solve`` resolves it)."""
        # The user's function, its answer checked.
        if not isinstance(stage, PricingStage):
            return _checked_search(stage)

        algorithm = _algorithm(stage.algorithm)
        params = stage.params if stage.params is not None else AlgorithmParams()

        if isinstance(params, BucketAlgorithmParams):
            params = params._to_cpp(self._internals._full_registration_order)

        params = _copied(params)

        # The tabu searches refuse the default number of iterations: they log an error and
        # search nothing, so the stage would hand every call over to the next one.
        if algorithm in _EPISODIC and params.max_iterations >= AlgorithmParams().max_iterations:
            raise ValueError(
                "GraphPricer: a tabu stage needs a finite params.max_iterations "
                f"({algorithm.name} refuses the default)"
            )

        direction = _chosen_direction(params, stage.direction)
        return _algorithm_search(algorithm, params, direction)


def _to_pricing_result(searched: SolveResult, threshold: float) -> PricingResult:
    """Keeps the paths below the threshold, as arrays; proves when the search is a proof
    (``searched.proven``)."""
    return PricingResult(
        columns=searched.column_arrays(threshold),
        proved=searched.proven,
        status=PricingStatus.Optimal if searched.proven else PricingStatus.SolverLimit,
    )
