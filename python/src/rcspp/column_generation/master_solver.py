#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The master solver: the LP solver that holds the master, behind four methods."""

from __future__ import annotations

import math
from abc import ABC, abstractmethod
from enum import Enum, auto

from .types import FloatArray, IntArray


class SolverStatus(Enum):
    """Outcome of an LP or MIP solve by a MasterSolver."""

    Optimal = auto()
    Infeasible = auto()
    Unbounded = auto()
    TimeLimit = auto()
    Other = auto()


class MasterSolver(ABC):
    """The LP solver holding the master, seen as a minimization with normalized duals
    (>= row: dual >= 0, <= row: dual <= 0).

    Duals follow one convention: ``pi_i = d(objective)/d(rhs_i)``, so a ``>=`` row has
    ``pi >= 0``, a ``<=`` row ``pi <= 0`` and an ``=`` row a free sign. A master solver
    wrapping a maximizing model negates its costs, its objective and its duals.

    The rows are the user's: a master solver wraps a model that holds them, numbered from 0.
    A column is the index the master solver gives it in that model. The loop calls these
    methods a few times per iteration, never inside pricing.

    Subclass it to use another solver: implement :meth:`add_columns`, :meth:`solve`,
    :meth:`duals` and :meth:`objective`; :meth:`dual_tolerance` and :meth:`solve_integer`
    are optional. A master solver that changes the user's model for a solve (an option, a
    variable's type) puts it back within that solve, or at the next one.
    """

    @abstractmethod
    def add_columns(
        self,
        column_costs: FloatArray,
        column_starts: IntArray,
        row_indices: IntArray,
        row_coefficients: FloatArray,
    ) -> int:
        """Appends continuous columns within 0 and infinity, in compressed sparse column
        form: column ``j`` costs ``column_costs[j]`` and has the entries
        ``row_indices[column_starts[j]:column_starts[j + 1]]`` with the matching
        ``row_coefficients`` (``column_starts`` has one more value than ``column_costs``, its
        last the number of entries). A batch the solver cannot hold is refused as a whole and
        adds nothing.

        Returns:
            The index of the first new column in the model; the others follow it.

        Raises:
            ValueError: For arrays that do not fit together, or a number the solver
                refuses.
            IndexError: For a column entering a row that does not exist.
        """

    @abstractmethod
    def solve(self, timeout_s: float = math.inf) -> SolverStatus:
        """Solves the master LP.

        Args:
            timeout_s: The time limit of the solve, in seconds; the solver's other options
                are the user's.

        Returns:
            The solver's status.
        """

    @abstractmethod
    def duals(self) -> FloatArray:
        """The duals of the last solve, normalized as described above: one per row.

        Read only after an LP solve that returned ``SolverStatus.Optimal``; after another
        status a master solver may raise.
        """

    @abstractmethod
    def objective(self) -> float:
        """The objective value of the last solve (minimization).

        After an LP solve, read only when it returned ``SolverStatus.Optimal``; after
        another status a master solver may raise. After :meth:`solve_integer`, whatever its
        status: the value of the best solution found, or ``math.inf`` when none was (the
        minimum over nothing).
        """

    def dual_tolerance(self) -> float:
        """The LP solver's own tolerance on reduced costs.

        E.g. Gurobi's ``OptimalityTol``: a column whose reduced cost is above minus this is
        priced out for the solver. The loop never asks pricers for less. 0 by default.
        """
        return 0.0

    def solve_integer(self) -> SolverStatus:
        """Solves the master with the generated columns integer, under the user's own
        settings (time limit, gap, threads); the next :meth:`solve` makes them
        continuous again. Optional: ``ColumnGeneration.run(end_with_mip=True)`` needs
        it.

        :meth:`objective` then gives the value of the best solution the solve found, or
        ``math.inf`` when it found none, whatever its status (a time limit reached with a
        solution, say).

        Returns:
            The solver's status.

        Raises:
            NotImplementedError: Unless overridden.
        """
        raise NotImplementedError(
            f"{type(self).__name__} has no integer solve: it does not override "
            "MasterSolver.solve_integer"
        )
