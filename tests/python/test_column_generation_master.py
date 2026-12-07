#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The master problem (the cases of the example's C++ tests and
test_cpp_column_generation.py, and more)."""

import math
import os
import sys
import warnings
from typing import Any

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from column_generation_fakes import (  # noqa: E402
    ScriptedMasterSolver,
    ScriptedPricer,
    make_path,
)

import rcspp.column_generation as layer  # noqa: E402
from rcspp._core.graph import Solution  # noqa: E402


def master_with_rows(rows: int, lower: float = 1.0) -> tuple[Any, Any]:
    """A master over a scripted master solver, with `rows` rows `>= lower`."""
    solver = ScriptedMasterSolver()
    solver.make_rows(rows, lower)
    return layer.MasterProblem(solver), solver


# MARK: The pricers


def test_convexity_rows() -> None:
    master, solver = master_with_rows(2)
    first, second, third = ScriptedPricer(), ScriptedPricer(), ScriptedPricer()

    created = master.add_pricer(first, solver.convexity_row(2.0))
    existing = master.add_pricer(second, layer.ConvexityRow(existing_row=1))
    none = master.add_pricer(third)

    assert (created, existing, none) == (0, 1, 2)
    assert solver.lower[2] == -math.inf and solver.upper[2] == 2.0
    assert [(entry.pricer, entry.convexity_row) for entry in master.pricers] == [
        (first, 2),
        (second, 1),
        (third, None),
    ]

    # A copy: the master's pricers change only through add_pricer.
    assert isinstance(master.pricers, tuple)

    with pytest.raises(AttributeError):
        master.pricers[0].convexity_row = 0  # type: ignore[misc]

    assert master.solver is solver


def test_bad_convexity_rows_are_refused() -> None:
    master, _ = master_with_rows(1)
    pricer = ScriptedPricer()

    with pytest.raises(TypeError, match="must be an integer"):
        layer.ConvexityRow(existing_row=0.0)  # pyright: ignore[reportArgumentType]

    # A numpy integer is taken as the integer it is.
    numpy_row = layer.ConvexityRow(existing_row=np.int64(0))  # pyright: ignore[reportArgumentType]
    assert type(numpy_row.existing_row) is int

    # A row beyond the model's: refused at the first solve, which tells the number of rows.
    master.add_pricer(pricer, layer.ConvexityRow(existing_row=1))

    with pytest.raises(IndexError, match="the convexity row 1 is not a row of the master"):
        layer.ColumnGeneration(master).run()


def test_an_unknown_pricer_is_an_index_error() -> None:
    master, _ = master_with_rows(1)
    master.add_pricer(ScriptedPricer())

    for index in (1, 7):
        with pytest.raises(IndexError):
            master.add_columns(index, [make_path(1.0, [(0, 1.0)], 0.0)])


# MARK: The columns


def test_add_columns_sends_one_batch() -> None:
    master, solver = master_with_rows(3)
    pricer = ScriptedPricer()
    k = master.add_pricer(pricer, solver.convexity_row(2.0))  # row 3

    master.add_columns(
        k,
        [
            make_path(7.0, [(0, 1.0)], 0.0),
            make_path(9.0, [(1, 1.0), (2, 2.0)], -4.0),
        ],
    )

    assert solver.add_columns_calls == 1
    first, second = solver.columns
    assert (first.id, first.cost) == (0, 7.0)
    assert first.entries == [(0, 1.0), (3, 1.0)]
    assert second.id == 1 and second.entries == [(1, 1.0), (2, 2.0), (3, 1.0)]

    assert master.number_of_columns == 2
    column = master.columns[1]
    assert (column.id, column.pricer) == (1, k)
    assert column.solution.cost == -4.0
    assert column.solution.column.cost == 9.0

    # Later columns go on from the ids.
    master.add_columns(k, [make_path(1.0, [(2, 1.0)], 0.0)])
    assert solver.columns[2].id == 2 and master.columns[2].id == 2


def test_a_column_id_is_its_index_in_the_model() -> None:
    # Two variables of the user's come first: the generated columns follow them.
    master, solver = master_with_rows(1)
    solver.user_variables = 2
    master.add_pricer(ScriptedPricer())
    master.add_columns(0, [make_path(1.0, [(0, 1.0)], 0.0), make_path(2.0, [(0, 1.0)], 0.0)])
    assert [column.id for column in master.columns] == [2, 3]


def test_add_columns_without_a_convexity_row() -> None:
    master, solver = master_with_rows(1)
    master.add_pricer(ScriptedPricer())
    master.add_columns(0, [make_path(5.0, [(0, 1.0)], 0.0)])
    assert [column.entries for column in solver.columns] == [[(0, 1.0)]]


def test_a_column_without_entries() -> None:
    master, solver = master_with_rows(1)
    master.add_pricer(ScriptedPricer(), solver.convexity_row(1.0))
    master.add_columns(0, [make_path(2.0, [], 0.0), make_path(3.0, [(0, 1.0)], 0.0)])
    assert [column.entries for column in solver.columns] == [[(1, 1.0)], [(0, 1.0), (1, 1.0)]]


@pytest.mark.filterwarnings("ignore:MasterProblem.add_columns:RuntimeWarning")
def test_a_row_listed_twice_gets_the_sum() -> None:
    master, solver = master_with_rows(2)
    master.add_pricer(ScriptedPricer())

    # A hand-built column, out of order and with row 1 twice, next to one in order: every master
    # solver gets it merged.
    master.add_columns(
        0,
        [
            make_path(1.0, [(1, 0.5), (0, 2.0), (1, 0.5)], 0.0),
            make_path(2.0, [(0, 1.0), (1, 1.0)], 0.0),
        ],
    )
    assert solver.columns[0].entries == [(0, 2.0), (1, 1.0)]
    assert solver.columns[1].entries == [(0, 1.0), (1, 1.0)]

    # Out of order only: sorted, nothing added together.
    master.add_columns(0, [make_path(1.0, [(1, 3.0), (0, 4.0)], 0.0)])
    assert solver.columns[2].entries == [(0, 4.0), (1, 3.0)]


@pytest.mark.filterwarnings("ignore:MasterProblem.add_columns:RuntimeWarning")
@pytest.mark.parametrize("convexity", [False, True])
def test_random_columns_reach_the_solver_sorted_and_summed(convexity: bool) -> None:
    generator = np.random.default_rng(7)
    master, solver = master_with_rows(6)
    master.add_pricer(
        ScriptedPricer(),
        solver.convexity_row(4.0) if convexity else layer.ConvexityRow(),
    )

    # Columns of any length (none included), in any order, with rows repeated.
    paths: list[Solution] = []
    expected: list[list[tuple[int, float]]] = []

    for _ in range(40):
        rows = generator.integers(0, 6, size=generator.integers(0, 9)).tolist()
        values = generator.integers(1, 5, size=len(rows)).astype(float).tolist()
        paths.append(make_path(float(len(rows)), list(zip(rows, values)), 0.0))
        summed: dict[int, float] = {}

        for row, value in zip(rows, values):
            summed[row] = summed.get(row, 0.0) + value

        expected.append(sorted(summed.items()) + ([(6, 1.0)] if convexity else []))

    master.add_columns(0, paths)

    assert [column.entries for column in solver.columns] == expected
    assert [column.cost for column in solver.columns] == [
        float(len(path.column.rows)) for path in paths
    ]
    assert [column.id for column in solver.columns] == list(range(40))


def test_bad_columns_are_refused_and_add_nothing() -> None:
    master, solver = master_with_rows(1)
    master.add_pricer(ScriptedPricer(), solver.convexity_row(1.0))  # row 1

    # A row that does not exist, then the convexity row; each after a good column.
    good = make_path(1.0, [(0, 1.0)], 0.0)

    with pytest.raises(IndexError):
        master.add_columns(0, [good, make_path(1.0, [(2, 1.0)], 0.0)])

    with pytest.raises(ValueError):
        master.add_columns(0, [good, make_path(1.0, [(1, 1.0)], 0.0)])

    master.add_columns(0, [])
    assert solver.add_columns_calls == 0
    assert master.number_of_columns == 0


def test_a_refused_batch_records_no_column() -> None:
    master, solver = master_with_rows(1)
    master.add_pricer(ScriptedPricer())

    def refuse(*arrays: Any) -> int:
        raise ValueError("the solver refuses")

    add_columns = solver.add_columns
    solver.add_columns = refuse

    with pytest.raises(ValueError, match="the solver refuses"):
        master.add_columns(0, [make_path(1.0, [(0, 1.0)], 0.0)])

    assert master.number_of_columns == 0

    # The ids are still free.
    solver.add_columns = add_columns
    master.add_columns(0, [make_path(1.0, [(0, 1.0)], 0.0)])
    assert solver.columns[0].id == 0


def test_the_state_of_a_new_master() -> None:
    master = layer.MasterProblem(ScriptedMasterSolver())
    assert master.number_of_columns == 0
    assert master.pricers == () and master.columns == []


def test_the_master_columns_are_plain_records() -> None:
    master, _ = master_with_rows(2)
    master.add_pricer(ScriptedPricer())
    master.add_columns(0, [make_path(4.0, [(0, 1.0)], 0.0)])
    column = master.columns[0]

    for name in ("id", "pricer"):
        with pytest.raises(AttributeError):
            setattr(column, name, 5)


# MARK: More on the master problem


def test_a_repeated_row_warns_once_per_master() -> None:
    master, _ = master_with_rows(2)
    master.add_pricer(ScriptedPricer())
    twice = make_path(1.0, [(1, 0.5), (1, 0.5)], 0.0)

    with pytest.warns(RuntimeWarning, match="more than once") as caught:
        master.add_columns(0, [twice])

    # The warning points at the caller.
    assert caught[0].filename == __file__

    with warnings.catch_warnings():
        warnings.simplefilter("error")
        master.add_columns(0, [twice])

        # Out of order alone is no mistake.
        master.add_columns(0, [make_path(1.0, [(1, 1.0), (0, 1.0)], 0.0)])

    # Another master warns again.
    other, _ = master_with_rows(2)
    other.add_pricer(ScriptedPricer())

    with pytest.warns(RuntimeWarning, match="more than once"):
        other.add_columns(0, [twice])


def test_the_columns_of_the_master_are_a_copy() -> None:
    master, _ = master_with_rows(1)
    master.add_pricer(ScriptedPricer())
    master.add_columns(0, [make_path(1.0, [(0, 1.0)], 0.0)])
    master.columns.clear()
    assert master.number_of_columns == 1 and len(master.columns) == 1


def test_a_batch_reaches_the_master_solver_as_arrays() -> None:
    received: list[Any] = []
    master, solver = master_with_rows(2)
    master.add_pricer(ScriptedPricer(), solver.convexity_row(1.0))

    def record(*arrays: Any) -> int:
        received.append(arrays)
        return 0

    solver.add_columns = record
    master.add_columns(0, [make_path(2.5, [(0, 1.0), (1, 2.0)], 0.0)])

    ((costs, starts, row_indices, values),) = received
    assert costs.dtype == values.dtype == np.float64
    assert starts.dtype == row_indices.dtype == np.int64
    assert costs.tolist() == [2.5] and starts.tolist() == [0, 3]
    assert row_indices.tolist() == [0, 1, 2] and values.tolist() == [1.0, 2.0, 1.0]


def test_add_columns_takes_any_iterable() -> None:
    master, solver = master_with_rows(1)
    master.add_pricer(ScriptedPricer())
    master.add_columns(0, (make_path(float(cost), [(0, 1.0)], 0.0) for cost in range(2)))
    assert [column.cost for column in solver.columns] == [0.0, 1.0]
    assert master.number_of_columns == 2
