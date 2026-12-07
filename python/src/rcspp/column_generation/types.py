#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The vocabulary of a master solver: statuses, options and the batches of columns it
receives."""

import math
from collections.abc import Sequence
from dataclasses import dataclass
from enum import Enum, auto
from typing import Any, TypeAlias

import numpy as np

# What a method receives or returns: duals, values, bounds; column ids.
FloatArray: TypeAlias = np.ndarray[Any, np.dtype[np.float64]]
IdArray: TypeAlias = np.ndarray[Any, np.dtype[np.uint64]]
IndexArray: TypeAlias = np.ndarray[Any, np.dtype[np.uint32]]

# What an argument accepts: anything numpy turns into an array of numbers.
ArrayLike: TypeAlias = Sequence[float] | np.ndarray[Any, Any]
IntArrayLike: TypeAlias = Sequence[int] | np.ndarray[Any, Any]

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


def _array(values: Any, dtype: Any, what: str) -> Any:
    """``values`` as a read-only one-dimensional numpy array of ``dtype``; ``what``
    names it in the error.

    A batch is a record: it holds a copy, so changing the caller's array afterwards does not
    change the batch, and its own arrays cannot be written through.
    """
    array = np.array(values, dtype=dtype, order="C")

    if array.ndim != 1:
        raise ValueError(f"{what}: expected a one-dimensional array")

    array.flags.writeable = False
    return array


class ColumnBatch:
    """Columns to add, in compressed sparse column form (numpy arrays): column j has the
    entries ``row_indices[starts[j]:starts[j + 1]]`` with the matching ``values``.

    Args:
        ids: The id of each column, assigned by the master.
        cost: The objective coefficient of each column.
        lower: The lower bound of each column.
        upper: The upper bound of each column.
        starts: The start of each column's entries, plus one end marker (one more than the
            columns).
        row_indices: The row of each entry.
        values: The coefficient of each entry.

    Raises:
        ValueError: If the arrays differ in size as above, or ``starts`` does not rise from 0
            to the number of entries.
    """

    def __init__(
        self,
        ids: IntArrayLike,
        cost: ArrayLike,
        lower: ArrayLike,
        upper: ArrayLike,
        starts: IntArrayLike,
        row_indices: IntArrayLike,
        values: ArrayLike,
    ) -> None:
        self._ids: IdArray = _array(ids, np.uint64, "ColumnBatch.ids")
        self._cost: FloatArray = _array(cost, np.float64, "ColumnBatch.cost")
        self._lower: FloatArray = _array(lower, np.float64, "ColumnBatch.lower")
        self._upper: FloatArray = _array(upper, np.float64, "ColumnBatch.upper")
        self._starts: IndexArray = _array(starts, np.uint32, "ColumnBatch.starts")
        self._row_indices: IndexArray = _array(row_indices, np.uint32, "ColumnBatch.row_indices")
        self._values: FloatArray = _array(values, np.float64, "ColumnBatch.values")

        size = len(self._ids)

        if (
            len(self._cost) != size
            or len(self._lower) != size
            or len(self._upper) != size
            or len(self._starts) != size + 1
            or len(self._values) != len(self._row_indices)
        ):
            raise ValueError(
                "ColumnBatch: cost, lower and upper need one value per id, starts one more, "
                "and values one per row index"
            )

        if (
            self._starts[0] != 0
            or self._starts[-1] != len(self._row_indices)
            or (np.diff(self._starts.astype(np.int64)) < 0).any()
        ):
            raise ValueError("ColumnBatch: starts must rise from 0 to the number of entries")

    @property
    def ids(self) -> IdArray:
        """The id of each column (read-only)."""
        return self._ids

    @property
    def cost(self) -> FloatArray:
        """The objective coefficient of each column (read-only)."""
        return self._cost

    @property
    def lower(self) -> FloatArray:
        """The lower bound of each column (read-only)."""
        return self._lower

    @property
    def upper(self) -> FloatArray:
        """The upper bound of each column (read-only)."""
        return self._upper

    @property
    def starts(self) -> IndexArray:
        """Where the entries of each column start, plus the end marker (read-only)."""
        return self._starts

    @property
    def row_indices(self) -> IndexArray:
        """The row of each entry (read-only)."""
        return self._row_indices

    @property
    def values(self) -> FloatArray:
        """The coefficient of each entry (read-only)."""
        return self._values

    def __len__(self) -> int:
        """The number of columns."""
        return len(self._ids)

    def __repr__(self) -> str:
        return f"ColumnBatch({len(self)} columns, {len(self._row_indices)} entries)"
