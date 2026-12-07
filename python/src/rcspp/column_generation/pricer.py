#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The pricer: what the loop asks of it and what it returns."""

import math
from abc import ABC, abstractmethod
from dataclasses import dataclass, field
from enum import Enum, auto

from .._core.graph import AlgorithmStatus, BidirectionalStats, ColumnArrays, Solution
from .types import FloatArray


class PricingStatus(Enum):
    """How a pricing call ended.

    A pricer proves that no improving column exists with an exact stage
    (:attr:`PricingResult.exact_stage`) that ended ``Optimal`` or ``Infeasible``, or with
    ``NotApplicable``. Any other answer, from a heuristic stage or a search that stopped
    early, proves nothing. The loop adds the columns returned and solves the master again;
    when no pricer returns a column, the run is optimal only if every pricer proved it, and
    ends ``NotProven`` otherwise (``TimeLimit`` when its time is up). A pricer that stopped
    before the end of its search answers ``SolverLimit``, never ``Optimal``.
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


@dataclass(eq=False, kw_only=True)
class PricingResult:
    """What one pricing call returns."""

    #: The new columns; each ``Solution.column`` holds its cost and rows. Empty when
    #: :attr:`column_arrays` holds them.
    columns: list[Solution] = field(default_factory=list[Solution])
    #: The new columns as arrays, from :meth:`SolveResult.column_arrays`: a graph pricer's
    #: answer, with no Python object per column. ``None`` when :attr:`columns` holds them.
    column_arrays: ColumnArrays | None = None
    status: PricingStatus = PricingStatus.Unknown
    #: A lower bound on the best reduced cost of any of its columns, without the convexity dual
    #: (``-inf`` when unknown). It must hold whatever the status: the loop builds the
    #: Lagrangian bound (:attr:`IterationInfo.lower_bound`) from it.
    min_reduced_cost_bound: float = -math.inf
    #: Only an exact call that is Optimal or Infeasible, or a call answering NotApplicable,
    #: proves that no improving column exists.
    exact_stage: bool = False
    #: The stages the call ran, in order, the last one the stage it ended with; filled when
    #: :attr:`PricingRequest.search_details` asks for it, and empty from a pricer without
    #: stages.
    search_details: tuple[PricingStageInfo, ...] = ()
    #: Time of the engine's own searches in the call, in seconds, every stage's added up: the
    #: search alone, not the reading of its paths into columns. 0 from a pricer that does not
    #: measure it.
    search_seconds: float = 0.0

    def number_of_columns(self) -> int:
        """How many columns the call returned."""
        if self.column_arrays is not None:
            return len(self.column_arrays)

        return len(self.columns)

    def best_column_reduced_cost(self) -> float | None:
        """The lowest reduced cost of the columns returned, without the convexity dual;
        ``None`` without a column."""
        if self.number_of_columns() == 0:
            return None

        if self.column_arrays is not None:
            return float(self.column_arrays.reduced_costs.min())

        return min(column.cost for column in self.columns)


@dataclass(frozen=True, kw_only=True)
class PricingChanges:
    """What changed in the pricing problem since the last call, passed to
    :meth:`Pricer.update`.

    The loop never sends it: the duals reach the pricer through :meth:`Pricer.price`. It is
    for the code that changes a pricer's problem between calls, e.g. a branching rule that
    removes arcs, so that a pricer can refresh what it caches.
    """

    #: Arc costs changed.
    costs: bool = False
    #: Resource bounds changed.
    bounds: bool = False
    #: Nodes or arcs were added or removed.
    structure: bool = False


class Pricer(ABC):
    """Finds columns with a negative reduced cost for one block of the master.

    Subclass it to price in Python: implement :meth:`price`, returning a
    :class:`PricingResult`; :meth:`update` and :meth:`cost_scale` are optional.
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

    def update(self, changes: PricingChanges) -> None:
        """Tells the pricer its problem changed, so it can refresh cached state."""

    def cost_scale(self) -> float:
        """The typical magnitude of the costs its columns are made of, the scale of
        automatic artificial costs and relative tolerances (1 by default)."""
        return 1.0
