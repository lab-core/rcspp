#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Checks on a pricing schedule for one pricer, across its elements: whether a run
surely ends proven, and what looks like a mistake.

Each element checks its own arguments when built; these checks read the whole tree with the
pricer it runs for. They run once, when :class:`~rcspp.column_generation.ColumnGeneration` is
built: it warns on what they find, and :func:`~rcspp.column_generation.explain` gives their
answers. The loop still decides every proof, iteration by iteration.
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from enum import Enum, auto

from .graph_pricer import GraphPricer, search_is_exact
from .pricer import Pricer
from .pricing_rules import FoundColumns, WaitForAll
from .pricing_schedule import (
    PricingDelegate,
    PricingElement,
    PricingSearch,
    PricingSequence,
    child_path,
    element_name,
)


class Exactness(Enum):
    """Whether a pricer's schedule surely proves, when no improving column is left, that
    none is.

    The run's own time and iteration limits are not counted: they end the run with
    statuses of their own.
    """

    #: An exact search that nothing can cut always runs when nothing is found.
    Guaranteed = auto()
    #: The run may end ``NotProven``: e.g. heuristic searches only, or a seconds limit on
    #: the exact one. Legitimate (a heuristic run), so only warned about.
    NotGuaranteed = auto()
    #: It depends on code the checks cannot read: a pricer or a stop rule of one's own.
    Unknown = auto()


class PricingScheduleWarning(UserWarning):
    """What the checks on a pricing schedule found when the loop was built."""


@dataclass(frozen=True)
class ScheduleNote:
    """One finding, on the element at ``path`` (``"sequence[1].search"``)."""

    path: str
    message: str

    def __str__(self) -> str:
        return f"{self.path}: {self.message}"


@dataclass(frozen=True, kw_only=True)
class PricingScheduleReport:
    """What the checks found on one pricer's schedule."""

    #: The pricer's position in the master.
    pricer: int
    exactness: Exactness
    #: Why it is not guaranteed; empty when it is.
    reasons: tuple[ScheduleNote, ...] = ()
    #: What looks like a mistake, though the schedule runs.
    warnings: tuple[ScheduleNote, ...] = ()


def check_schedule(schedule: PricingElement, pricer: Pricer, index: int) -> PricingScheduleReport:
    """The checks on ``schedule`` run for ``pricer``, the master's pricer ``index``."""
    root = element_name(schedule)
    exactness, reasons = _exactness(schedule, pricer, root, capped=False)
    warnings = _warnings(schedule, root, math.inf)

    if isinstance(pricer, GraphPricer) and not _has_delegate(schedule):
        if pricer.stages != (PricingSearch(),):
            warnings.append(
                ScheduleNote(
                    root,
                    "the graph pricer's own stages never run: the schedule has no "
                    "PricingDelegate, which runs them",
                )
            )

    return PricingScheduleReport(
        pricer=index, exactness=exactness, reasons=tuple(reasons), warnings=tuple(warnings)
    )


def _exactness(
    element: PricingElement, pricer: Pricer, path: str, capped: bool
) -> tuple[Exactness, list[ScheduleNote]]:
    """Whether ``element`` surely proves, and why not; ``capped`` when an ancestor has a
    finite seconds limit."""
    capped = capped or element.limits.seconds < math.inf

    if isinstance(element, PricingSearch):
        return _search_exactness(element, path, capped)

    if isinstance(element, PricingDelegate):
        if not isinstance(pricer, GraphPricer):
            return Exactness.Unknown, [
                ScheduleNote(path, "a pricer of one's own: whether it proves is its own")
            ]

        # The graph pricer's own call runs its stages as a sequence.
        answers = [
            _search_exactness(stage, f"{path}.stages[{index}]", capped)
            for index, stage in enumerate(pricer.stages)
        ]
        return _any_proves(answers)

    if isinstance(element, PricingSequence):
        answers = [
            _exactness(child, pricer, child_path(path, index, child), capped)
            for index, child in enumerate(element.children)
        ]

        # Nothing found: a built-in stop rule lets every child run.
        if not isinstance(element.stop, FoundColumns | WaitForAll):
            reached = [answers[0]]
            reached += [
                (
                    (
                        Exactness.Unknown,
                        [ScheduleNote(path, "a stop rule of one's own may skip it")],
                    )
                    if exactness == Exactness.Guaranteed
                    else (exactness, reasons)
                )
                for exactness, reasons in answers[1:]
            ]
            answers = reached

        return _any_proves(answers)

    return Exactness.Unknown, [ScheduleNote(path, f"an element of one's own: {type(element)}")]


def _search_exactness(
    leaf: PricingSearch, path: str, capped: bool
) -> tuple[Exactness, list[ScheduleNote]]:
    if not search_is_exact(leaf):
        return Exactness.NotGuaranteed, [ScheduleNote(path, "a heuristic search never proves")]

    if capped or leaf.limits.seconds < math.inf:
        return Exactness.NotGuaranteed, [
            ScheduleNote(
                path, "an exact search that a seconds limit (its own or a parent's) can cut"
            )
        ]

    return Exactness.Guaranteed, []


def _any_proves(
    answers: list[tuple[Exactness, list[ScheduleNote]]],
) -> tuple[Exactness, list[ScheduleNote]]:
    """Children run one after another while nothing is found: one that surely proves is
    enough."""
    if any(exactness == Exactness.Guaranteed for exactness, _ in answers):
        return Exactness.Guaranteed, []

    reasons = [reason for _, notes in answers for reason in notes]

    if any(exactness == Exactness.Unknown for exactness, _ in answers):
        return Exactness.Unknown, reasons

    return Exactness.NotGuaranteed, reasons


def _warnings(element: PricingElement, path: str, parent_seconds: float) -> list[ScheduleNote]:
    """What looks like a mistake under ``element``, whose parent has
    ``parent_seconds``."""
    found: list[ScheduleNote] = []
    seconds = element.limits.seconds

    if parent_seconds < seconds < math.inf:
        found.append(
            ScheduleNote(
                path,
                f"its seconds limit, {seconds}, is above its parent's, {parent_seconds}: "
                "the parent's caps it",
            )
        )

    if isinstance(element, PricingSequence) and len(element.children) == 1:
        found.append(ScheduleNote(path, "a sequence of one child runs as the child alone"))

    for index, child in enumerate(element.children):
        found += _warnings(child, child_path(path, index, child), min(seconds, parent_seconds))

    return found


def _has_delegate(element: PricingElement) -> bool:
    return isinstance(element, PricingDelegate) or any(map(_has_delegate, element.children))
