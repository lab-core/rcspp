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
    """How a pricing call ended, for the statistics: :attr:`PricingResult.proved`, not
    the status, says whether the call proved that no improving column exists."""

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
    #: Wall-clock limit in seconds of the whole call, its own preparation included.
    timeout_s: float = math.inf


@dataclass(frozen=True, kw_only=True)
class PricingStageInfo:
    """What one stage of a pricing call did, in :attr:`PricingResult.stages`."""

    #: The stage's position in the pricer's stages, from 0.
    stage: int
    #: How the stage's search ended.
    status: AlgorithmStatus
    #: Columns the stage returned (below the threshold).
    new_columns: int
    #: Time of the stage's search, in seconds.
    seconds: float
    #: Labels the search extended (:attr:`SolveResult.extended_labels`); ``None`` from a
    #: pricer that does not count them.
    extended_labels: int | None = None
    #: A bidirectional search's half-way point and join; ``None`` from another search.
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
    #: Whether no column below the request's threshold exists beyond those returned. The
    #: loop adds the columns and solves the master again; when no column is added at the
    #: LP's duals, the run is optimal only if every pricer proved it, and ends ``NotProven``
    #: otherwise (``TimeLimit`` when its time is up). A proof at stabilized duals
    #: (:attr:`ColumnGenerationParams.stabilization`) is about those duals, not the LP's: it
    #: never makes the run optimal. A :class:`~rcspp.column_generation.GraphPricer` stage
    #: proves when its search's ``SolveResult.proven`` does. Only this field counts:
    #: the ``proven`` of a :class:`ColumnArrays` is information, which the loop never reads.
    proved: bool = False
    #: How the call ended, for the statistics.
    status: PricingStatus = PricingStatus.Unknown
    #: The stages the call ran, in order, the last one the stage it ended with; empty from a
    #: pricer without stages.
    stages: tuple[PricingStageInfo, ...] = ()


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
            duals: The duals, read-only: copy them to change them.
            request: The threshold and the time limit.

        Returns:
            The columns found, whether no other column below the threshold exists
            (:attr:`PricingResult.proved`), the status and the stages run.
        """
