#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Scripted master solvers and pricers for the tests of the pure-Python column
generation layer.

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

from rcspp._core.graph import Column, Row, Solution  # noqa: E402
from rcspp.column_generation import (  # noqa: E402
    ColumnBatch,
    ColumnType,
    ConvexityRow,
    IntegerParams,
    MasterSolver,
    Pricer,
    PricingRequest,
    PricingResult,
    PricingStatus,
    SolverStatus,
)
from rcspp.column_generation.types import FloatArray  # noqa: E402

# A pricer's answer to the duals and the request it receives.
Respond: TypeAlias = Callable[[FloatArray, PricingRequest], PricingResult]


def make_path(cost: float, rows: Sequence[tuple[int, float]], reduced_cost: float) -> Solution:
    """A pricer's solution: a path of reduced cost `reduced_cost` whose column has
    `cost` and the (row, coefficient) entries `rows`."""
    column = Column()
    column.cost = cost
    column.rows = [Row(index=row, coefficient=coefficient) for row, coefficient in rows]
    solution = Solution()
    solution.cost = reduced_cost
    solution.path_node_ids = [0, 1]
    solution.path_arc_ids = [0]
    solution.column = column
    return solution


def proven_none() -> PricingResult:
    """No column, proven by an exact stage."""
    return PricingResult(status=PricingStatus.Optimal, exact_stage=True)


class ReceivedColumn(NamedTuple):
    """A column as the master solver received it."""

    id: int
    cost: float
    lower: float
    upper: float
    entries: list[tuple[int, float]]


class ScriptedMasterSolver(MasterSolver):
    """A master solver that records what it is given and answers what the test
    scripts."""

    def __init__(self) -> None:
        super().__init__()

        # The rows of the user's model, which the test makes.
        self.lower: list[float] = []
        self.upper: list[float] = []

        # What was received.
        self.columns: list[ReceivedColumn] = []
        self.add_columns_calls = 0
        self.relaxation_calls: list[float] = []  # the time limit of each LP solve
        self.integer_calls: list[IntegerParams] = []
        self.restore_calls = 0

        # The script: called by every LP solve, it sets the answers below.
        self.on_solve: Callable[[ScriptedMasterSolver], SolverStatus] | None = None
        self.objective_value = 0.0
        self.dual_values: list[float] = []
        self.dual_tolerance_value = 0.0

    def number_of_rows(self) -> int:
        return len(self.lower)

    def make_rows(self, count: int, lower: float, upper: float = math.inf) -> int:
        """Appends ``count`` rows ``lower <= a*x <= upper`` to the model; returns the
        first."""
        first = len(self.lower)
        self.lower.extend([lower] * count)
        self.upper.extend([upper] * count)
        return first

    def convexity_row(self, max_paths: float) -> ConvexityRow:
        """Appends the row "at most ``max_paths`` paths", for a pricer's convexity
        row."""
        return ConvexityRow(existing_row=self.make_rows(1, -math.inf, max_paths))

    def add_columns(self, columns: ColumnBatch) -> None:
        self.add_columns_calls += 1
        starts = [int(start) for start in columns.starts]

        for column in range(len(columns)):
            entries = range(starts[column], starts[column + 1])
            self.columns.append(
                ReceivedColumn(
                    id=int(columns.ids[column]),
                    cost=float(columns.cost[column]),
                    lower=float(columns.lower[column]),
                    upper=float(columns.upper[column]),
                    entries=[
                        (int(columns.row_indices[entry]), float(columns.values[entry]))
                        for entry in entries
                    ],
                )
            )

    def solve_relaxation(self, timeout_s: float = math.inf) -> SolverStatus:
        self.relaxation_calls.append(timeout_s)
        return self.on_solve(self) if self.on_solve else SolverStatus.Optimal

    def objective(self) -> float:
        return self.objective_value

    def duals(self) -> FloatArray:
        rows = self.number_of_rows()
        duals = [
            self.dual_values[row] if row < len(self.dual_values) else 0.0 for row in range(rows)
        ]
        return np.array(duals, dtype=np.float64)

    def solve_integer(self, params: IntegerParams = IntegerParams()) -> SolverStatus:
        self.integer_calls.append(params)
        return SolverStatus.Optimal

    def restore_user_model(self) -> None:
        self.restore_calls += 1

    def dual_tolerance(self) -> float:
        return self.dual_tolerance_value


class ScriptedPricer(Pricer):
    """A pricer that records each call and answers what the test scripts.

    Keeps the base class's update and cost_scale.
    """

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


# MARK: The master solver script


def master_solver_script(solver: MasterSolver) -> None:
    """Checks a master solver on an LP whose answers are known. Its model holds three
    empty rows, ``= 2``, ``>= 1`` and ``<= 1.5``, and no variable.

    Columns under ids that are not their positions, a column added after a solve, the
    integer solve with integer, binary, then integer columns.
    """
    assert solver.number_of_rows() == 3

    solver.add_columns(
        ColumnBatch(
            ids=[7, 3, 5],
            cost=[1.0, 3.0, 1.0],
            lower=[0.0, 0.0, 0.0],
            upper=[math.inf] * 3,
            starts=[0, 2, 4, 6],
            row_indices=[0, 2, 0, 1, 1, 2],
            values=[1.0] * 6,
        )
    )
    assert solver.solve_relaxation() == SolverStatus.Optimal
    assert solver.objective() == pytest.approx(3.75)
    assert solver.duals() == pytest.approx([1.5, 1.5, -0.5])

    solver.add_columns(_one_column(9, 0.5, [(0, 1.0), (1, 1.0)]))
    assert solver.solve_relaxation() == SolverStatus.Optimal
    assert solver.objective() == pytest.approx(1.0)
    assert solver.duals() == pytest.approx([0.5, 0.0, 0.0])

    # The relaxation gives 0.55; the integer optimum stays 1.0.
    solver.add_columns(_one_column(11, 0.2, [(0, 4.0)]))
    assert solver.solve_integer(IntegerParams()) == SolverStatus.Optimal
    assert solver.objective() == pytest.approx(1.0)

    # Binary columns: x4 can no longer be 2. Then integer ones again, without that bound.
    binary = IntegerParams(column_type=ColumnType.Binary)
    assert solver.solve_integer(binary) == SolverStatus.Optimal
    assert solver.objective() == pytest.approx(1.5)
    assert solver.solve_integer(IntegerParams()) == SolverStatus.Optimal
    assert solver.objective() == pytest.approx(1.0)


def _one_column(column_id: int, cost: float, entries: list[tuple[int, float]]) -> ColumnBatch:
    """One column bounded by 0 and infinity."""
    return ColumnBatch(
        ids=[column_id],
        cost=[cost],
        lower=[0.0],
        upper=[math.inf],
        starts=[0, len(entries)],
        row_indices=[row for row, _ in entries],
        values=[value for _, value in entries],
    )
