#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The vocabulary of a master solver: its arrays, statuses and options."""

import math
from dataclasses import dataclass
from enum import Enum, auto
from typing import Any, TypeAlias

import numpy as np

# What a method receives or returns: costs, coefficients, duals; starts and row indices.
FloatArray: TypeAlias = np.ndarray[Any, np.dtype[np.float64]]
IntArray: TypeAlias = np.ndarray[Any, np.dtype[np.int64]]

#: Default relative optimality gap of the final integer solve.
DEFAULT_RELATIVE_GAP = 1e-4


class SolverStatus(Enum):
    """Outcome of an LP or MIP solve by a MasterSolver."""

    Optimal = auto()
    Infeasible = auto()
    Unbounded = auto()
    TimeLimit = auto()
    Other = auto()


class ColumnType(Enum):
    """Type of the generated columns in the integer solve."""

    Integer = auto()
    Binary = auto()


@dataclass(frozen=True, kw_only=True)
class IntegerParams:
    """Options of the integer solve of the master."""

    timeout_s: float = math.inf
    relative_gap: float = DEFAULT_RELATIVE_GAP
    column_type: ColumnType = ColumnType.Integer
    threads: int = 0
    verbose: bool = False
