#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""What a stabilization sees: the duals it may change before each round of pricing."""

from __future__ import annotations

from dataclasses import dataclass

from .statistics import PricerInfo
from .types import FloatArray


@dataclass(frozen=True, eq=False, kw_only=True)
class StabilizationContext:
    """What the stabilization (:attr:`ColumnGenerationParams.stabilization`) sees before
    each round of pricing.

    Its arrays are read-only: copy one to change it. They never change afterwards: keep one
    from round to round without a copy.
    """

    #: Iteration number (the LP solve), from 1 in this run.
    iteration: int
    #: The LP's duals, one per row.
    lp_duals: FloatArray
    #: Value of the master LP.
    lp_objective: float
    #: Rounds at this iteration that priced stabilized duals and added no column.
    number_of_mispricings: int
    #: The duals of the last round priced, at this iteration or the one before; ``None``
    #: before the run's first round.
    priced_duals: FloatArray | None
    #: What each pricer did in that round; empty before the run's first round.
    pricers: tuple[PricerInfo, ...]
