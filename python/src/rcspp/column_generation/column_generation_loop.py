#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The column generation loop: solve the master LP, price its duals, add columns."""

import logging
import operator
import time
from collections.abc import Generator
from contextlib import contextmanager
from dataclasses import dataclass, replace
from enum import Enum, auto
from typing import TYPE_CHECKING, Any, cast

import numpy as np

# The LP solvers' packages are imported only to type the model a user passes.
if TYPE_CHECKING:
    import gurobipy
    import highspy

from .._core.graph import ColumnArrays
from .master_solver import MasterSolver
from .master_solvers import GurobipyMasterSolver, HighspyMasterSolver
from .params import ColumnGenerationParams
from .pricer import Pricer, PricingRequest, PricingResult
from .statistics import IterationInfo, PricerIterationInfo, Statistics, StatisticsParams
from .types import FloatArray, IntArray, IntegerParams, SolverStatus

#: Where the progress log goes (``ColumnGenerationParams.log_frequency``).
logger = logging.getLogger("rcspp.column_generation")


class ColumnGenerationStatus(Enum):
    """How a run ended."""

    #: Proven: no improving column exists.
    Optimal = auto()
    #: No new column, but some pricer did not prove it found the best ones.
    NotProven = auto()
    #: The master LP, with the columns it has so far, has no feasible solution. This does not
    #: prove the problem infeasible: add starting columns or slack variables to the model.
    RestrictedMasterInfeasible = auto()
    #: The master LP is unbounded: some column can be used without limit at a negative cost.
    #: More columns cannot bound it, so the problem itself is unbounded; look for a missing
    #: convexity row or bound.
    Unbounded = auto()
    #: Stopped by ``ColumnGenerationParams.timeout_s``, in LP or pricing.
    TimeLimit = auto()
    #: Stopped by ``ColumnGenerationParams.max_iterations``.
    IterationLimit = auto()
    #: Stopped by ``ColumnGenerationParams.on_iteration``, which returned ``True``.
    Stopped = auto()
    #: An LP solve failed for another reason (numerical trouble...).
    SolverError = auto()


@dataclass(frozen=True, eq=False, kw_only=True)
class ColumnGenerationResult:
    """Result of a run."""

    #: How the run ended.
    status: ColumnGenerationStatus
    #: Value of the last master LP solved (``None`` when none was).
    objective: float | None
    #: Number of iterations (LP solves).
    iterations: int
    #: Counters and times.
    statistics: Statistics


@dataclass(frozen=True, eq=False)
class MasterColumn:
    """A column the loop generated, as :attr:`ColumnGeneration.columns` lists it."""

    #: Its index in the user's model.
    id: int
    #: The index of its pricer, as :meth:`ColumnGeneration.add_pricer` returned it.
    pricer: int
    #: Its cost.
    cost: float
    #: The nodes of its path; empty when the pricer gave none.
    path_node_ids: list[int]
    #: The arcs of its path; empty when the pricer gave none.
    path_arc_ids: list[int]


# How a run ends when the master LP was not solved to optimality.
_STATUS_AFTER_FAILED_SOLVE = {
    SolverStatus.Infeasible: ColumnGenerationStatus.RestrictedMasterInfeasible,
    SolverStatus.Unbounded: ColumnGenerationStatus.Unbounded,
    SolverStatus.TimeLimit: ColumnGenerationStatus.TimeLimit,
    SolverStatus.Other: ColumnGenerationStatus.SolverError,
}


def _checked(status: object) -> SolverStatus:
    """The status of an LP solve, checked: a master solver written in Python may answer
    anything, which would fail far from its cause."""
    if not isinstance(status, SolverStatus):
        raise TypeError(f"MasterSolver.solve: expected a SolverStatus, got {type(status).__name__}")

    return status


class _Stopwatch:
    """Adds up the time of the blocks it measures; reads no clock when disabled."""

    def __init__(self, enabled: bool) -> None:
        self.seconds = 0.0
        self._enabled = enabled

    @contextmanager
    def measure(self) -> Generator[None, None, None]:
        if not self._enabled:
            yield
            return

        start = time.perf_counter()
        yield
        self.seconds += time.perf_counter() - start


class ColumnGeneration:
    """The column generation loop: solve the master LP, price its duals, add columns.

    The master is the user's model: its rows, and any variables of the user's (starting
    columns, slacks). Add the pricers with :meth:`add_pricer`, then :meth:`run`; :meth:`run`
    may be called again, e.g. after the model or a pricer changed, and goes on from the
    columns it has.

    Args:
        model: The user's model, a ``highspy.Highs`` or a ``gurobipy.Model``, which the loop
            works on through a :class:`HighspyMasterSolver` or a
            :class:`GurobipyMasterSolver`; or a :class:`MasterSolver` of the user's.
        params: Options.

    Raises:
        TypeError: When ``model`` is none of these, or ``params`` not
            :class:`ColumnGenerationParams`.
    """

    def __init__(
        self,
        model: highspy.Highs | gurobipy.Model | MasterSolver,
        params: ColumnGenerationParams = ColumnGenerationParams(),
    ) -> None:
        # Checked: a wrong argument would otherwise fail deep inside the first run.
        if not isinstance(cast(object, params), ColumnGenerationParams):
            raise TypeError("ColumnGeneration: expected ColumnGenerationParams")

        self._solver = _master_solver(model)
        self._params = params

        # Each pricer and its convexity row.
        self._pricers: list[tuple[Pricer, int | None]] = []

        # The columns generated, as they came: each batch's pricer, the model index of its first
        # column, and its columns. Never removed for now.
        self._batches: list[tuple[int, int, ColumnArrays]] = []
        self._number_of_columns = 0

    def add_pricer(self, pricer: Pricer, convexity_row: int | None = None) -> int:
        """Adds a pricer.

        Args:
            pricer: The pricer.
            convexity_row: The row of the user's model that bounds how many of its paths the
                solution uses (a fleet size, a number of crews...), if any: its dual is the
                pricer's threshold, and each of its columns gets a 1 in it.

        Returns:
            The pricer's index, which :attr:`MasterColumn.pricer` gives.

        Raises:
            TypeError: When ``pricer`` is not a :class:`Pricer`, or ``convexity_row`` not an
                integer.
        """
        if not isinstance(pricer, Pricer):  # pyright: ignore[reportUnnecessaryIsInstance]
            raise TypeError("ColumnGeneration.add_pricer: expected a Pricer")

        # A float row would fail far from here; a numpy integer is one.
        if convexity_row is not None:
            try:
                convexity_row = operator.index(convexity_row)
            except TypeError:
                raise TypeError(
                    "ColumnGeneration.add_pricer: convexity_row must be an integer"
                ) from None

        self._pricers.append((pricer, convexity_row))
        return len(self._pricers) - 1

    @property
    def columns(self) -> list[MasterColumn]:
        """The columns the loop generated, in the order they came in: each with its
        index in the user's model, its pricer, its cost and its path; built at each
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

    def run(self) -> ColumnGenerationResult:
        """Runs column generation until convergence or a limit, then has the master
        solver restore the user's model (:meth:`MasterSolver.restore_user_model`), also
        when the run ends with an exception, Ctrl-C included.

        Raises:
            ValueError: When the master solver's duals are not one value per row.
            IndexError: When a pricer's convexity row is not a row of the master.
            TypeError: When an LP solve of the master solver answers anything but a
                :class:`SolverStatus`.
        """
        try:
            return self._iterate()
        finally:
            self._solver.restore_user_model()

    def solve_restricted_master_integer(
        self, params: IntegerParams = IntegerParams()
    ) -> SolverStatus:
        """Solves the master as a MIP over the columns it holds (a heuristic: the best
        plan may need columns that column generation never produced).

        Args:
            params: Time limit, gap and column type.

        Returns:
            The master solver's status.
        """
        return self._solver.solve_integer(params)

    @property
    def params(self) -> ColumnGenerationParams:
        """The options."""
        return self._params

    # MARK: Inside

    def _iterate(self) -> ColumnGenerationResult:
        """The loop itself: solve, price, add columns, until convergence or a limit."""
        params, solver = self._params, self._solver
        start = time.perf_counter()
        relaxing = _Stopwatch(params.statistics.timers)
        pricing = _Stopwatch(params.statistics.timers)

        # Never below the LP solver's own tolerance, or a column it leaves out would come back
        # forever.
        reduced_cost_tolerance = max(params.reduced_cost_tolerance, solver.dual_tolerance())

        status = ColumnGenerationStatus.SolverError
        objective: float | None = None
        iterations = generated_columns = 0
        statistics = params.statistics
        wants_info = params.on_iteration is not None or params.log_frequency > 0
        last_info: IterationInfo | None = None

        while True:
            # Limits.
            if iterations >= params.max_iterations:
                status = ColumnGenerationStatus.IterationLimit
                break

            remaining = params.timeout_s - (time.perf_counter() - start)

            if remaining <= 0.0:
                status = ColumnGenerationStatus.TimeLimit
                break

            # Solve the master LP, within the time left.
            relaxation_before = relaxing.seconds

            with relaxing.measure():
                solver_status = _checked(solver.solve(remaining))

            if solver_status != SolverStatus.Optimal:
                status = _STATUS_AFTER_FAILED_SOLVE[solver_status]
                break

            # Read its value and duals.
            iterations += 1
            objective = solver.objective()
            duals = np.asarray(solver.duals(), dtype=np.float64)

            if duals.ndim != 1:
                raise ValueError("MasterSolver.duals: expected one value per row")

            # The duals give the number of rows, which a convexity row must be one of.
            for _, row in self._pricers:
                if row is not None and not 0 <= row < len(duals):
                    raise IndexError(
                        f"ColumnGeneration: the convexity row {row} is not a row of the master "
                        f"({len(duals)} rows)"
                    )

            # Price the duals and add the columns found.
            relaxation_seconds = relaxing.seconds - relaxation_before
            pricing_before = pricing.seconds

            with pricing.measure():
                new_columns, proven, pricers = self._price(
                    duals, start, reduced_cost_tolerance, wants_info
                )

            generated_columns += new_columns

            if wants_info:
                timers = statistics.timers
                last_info = IterationInfo(
                    iteration=iterations,
                    objective=objective,
                    new_columns=new_columns,
                    total_columns=self._number_of_columns,
                    elapsed_seconds=time.perf_counter() - start,
                    relaxation_seconds=relaxation_seconds if timers else None,
                    pricing_seconds=pricing.seconds - pricing_before if timers else None,
                    pricers=pricers,
                    duals=duals.copy() if statistics.duals else None,
                )

                if params.log_frequency > 0 and iterations % params.log_frequency == 0:
                    _log_iteration(last_info)

                # The user's hook may stop the run.
                if params.on_iteration is not None and params.on_iteration(last_info) is True:
                    status = ColumnGenerationStatus.Stopped
                    break

            # New columns: solve again.
            if new_columns > 0:
                continue

            # Unproven: the run's time limit may have cut pricing short.
            if not proven:
                status = (
                    ColumnGenerationStatus.TimeLimit
                    if time.perf_counter() - start >= params.timeout_s
                    else ColumnGenerationStatus.NotProven
                )
                break

            status = ColumnGenerationStatus.Optimal
            break

        result = ColumnGenerationResult(
            status=status,
            objective=objective,
            iterations=iterations,
            statistics=Statistics(
                generated_columns=generated_columns,
                total_seconds=time.perf_counter() - start,
                relaxation_seconds=relaxing.seconds,
                pricing_seconds=pricing.seconds,
            ),
        )

        if params.log_frequency > 0:
            # The last iteration, unless its line is out already, then how the run ended.
            if last_info is not None and last_info.iteration % params.log_frequency != 0:
                _log_iteration(last_info)

            _log_end(result)

        return result

    def _price(
        self,
        duals: FloatArray,
        start: float,
        reduced_cost_tolerance: float,
        wants_info: bool,
    ) -> tuple[int, bool, tuple[PricerIterationInfo, ...] | None]:
        """Prices every pricer once and adds what they find: the number of columns added,
        whether pricing proved that no column improves, and what each pricer did when the
        run collects it (``None`` otherwise)."""
        statistics = self._params.statistics
        collect = wants_info and statistics.pricers
        pricers: list[PricerIterationInfo] = []
        new_columns = 0
        proven = True

        for index, (pricer, convexity) in enumerate(self._pricers):
            # A column improves when its reduced cost, convexity dual included, is negative.
            convexity_dual = float(duals[convexity]) if convexity is not None else 0.0
            pricing_start = time.perf_counter()
            request = PricingRequest(
                reduced_cost_threshold=convexity_dual - reduced_cost_tolerance,
                timeout_s=max(0.0, self._params.timeout_s - (pricing_start - start)),
                search_details=collect,
            )

            priced = pricer.price(duals, request)

            if collect:
                seconds = time.perf_counter() - pricing_start
                pricers.append(_pricer_info(priced, convexity_dual, seconds, statistics))

            proven = proven and priced.proved

            new_columns += len(priced.columns)
            self._add_columns(index, priced.columns)

        return new_columns, proven, tuple(pricers) if collect else None

    def _add_columns(self, pricer: int, columns: ColumnArrays) -> None:
        """Adds a pricer's columns to the model in one master solver call, each with a 1
        in the pricer's convexity row, and records them.

        Raises:
            TypeError: When ``columns`` is not a :class:`ColumnArrays`.
            ValueError: When a column already has an entry in the convexity row.
        """
        if not isinstance(columns, ColumnArrays):  # pyright: ignore[reportUnnecessaryIsInstance]
            raise TypeError(
                f"PricingResult.columns: expected a ColumnArrays, got {type(columns).__name__}"
            )

        if len(columns) == 0:
            return

        starts = columns.starts
        row_indices = columns.row_indices
        values = columns.values
        convexity = self._pricers[pricer][1]

        if convexity is not None:
            if (row_indices == convexity).any():
                raise ValueError(
                    "ColumnGeneration: a column already has an entry in its pricer's convexity row"
                )

            starts, row_indices, values = _with_entry_at_end(starts, row_indices, values, convexity)

        first = self._solver.add_columns(columns.costs, starts, row_indices, values)
        self._batches.append((pricer, first, columns))
        self._number_of_columns += len(columns)


def _master_solver(model: object) -> MasterSolver:
    """The master solver over ``model``: a highspy or gurobipy model gets the provided
    one, found by the modules of its class (a subclass of the user's too), without
    importing either package; a master solver is its own."""
    if isinstance(model, MasterSolver):
        return model

    packages = {kind.__module__.split(".")[0] for kind in type(model).__mro__}

    if "highspy" in packages:
        return HighspyMasterSolver(cast(Any, model))

    if "gurobipy" in packages:
        return GurobipyMasterSolver(cast(Any, model))

    raise TypeError(
        "ColumnGeneration: expected a highspy.Highs, a gurobipy.Model or a MasterSolver, got "
        f"{type(model).__name__}"
    )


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


# MARK: Statistics and the log


def _pricer_info(
    priced: PricingResult, convexity_dual: float, seconds: float, statistics: StatisticsParams
) -> PricerIterationInfo:
    """What a pricer did, from its answer; the engine's counts dropped unless
    collected."""
    details = priced.search_details

    if not statistics.search:
        details = tuple(
            replace(stage, extended_labels=None, bidirectional=None) for stage in details
        )

    return PricerIterationInfo(
        status=priced.status,
        new_columns=len(priced.columns),
        min_reduced_cost=(
            float(priced.columns.reduced_costs.min()) - convexity_dual
            if len(priced.columns) > 0
            else None
        ),
        seconds=seconds,
        search_details=details,
    )


def _log_iteration(info: IterationInfo) -> None:
    """One line of the progress log."""
    logger.info(
        "iteration %d  %.2f s  LP %s  pricing %s  columns +%d / %d  LP value %.6g",
        info.iteration,
        info.elapsed_seconds,
        _seconds(info.relaxation_seconds),
        _seconds(info.pricing_seconds),
        info.new_columns,
        info.total_columns,
        info.objective,
    )


def _log_end(result: ColumnGenerationResult) -> None:
    """The last line of the progress log: how the run ended."""
    statistics = result.statistics
    logger.info(
        "%s after %d iterations, %.2f s (LP %.2f s, pricing %.2f s), %d columns generated, "
        "LP value %s",
        result.status.name,
        result.iterations,
        statistics.total_seconds,
        statistics.relaxation_seconds,
        statistics.pricing_seconds,
        statistics.generated_columns,
        "-" if result.objective is None else f"{result.objective:.6g}",
    )


def _seconds(seconds: float | None) -> str:
    """A time of the log; ``-`` when not measured."""
    return "-" if seconds is None else f"{seconds:.3f} s"
