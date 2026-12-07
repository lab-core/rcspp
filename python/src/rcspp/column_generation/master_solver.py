#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The adapter to the LP/MIP solver that holds the master."""

import math
from abc import ABC, abstractmethod

from .types import ColumnBatch, FloatArray, IntegerParams, SolverStatus


class MasterSolver(ABC):
    """Adapter to the LP/MIP solver holding the master, seen as a minimization with
    normalized duals (>= row: dual >= 0, <= row: dual <= 0).

    Duals follow one convention: ``pi_i = d(objective)/d(rhs_i)``, so a ``>=`` row has
    ``pi >= 0``, a ``<=`` row ``pi <= 0`` and an ``=`` row a free sign. A master solver
    wrapping a maximizing model negates its costs and duals.

    Rows are numbered ``0 ... number_of_rows() - 1``. Columns are named by the id the master
    assigns; the master solver maps ids to its own indices. The loop calls these methods a few
    times per iteration, never inside pricing.

    Subclass it to use another solver: implement :meth:`number_of_rows`, :meth:`add_columns`,
    :meth:`solve_relaxation`, :meth:`objective`, :meth:`duals` (returns one value per row) and
    :meth:`solve_integer`; :meth:`dual_tolerance` and :meth:`restore_user_model` are
    optional. The rows are the user's: a master solver wraps a model that holds them.
    """

    @abstractmethod
    def number_of_rows(self) -> int:
        """The number of rows of the master."""

    @abstractmethod
    def add_columns(self, columns: ColumnBatch) -> None:
        """Appends columns. A batch the solver cannot hold is refused as a whole and
        adds nothing.

        Raises:
            ValueError: For an id already used, or a number the solver refuses.
            IndexError: For a column entering a row that does not exist.
        """

    @abstractmethod
    def solve_relaxation(self, timeout_s: float = math.inf) -> SolverStatus:
        """Solves the LP relaxation; integer variables are relaxed in place.

        Args:
            timeout_s: The time limit of the solve, in seconds; the solver's other options
                are the user's.

        Returns:
            The solver's status.
        """

    @abstractmethod
    def objective(self) -> float:
        """The objective value of the last solve (minimization).

        This and the other accessors of a solution read the last solve, which must have
        returned ``SolverStatus.Optimal``; after another status a master solver may raise.
        """

    @abstractmethod
    def duals(self) -> FloatArray:
        """The duals of the last LP solve, normalized as described above: one per
        row."""

    @abstractmethod
    def solve_integer(self, params: IntegerParams = IntegerParams()) -> SolverStatus:
        """Restores integrality, makes the generated columns of ``params.column_type``,
        solves.

        Returns:
            The solver's status.
        """

    def dual_tolerance(self) -> float:
        """The LP solver's own tolerance on reduced costs.

        E.g. Gurobi's ``OptimalityTol``: a column whose reduced cost is above minus this is
        priced out for the solver. The loop never asks pricers for less. 0 by default.
        """
        return 0.0

    def restore_user_model(self) -> None:
        """Puts back what the LP solves of a run changed in the user's model (relaxed
        variable types, solver options...). ``ColumnGeneration.run`` calls it when the
        run ends, however it ends.

        During a run the model is in the master solver's hands: what it holds between
        two solves must not be relied on. Optional: a master solver that changes nothing
        keeps this default, which does nothing.
        """
