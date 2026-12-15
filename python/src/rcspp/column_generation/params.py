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
            round at the LP's duals. After ``max_mispricings_per_iteration`` mispricings in a
            row the loop prices the LP's duals itself, with a warning. An exception in it ends
            the run and is raised from :meth:`ColumnGeneration.run`. Its time counts in
            :attr:`Statistics.total_seconds` only. ``None`` (the default) prices the LP's
            duals.
        max_mispricings_per_iteration: Mispricings in a row after which the loop prices the
            LP's duals itself, warning once per run: so that a stabilization cannot stall a
            run. The stabilization is called again from the next iteration. Each mispricing
            costs a round of pricing; a smoothing with a high ``alpha`` may need more than
            the default 10.

    Raises:
        ValueError: When ``max_iterations`` or ``timeout_s`` is NaN, when
            ``reduced_cost_tolerance`` is negative or not finite, when ``log_frequency`` is
            negative, or when ``max_mispricings_per_iteration`` is below 1.
        TypeError: When ``log_frequency`` or ``max_mispricings_per_iteration`` is not an
            integer.
    """

    max_iterations: float = math.inf
    timeout_s: float = math.inf
    reduced_cost_tolerance: float = 1e-9
    log_frequency: int = 0
    on_iteration: Callable[[IterationInfo], bool | None] | None = None
    stabilization: Callable[[StabilizationContext], ArrayLike | None] | None = None
    max_mispricings_per_iteration: int = 10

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

        # Counts: a float log_frequency would never divide the iteration count evenly.
        _check_integer("log_frequency", self.log_frequency, 0)
        _check_integer("max_mispricings_per_iteration", self.max_mispricings_per_iteration, 1)


def _check_integer(name: str, value: int, minimum: int) -> None:
    """Raises when the option ``name`` is not an integer (a bool is not) of at least
    ``minimum``."""
    if isinstance(value, bool) or not isinstance(
        value, int  # pyright: ignore[reportUnnecessaryIsInstance]
    ):
        raise TypeError(f"ColumnGenerationParams: {name} must be an integer")

    if value < minimum:
        raise ValueError(f"ColumnGenerationParams: {name} must be at least {minimum}")
