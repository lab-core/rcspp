#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The pricer: what the loop asks of it and what it returns."""

from __future__ import annotations

import math
from abc import ABC, abstractmethod
from dataclasses import dataclass, field
from enum import Enum, auto

from .._core.graph import AlgorithmStatus, BidirectionalStats, ColumnArrays
from .types import FloatArray


class PricingStatus(Enum):
    """How a pricing call ended, for the statistics.

    Whether the call is a proof is :attr:`PricingResult.proven`, the only one of the two the
    loop reads.
    """

    #: The search is a proof, as :attr:`PricingResult.proven` defines it.
    Optimal = auto()
    #: The search is not a proof. It stopped early, on a time, label or solution limit, or
    #: finished but may have missed a cheaper path, as a tabu search can.
    SolverLimit = auto()
    #: The pricing problem has no path at all, so no column of any cost.
    Infeasible = auto()
    #: Nothing to price in this state, so no improving column either.
    NotApplicable = auto()
    #: Anything else, or not given.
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
    number_of_columns_returned: int
    #: Time of the stage, in seconds. It is its search and the extraction of its columns.
    seconds: float
    #: Labels the search extended (:attr:`SolveResult.number_of_extended_labels`); ``None`` from a
    #: pricer that does not count them.
    number_of_extended_labels: int | None = None
    #: A bidirectional search's half-way point and join; ``None`` from another search.
    bidirectional: BidirectionalStats | None = None


def _no_columns() -> ColumnArrays:
    """An empty :class:`ColumnArrays`."""
    return ColumnArrays([], [], [0], [], [])


@dataclass(eq=False, kw_only=True)
class PricingResult:
    """What one pricing call returns."""

    #: The new columns, from a graph search's ``SolveResult.column_arrays(threshold)`` or as a
    #: :class:`ColumnArrays` built from numpy arrays.
    columns: ColumnArrays = field(default_factory=_no_columns)
    #: Whether the call is a proof that no column has a lower reduced cost than the best one
    #: returned or, when none is returned, that none is below the request's threshold. It does
    #: not say that every column below the threshold is returned, since a search drops the paths
    #: that others dominate.
    #:
    #: ``None`` (the default) for the columns' own flag, ``columns.proven``, which a graph
    #: search's ``column_arrays`` sets from the search. Set it to give the proof a rule of
    #: your own without building the columns again. A
    #: :class:`~rcspp.column_generation.GraphPricer` sets it from its last search's
    #: ``SolveResult.proven``.
    #:
    #: The loop reads it when no column is added at the LP's duals: the run is then optimal only
    #: if every pricer's call is a proof, and ends ``NotProven`` otherwise (``TimeLimit`` when its
    #: time is up). A proof at stabilized duals (:attr:`ColumnGenerationParams.stabilization`) is
    #: about those duals, not the LP's: it never makes the run optimal.
    proven: bool | None = None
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
            The columns found, whether the call is a proof (:attr:`PricingResult.proven`), the
            status and the stages run.
        """
