#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The restricted master problem: rows, pricers and the columns generated so far."""

import operator
import warnings
from collections.abc import Iterable
from dataclasses import dataclass, field
from typing import Any, Protocol, cast

import numpy as np

from .._core.graph import Solution
from .master_solver import MasterSolver
from .pricer import Pricer
from .types import FloatArray


class _ColumnArrays(Protocol):
    """A column read as arrays: its binding returns a tuple the generated stub leaves
    untyped."""

    def to_arrays(self) -> tuple[float, np.ndarray[Any, np.dtype[np.int64]], FloatArray]:
        """The cost, the row indices and the row coefficients."""
        ...


@dataclass(frozen=True, eq=False)
class MasterColumn:
    """A column of the master and what the master knows about it."""

    #: Its index in the master solver's model.
    id: int
    #: Index of the pricer it belongs to.
    pricer: int
    #: The pricer's solution: for a graph pricer, the path and its column.
    solution: Solution = field(default_factory=Solution)


@dataclass(frozen=True, kw_only=True)
class ConvexityRow:
    """The convexity row of a pricer, which bounds how many of its paths the solution
    uses (a fleet size, a number of crews...): a row of the user's model. Unset: no
    convexity row, any number of paths.

    Raises:
        TypeError: When ``existing_row`` is not an integer.
    """

    #: A row the user already built, e.g. in a wrapped model.
    existing_row: int | None = None

    def __post_init__(self) -> None:
        # A float row would pass the bounds check of add_pricer and fail in the first solve;
        # a numpy integer is one.
        if self.existing_row is not None:
            try:
                row = operator.index(self.existing_row)
            except TypeError:
                raise TypeError("ConvexityRow: existing_row must be an integer") from None

            object.__setattr__(self, "existing_row", row)


@dataclass(frozen=True, eq=False)
class PricerEntry:
    """A pricer of the master and its convexity row."""

    pricer: Pricer
    #: The pricer's convexity row; ``None`` when it has none.
    convexity_row: int | None


class MasterProblem:
    """The restricted master problem: rows, pricers and the columns generated so far.

    Columns are never removed for now: a column's position in :attr:`columns` is the order it
    came in, and its id the index the master solver gave it in the model.

    Args:
        solver: The LP solver holding the master. Its existing rows are the master's rows. It
            may hold variables of its own (a user's slacks or starting columns): the master
            ignores them.
    """

    def __init__(self, solver: MasterSolver) -> None:
        self._solver = solver
        self._pricers: list[PricerEntry] = []
        self._columns: list[MasterColumn] = []
        self._warned_repeated_rows = False

    # MARK: The pricers

    def add_pricer(self, pricer: Pricer, convexity: ConvexityRow = ConvexityRow()) -> int:
        """Registers a pricer and its convexity row.

        Args:
            pricer: The pricer.
            convexity: Its convexity row, if any.

        Returns:
            The pricer's index ``k``.
        """
        self._pricers.append(PricerEntry(pricer, convexity.existing_row))
        return len(self._pricers) - 1

    # MARK: The columns

    def add_columns(self, pricer: int, columns: Iterable[Solution]) -> None:
        """Adds columns of pricer ``pricer``: starting columns or generated ones.

        Each column takes the cost and rows of ``Solution.column``, plus a 1 in the pricer's
        convexity row. A row listed more than once in a column gets the sum of its entries (with
        one warning per master: it is usually a mistake). The master solver receives the columns
        as one batch.

        Args:
            pricer: Index of the pricer the columns belong to.
            columns: The pricer's solutions.

        Raises:
            IndexError: When ``pricer`` does not exist, or the master solver refuses a row
                index.
            ValueError: When a column already has an entry in the convexity row.
        """
        if not 0 <= pricer < len(self._pricers):
            raise IndexError("MasterProblem.add_columns: no such pricer")

        columns = list(columns)

        if len(columns) == 0:
            return

        convexity = self._pricers[pricer].convexity_row
        count = len(columns)
        costs = np.empty(count)
        lengths = np.empty(count, dtype=np.int64)
        row_parts: list[Any] = []
        value_parts: list[Any] = []

        for position, solution in enumerate(columns):
            costs[position], rows, values = cast(_ColumnArrays, solution.column).to_arrays()
            lengths[position] = len(rows)
            row_parts.append(rows)
            value_parts.append(values)

        row_indices = np.concatenate(row_parts)
        values = np.concatenate(value_parts)

        if convexity is not None and (row_indices == convexity).any():
            raise ValueError(
                "MasterProblem.add_columns: a column already has an entry in its pricer's "
                "convexity row"
            )

        row_indices, values, lengths = self._sorted_without_repeats(row_indices, values, lengths)

        if convexity is not None:
            row_indices, values, lengths = _with_entry_at_end(
                row_indices, values, lengths, convexity
            )

        first = self._send(costs, row_indices, values, lengths)

        for offset, solution in enumerate(columns):
            self._columns.append(MasterColumn(first + offset, pricer, solution))

    # MARK: What the master holds

    @property
    def number_of_columns(self) -> int:
        """Number of columns."""
        return len(self._columns)

    @property
    def pricers(self) -> tuple[PricerEntry, ...]:
        """Every pricer and its convexity row, in the order they were added: the
        position of a pricer is the index :meth:`add_pricer` returned."""
        return tuple(self._pricers)

    @property
    def columns(self) -> list[MasterColumn]:
        """Every column, in id order (a copy)."""
        return list(self._columns)

    @property
    def solver(self) -> MasterSolver:
        """The master solver."""
        return self._solver

    # MARK: Inside

    def _sorted_without_repeats(
        self, row_indices: Any, values: FloatArray, lengths: Any
    ) -> tuple[Any, FloatArray, Any]:
        """The entries of the columns with each column's rows in order, a row listed
        twice in a column given the sum of its entries.

        A graph pricer gives each row once, in order, which is the one case checked
        cheaply here; the other columns are sorted, and an LP solver would read a
        repeated row the same way.
        """
        owner = np.repeat(np.arange(len(lengths)), lengths)
        in_order = (owner[1:] != owner[:-1]) | (row_indices[1:] > row_indices[:-1])

        if in_order.all():
            return row_indices, values, lengths

        order = np.lexsort((row_indices, owner))
        row_indices, values, owner = row_indices[order], values[order], owner[order]
        first_of_row = np.ones(len(row_indices), dtype=bool)
        first_of_row[1:] = (owner[1:] != owner[:-1]) | (row_indices[1:] != row_indices[:-1])

        if not first_of_row.all():
            if not self._warned_repeated_rows:
                self._warned_repeated_rows = True
                warnings.warn(
                    "MasterProblem.add_columns: a column lists a row more than once; its "
                    "entries are added together",
                    RuntimeWarning,
                    stacklevel=3,
                )

            values = np.add.reduceat(values, np.flatnonzero(first_of_row))
            row_indices, owner = row_indices[first_of_row], owner[first_of_row]

        return row_indices, values, np.bincount(owner, minlength=len(lengths))

    def _send(self, costs: FloatArray, row_indices: Any, values: FloatArray, lengths: Any) -> int:
        """Sends columns of cost ``costs`` and ``lengths`` entries each in one master
        solver call; returns the model index of the first."""
        starts = np.zeros(len(costs) + 1, dtype=np.int64)
        starts[1:] = np.cumsum(lengths)
        return self._solver.add_columns(costs, starts, row_indices.astype(np.int64), values)


def _with_entry_at_end(
    row_indices: Any, values: FloatArray, lengths: Any, row: int
) -> tuple[Any, FloatArray, Any]:
    """The entries of the columns with a 1 in ``row`` after each column's own."""
    lengths = lengths + 1
    ends = np.cumsum(lengths)
    added = np.zeros(ends[-1], dtype=bool)
    added[ends - 1] = True

    all_rows = np.empty(ends[-1], dtype=row_indices.dtype)
    all_rows[added] = row
    all_rows[~added] = row_indices
    all_values = np.ones(ends[-1])
    all_values[~added] = values
    return all_rows, all_values, lengths
