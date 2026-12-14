#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The arrays the master solvers and the pricers exchange."""

from __future__ import annotations

from typing import Any, TypeAlias

import numpy as np

# What a method receives or returns: costs, coefficients, duals; starts and row indices.
FloatArray: TypeAlias = np.ndarray[Any, np.dtype[np.float64]]
IntArray: TypeAlias = np.ndarray[Any, np.dtype[np.int64]]
