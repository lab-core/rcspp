#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The options of a column generation run, with components by name."""

import math
from collections.abc import Callable
from dataclasses import dataclass, field

from .convergence import ConvergenceAction, ConvergenceContext
from .master_initialization import ArtificialColumns, MasterInitialization
from .statistics import IterationInfo, StatisticsParams
from .tolerances import AbsoluteTolerances, Tolerances
from .types import RelaxationParams


@dataclass(frozen=True, kw_only=True)
class ColumnGenerationParams:
    """Options of a run.

    Args:
        max_iterations: Maximum number of iterations (LP solves); no limit by default.
        timeout_s: Wall-clock limit of the run, in seconds.
        relaxation: Options of every LP solve; its time limit is capped by what is left of
            ``timeout_s``.
        tolerances: The tolerances.
        initialization: How the first LP becomes solvable.
        statistics: Which statistics to collect.
        log_frequency: Log a line every this many iterations, the last one too, and one
            when the run ends, to the logger ``rcspp.column_generation`` at level INFO; 0 (the
            default) logs nothing.
        on_iteration: Called after every iteration with an :class:`IterationInfo`.
        on_converged: Called after each proven convergence with a
            :class:`ConvergenceContext`; returns a :class:`ConvergenceAction`.

    Raises:
        ValueError: When ``log_frequency`` is negative.
        TypeError: When ``log_frequency`` is not an integer.
    """

    max_iterations: float = math.inf
    timeout_s: float = math.inf
    relaxation: RelaxationParams = field(default_factory=RelaxationParams)
    tolerances: Tolerances = field(default_factory=AbsoluteTolerances)
    initialization: MasterInitialization = field(default_factory=ArtificialColumns)
    statistics: StatisticsParams = field(default_factory=StatisticsParams)
    log_frequency: int = 0
    on_iteration: Callable[[IterationInfo], None] | None = None
    on_converged: Callable[[ConvergenceContext], ConvergenceAction] | None = None

    def __post_init__(self) -> None:
        # A float would never divide the iteration count evenly.
        frequency = self.log_frequency

        if isinstance(frequency, bool) or not isinstance(
            frequency, int  # pyright: ignore[reportUnnecessaryIsInstance]
        ):
            raise TypeError("ColumnGenerationParams: log_frequency must be an integer")

        if self.log_frequency < 0:
            raise ValueError("ColumnGenerationParams: log_frequency must be at least 0")
