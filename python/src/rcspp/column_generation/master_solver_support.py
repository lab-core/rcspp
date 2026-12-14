#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""What every master solver checks whatever its solver: the columns it receives. Written
once, so that master solvers cannot drift apart."""

from __future__ import annotations

import numpy as np

from .types import FloatArray, IntArray


def check_columns(
    column_costs: FloatArray,
    column_starts: IntArray,
    row_indices: IntArray,
    row_coefficients: FloatArray,
    rows: int,
) -> None:
    """Checks a batch before anything of it is added, so that a refused batch adds
    nothing.

    Args:
        column_costs: The cost of each column.
        column_starts: Where each column's entries start, and the number of entries last.
        row_indices: The row of each entry.
        row_coefficients: The coefficient of each entry.
        rows: The number of rows of the master solver.

    Raises:
        ValueError: When the arrays do not fit together, or a cost or a coefficient is not
            finite.
        IndexError: When a column enters a row that does not exist.
    """
    # A solver reading arrays that do not fit together would read past their end, or add some
    # columns before failing.
    if len(column_starts) != len(column_costs) + 1:
        raise ValueError("add_columns: column_starts must hold one entry per column plus one")

    if len(row_coefficients) != len(row_indices):
        raise ValueError("add_columns: row_coefficients must hold one entry per row index")

    if (
        column_starts[0] != 0
        or np.any(np.diff(column_starts) < 0)
        or column_starts[-1] != len(row_indices)
    ):
        raise ValueError(
            "add_columns: column_starts must start at 0, never fall, and end at the number of "
            "entries"
        )

    if len(row_indices) > 0 and (int(np.min(row_indices)) < 0 or int(np.max(row_indices)) >= rows):
        raise IndexError("add_columns: a column enters a row that does not exist")

    # A NaN or an infinite cost would poison the LP without an error.
    if not np.isfinite(column_costs).all() or not np.isfinite(row_coefficients).all():
        raise ValueError("add_columns: a column has a cost or a coefficient that is not finite")
