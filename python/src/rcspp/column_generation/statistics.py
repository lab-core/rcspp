#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""What a column generation run measures and what its hook sees."""

from dataclasses import dataclass

from .pricer import PricingStageInfo, PricingStatus
from .types import FloatArray


@dataclass(frozen=True, eq=False, kw_only=True)
class Statistics:
    """Counters and times of one run."""

    #: Columns added by the pricers during the run.
    generated_columns: int
    #: Wall-clock time of the loop, in seconds, without the integer solve
    #: (:attr:`integer_seconds`). What the master, the column adds and the search leave is the
    #: loop's own work, the pricers' own work around their searches, the ``on_iteration`` hook
    #: and the log.
    total_seconds: float
    #: Time in the master solver's LP solves during the loop, in seconds: the solves, and the
    #: objective and the duals read after each. Not the columns added
    #: (:attr:`column_add_seconds`).
    master_seconds: float
    #: Time in the master solver adding the columns, in seconds.
    column_add_seconds: float
    #: Time in the pricers' calls, in seconds.
    pricing_seconds: float
    #: Time of the pricers' searches, in seconds: the sum of their stages' time
    #: (:attr:`PricingStageInfo.seconds`), part of :attr:`pricing_seconds`. A pricer without
    #: stages adds nothing to it.
    search_seconds: float
    #: Time of the integer solve (``run(solve_integer=True)``) and of its objective read, in
    #: seconds; 0 without it.
    integer_seconds: float = 0.0


@dataclass(frozen=True, eq=False, kw_only=True)
class PricerInfo:
    """What one pricer did at one iteration, measured by the loop around its call."""

    #: How its call ended.
    status: PricingStatus
    #: Whether its call proved that no column below its threshold exists beyond those it
    #: returned (:attr:`PricingResult.proved`).
    proved: bool
    #: Columns it returned.
    new_columns: int
    #: The most negative reduced cost of the columns it returned, its convexity dual included;
    #: ``None`` when it returned none.
    min_reduced_cost: float | None
    #: Time of its call, in seconds.
    seconds: float
    #: The stages it ran (:attr:`PricingResult.stages`); empty from a pricer without stages.
    stages: tuple[PricingStageInfo, ...] = ()


@dataclass(frozen=True, eq=False, kw_only=True)
class IterationInfo:
    """What the iteration hook and the log see; built only for them."""

    #: Iteration number, from 1.
    iteration: int
    #: Value of the master LP at this iteration.
    objective: float
    #: Columns the pricers added at this iteration.
    new_columns: int
    #: Columns the loop generated so far, this iteration's included.
    total_columns: int
    #: Time since the run started, in seconds.
    elapsed_seconds: float
    #: Time in the master solver's LP solve at this iteration, in seconds: the solve, and
    #: the objective and the duals read.
    master_seconds: float
    #: Time in the master solver adding the columns after pricing, in seconds.
    column_add_seconds: float
    #: Time of this iteration's pricer calls, in seconds.
    pricing_seconds: float
    #: One entry per pricer, in the order they were added.
    pricers: tuple[PricerInfo, ...]
    #: The LP's duals, one per row, as the pricers received them (a copy).
    duals: FloatArray
