#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""What every master solver checks whatever its solver: the columns it receives. Written
once, so that master solvers cannot drift apart."""

import numpy as np

from .types import FloatArray, IntArray


def check_columns(costs: FloatArray, row_indices: IntArray, values: FloatArray, rows: int) -> None:
    """Checks a batch before anything of it is added, so that a refused batch adds
    nothing.

    Args:
        costs: The cost of each column.
        row_indices: The row of each entry.
        values: The coefficient of each entry.
        rows: The number of rows of the master solver.

    Raises:
        ValueError: When a cost or a coefficient is not finite.
        IndexError: When a column enters a row that does not exist.
    """
    if len(row_indices) > 0 and (int(np.min(row_indices)) < 0 or int(np.max(row_indices)) >= rows):
        raise IndexError("add_columns: a column enters a row that does not exist")

    # A NaN or an infinite cost would poison the LP without an error.
    if not np.isfinite(costs).all() or not np.isfinite(values).all():
        raise ValueError("add_columns: a column has a cost or a coefficient that is not finite")
