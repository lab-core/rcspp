#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""A pricing schedule: how one pricer's pricing call is run, as a tree of elements.

The leaves search: a :class:`~rcspp.column_generation.PricingSearch` runs an algorithm on a
graph pricer's graph, a :class:`PricingDelegate` calls the pricer's own
:meth:`~rcspp.column_generation.Pricer.price`. The other elements run their children: a
:class:`PricingSequence` one after another. Every element takes :class:`PricingLimits`, capped
by what its parent has left.

A schedule is a frozen description: built once, it runs on every call and every pricer it is
given to, and what a run keeps between calls lives outside it. Each element checks its own
arguments when built, so that a schedule read from a file fails while it is read.
"""

from __future__ import annotations

import math
import numbers
from abc import ABC, abstractmethod
from collections.abc import Callable, Sequence
from dataclasses import dataclass, field
from typing import TypeAlias, cast

from .._core.graph import Algorithm, AlgorithmParams, SearchDirection, SolveResult
from ..graph import _algorithm  # pyright: ignore[reportPrivateUsage]
from ..graph import ALGORITHMS, BucketAlgorithmParams, ResourceGraph
from .pricing_rules import FoundColumns, KeepAll, MergeRule, StopRule


class PricingElement(ABC):
    """An element of a pricing schedule: a leaf that searches, or an element that runs its
    children."""

    __slots__ = ()

    @property
    @abstractmethod
    def children(self) -> tuple[PricingElement, ...]:
        """The elements it runs, in order; none for a leaf."""

    @property
    @abstractmethod
    def limits(self) -> PricingLimits:
        """Its own limits; its parent's remainder caps them."""


@dataclass(frozen=True, kw_only=True)
class PricingLimits:
    """Limits on an element's work in one pricing call. Each is capped by what the
    element's parent has left when it starts.

    Args:
        seconds: Wall-clock seconds.
        columns: The most columns a search returns; ``None`` for no limit. Only searches and
            delegates take it: an element with children keeps fewer columns through its
            merge rules.

    Raises:
        TypeError: When ``seconds`` is not a number or ``columns`` not an integer.
        ValueError: When ``seconds`` is negative or NaN, or ``columns`` below 1.
    """

    seconds: float = math.inf
    columns: int | None = None

    def __post_init__(self) -> None:
        # Checked at run time: a file or a tuner never meets the type checker.
        seconds = cast(object, self.seconds)

        if isinstance(seconds, bool) or not isinstance(seconds, numbers.Real):
            raise TypeError("PricingLimits: seconds must be a number")

        # NaN is not at least 0 either.
        if not float(seconds) >= 0.0:
            raise ValueError(f"PricingLimits: seconds must be at least 0, got {seconds}")

        columns = cast(object, self.columns)

        if columns is None:
            return

        if isinstance(columns, bool) or not isinstance(columns, int):
            raise TypeError("PricingLimits: columns must be an integer or None")

        if columns < 1:
            raise ValueError(f"PricingLimits: columns must be at least 1, got {columns}")


def checked_limits(limits: object, element: str) -> PricingLimits:
    """Refuses limits that are not :class:`PricingLimits`."""
    if not isinstance(limits, PricingLimits):
        raise TypeError(f"{element}: limits must be PricingLimits")

    return limits


@dataclass(frozen=True, kw_only=True)
class PricingDelegate(PricingElement):
    """A leaf that calls the pricer's own :meth:`~rcspp.column_generation.Pricer.price`:
    a pricer of one's own, or a graph pricer with its own stages. The default schedule
    is this leaf alone.

    Args:
        limits: Its limits; ``columns`` is passed to the pricer, which honors it if it can.

    Raises:
        TypeError: When ``limits`` is not :class:`PricingLimits`.
    """

    limits: PricingLimits = PricingLimits()  # pyright: ignore[reportIncompatibleMethodOverride]

    def __post_init__(self) -> None:
        checked_limits(self.limits, "PricingDelegate")

    @property
    def children(self) -> tuple[PricingElement, ...]:
        return ()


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
    #: The most paths to return; ``None`` for no limit.
    max_columns: int | None = None


#: A stage's own search: ``search(graph, request)`` searches ``graph`` as ``request`` asks.
SearchFunction: TypeAlias = Callable[[ResourceGraph, StageRequest], SolveResult]


@dataclass(frozen=True)
class PricingSearch(PricingElement):
    """One way of searching the pricing graph: an algorithm, with the arguments of
    :meth:`ResourceGraph.solve <rcspp.graph.ResourceGraph.solve>`, or the user's own search.

    It is a graph pricer's stage, and a leaf of a pricing schedule.

    Args:
        algorithm: The algorithm, a name (``"simple"``, ``"greedy"``...) or an ``Algorithm``.
        params: Its :class:`AlgorithmParams` or :class:`BucketAlgorithmParams`; ``None``
            for the defaults. Copied when the pricer is built: changing them afterwards
            changes nothing. The time limit of a pricing call caps ``params.timeout_s``.
            A tabu stage (``tabu``, ``dominance_tabu``, ``dominance_improving_tabu``) needs a
            finite ``max_iterations``, which the defaults are not.
        direction: ``"forward"``, ``"backward"`` or ``"bidirectional"``; ``None`` as in
            ``solve``.
        exact: Whether a search that is a proof (``SolveResult.proven``) proves that no
            better path exists. ``None`` takes it from the algorithm: the dives (``greedy``,
            ``bound_guided_greedy``, ``dominance_dive``) and the tabu searches (``tabu``,
            ``dominance_tabu``, ``dominance_improving_tabu``) are heuristics, the others
            exact. Only an exact stage whose search is a proof and finds nothing lets the
            loop stop with a proof.
        search: The user's own search, run instead of an algorithm, e.g. several calls of
            ``solve``: ``search(graph, request)`` returns a :class:`SolveResult`, whose
            ``proven`` says whether it is a proof, and must honor every field of the
            :class:`StageRequest`. It needs ``exact``, and takes no
            other ``algorithm`` than the default, no ``params`` and no ``direction``.
        limits: Its limits in a pricing schedule (keyword only), capped by its parent's
            remainder; ``columns`` caps the paths the search returns.

    Raises:
        TypeError: When ``search`` is not callable, or ``limits`` not
            :class:`PricingLimits`.
        ValueError: When ``search`` is given without ``exact``, or with an algorithm,
            ``params`` or ``direction``.
    """

    algorithm: str | Algorithm = "simple"
    params: AlgorithmParams | BucketAlgorithmParams | None = None
    direction: str | SearchDirection | None = None
    exact: bool | None = None
    search: SearchFunction | None = None
    limits: PricingLimits = field(  # pyright: ignore[reportIncompatibleMethodOverride]
        default=PricingLimits(), kw_only=True
    )

    def __post_init__(self) -> None:
        checked_limits(self.limits, "PricingSearch")

        if self.search is None:
            return

        if not callable(self.search):
            raise TypeError("PricingSearch: the search must be callable")

        if self.exact is None:
            raise ValueError("PricingSearch: a stage with its own search must say if it is exact")

        if self.algorithm != "simple" or self.params is not None or self.direction is not None:
            raise ValueError(
                "PricingSearch: a stage with its own search takes no algorithm, params or direction"
            )

    @property
    def children(self) -> tuple[PricingElement, ...]:
        return ()


class PricingSequence(PricingElement):
    """Runs its children one after another, on the same duals.

    After each child, the sequence stops when the child proved that no improving column
    exists, when its time is up, or when ``stop`` says so; otherwise the next child runs.
    The default, ``FoundColumns()``, stops at the first child that returns columns: a graph
    pricer's stages, from the cheapest to the most exact. The columns of the children run go
    through ``merge``, each rule in order.

    Args:
        first: The first child.
        *rest: The other children, in order.
        stop: When to skip the children not run yet.
        merge: The merge rules, applied in order; at least one.
        limits: Its limits, shared by its children as they run; no ``columns``.

    Raises:
        TypeError: When a child is not a :class:`PricingElement`, ``stop`` not a
            :class:`StopRule`, a merge rule not a :class:`MergeRule`, or ``limits`` not
            :class:`PricingLimits`.
        ValueError: When ``merge`` is empty, or ``limits`` has ``columns``.
    """

    __slots__ = ("_children", "_stop", "_merge", "_limits")

    def __init__(
        self,
        first: PricingElement,
        /,
        *rest: PricingElement,
        stop: StopRule = FoundColumns(),
        merge: Sequence[MergeRule] = (KeepAll(),),
        limits: PricingLimits = PricingLimits(),
    ) -> None:
        children = cast(tuple[object, ...], (first, *rest))

        if not all(isinstance(child, PricingElement) for child in children):
            raise TypeError("PricingSequence: children must be pricing elements")

        if not isinstance(stop, StopRule):  # pyright: ignore[reportUnnecessaryIsInstance]
            raise TypeError("PricingSequence: stop must be a StopRule")

        # A string is a sequence too, and would fail on its first letter.
        if isinstance(merge, str) or not isinstance(  # pyright: ignore[reportUnnecessaryIsInstance]
            merge, Sequence
        ):
            raise TypeError("PricingSequence: merge must be a sequence of MergeRule")

        rules = cast(tuple[object, ...], tuple(merge))

        if not rules:
            raise ValueError("PricingSequence: merge needs a rule (KeepAll() keeps every column)")

        if not all(isinstance(rule, MergeRule) for rule in rules):
            raise TypeError("PricingSequence: merge must be a sequence of MergeRule")

        checked_limits(limits, "PricingSequence")

        if limits.columns is not None:
            raise ValueError(
                "PricingSequence: only a search or a delegate takes a columns limit "
                "(a merge rule keeps fewer columns)"
            )

        self._children = cast(tuple[PricingElement, ...], children)
        self._stop = stop
        self._merge = cast(tuple[MergeRule, ...], rules)
        self._limits = limits

    @property
    def children(self) -> tuple[PricingElement, ...]:
        return self._children

    @property
    def stop(self) -> StopRule:
        """When to skip the children not run yet."""
        return self._stop

    @property
    def merge(self) -> tuple[MergeRule, ...]:
        """The merge rules, applied in order."""
        return self._merge

    @property
    def limits(self) -> PricingLimits:
        return self._limits

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, PricingSequence):
            return NotImplemented

        return self._key() == other._key()

    def __hash__(self) -> int:
        return hash(self._key())

    def __repr__(self) -> str:
        children = ", ".join(repr(child) for child in self._children)
        return (
            f"PricingSequence({children}, stop={self._stop!r}, merge={list(self._merge)!r}, "
            f"limits={self._limits!r})"
        )

    def _key(self) -> tuple[object, ...]:
        return (self._children, self._stop, self._merge, self._limits)


def element_name(element: PricingElement) -> str:
    """An element's name in a path: its kind, the class without ``Pricing``, in lower
    case (``"search"``, ``"sequence"``)."""
    return type(element).__name__.removeprefix("Pricing").lower()


def child_path(parent: str, index: int, child: PricingElement) -> str:
    """The path of a parent's child: ``"sequence[1].search"``."""
    return f"{parent}[{index}].{element_name(child)}"


def algorithm_name(algorithm: str | Algorithm) -> str:
    """The name of an algorithm given by name or as an ``Algorithm``."""
    if isinstance(algorithm, str):
        return algorithm

    return next(name for name in ALGORITHMS if _algorithm(name) == algorithm)
