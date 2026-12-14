#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""What every master solver checks whatever its solver: the columns it receives. Written
once, so that master solvers cannot drift apart."""

from __future__ import annotations

import numpy as np

from .types import FloatArray, IntArray


def check_columns(
    costs: FloatArray, starts: IntArray, row_indices: IntArray, values: FloatArray, rows: int
) -> None:
    """Checks a batch before anything of it is added, so that a refused batch adds
    nothing.

    Args:
        costs: The cost of each column.
        starts: Where each column's entries start, and the number of entries last.
        row_indices: The row of each entry.
        values: The coefficient of each entry.
        rows: The number of rows of the master solver.

    Raises:
        ValueError: When the arrays do not fit together, or a cost or a coefficient is not
            finite.
        IndexError: When a column enters a row that does not exist.
    """
    # A solver reading arrays that do not fit together would read past their end, or add some
    # columns before failing.
    if len(starts) != len(costs) + 1:
        raise ValueError("add_columns: starts must hold one entry per column plus one")

    if len(values) != len(row_indices):
        raise ValueError("add_columns: values must hold one entry per row index")

    if starts[0] != 0 or np.any(np.diff(starts) < 0) or starts[-1] != len(row_indices):
        raise ValueError(
            "add_columns: starts must start at 0, never fall, and end at the number of entries"
        )

    if len(row_indices) > 0 and (int(np.min(row_indices)) < 0 or int(np.max(row_indices)) >= rows):
        raise IndexError("add_columns: a column enters a row that does not exist")

    # A NaN or an infinite cost would poison the LP without an error.
    if not np.isfinite(costs).all() or not np.isfinite(values).all():
        raise ValueError("add_columns: a column has a cost or a coefficient that is not finite")
