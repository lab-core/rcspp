#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The options of a column generation run."""

from __future__ import annotations

import math
from collections.abc import Callable
from dataclasses import dataclass

from numpy.typing import ArrayLike

from .stabilization import StabilizationContext
from .statistics import IterationInfo


@dataclass(frozen=True, kw_only=True)
class ColumnGenerationParams:
    """Options of a run.

    Args:
        max_iterations: Maximum number of iterations (LP solves); no limit by default.
        timeout_s: Wall-clock limit of the run, in seconds.
        reduced_cost_tolerance: A column improves when its reduced cost, the dual of its
            pricer's convexity row included, is below minus this. The loop never uses less than
            the master solver's own tolerance (:meth:`MasterSolver.dual_tolerance`, by default
            1e-7 for HiGHS and 1e-6 for Gurobi): the LP solver would leave a column improving by
            less out of its basis, and pricing would return it again and again. For costs far
            from 1, use a larger tolerance.
        log_frequency: Log a line every this many iterations, the last one too, one when
            the run starts and one when it ends, and one before and after the final MIP,
            to the logger ``rcspp.column_generation`` at level INFO; 0 (the default) logs
            nothing.
        on_iteration: Called after every complete iteration (an LP solve, then pricing and
            the columns added) with an :class:`IterationInfo`, before the loop checks whether
            to stop. Returning ``True`` (or numpy's) stops the run, with the status ``Stopped``, or
            ``Optimal`` on an iteration where no pricer found a column and every one proved
            it; any other answer (``None`` too) lets it go on. To change the model, stop,
            change it, and :meth:`ColumnGeneration.run` again. An exception in it ends the
            run and is raised from :meth:`ColumnGeneration.run`. Its time counts in
            :attr:`Statistics.total_seconds` only.
        stabilization: Chooses the duals to price, called before each round of pricing with a
            :class:`StabilizationContext`: returns one dual per row (any array of floats,
            copied), or ``None`` for the LP's own duals. The loop adds only the columns that
            improve at the LP's duals; a round that adds none is a mispricing, after which the
            stabilization is called again with the same LP, and the run is optimal only after a
            round at the LP's duals. After 10 mispricings in a row the loop prices the LP's
            duals itself, with a warning. An exception in it ends the run and is raised from
            :meth:`ColumnGeneration.run`. Its time counts in :attr:`Statistics.total_seconds`
            only. ``None`` (the default) prices the LP's duals.

    Raises:
        ValueError: When ``max_iterations`` or ``timeout_s`` is NaN, when
            ``reduced_cost_tolerance`` is negative or not finite, or when ``log_frequency``
            is negative.
        TypeError: When ``log_frequency`` is not an integer.
    """

    max_iterations: float = math.inf
    timeout_s: float = math.inf
    reduced_cost_tolerance: float = 1e-9
    log_frequency: int = 0
    on_iteration: Callable[[IterationInfo], bool | None] | None = None
    stabilization: Callable[[StabilizationContext], ArrayLike | None] | None = None

    def __post_init__(self) -> None:
        # Every comparison with NaN is false: a limit would never be reached.
        if math.isnan(self.max_iterations):
            raise ValueError("ColumnGenerationParams: max_iterations must not be NaN")

        if math.isnan(self.timeout_s):
            raise ValueError("ColumnGenerationParams: timeout_s must not be NaN")

        # No reduced cost is below a threshold of NaN or -inf: the search would keep no path
        # and still prove, and the run would end Optimal.
        if not math.isfinite(self.reduced_cost_tolerance) or self.reduced_cost_tolerance < 0.0:
            raise ValueError(
                "ColumnGenerationParams: reduced_cost_tolerance must be finite and at least 0"
            )

        # A float would never divide the iteration count evenly.
        frequency = self.log_frequency

        if isinstance(frequency, bool) or not isinstance(
            frequency, int  # pyright: ignore[reportUnnecessaryIsInstance]
        ):
            raise TypeError("ColumnGenerationParams: log_frequency must be an integer")

        if self.log_frequency < 0:
            raise ValueError("ColumnGenerationParams: log_frequency must be at least 0")
