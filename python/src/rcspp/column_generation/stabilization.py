#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""A stabilization, and what it sees: the duals it may change before each round of
pricing."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Protocol

from numpy.typing import ArrayLike

from .._core.graph import ColumnArrays
from .statistics import PricerInfo
from .types import FloatArray


@dataclass(frozen=True, eq=False, kw_only=True)
class StabilizationContext:
    """What the stabilization (:attr:`ColumnGenerationParams.stabilization`) sees before
    each round of pricing.

    A round of pricing calls every pricer once, at one set of duals. An iteration (an LP
    solve) has one round, plus one more per mispricing. The fields on the previous round
    describe that round only, which may belong to the iteration before; at the run's first
    round there is none.

    Its arrays are read-only: copy one to change it. They never change afterwards: keep one
    from round to round without a copy.
    """

    #: Iteration number (the LP solve), from 1 in this run.
    iteration: int
    #: The round of pricing about to start, from 1 in this run, mispricings counted too. 1 is
    #: the run's first, where a stabilization with state of its own starts afresh.
    pricing_round: int
    #: The LP's duals, one per row.
    lp_duals: FloatArray
    #: Value of the master LP.
    lp_objective: float
    #: Rounds at this iteration that priced stabilized duals and added no column.
    number_of_mispricings: int
    #: The previous round's duals; ``None`` at the run's first round.
    priced_duals: FloatArray | None
    #: Whether the previous round priced stabilized duals, not the LP's (duals equal to the
    #: LP's are the LP's); ``False`` at the run's first round.
    stabilized: bool
    #: What each pricer did in the previous round; empty at the run's first round.
    pricers: tuple[PricerInfo, ...]
    #: Each pricer's columns in the previous round, as it returned them, including those the
    #: loop did not add because they did not improve at the LP's duals; empty at the run's
    #: first round.
    columns: tuple[ColumnArrays, ...]


class Stabilization(Protocol):
    """A stabilization as a function of the user's
    (:attr:`ColumnGenerationParams.stabilization`): ``stabilization(context)``, called
    before each round of pricing, chooses the duals to price.

    - **What it returns:** one dual per row, any array or list of finite numbers (floats or
      integers), which the loop copies; or ``None`` for the LP's own duals. Anything else
      raises: a ``TypeError`` for an answer that is not ``None`` or numbers, a ``ValueError``
      for one that is not one finite value per row.
    - **What the loop does with it:** it adds only the columns that improve at the LP's
      duals. A round that adds none is a mispricing: the LP is not solved again, and the
      stabilization is called again with ``number_of_mispricings`` one higher. Only a
      round at the LP's duals proves the LP optimal.
    - **When to return None:** after a few mispricings, so that the iteration ends. After
      :attr:`ColumnGenerationParams.max_mispricings_per_iteration` in a row, the loop
      prices the LP's duals itself, with a warning.
    - **When to reset:** at ``context.pricing_round == 1``, a run's first round, a
      stabilization that keeps state of its own starts afresh; the loop keeps none from
      one run to the next.
    - **Errors and time:** an exception in it ends the run and is raised from
      :meth:`ColumnGeneration.run`; its time counts in :attr:`Statistics.total_seconds`
      only.
    """

    def __call__(self, context: StabilizationContext, /) -> ArrayLike | None:
        """The duals to price before the round ``context`` describes."""
        ...
