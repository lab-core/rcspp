#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The vocabulary of a master solver: its arrays and statuses."""

from enum import Enum, auto
from typing import Any, TypeAlias

import numpy as np

# What a method receives or returns: costs, coefficients, duals; starts and row indices.
FloatArray: TypeAlias = np.ndarray[Any, np.dtype[np.float64]]
IntArray: TypeAlias = np.ndarray[Any, np.dtype[np.int64]]


class SolverStatus(Enum):
    """Outcome of an LP or MIP solve by a MasterSolver."""

    Optimal = auto()
    Infeasible = auto()
    Unbounded = auto()
    TimeLimit = auto()
    Other = auto()
