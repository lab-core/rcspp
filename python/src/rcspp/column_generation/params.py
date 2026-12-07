#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The options of a column generation run, with components by name."""

import math
from collections.abc import Callable
from dataclasses import dataclass, field

from .statistics import IterationInfo, StatisticsParams
from .types import RelaxationParams


@dataclass(frozen=True, kw_only=True)
class ColumnGenerationParams:
    """Options of a run.

    Args:
        max_iterations: Maximum number of iterations (LP solves); no limit by default.
        timeout_s: Wall-clock limit of the run, in seconds.
        relaxation: Options of every LP solve; its time limit is capped by what is left of
            ``timeout_s``.
        reduced_cost_tolerance: A column improves when its reduced cost is below minus this.
            The loop never uses less than the master solver's own tolerance
            (:meth:`MasterSolver.dual_tolerance`): the LP solver would leave a column improving
            by less out of its basis, and pricing would return it again and again. For costs
            far from 1, use a larger tolerance.
        statistics: Which statistics to collect.
        log_frequency: Log a line every this many iterations, the last one too, and one
            when the run ends, to the logger ``rcspp.column_generation`` at level INFO; 0 (the
            default) logs nothing.
        on_iteration: Called after every iteration with an :class:`IterationInfo`.

    Raises:
        ValueError: When ``log_frequency`` is negative.
        TypeError: When ``log_frequency`` is not an integer.
    """

    max_iterations: float = math.inf
    timeout_s: float = math.inf
    relaxation: RelaxationParams = field(default_factory=RelaxationParams)
    reduced_cost_tolerance: float = 1e-9
    statistics: StatisticsParams = field(default_factory=StatisticsParams)
    log_frequency: int = 0
    on_iteration: Callable[[IterationInfo], None] | None = None

    def __post_init__(self) -> None:
        # A float would never divide the iteration count evenly.
        frequency = self.log_frequency

        if isinstance(frequency, bool) or not isinstance(
            frequency, int  # pyright: ignore[reportUnnecessaryIsInstance]
        ):
            raise TypeError("ColumnGenerationParams: log_frequency must be an integer")

        if self.log_frequency < 0:
            raise ValueError("ColumnGenerationParams: log_frequency must be at least 0")
