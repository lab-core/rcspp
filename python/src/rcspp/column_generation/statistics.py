#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""What a column generation run measures and what its hook sees."""

from __future__ import annotations

from dataclasses import dataclass

from .pricer import PricingStageInfo, PricingStatus
from .types import FloatArray


@dataclass(frozen=True, eq=False, kw_only=True)
class Statistics:
    """Counters and times of one run."""

    #: Columns added by the pricers during the run.
    number_of_generated_columns: int
    #: Rounds of pricing at stabilized duals that added no column
    #: (:attr:`ColumnGenerationParams.stabilization`), over the whole run.
    number_of_mispricings: int = 0
    #: Wall-clock time of the loop, in seconds, without the final MIP
    #: (:attr:`final_mip_seconds`). What the master, the column adds and the search leave is the
    #: loop's own work, the pricers' own work around their searches, the ``on_iteration`` hook,
    #: the stabilization and the log.
    total_seconds: float
    #: Time in the master solver's LP solves during the loop, in seconds, the reading of the
    #: objective and the duals after each included. Not the columns added
    #: (:attr:`column_add_seconds`).
    master_seconds: float
    #: Time in the master solver adding the columns, in seconds.
    column_add_seconds: float
    #: Time in the pricers' calls, in seconds.
    pricing_seconds: float
    #: Time of the pricers' searches, in seconds. It is the sum of their stages' time
    #: (:attr:`PricingStageInfo.seconds`), part of :attr:`pricing_seconds`. A pricer without
    #: stages adds nothing to it.
    search_seconds: float
    #: Time of the final MIP (``run(end_with_mip=True)``) and of its objective read, in
    #: seconds; 0 without it.
    final_mip_seconds: float = 0.0


@dataclass(frozen=True, eq=False, kw_only=True)
class PricerInfo:
    """What one pricer did at one iteration, measured by the loop around its call: at
    the iteration's last round of pricing when the duals are stabilized."""

    #: How its call ended.
    status: PricingStatus
    #: Whether its call is a proof at the duals it priced, as :attr:`PricingResult.proven`
    #: defines it. It is that flag, or its columns' own when that is ``None``.
    proven: bool
    #: Columns of its call the loop added. They are all it returned, but those a stabilized
    #: round drops because they do not improve at the LP's duals.
    number_of_new_columns: int
    #: The most negative reduced cost of the columns it returned, its convexity dual included,
    #: at the duals it priced; ``None`` when it returned none.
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
    number_of_new_columns: int
    #: Columns the loop generated so far, this iteration's included.
    number_of_columns: int
    #: Time since the run started, in seconds.
    elapsed_seconds: float
    #: Time in the master solver's LP solve at this iteration, in seconds, the reading of the
    #: objective and the duals included.
    master_seconds: float
    #: Time in the master solver adding the columns after pricing, in seconds.
    column_add_seconds: float
    #: Time of this iteration's pricer calls, in seconds, every round's.
    pricing_seconds: float
    #: Rounds of pricing at stabilized duals that added no column at this iteration.
    number_of_mispricings: int
    #: One entry per pricer, in the order they were added, for the iteration's last round.
    pricers: tuple[PricerInfo, ...]
    #: The LP's duals, one per row (a copy). The pricers received them, unless the duals were
    #: stabilized.
    duals: FloatArray
