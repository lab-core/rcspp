#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The rules a pricing schedule's elements take: when to stop running children, and
which columns go up.

A rule is a small frozen object passed to an element, not a subclass of the element: stopping
and merging vary on their own, and each rule has a name and numbers that a file or a tuner can
set. A rule of one's own subclasses :class:`StopRule` or :class:`MergeRule`.
"""

from abc import ABC, abstractmethod
from collections.abc import Sequence
from dataclasses import dataclass

from .._core.graph import Solution
from .pricer import PricingResult

#: The columns of each child, in the children's order.
ChildColumns = tuple[tuple[Solution, ...], ...]


class StopRule(ABC):
    """Asked after each child of an element ends: whether to stop running the others."""

    @abstractmethod
    def stops(self, outcomes: Sequence[PricingResult]) -> bool:
        """Whether the children not run yet are skipped.

        Args:
            outcomes: What the children run so far returned, in order.

        Returns:
            ``True`` to stop.
        """


class MergeRule(ABC):
    """Asked once an element's children ended: which of their columns go up."""

    @abstractmethod
    def merge(self, columns: ChildColumns) -> ChildColumns:
        """The columns kept, still grouped by child.

        Args:
            columns: Each child's columns, in the children's order.

        Returns:
            The columns kept, one group per child, in the same order.
        """


def _positive_integer(value: object, rule: str, name: str) -> None:
    """Refuses anything but an integer of at least 1 (a bool is not one)."""
    if isinstance(value, bool) or not isinstance(value, int):
        raise TypeError(f"{rule}: {name} must be an integer")

    if value < 1:
        raise ValueError(f"{rule}: {name} must be at least 1, got {value}")


@dataclass(frozen=True)
class FoundColumns(StopRule):
    """Stops once ``children`` children returned columns; ``FoundColumns()`` stops at
    the first.

    Args:
        children: How many children must have returned columns.

    Raises:
        TypeError: When ``children`` is not an integer.
        ValueError: When ``children`` is below 1.
    """

    children: int = 1

    def __post_init__(self) -> None:
        _positive_integer(self.children, "FoundColumns", "children")

    def stops(self, outcomes: Sequence[PricingResult]) -> bool:
        return sum(1 for outcome in outcomes if outcome.columns) >= self.children


@dataclass(frozen=True)
class WaitForAll(StopRule):
    """Never stops: every child runs."""

    def stops(self, outcomes: Sequence[PricingResult]) -> bool:
        return False


@dataclass(frozen=True)
class KeepAll(MergeRule):
    """Keeps every column."""

    def merge(self, columns: ChildColumns) -> ChildColumns:
        return columns


@dataclass(frozen=True)
class Deduplicated(MergeRule):
    """Keeps one column per path: a column whose nodes, in order, are those of a column before
    it (in the same child or an earlier one) is dropped. A column without a path (e.g. from a
    pricer of one's own) is always kept."""

    def merge(self, columns: ChildColumns) -> ChildColumns:
        seen: set[tuple[int, ...]] = set()
        kept: list[tuple[Solution, ...]] = []

        for group in columns:
            unique: list[Solution] = []

            for column in group:
                nodes = tuple(column.path_node_ids)

                if nodes:
                    if nodes in seen:
                        continue

                    seen.add(nodes)

                unique.append(column)

            kept.append(tuple(unique))

        return tuple(kept)
