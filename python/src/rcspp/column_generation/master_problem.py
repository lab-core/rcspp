#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The restricted master problem: rows, pricers and the columns generated so far."""

import operator
from dataclasses import dataclass

import numpy as np

from .._core.graph import ColumnArrays
from .master_solver import MasterSolver
from .pricer import Pricer
from .types import FloatArray, IntArray


@dataclass(frozen=True, eq=False)
class MasterColumn:
    """A column of the master and what the master knows about it."""

    #: Its index in the master solver's model.
    id: int
    #: Index of the pricer it belongs to.
    pricer: int
    #: Its cost.
    cost: float
    #: The nodes of its path; empty when the pricer gave none.
    path_node_ids: list[int]
    #: The arcs of its path; empty when the pricer gave none.
    path_arc_ids: list[int]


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
    came in, and its id the index the master solver gave it in the model. The columns are kept
    as the arrays they came in, one :class:`ColumnArrays` per batch.

    Args:
        solver: The LP solver holding the master. Its existing rows are the master's rows. It
            may hold variables of its own (a user's slacks or starting columns): the master
            ignores them.
    """

    def __init__(self, solver: MasterSolver) -> None:
        self._solver = solver
        self._pricers: list[PricerEntry] = []

        # Each batch: its pricer, the model index of its first column, and its columns.
        self._batches: list[tuple[int, int, ColumnArrays]] = []
        self._number_of_columns = 0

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

    def add_columns(self, pricer: int, columns: ColumnArrays) -> None:
        """Adds columns of pricer ``pricer``, in one master solver call.

        Each column takes its cost and rows, plus a 1 in the pricer's convexity row.

        Args:
            pricer: Index of the pricer the columns belong to.
            columns: The columns, as a pricer returns them.

        Raises:
            TypeError: When ``columns`` is not a :class:`ColumnArrays`.
            IndexError: When ``pricer`` does not exist, or the master solver refuses a row
                index.
            ValueError: When a column already has an entry in the convexity row.
        """
        if not isinstance(columns, ColumnArrays):  # pyright: ignore[reportUnnecessaryIsInstance]
            raise TypeError(
                f"MasterProblem.add_columns: expected a ColumnArrays, got {type(columns).__name__}"
            )

        if not 0 <= pricer < len(self._pricers):
            raise IndexError("MasterProblem.add_columns: no such pricer")

        if len(columns) == 0:
            return

        starts = columns.starts
        row_indices = columns.row_indices
        values = columns.values
        convexity = self._pricers[pricer].convexity_row

        if convexity is not None:
            if (row_indices == convexity).any():
                raise ValueError(
                    "MasterProblem.add_columns: a column already has an entry in its pricer's "
                    "convexity row"
                )

            starts, row_indices, values = _with_entry_at_end(starts, row_indices, values, convexity)

        first = self._solver.add_columns(columns.costs, starts, row_indices, values)
        self._batches.append((pricer, first, columns))
        self._number_of_columns += len(columns)

    # MARK: What the master holds

    @property
    def number_of_columns(self) -> int:
        """Number of columns."""
        return self._number_of_columns

    @property
    def pricers(self) -> tuple[PricerEntry, ...]:
        """Every pricer and its convexity row, in the order they were added: the
        position of a pricer is the index :meth:`add_pricer` returned."""
        return tuple(self._pricers)

    @property
    def columns(self) -> list[MasterColumn]:
        """Every column, in the order they came in; built from the arrays at each
        read."""
        columns: list[MasterColumn] = []

        for pricer, first, batch in self._batches:
            costs = batch.costs.tolist()
            node_starts, node_ids = batch.node_starts.tolist(), batch.node_ids.tolist()
            path_starts, arc_ids = batch.path_starts.tolist(), batch.arc_ids.tolist()

            for position, cost in enumerate(costs):
                columns.append(
                    MasterColumn(
                        id=first + position,
                        pricer=pricer,
                        cost=cost,
                        path_node_ids=node_ids[node_starts[position] : node_starts[position + 1]],
                        path_arc_ids=arc_ids[path_starts[position] : path_starts[position + 1]],
                    )
                )

        return columns

    @property
    def solver(self) -> MasterSolver:
        """The master solver."""
        return self._solver


def _with_entry_at_end(
    starts: IntArray, row_indices: IntArray, values: FloatArray, row: int
) -> tuple[IntArray, IntArray, FloatArray]:
    """The columns with a 1 in ``row`` after each column's own entries."""
    # Column j's entries move down by j, its 1 right after them.
    count = len(starts) - 1
    new_starts = starts + np.arange(count + 1)
    added = new_starts[1:] - 1
    kept = np.ones(len(row_indices) + count, dtype=bool)
    kept[added] = False

    all_rows = np.empty(len(kept), dtype=np.int64)
    all_rows[kept] = row_indices
    all_rows[added] = row
    all_values = np.ones(len(kept))
    all_values[kept] = values
    return new_starts, all_rows, all_values
