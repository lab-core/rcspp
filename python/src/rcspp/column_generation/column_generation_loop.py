#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The column generation loop: solve the master LP, price its duals, add columns."""

from __future__ import annotations

import logging
import math
import operator
import time
from dataclasses import dataclass, replace
from enum import Enum, auto
from typing import TYPE_CHECKING, Any, cast

import numpy as np
import numpy.typing as npt

# The LP solvers' packages are imported only to type the model a user passes. The annotations
# naming them are never evaluated (the __future__ import above), or Python before 3.14 would
# fail to import this module.
if TYPE_CHECKING:
    import gurobipy
    import highspy

from .._core.graph import ColumnArrays
from ..graph import ResourceGraph
from .graph_pricer import GraphPricer, Stages
from .master_solver import MasterSolver, SolverStatus
from .master_solvers import GurobipyMasterSolver, HighspyMasterSolver
from .params import ColumnGenerationParams
from .pricer import Pricer, PricingRequest, PricingResult
from .stabilization import StabilizationContext
from .statistics import IterationInfo, PricerInfo, Statistics
from .types import FloatArray, IntArray

#: Where the progress log goes (``ColumnGenerationParams.log_frequency``).
logger = logging.getLogger("rcspp.column_generation")

# The columns of a batch the stabilized check drops whole: read-only, so one serves all.
_NO_COLUMNS = ColumnArrays([], [], [0], [], [])


class ColumnGenerationStatus(Enum):
    """How a run ended."""

    #: No improving column exists, and every pricer proved it.
    Optimal = auto()
    #: No new column, but some pricer did not prove that none improves.
    NotProven = auto()
    #: The master LP, with the columns it has so far, has no feasible solution. This does not
    #: prove the problem infeasible: add starting columns or slack variables to the model.
    RestrictedMasterInfeasible = auto()
    #: The master LP is unbounded. Some column can be used without limit at a negative cost.
    #: More columns cannot bound it, so the problem itself is unbounded; look for a missing
    #: convexity row or bound.
    Unbounded = auto()
    #: Stopped by ``ColumnGenerationParams.timeout_s``, in LP or pricing.
    TimeLimit = auto()
    #: Stopped by ``ColumnGenerationParams.max_iterations``.
    IterationLimit = auto()
    #: Stopped by ``ColumnGenerationParams.on_iteration``, which returned ``True`` on an
    #: iteration that did not prove the LP optimal (on one that did, the run is ``Optimal``).
    Stopped = auto()
    #: An LP solve failed for another reason (numerical trouble...).
    SolverError = auto()


@dataclass(frozen=True, eq=False, kw_only=True)
class ColumnGenerationResult:
    """Result of a run."""

    #: How the run ended.
    status: ColumnGenerationStatus
    #: Value of the last master LP solved (``None`` when none was), as a minimization. For a
    #: maximizing model, it is the negated value of the model (its own -4 gives 4.0), and so is
    #: :attr:`final_mip_objective`.
    objective: float | None
    #: Number of completed LP solves (a failed last solve is not counted).
    number_of_iterations: int
    #: Counters and times.
    statistics: Statistics
    #: The final MIP's status, ``None`` when it was not asked for (``run(end_with_mip=True)``).
    final_mip_status: SolverStatus | None = None
    #: The value of the best solution the final MIP found, whatever its status (a time
    #: limit reached with a solution, say): optimal only when ``final_mip_status`` is
    #: ``SolverStatus.Optimal``. ``None`` when it found none, or was not asked for; the model
    #: holds the solution.
    final_mip_objective: float | None = None


@dataclass(frozen=True, eq=False)
class MasterColumn:
    """A column the loop generated, as :attr:`ColumnGeneration.columns` lists it."""

    #: Its index in the user's model.
    column_id: int
    #: The index of its pricer, as :meth:`ColumnGeneration.add_pricer` returned it.
    pricer: int
    #: Its cost, as a minimization. For a maximizing model, it is the negated cost the column
    #: has in the model (the graph's arc costs are then the negated profits).
    cost: float
    #: The nodes of its path; empty when the pricer gave none.
    path_node_ids: tuple[int, ...]
    #: The arcs of its path; empty when the pricer gave none.
    path_arc_ids: tuple[int, ...]


@dataclass(frozen=True, eq=False)
class GeneratedColumns:
    """Every column the loop generated, as :meth:`ColumnGeneration.column_arrays` gives
    them: in the order they came in, as arrays, all read-only."""

    #: The columns as their pricers returned them, with their costs (as a minimization, as
    #: :attr:`MasterColumn.cost`), their reduced costs when they were generated, their rows
    #: without the convexity row's 1, and their paths. Their ``proven`` and
    #: ``best_reduced_cost`` mean nothing here: the columns come from several pricing calls.
    columns: ColumnArrays
    #: Each column's index in the user's model (:attr:`MasterColumn.column_id`).
    column_ids: IntArray
    #: Each column's pricer (:attr:`MasterColumn.pricer`).
    pricers: IntArray


# How a run ends when the master LP was not solved to optimality.
_STATUS_AFTER_FAILED_SOLVE = {
    SolverStatus.Infeasible: ColumnGenerationStatus.RestrictedMasterInfeasible,
    SolverStatus.Unbounded: ColumnGenerationStatus.Unbounded,
    SolverStatus.TimeLimit: ColumnGenerationStatus.TimeLimit,
    SolverStatus.Other: ColumnGenerationStatus.SolverError,
}


def _checked(status: object, method: str) -> SolverStatus:
    """The status of a solve, checked: a master solver written in Python may answer
    anything, which would fail far from its cause."""
    if not isinstance(status, SolverStatus):
        raise TypeError(
            f"MasterSolver.{method}: expected a SolverStatus, got {type(status).__name__}"
        )

    return status


def _stops(answer: object) -> bool:
    """Whether the hook's answer stops the run: ``True``, or numpy's, which a hook that
    compares the duals returns."""
    # numpy's booleans are singletons, as Python's are.
    return answer is True or answer is np.True_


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
        ValueError: When the ``highspy`` or ``gurobipy`` model is not an LP, as
            :class:`HighspyMasterSolver` and :class:`GurobipyMasterSolver` define it.
    """

    def __init__(
        self,
        model: highspy.Highs | gurobipy.Model | MasterSolver,
        params: ColumnGenerationParams = ColumnGenerationParams(),
    ) -> None:
        # Checked: a wrong argument would otherwise fail deep inside the first run.
        if not isinstance(cast(object, params), ColumnGenerationParams):
            raise TypeError("ColumnGeneration: expected ColumnGenerationParams")

        self._master_solver = _as_master_solver(model)
        self._params = params

        # Each pricer and its convexity row.
        self._pricers: list[tuple[Pricer, int | None]] = []

        # The columns generated, as they came: each batch's pricer, the model index of its first
        # column, and its columns. Never removed for now.
        self._batches: list[tuple[int, int, ColumnArrays]] = []
        self._number_of_columns = 0

        # The batches as columns, the first so many of them; joined as arrays, built at the
        # first read after a batch came in.
        self._master_columns: list[MasterColumn] = []
        self._converted_batches = 0
        self._generated_columns: GeneratedColumns | None = None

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

    def add_graph_pricer(
        self,
        graph: ResourceGraph,
        stages: Stages | None = None,
        convexity_row: int | None = None,
    ) -> int:
        """Adds a :class:`GraphPricer` over ``graph``: ``add_pricer(GraphPricer(graph,
        stages), convexity_row)``.

        For its other arguments (``cost_index``, ``preprocess``), build the
        :class:`GraphPricer` and pass it to :meth:`add_pricer`.

        Args:
            graph: The pricing graph, as :class:`GraphPricer` takes it.
            stages: An algorithm (its name or an ``Algorithm``), a :class:`PricingStage`, a
                :class:`StageFunction`, or a sequence of them; one ``simple`` stage by default.
            convexity_row: As :meth:`add_pricer` takes it.

        Returns:
            The pricer's index, which :attr:`MasterColumn.pricer` gives.

        Raises:
            TypeError: As :class:`GraphPricer` and :meth:`add_pricer` raise it.
            ValueError: As :class:`GraphPricer` raises it.
        """
        return self.add_pricer(GraphPricer(graph, stages), convexity_row)

    @property
    def columns(self) -> list[MasterColumn]:
        """The columns the loop generated, in the order they came in.

        Each has its index in the user's model, its pricer, its cost and its path.

        A new list at each read, of columns built once: only those that came in since
        the last read are new.
        """
        columns = self._master_columns

        for pricer, first, batch in self._batches[self._converted_batches :]:
            costs = batch.column_costs.tolist()
            node_starts, node_ids = batch.path_node_starts.tolist(), batch.path_node_ids.tolist()
            arc_starts, arc_ids = batch.path_arc_starts.tolist(), batch.path_arc_ids.tolist()

            for position, cost in enumerate(costs):
                columns.append(
                    MasterColumn(
                        column_id=first + position,
                        pricer=pricer,
                        cost=cost,
                        path_node_ids=tuple(
                            node_ids[node_starts[position] : node_starts[position + 1]]
                        ),
                        path_arc_ids=tuple(
                            arc_ids[arc_starts[position] : arc_starts[position + 1]]
                        ),
                    )
                )

        self._converted_batches = len(self._batches)
        return list(columns)

    def column_arrays(self) -> GeneratedColumns:
        """Every column the loop generated, in the order of :attr:`columns`, as arrays.

        Cheaper to read often (from an iteration hook, say) than :attr:`columns`, which keeps
        one object per column and copies their list at each read. Built at the first call after
        new columns came in, then the same object until more come.
        """
        if self._generated_columns is None:
            self._generated_columns = _joined(self._batches)

        return self._generated_columns

    def run(self, end_with_mip: bool = False) -> ColumnGenerationResult:
        """Runs column generation until convergence or a limit.

        The model must stay an LP during a run: mark variables integer (the user's own, or
        generated columns through :attr:`columns`) after the last run, and back to continuous
        before running again. An exception from a pricer, the master solver or the
        ``on_iteration`` hook ends the run and is raised from here.

        Args:
            end_with_mip: Then solves the model once more, however the loop ended, with the
                generated columns integer (:meth:`MasterSolver.solve_integer`): a heuristic,
                since the best plan may need columns the loop never generated. Only the
                loop's columns become integer; the user's own variables (starting columns,
                slacks) stay as they are. The solve runs under the model's own settings: set
                a time limit on the model first. The model then holds its solution, and the
                generated columns stay integer until this loop's next run. A new
                ``ColumnGeneration`` over the model refuses them: make them continuous first.

        Returns:
            How the run ended, the last LP's value, the counters and times and, with
            ``end_with_mip``, the final MIP's status and value. The columns are in
            :attr:`columns`.

        Raises:
            NotImplementedError: When ``end_with_mip`` is true and the master solver has no
                integer solve, before the loop starts.
            ValueError: When the master solver's duals are not one finite value per row, or the
                stabilization's are not, or a column already has an entry in its pricer's
                convexity row; from the provided master solvers, when the model is no longer an
                LP, or a column has a cost or a coefficient that is not finite.
            IndexError: When a pricer's convexity row is not a row of the master, or an arc's
                or a column's row is not one.
            TypeError: When a solve of the master solver answers anything but a
                :class:`SolverStatus`, its ``add_columns`` anything but an integer, a pricer
                anything but a :class:`PricingResult` holding a :class:`ColumnArrays`, or the
                stabilization anything but ``None`` or an array of numbers.
        """
        # Checked first: an error after a long loop would waste it.
        if end_with_mip and type(self._master_solver).solve_integer is MasterSolver.solve_integer:
            raise NotImplementedError(
                f"ColumnGeneration.run: end_with_mip=True needs an integer solve, and "
                f"{type(self._master_solver).__name__} does not override MasterSolver.solve_integer"
            )

        start = time.perf_counter()
        logs = self._params.log_frequency > 0

        if logs:
            _log_start(len(self._pricers), self._number_of_columns, self._params.timeout_s)

        result = self._iterate(start)

        if not end_with_mip:
            return result

        # The final MIP may run long, under the model's own time limit.
        if logs:
            _log_final_mip_start(self._number_of_columns)

        final_mip_start = time.perf_counter()
        final_mip_status = _checked(self._master_solver.solve_integer(), "solve_integer")

        # A solve stopped by its time limit usually has a solution too; +inf means none.
        value = self._master_solver.objective()
        final_mip_objective = value if math.isfinite(value) else None
        final_mip_seconds = time.perf_counter() - final_mip_start

        statistics = replace(result.statistics, final_mip_seconds=final_mip_seconds)
        result = replace(
            result,
            statistics=statistics,
            final_mip_status=final_mip_status,
            final_mip_objective=final_mip_objective,
        )

        if logs:
            _log_final_mip(final_mip_status, final_mip_seconds, final_mip_objective)

        return result

    @property
    def params(self) -> ColumnGenerationParams:
        """The options."""
        return self._params

    @property
    def master_solver(self) -> MasterSolver:
        """The master solver the loop works through.

        It is the one given, or the :class:`HighspyMasterSolver` or
        :class:`GurobipyMasterSolver` built over the model given, to read its
        :attr:`~HighspyMasterSolver.number_of_retried_solves`, say.

        Its :meth:`~MasterSolver.duals` are those of the last LP solve as the pricers saw
        them (negated for a maximizing model); after a run that added columns since, or after
        the final MIP, they may raise, as :meth:`MasterSolver.duals` allows. It is for
        reading: columns added through it are not in :attr:`columns`.
        """
        return self._master_solver

    # MARK: Inside

    def _iterate(self, start: float) -> ColumnGenerationResult:
        """The loop itself: solve, price, add columns, until convergence or a limit."""
        params, solver = self._params, self._master_solver
        master_seconds = column_add_seconds = pricing_seconds = search_seconds = 0.0

        # Never below the LP solver's own tolerance, or a column it leaves out would come back
        # forever.
        reduced_cost_tolerance = max(params.reduced_cost_tolerance, solver.dual_tolerance())

        status = ColumnGenerationStatus.SolverError
        objective: float | None = None
        iterations = number_of_generated_columns = number_of_mispricings = 0
        wants_info = params.on_iteration is not None or params.log_frequency > 0
        last_info: IterationInfo | None = None

        # The last round priced, which the stabilization sees; and whether its fallback
        # warned yet.
        pricing_rounds = 0
        priced_duals: FloatArray | None = None
        priced_stabilized = False
        priced_pricers: tuple[PricerInfo, ...] = ()
        priced_columns: tuple[ColumnArrays, ...] = ()
        warned = False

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
            master_start = time.perf_counter()
            solver_status = _checked(solver.solve(remaining), "solve")

            if solver_status != SolverStatus.Optimal:
                master_seconds += time.perf_counter() - master_start
                status = _STATUS_AFTER_FAILED_SOLVE[solver_status]
                break

            # Read its value and duals. A stabilization sees them again after the next solve: a
            # copy then, since a master solver may fill the same array at each solve.
            iterations += 1
            objective = solver.objective()

            if params.stabilization is None:
                duals = np.asarray(solver.duals(), dtype=np.float64)
            else:
                duals = np.array(solver.duals(), dtype=np.float64)

            iteration_master_seconds = time.perf_counter() - master_start
            self._check_duals(duals)

            # Price and add the columns found, in rounds while the stabilization's duals add
            # none: the pricers' time and their searches', and the master's in adding the
            # columns.
            lp_duals = _read_only(duals)
            iteration_mispricings = 0
            iteration_pricing_seconds = iteration_search_seconds = adding_seconds = 0.0

            while True:
                # The duals to price: the stabilization's, or the LP's when it returns None or
                # after too many mispricings.
                stabilized: FloatArray | None = None

                if params.stabilization is not None:
                    if iteration_mispricings < params.max_mispricings_per_iteration:
                        context = StabilizationContext(
                            iteration=iterations,
                            pricing_round=pricing_rounds + 1,
                            lp_duals=lp_duals,
                            lp_objective=objective,
                            number_of_mispricings=iteration_mispricings,
                            priced_duals=priced_duals,
                            stabilized=priced_stabilized,
                            pricers=priced_pricers,
                            columns=priced_columns,
                        )
                        stabilized = _stabilized_duals(params.stabilization(context), duals)
                    elif not warned:
                        logger.warning(
                            "iteration %d: %d mispricings in a row, pricing at the LP's duals; "
                            "the stabilization should return None sooner, or "
                            "max_mispricings_per_iteration be higher",
                            iterations,
                            params.max_mispricings_per_iteration,
                        )
                        warned = True

                # The pricers get read-only duals: what they price is what the next
                # stabilization sees.
                priced_duals = lp_duals if stabilized is None else _read_only(stabilized)
                (
                    number_of_new_columns,
                    proven,
                    pricers,
                    pricer_columns,
                    seconds,
                    searched,
                    added,
                ) = self._price(
                    priced_duals,
                    None if stabilized is None else lp_duals,
                    start,
                    reduced_cost_tolerance,
                    wants_info or params.stabilization is not None,
                )
                adding_seconds += added
                iteration_pricing_seconds += seconds
                iteration_search_seconds += searched
                pricing_rounds += 1
                priced_stabilized = stabilized is not None
                priced_pricers = pricers
                priced_columns = pricer_columns

                # A round at the LP's duals, or one that added columns, ends the iteration.
                if stabilized is None or number_of_new_columns > 0:
                    break

                # A mispricing: the same LP, priced again while time is left.
                iteration_mispricings += 1

                if time.perf_counter() - start >= params.timeout_s:
                    break

            master_seconds += iteration_master_seconds
            column_add_seconds += adding_seconds
            pricing_seconds += iteration_pricing_seconds
            search_seconds += iteration_search_seconds
            number_of_generated_columns += number_of_new_columns
            number_of_mispricings += iteration_mispricings

            # Only a round at the LP's duals proves them optimal for the full master.
            converged = stabilized is None and number_of_new_columns == 0 and proven

            if wants_info:
                last_info = IterationInfo(
                    iteration=iterations,
                    objective=objective,
                    number_of_new_columns=number_of_new_columns,
                    number_of_columns=self._number_of_columns,
                    elapsed_seconds=time.perf_counter() - start,
                    master_seconds=iteration_master_seconds,
                    column_add_seconds=adding_seconds,
                    pricing_seconds=iteration_pricing_seconds,
                    number_of_mispricings=iteration_mispricings,
                    pricers=pricers,
                    duals=duals.copy(),
                )

                if params.log_frequency > 0 and iterations % params.log_frequency == 0:
                    _log_iteration(last_info)

                # The user's hook may stop the run; on an iteration that proved the LP optimal,
                # the run keeps its proof.
                if params.on_iteration is not None and _stops(params.on_iteration(last_info)):
                    status = (
                        ColumnGenerationStatus.Optimal
                        if converged
                        else ColumnGenerationStatus.Stopped
                    )
                    break

            # New columns: solve again.
            if number_of_new_columns > 0:
                continue

            if converged:
                status = ColumnGenerationStatus.Optimal
                break

            # Unproven, or mispricings until the time was up: the run's time limit may have
            # cut pricing short.
            status = (
                ColumnGenerationStatus.TimeLimit
                if time.perf_counter() - start >= params.timeout_s
                else ColumnGenerationStatus.NotProven
            )
            break

        result = ColumnGenerationResult(
            status=status,
            objective=objective,
            number_of_iterations=iterations,
            statistics=Statistics(
                number_of_generated_columns=number_of_generated_columns,
                number_of_mispricings=number_of_mispricings,
                total_seconds=time.perf_counter() - start,
                master_seconds=master_seconds,
                column_add_seconds=column_add_seconds,
                pricing_seconds=pricing_seconds,
                search_seconds=search_seconds,
            ),
        )

        if params.log_frequency > 0:
            # The last iteration, unless its line is out already, then how the run ended.
            if last_info is not None and last_info.iteration % params.log_frequency != 0:
                _log_iteration(last_info)

            _log_end(result)

        return result

    def _check_duals(self, duals: FloatArray) -> None:
        """Checks the master solver's duals: one finite value per row, and every
        pricer's convexity row among those rows.

        Raises:
            ValueError: When the duals are not one finite value per row.
            IndexError: When a convexity row is not a row of the master.
        """
        if duals.ndim != 1:
            raise ValueError("MasterSolver.duals: expected one value per row")

        # A NaN dual makes every reduced cost that uses it NaN: the search keeps no path but
        # still proves, and the run would end Optimal with no column.
        if not np.isfinite(duals).all():
            raise ValueError("MasterSolver.duals: the duals must be finite")

        # The duals give the number of rows, which a convexity row must be one of.
        for _, row in self._pricers:
            if row is not None and not 0 <= row < len(duals):
                raise IndexError(
                    f"ColumnGeneration: the convexity row {row} is not a row of the master "
                    f"({len(duals)} rows)"
                )

    def _price(
        self,
        duals: FloatArray,
        lp_duals: FloatArray | None,
        start: float,
        reduced_cost_tolerance: float,
        wants_info: bool,
    ) -> tuple[int, bool, tuple[PricerInfo, ...], tuple[ColumnArrays, ...], float, float, float]:
        """Prices every pricer once at ``duals`` and adds what they find: the number of
        columns added, whether every pricer's call is a proof at ``duals``, what each
        pricer did when ``wants_info`` (empty otherwise), each pricer's columns as it
        returned them, the time of the pricers' calls, that of their searches (their
        stages') and that of the master solver adding the columns.

        When ``duals`` are stabilized, ``lp_duals`` are the LP's: only the columns that
        improve at them are added.

        Raises:
            TypeError: When a pricer's answer is not a :class:`PricingResult`, or its columns
                not a :class:`ColumnArrays`.
            ValueError: When a column already has an entry in its pricer's convexity row.
        """
        pricers: list[PricerInfo] = []
        pricer_columns: list[ColumnArrays] = []
        number_of_new_columns = 0
        proven = True
        pricing_seconds = search_seconds = adding_seconds = 0.0

        for index, (pricer, convexity_row) in enumerate(self._pricers):
            # A column improves when its reduced cost, convexity dual included, is negative: the
            # pricer's reduced costs are at the duals priced, and so is its convexity dual.
            convexity_dual = float(duals[convexity_row]) if convexity_row is not None else 0.0
            pricing_start = time.perf_counter()
            request = PricingRequest(
                reduced_cost_threshold=convexity_dual - reduced_cost_tolerance,
                timeout_s=max(0.0, self._params.timeout_s - (pricing_start - start)),
            )

            priced = pricer.price(duals, request)
            seconds = time.perf_counter() - pricing_start

            # Checked: a pricer written in Python may return anything.
            if not isinstance(cast(object, priced), PricingResult):
                raise TypeError(
                    f"Pricer.price: expected a PricingResult, got {type(priced).__name__}"
                )

            pricing_seconds += seconds
            search_seconds += sum(stage.seconds for stage in priced.stages)

            columns = priced.columns

            if not isinstance(cast(object, columns), ColumnArrays):
                raise TypeError(
                    f"PricingResult.columns: expected a ColumnArrays, got {type(columns).__name__}"
                )

            # The loop puts the convexity entry in: checked before any column is dropped, so
            # that a broken pricer is caught whatever the duals.
            if convexity_row is not None and (columns.row_indices == convexity_row).any():
                raise ValueError(
                    "ColumnGeneration: a column already has an entry in its pricer's convexity row"
                )

            pricer_columns.append(columns)

            # Stabilized duals: a column that does not improve at the LP's would not move the
            # LP now.
            if lp_duals is not None:
                columns = _improving(columns, lp_duals, convexity_row, reduced_cost_tolerance)

            if wants_info:
                pricers.append(_pricer_info(priced, len(columns), convexity_dual, seconds))

            number_of_new_columns += len(columns)
            adding_seconds += self._add_columns(index, columns)

            # A pricer that leaves its proof to its columns, checked above, proves as they say.
            proves = priced.proven if priced.proven is not None else priced.columns.proven
            proven = proven and proves

        return (
            number_of_new_columns,
            proven,
            tuple(pricers),
            tuple(pricer_columns),
            pricing_seconds,
            search_seconds,
            adding_seconds,
        )

    def _add_columns(self, pricer: int, columns: ColumnArrays) -> float:
        """Adds a pricer's columns to the model in one master solver call, each with a 1
        in the pricer's convexity row, and records them; returns the time of that call.

        Raises:
            TypeError: When the master solver does not return an index.
        """
        if len(columns) == 0:
            return 0.0

        column_starts = columns.column_starts
        row_indices = columns.row_indices
        row_coefficients = columns.row_coefficients
        convexity_row = self._pricers[pricer][1]

        if convexity_row is not None:
            column_starts, row_indices, row_coefficients = _with_convexity_entries(
                column_starts, row_indices, row_coefficients, convexity_row
            )

        adding_start = time.perf_counter()
        first = self._master_solver.add_columns(
            columns.column_costs, column_starts, row_indices, row_coefficients
        )
        adding_seconds = time.perf_counter() - adding_start

        # Checked: a wrong index would fail only when the columns are read, after the run.
        try:
            first = operator.index(first)
        except TypeError:
            raise TypeError(
                "MasterSolver.add_columns: expected the first new column's index, got "
                f"{type(first).__name__}"
            ) from None

        self._batches.append((pricer, first, columns))
        self._number_of_columns += len(columns)
        self._generated_columns = None
        return adding_seconds


def _joined(batches: list[tuple[int, int, ColumnArrays]]) -> GeneratedColumns:
    """The batches as one set of arrays: each batch's starts shifted by the entries before
    it, its model indices from its first."""
    arrays = [batch for _, _, batch in batches]
    columns = ColumnArrays(
        _concatenated([batch.column_costs for batch in arrays], np.float64),
        _concatenated([batch.reduced_costs for batch in arrays], np.float64),
        _joined_starts([batch.column_starts for batch in arrays]),
        _concatenated([batch.row_indices for batch in arrays], np.int64),
        _concatenated([batch.row_coefficients for batch in arrays], np.float64),
        path_arc_starts=_joined_starts([batch.path_arc_starts for batch in arrays]),
        path_arc_ids=_concatenated([batch.path_arc_ids for batch in arrays], np.int64),
        path_node_starts=_joined_starts([batch.path_node_starts for batch in arrays]),
        path_node_ids=_concatenated([batch.path_node_ids for batch in arrays], np.int64),
    )
    column_ids = _concatenated(
        [np.arange(first, first + len(batch)) for _, first, batch in batches], np.int64
    )
    pricers = _concatenated([np.full(len(batch), pricer) for pricer, _, batch in batches], np.int64)

    # Read-only, as the columns' own arrays are.
    column_ids.flags.writeable = False
    pricers.flags.writeable = False
    return GeneratedColumns(columns, column_ids, pricers)


def _concatenated(parts: list[Any], dtype: Any) -> Any:
    """The arrays one after the other, of ``dtype``; empty without any."""
    return np.concatenate([np.zeros(0, dtype=dtype), *parts]).astype(dtype, copy=False)


def _joined_starts(parts: list[IntArray]) -> IntArray:
    """Start arrays of consecutive batches as one: each batch's shifted by the entries of
    those before it, its leading 0 dropped."""
    joined = [np.zeros(1, dtype=np.int64)]
    offset = 0

    for starts in parts:
        joined.append(starts[1:] + offset)
        offset += int(starts[-1])

    return np.concatenate(joined)


def _as_master_solver(model: object) -> MasterSolver:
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


def _with_convexity_entries(
    column_starts: IntArray,
    row_indices: IntArray,
    row_coefficients: FloatArray,
    convexity_row: int,
) -> tuple[IntArray, IntArray, FloatArray]:
    """The columns with a 1 in their pricer's ``convexity_row``, after each column's own
    entries."""
    # Column j's entries move down by j, its 1 right after them.
    count = len(column_starts) - 1
    new_starts = column_starts + np.arange(count + 1)
    added = new_starts[1:] - 1
    kept = np.ones(len(row_indices) + count, dtype=bool)
    kept[added] = False

    all_rows = np.empty(len(kept), dtype=np.int64)
    all_rows[kept] = row_indices
    all_rows[added] = convexity_row
    all_coefficients = np.ones(len(kept))
    all_coefficients[kept] = row_coefficients
    return new_starts, all_rows, all_coefficients


# MARK: Stabilization


def _read_only(array: FloatArray) -> FloatArray:
    """A view of ``array`` that cannot be written through: no copy."""
    view = array.view()
    view.flags.writeable = False
    return view


def _stabilized_duals(answer: object, lp_duals: FloatArray) -> FloatArray | None:
    """The duals the stabilization answered, checked and copied (the user may change
    their array later): ``None`` for the LP's own, when it answered ``None`` or the LP's
    duals by value.

    Raises:
        TypeError: When ``answer`` is not ``None`` or an array of numbers (integers or
            floats).
        ValueError: When it does not have one value per row, or a value is not finite.
    """
    if answer is None:
        return None

    # Numbers only: numpy would also read strings, booleans and complex numbers as floats.
    try:
        given = np.asarray(answer)
    except (TypeError, ValueError):
        given = None

    if given is None or given.dtype.kind not in "iuf":
        dtype = "" if given is None else f" (dtype {given.dtype})"
        raise TypeError(
            "ColumnGenerationParams.stabilization: expected None or an array of numbers, got "
            f"{type(answer).__name__}{dtype}"
        )

    duals = np.array(given, dtype=np.float64, copy=True)

    rows = len(lp_duals)

    if duals.shape != (rows,):
        raise ValueError(
            f"ColumnGenerationParams.stabilization: expected one dual per row ({rows}), got "
            f"shape {duals.shape}"
        )

    if not np.isfinite(duals).all():
        raise ValueError("ColumnGenerationParams.stabilization: the duals must be finite")

    return None if np.array_equal(duals, lp_duals) else duals


def _improving(
    columns: ColumnArrays, lp_duals: FloatArray, convexity_row: int | None, tolerance: float
) -> ColumnArrays:
    """The columns whose reduced cost at ``lp_duals``, convexity dual included, is below
    minus ``tolerance``: ``columns`` itself when all are."""
    count = len(columns)
    row_indices = columns.row_indices

    # A row out of range is the master solver's to refuse, with its own message.
    if count == 0 or (len(row_indices) > 0 and row_indices.max() >= len(lp_duals)):
        return columns

    # From the costs the master pays, not from the pricer's reduced costs: summed per
    # column by bincount, which an empty column (a path without rows) does not trouble.
    owners = np.repeat(np.arange(count), np.diff(columns.column_starts))
    dual_sums = np.bincount(
        owners, weights=columns.row_coefficients * lp_duals[row_indices], minlength=count
    )
    reduced_costs = columns.column_costs - dual_sums

    if convexity_row is not None:
        reduced_costs -= lp_duals[convexity_row]

    kept = reduced_costs < -tolerance

    if kept.all():
        return columns

    # All dropped, as at a mispricing: no new arrays.
    if not kept.any():
        return _NO_COLUMNS

    return _kept(columns, kept)


def _kept(columns: ColumnArrays, kept: npt.NDArray[np.bool_]) -> ColumnArrays:
    """The columns where ``kept`` is true, with their entries, arcs and nodes."""
    column_starts, entries = _cut(columns.column_starts, kept)
    path_arc_starts, arcs = _cut(columns.path_arc_starts, kept)
    path_node_starts, nodes = _cut(columns.path_node_starts, kept)
    return ColumnArrays(
        columns.column_costs[kept],
        columns.reduced_costs[kept],
        column_starts,
        columns.row_indices[entries],
        columns.row_coefficients[entries],
        path_arc_starts=path_arc_starts,
        path_arc_ids=columns.path_arc_ids[arcs],
        path_node_starts=path_node_starts,
        path_node_ids=columns.path_node_ids[nodes],
        proven=columns.proven,
    )


def _cut(starts: IntArray, kept: npt.NDArray[np.bool_]) -> tuple[IntArray, npt.NDArray[np.bool_]]:
    """For compressed sparse arrays cut by ``starts``, the starts of the columns kept
    and which of the items to keep."""
    lengths = np.diff(starts)
    new_starts = np.zeros(np.count_nonzero(kept) + 1, dtype=np.int64)
    np.cumsum(lengths[kept], out=new_starts[1:])
    return new_starts, np.repeat(kept, lengths)


# MARK: Statistics and the log


def _pricer_info(
    priced: PricingResult, added: int, convexity_dual: float, seconds: float
) -> PricerInfo:
    """What a pricer did, from its answer and the number of its columns added."""
    # With columns, the best reduced cost of the call is that of the best column; a pricer's
    # best_reduced_cost may be another number, a bound over the paths it did not return.
    columns = priced.columns
    return PricerInfo(
        status=priced.status,
        proven=priced.proven if priced.proven is not None else columns.proven,
        number_of_new_columns=added,
        min_reduced_cost=(
            float(columns.reduced_costs.min()) - convexity_dual if len(columns) > 0 else None
        ),
        seconds=seconds,
        stages=priced.stages,
    )


def _log_start(pricers: int, columns: int, timeout_s: float) -> None:
    """The first line of the progress log: what the run starts from."""
    logger.info(
        "run started: %d pricers, %d generated columns so far, %s",
        pricers,
        columns,
        "no time limit" if math.isinf(timeout_s) else f"time limit {timeout_s:g} s",
    )


def _log_iteration(info: IterationInfo) -> None:
    """One line of the progress log; the mispricings only when there were some."""
    logger.info(
        "iteration %d  %.2f s  master %.3f s  adds %.3f s  pricing %.3f s  columns +%d / %d  "
        "LP value %.6g%s",
        info.iteration,
        info.elapsed_seconds,
        info.master_seconds,
        info.column_add_seconds,
        info.pricing_seconds,
        info.number_of_new_columns,
        info.number_of_columns,
        info.objective,
        f"  mispricings {info.number_of_mispricings}" if info.number_of_mispricings > 0 else "",
    )


def _log_end(result: ColumnGenerationResult) -> None:
    """The last line of the progress log: how the run ended; the mispricings only when there
    were some."""
    statistics = result.statistics
    logger.info(
        "%s after %d iterations, %.2f s (master %.2f s, adds %.2f s, pricing %.2f s of which "
        "search %.2f s), %d columns generated, LP value %s%s",
        result.status.name,
        result.number_of_iterations,
        statistics.total_seconds,
        statistics.master_seconds,
        statistics.column_add_seconds,
        statistics.pricing_seconds,
        statistics.search_seconds,
        statistics.number_of_generated_columns,
        "-" if result.objective is None else f"{result.objective:.6g}",
        (
            f", mispricings {statistics.number_of_mispricings}"
            if statistics.number_of_mispricings > 0
            else ""
        ),
    )


def _log_final_mip_start(columns: int) -> None:
    """The line of the progress log before the final MIP."""
    logger.info("final MIP started: %d generated columns", columns)


def _log_final_mip(status: SolverStatus, seconds: float, objective: float | None) -> None:
    """The line of the progress log after the final MIP."""
    logger.info(
        "final MIP %s, %.2f s, value %s",
        status.name,
        seconds,
        "-" if objective is None else f"{objective:.6g}",
    )
