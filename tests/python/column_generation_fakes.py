#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Scripted master solvers and pricers for the tests of the pure-Python column
generation package.

Each records what it is given and answers what the test scripts.
"""

import math
import os
import sys
from collections.abc import Callable, Sequence
from typing import NamedTuple, TypeAlias

import numpy as np
import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

from rcspp.column_generation import (  # noqa: E402
    ColumnArrays,
    MasterSolver,
    Pricer,
    PricingRequest,
    PricingResult,
    PricingStatus,
    SolverStatus,
)
from rcspp.column_generation.master_solver_support import check_columns  # noqa: E402
from rcspp.column_generation.types import FloatArray, IntArray  # noqa: E402

# A pricer's answer to the duals and the request it receives.
Respond: TypeAlias = Callable[[FloatArray, PricingRequest], PricingResult]


class Path(NamedTuple):
    """A path a pricer found: its column's cost and (row, coefficient) entries, and its
    reduced cost."""

    cost: float
    rows: Sequence[tuple[int, float]]
    reduced_cost: float


def make_path(cost: float, rows: Sequence[tuple[int, float]], reduced_cost: float) -> Path:
    """A path of reduced cost `reduced_cost` whose column has `cost` and the (row,
    coefficient) entries `rows`."""
    return Path(cost, rows, reduced_cost)


def make_columns(paths: Sequence[Path]) -> ColumnArrays:
    """The paths as a pricer returns them; each has the nodes 0, 1 and the arc 0."""
    starts = np.zeros(len(paths) + 1, dtype=np.int64)
    starts[1:] = np.cumsum([len(path.rows) for path in paths])
    entries = [entry for path in paths for entry in path.rows]
    return ColumnArrays(
        [path.cost for path in paths],
        [path.reduced_cost for path in paths],
        starts,
        np.array([row for row, _ in entries], dtype=np.int64),
        np.array([value for _, value in entries], dtype=np.float64),
        path_arc_starts=np.arange(len(paths) + 1),
        path_arc_ids=np.zeros(len(paths), dtype=np.int64),
        path_node_starts=np.arange(0, 2 * len(paths) + 1, 2),
        path_node_ids=np.tile([0, 1], len(paths)),
    )


def proven_none() -> PricingResult:
    """No column, and a proof that none is missing."""
    return PricingResult(proven=True, status=PricingStatus.Optimal)


class ReceivedColumn(NamedTuple):
    """A column as the master solver received it."""

    column_id: int
    cost: float
    entries: list[tuple[int, float]]


class ScriptedMasterSolver(MasterSolver):
    """A master solver that records what it is given and answers what the test
    scripts."""

    def __init__(self) -> None:
        super().__init__()

        # The rows of the user's model, which the test makes, and how many variables of the
        # user's come before the generated columns.
        self.lower: list[float] = []
        self.upper: list[float] = []
        self.user_variables = 0

        # What was received.
        self.columns: list[ReceivedColumn] = []
        self.add_columns_calls = 0
        self.solve_calls: list[float] = []  # the time limit of each LP solve
        self.integer_calls = 0

        # The script: called by every LP solve, it sets the answers below.
        self.on_solve: Callable[[ScriptedMasterSolver], SolverStatus] | None = None
        self.objective_value = 0.0
        self.dual_values: list[float] = []
        self.dual_tolerance_value = 0.0
        self.integer_status = SolverStatus.Optimal
        self.integer_objective = 0.0

    def make_rows(self, count: int, lower: float, upper: float = math.inf) -> int:
        """Appends ``count`` rows ``lower <= a*x <= upper`` to the model; returns the
        first."""
        first = len(self.lower)
        self.lower.extend([lower] * count)
        self.upper.extend([upper] * count)
        return first

    def convexity_row(self, max_paths: float) -> int:
        """Appends the row "at most ``max_paths`` paths", for a pricer's convexity row;
        returns it."""
        return self.make_rows(1, -math.inf, max_paths)

    def add_columns(
        self,
        column_costs: FloatArray,
        column_starts: IntArray,
        row_indices: IntArray,
        row_coefficients: FloatArray,
    ) -> int:
        check_columns(column_costs, column_starts, row_indices, row_coefficients, len(self.lower))
        self.add_columns_calls += 1
        first = self.user_variables + len(self.columns)

        for column in range(len(column_costs)):
            entries = range(int(column_starts[column]), int(column_starts[column + 1]))
            self.columns.append(
                ReceivedColumn(
                    column_id=first + column,
                    cost=float(column_costs[column]),
                    entries=[
                        (int(row_indices[entry]), float(row_coefficients[entry]))
                        for entry in entries
                    ],
                )
            )

        return first

    def solve(self, timeout_s: float = math.inf) -> SolverStatus:
        self.solve_calls.append(timeout_s)
        return self.on_solve(self) if self.on_solve else SolverStatus.Optimal

    def objective(self) -> float:
        return self.objective_value

    def duals(self) -> FloatArray:
        rows = len(self.lower)
        duals = [
            self.dual_values[row] if row < len(self.dual_values) else 0.0 for row in range(rows)
        ]
        return np.array(duals, dtype=np.float64)

    def solve_integer(self) -> SolverStatus:
        # The objective then reads the integer solve.
        self.integer_calls += 1
        self.objective_value = self.integer_objective
        return self.integer_status

    def dual_tolerance(self) -> float:
        return self.dual_tolerance_value


class ScriptedPricer(Pricer):
    """A pricer that records each call and answers what the test scripts."""

    def __init__(self, respond: Respond | None = None) -> None:
        super().__init__()
        self.respond = respond
        self.requests: list[PricingRequest] = []
        self.seen_duals: list[FloatArray] = []

    def price(self, duals: FloatArray, request: PricingRequest = PricingRequest()) -> PricingResult:
        self.requests.append(request)
        self.seen_duals.append(duals)

        if self.respond:
            return self.respond(duals, request)

        return proven_none()


def offering_once(columns: ColumnArrays) -> ScriptedPricer:
    """A pricer that returns `columns` at its first call, then proves that nothing is
    missing."""
    calls: list[None] = []

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        calls.append(None)
        return PricingResult(columns=columns) if len(calls) == 1 else proven_none()

    return ScriptedPricer(respond)


# MARK: The master solver script


def master_solver_script(solver: MasterSolver) -> None:
    """Checks a master solver on an LP whose answers are known. Its model holds three
    empty rows, ``= 2``, ``>= 1`` and ``<= 1.5``, and no variable.

    The indices of the columns added, a column added after a solve, the integer solve,
    then an LP solve again.
    """
    first = add_columns(solver, [(1.0, [(0, 1.0), (2, 1.0)]), (3.0, [(0, 1.0), (1, 1.0)])])
    assert first == 0
    assert add_columns(solver, [(1.0, [(1, 1.0), (2, 1.0)])]) == 2
    assert solver.solve() == SolverStatus.Optimal
    assert solver.objective() == pytest.approx(3.75)
    assert solver.duals() == pytest.approx([1.5, 1.5, -0.5])

    assert add_columns(solver, [(0.5, [(0, 1.0), (1, 1.0)])]) == 3
    assert solver.solve() == SolverStatus.Optimal
    assert solver.objective() == pytest.approx(1.0)
    assert solver.duals() == pytest.approx([0.5, 0.0, 0.0])

    # No column: nothing added, the next index.
    assert add_columns(solver, []) == 4

    # The relaxation gives 0.55; the integer optimum stays 1.0.
    assert add_columns(solver, [(0.2, [(0, 4.0)])]) == 4
    assert solver.solve_integer() == SolverStatus.Optimal
    assert solver.objective() == pytest.approx(1.0)

    # The next LP solve makes the columns continuous again.
    assert solver.solve() == SolverStatus.Optimal
    assert solver.objective() == pytest.approx(0.55)


def add_columns(solver: MasterSolver, columns: list[tuple[float, list[tuple[int, float]]]]) -> int:
    """Adds ``columns``, each a cost and its (row, coefficient) entries, in one call;
    returns what the master solver returned."""
    starts = np.zeros(len(columns) + 1, dtype=np.int64)
    starts[1:] = np.cumsum([len(entries) for _, entries in columns])
    entries = [entry for _, column in columns for entry in column]
    return solver.add_columns(
        np.array([cost for cost, _ in columns], dtype=np.float64),
        starts,
        np.array([row for row, _ in entries], dtype=np.int64),
        np.array([value for _, value in entries], dtype=np.float64),
    )


# Batches of two columns of cost 1 on row 0 whose arrays do not fit together: the column starts,
# row indices and row coefficients of each, and the start of the error it raises.
MALFORMED_BATCHES = [
    pytest.param(
        [0, 1], [0, 0], [1.0, 1.0], "column_starts must hold one entry", id="starts-too-short"
    ),
    pytest.param(
        [0, 1, 2],
        [0, 0],
        [1.0],
        "row_coefficients must hold one entry",
        id="coefficients-too-short",
    ),
    pytest.param(
        [1, 1, 2], [0, 0], [1.0, 1.0], "column_starts must start at 0", id="starts-not-at-0"
    ),
    pytest.param(
        [0, 2, 1], [0, 0], [1.0, 1.0], "column_starts must start at 0", id="starts-falling"
    ),
    pytest.param(
        [0, 1, 3], [0, 0], [1.0, 1.0], "column_starts must start at 0", id="starts-past-end"
    ),
]


def add_malformed_batch(
    solver: MasterSolver, starts: list[int], row_indices: list[int], values: list[float]
) -> int:
    """Adds two columns of cost 1 with the arrays given as they are; returns what the
    master solver returned."""
    return solver.add_columns(
        np.ones(2),
        np.array(starts, dtype=np.int64),
        np.array(row_indices, dtype=np.int64),
        np.array(values, dtype=np.float64),
    )
