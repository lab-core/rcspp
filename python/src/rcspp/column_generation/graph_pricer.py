#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The graph pricer: a :class:`~rcspp.graph.ResourceGraph` as a pricer the loop calls."""

# The pricer reads the graph's buffers and resolves its stages as ResourceGraph.solve does.
# pyright: reportPrivateUsage=false

from __future__ import annotations

import math
import operator
import time
from collections.abc import Sequence
from dataclasses import dataclass
from typing import Any, Protocol, TypeAlias, cast

from .._core.graph import Algorithm, AlgorithmParams, SearchDirection, SolveResult
from ..graph import BucketAlgorithmParams, ResourceGraph, Solver, _algorithm, _chosen_direction
from .pricer import Pricer, PricingRequest, PricingResult, PricingStageInfo, PricingStatus
from .types import FloatArray

# Algorithms whose max_iterations counts episodes, and must be finite.
_EPISODIC = (Algorithm.Tabu, Algorithm.DominanceTabu, Algorithm.DominanceImprovingTabu)

# Algorithms that search forward or backward, never bidirectional (ResourceGraph.solve).
_ONE_WAY = (Algorithm.Greedy, Algorithm.BoundGuidedGreedy, *_EPISODIC)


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


class StageFunction(Protocol):
    """A stage as a function of the user's: ``stage(graph, request)`` searches ``graph``
    as the :class:`StageRequest` asks, honoring every field, and returns a
    :class:`SolveResult`.

    Like any stage, it proves when the result it returns does (``SolveResult.proven``),
    which the engine sets: return a result for the graph as the pricer gave it.
    """

    def __call__(self, graph: ResourceGraph, request: StageRequest, /) -> SolveResult:
        """Searches ``graph`` as ``request`` asks."""
        ...


@dataclass(frozen=True)
class PricingStage:
    """One way of searching the pricing graph: an algorithm, with the arguments of
    :meth:`ResourceGraph.solve <rcspp.graph.ResourceGraph.solve>`.

    Args:
        algorithm: The algorithm, a name (``"simple"``, ``"greedy"``...) or an ``Algorithm``.
        params: Its :class:`AlgorithmParams` or :class:`BucketAlgorithmParams`; ``None``
            for the defaults. Read once, when the pricer is built: changing them afterwards
            changes nothing. The time limit of a pricing call caps ``params.timeout_s``.
            A tabu stage (``tabu``, ``dominance_tabu``, ``dominance_improving_tabu``) needs a
            finite ``max_iterations``, which the defaults are not.
        direction: ``"forward"``, ``"backward"`` or ``"bidirectional"``; ``None`` as in
            ``solve``.
    """

    algorithm: str | Algorithm = "simple"
    params: AlgorithmParams | BucketAlgorithmParams | None = None
    direction: str | SearchDirection | None = None


# Strings, so that the docs' mocked Algorithm is never put in a union.
_Stage: TypeAlias = "str | Algorithm | PricingStage | StageFunction"

#: The stages a :class:`GraphPricer` takes, one or a sequence of them. A stage is an algorithm
#: (its name or an ``Algorithm``), a :class:`PricingStage` or a :class:`StageFunction`.
Stages: TypeAlias = "_Stage | Sequence[_Stage]"


def _as_stages(stages: Stages | None, caller: str) -> tuple[PricingStage | StageFunction, ...]:
    """The stages as a tuple: a name or an ``Algorithm`` becomes a :class:`PricingStage`, one
    stage a tuple of one, ``None`` one ``simple`` stage."""
    if stages is None:
        return (PricingStage(),)

    # A string is a sequence too: of letters.
    given: list[object] = (
        list(stages) if isinstance(stages, Sequence) and not isinstance(stages, str) else [stages]
    )

    if not given:
        raise ValueError(f"{caller}: no stage")

    resolved: list[PricingStage | StageFunction] = []

    for stage in given:
        if isinstance(stage, (str, Algorithm)):
            resolved.append(PricingStage(stage))
        elif isinstance(stage, PricingStage) or callable(stage):
            resolved.append(cast(PricingStage | StageFunction, stage))
        else:
            raise TypeError(
                f"{caller}: a stage must be an algorithm's name, a PricingStage or a function, "
                f"got {type(stage).__name__}"
            )

    return tuple(resolved)


def _algorithm_search(solver: Solver, timeout_s: float) -> StageFunction:
    """The search of an algorithm stage: a solve of its solver, the stage's time limit
    ``timeout_s`` capped by the request's."""

    def search(graph: ResourceGraph, request: StageRequest) -> SolveResult:
        return cast(
            SolveResult,
            solver.solve(
                request.upper_bound,
                request.preprocess,
                request.cost_index,
                timeout_s=min(timeout_s, request.timeout_s),
            ),
        )

    return search


class GraphPricer(Pricer):
    """A pricer over a :class:`~rcspp.graph.ResourceGraph` whose arcs carry master rows.

    Each call writes the reduced costs into the graph (an arc's cost minus the duals of its
    rows, in the cost component ``cost_index``), then runs the stages from the first: it
    stops at the first stage that finds a path below the threshold, or whose search proves
    that none exists, or when the request's time is up. :attr:`last_stage_index` tells which
    stage the last call ended with.

    A stage proves that no path is cheaper than the best one it returned or, when it returned
    none, that none is below the threshold. It does when its search says so
    (``SolveResult.proven``), which the engine sets for every algorithm: a search is a proof
    when it finished and dropped no label that could hide a cheaper path. A heuristic is one
    only when it ran out of paths to try: a dive that tried every path is a proof, one cut
    short by its budget is not, and neither is a tabu search once it has made an arc tabu.

    A stage is a :class:`PricingStage`, an algorithm (its name or an ``Algorithm``) for one
    with the defaults, or a :class:`StageFunction` of the user's, e.g. several calls of
    ``solve``: ``stage(graph, request)`` searches ``graph`` as the :class:`StageRequest` asks,
    honoring every field, and returns a :class:`SolveResult`, whose ``proven`` is the stage's
    proof. Return a result for the graph as the pricer gave it: a search on a graph changed by
    the function proves nothing about the pricer's. To decide the proof yourself, write a
    :class:`Pricer` subclass: its :attr:`PricingResult.proven` is yours to set.

    Each algorithm stage keeps one :class:`~rcspp.graph.Solver` for the pricer's life, built
    with the pricer: a call reuses the labels of the calls before it instead of allocating them
    again. Between calls, a stage holds the labels of its largest search, whatever
    ``params.release_after_solve`` says; ``params.max_retained_labels`` bounds them (0 releases
    them after every call).

    The pricer keeps the graph alive; do not solve the graph elsewhere during a run.

    Args:
        graph: The pricing graph; its first resource is the real cost.
        stages: The stages, from the cheapest to the most exact: one stage, or a sequence of
            them (``["greedy", "simple"]``); one ``simple`` stage by default.
        cost_index: The cost component that holds the reduced costs: its index among the
            graph's ``real`` resources, 0 for the first.
        preprocess: Whether each search first reduces the graph, as
            :meth:`ResourceGraph.solve <rcspp.graph.ResourceGraph.solve>` does.

    Raises:
        TypeError: When ``graph`` is not a :class:`~rcspp.graph.ResourceGraph`, a stage is
            neither an algorithm, a :class:`PricingStage` nor callable, or ``cost_index`` is not
            an integer.
        ValueError: For a negative ``cost_index``, no stage, a stage whose algorithm or
            direction the graph refuses, or a ``tabu`` stage without a finite
            ``params.max_iterations``.
    """

    def __init__(
        self,
        graph: ResourceGraph,
        stages: Stages | None = None,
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

        resolved = _as_stages(stages, "GraphPricer")

        # The graph's internals are not annotated.
        self._internals = cast(Any, graph)

        # The registered resources are known once the graph is built.
        self._internals._flush()
        self._graph = graph
        self._cost_index = cost_index
        self._preprocess = preprocess
        self._stages = resolved
        self._searches = [self._resolved(stage) for stage in self._stages]
        self._last_stage_index: int | None = None

    @property
    def graph(self) -> ResourceGraph:
        """The pricing graph."""
        return self._graph

    @property
    def stages(self) -> tuple[PricingStage | StageFunction, ...]:
        """The stages, from the cheapest to the most exact; a name given for one is a
        :class:`PricingStage`."""
        return self._stages

    @property
    def last_stage_index(self) -> int | None:
        """The position of the stage the last call ended with; ``None`` before the first
        call."""
        return self._last_stage_index

    def price(self, duals: FloatArray, request: PricingRequest = PricingRequest()) -> PricingResult:
        """Prices the duals: one per master row.

        Args:
            duals: The duals, read-only.
            request: The threshold and the time limit.

        Returns:
            The paths below the threshold as columns, each with its original cost, rows and
            path. ``proven`` when the last stage's search is a proof, the status then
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

        # The call's time starts before the update, which goes over the whole graph: the stages
        # get only what it leaves.
        start = time.perf_counter()
        graph.update_reduced_costs(duals, self._cost_index)

        last = len(self._searches) - 1
        stage_infos: list[PricingStageInfo] = []
        index = 0

        # From the cheapest stage: the last one ends the call, as do columns, a proof or no
        # time left.
        while True:
            self._last_stage_index = index
            result = self._search(index, self._searches[index], request, start, stage_infos)
            out_of_time = time.perf_counter() - start >= request.timeout_s

            if index == last or len(result.columns) > 0 or result.proven or out_of_time:
                result.stages = tuple(stage_infos)
                return result

            index += 1

    def _search(
        self,
        index: int,
        search: StageFunction,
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
        is_function = not isinstance(self._stages[index], PricingStage)

        # A function stage may return anything, which would fail deep inside.
        if is_function and not isinstance(cast(object, searched), SolveResult):
            raise TypeError(
                f"GraphPricer: a stage returned {type(searched).__name__}, not a SolveResult"
            )

        result = _to_pricing_result(searched, request.reduced_cost_threshold)

        stage_infos.append(
            PricingStageInfo(
                stage=index,
                status=searched.status,
                number_of_columns_returned=len(result.columns),
                seconds=time.perf_counter() - stage_start,
                number_of_extended_labels=searched.number_of_extended_labels,
                bidirectional=searched.bidirectional,
            )
        )
        return result

    def _resolved(self, stage: PricingStage | StageFunction) -> StageFunction:
        """The stage as a search: the user's function, or its algorithm's (as
        ``ResourceGraph.solve`` resolves it)."""
        # The user's function, its answer checked by _search.
        if not isinstance(stage, PricingStage):
            return stage

        algorithm = _algorithm(stage.algorithm)
        params = stage.params if stage.params is not None else AlgorithmParams()

        # A bucket stage's resources are resolved against the graph's: its C++ params, a
        # bucket AlgorithmParams.
        if isinstance(params, BucketAlgorithmParams):
            params = cast(AlgorithmParams, params._to_cpp(self._internals._full_registration_order))

        # The tabu searches refuse the default number of iterations: they log an error and
        # search nothing, so the stage would hand every call over to the next one.
        if algorithm in _EPISODIC and params.max_iterations >= AlgorithmParams().max_iterations:
            raise ValueError(
                "GraphPricer: a tabu stage needs a finite params.max_iterations "
                f"({algorithm.name} refuses the default)"
            )

        # The engine refuses the pair at the first search: in a run, after the first LP solve.
        direction = _chosen_direction(params, stage.direction)

        if algorithm in _ONE_WAY and direction == SearchDirection.Bidirectional:
            raise ValueError(
                f"GraphPricer: {algorithm.name} cannot search bidirectional, only forward or "
                "backward"
            )

        # One solver for the pricer's life, which reads the params once, here: each call reuses
        # the labels of the calls before it, instead of a new algorithm allocating them again.
        solver: Solver = self._internals.solver(algorithm, params, direction)
        return _algorithm_search(solver, params.timeout_s)


def _to_pricing_result(searched: SolveResult, threshold: float) -> PricingResult:
    """Keeps the paths below the threshold, as arrays; proves when the search is a proof
    (``searched.proven``)."""
    return PricingResult(
        columns=searched.column_arrays(threshold),
        proven=searched.proven,
        status=PricingStatus.Optimal if searched.proven else PricingStatus.SolverLimit,
    )
