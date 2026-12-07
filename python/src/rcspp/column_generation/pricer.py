#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The pricer: what the loop asks of it and what it returns."""

import math
from abc import ABC, abstractmethod
from dataclasses import dataclass, field
from enum import Enum, auto

from .._core.graph import AlgorithmStatus, BidirectionalStats, ColumnArrays
from .types import FloatArray


class PricingStatus(Enum):
    """How a pricing call ended.

    A pricer proves that no improving column exists by answering ``Optimal`` or
    ``Infeasible`` (its search finished) or ``NotApplicable``. Any other answer proves
    nothing; a heuristic search, which may miss a column, never answers ``Optimal``. The
    loop adds the columns returned and solves the master again; when no pricer returns a
    column, the run is optimal only if every pricer proved it, and ends ``NotProven``
    otherwise (``TimeLimit`` when its time is up). A pricer that stopped before the end of
    its search answers ``SolverLimit``, never ``Optimal``.
    """

    #: The search finished: no column better than those returned exists.
    Optimal = auto()
    #: The search stopped early, on a time, label or solution limit.
    SolverLimit = auto()
    #: The pricing problem has no path at all, so no column of any cost.
    Infeasible = auto()
    #: Nothing to price in this state, so no improving column either.
    NotApplicable = auto()
    #: Anything else; proves nothing.
    Unknown = auto()


@dataclass(frozen=True, kw_only=True)
class PricingRequest:
    """What the loop asks of one pricing call."""

    #: Return only columns whose reduced cost (without the convexity dual) is below this value.
    reduced_cost_threshold: float = 0.0
    timeout_s: float = math.inf
    #: Whether the run reads :attr:`PricingResult.search_details`; a pricer may skip them
    #: otherwise.
    search_details: bool = False


@dataclass(frozen=True, kw_only=True)
class PricingStageInfo:
    """What one stage of a pricing call did, in :attr:`PricingResult.search_details`."""

    #: The stage's position in the pricer's stages, from 0.
    stage: int
    #: How the stage's search ended.
    status: AlgorithmStatus
    #: Columns the stage returned (below the threshold).
    new_columns: int
    #: Time of the stage's search, in seconds.
    seconds: float
    #: Labels the search extended (:attr:`SolveResult.extended_labels`); ``None`` when the
    #: run does not collect it.
    extended_labels: int | None = None
    #: A bidirectional search's half-way point and join; ``None`` from another search, or when
    #: the run does not collect it.
    bidirectional: BidirectionalStats | None = None


def _no_columns() -> ColumnArrays:
    """An empty :class:`ColumnArrays`."""
    return ColumnArrays([], [], [0], [], [])


@dataclass(eq=False, kw_only=True)
class PricingResult:
    """What one pricing call returns."""

    #: The new columns: a graph search's ``SolveResult.column_arrays(threshold)``, or a
    #: :class:`ColumnArrays` built from numpy arrays.
    columns: ColumnArrays = field(default_factory=_no_columns)
    #: Optimal, Infeasible or NotApplicable proves that no improving column exists.
    status: PricingStatus = PricingStatus.Unknown
    #: The stages the call ran, in order, the last one the stage it ended with; filled when
    #: :attr:`PricingRequest.search_details` asks for it, and empty from a pricer without
    #: stages.
    search_details: tuple[PricingStageInfo, ...] = ()


class Pricer(ABC):
    """Finds columns with a negative reduced cost for one block of the master.

    Subclass it to price in Python: implement :meth:`price`, returning a
    :class:`PricingResult`.
    """

    @abstractmethod
    def price(self, duals: FloatArray, request: PricingRequest = PricingRequest()) -> PricingResult:
        """Prices the master's duals: one per master row, normalized as a
        :class:`~rcspp.column_generation.MasterSolver` gives them.

        Args:
            duals: The duals.
            request: The threshold and the time limit.

        Returns:
            The columns found, the status and a bound.
        """
