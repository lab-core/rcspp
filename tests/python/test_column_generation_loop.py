#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The pure-Python column generation loop over master solvers and pricers written in
Python, its options and its results."""

import gc
import logging
import math
import os
import re
import sys
import time
from collections.abc import Callable
from dataclasses import FrozenInstanceError, replace
from types import SimpleNamespace
from typing import Any, cast

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from column_generation_fakes import (  # noqa: E402
    Path,
    ScriptedMasterSolver,
    ScriptedPricer,
    add_columns,
    make_columns,
    make_path,
    proven_none,
)

from rcspp.column_generation import (  # noqa: E402
    ColumnArrays,
    ColumnGeneration,
    ColumnGenerationParams,
    ColumnGenerationResult,
    ColumnGenerationStatus,
    GraphPricer,
    IterationInfo,
    MasterSolver,
    PricingRequest,
    PricingResult,
    PricingStatus,
    SolverStatus,
    StabilizationContext,
    Statistics,
)
from rcspp.column_generation.types import FloatArray, IntArray  # noqa: E402
from rcspp.graph import ResourceGraph  # noqa: E402
from rcspp.resource import (  # noqa: E402
    AdditionExtensionFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

PATH_COST = 10.0

# The cost of the user's own variable that covers a row before any path does.
START_COST = 1e4


class CoverOneRow:
    """The smallest master with a real choice: one row "cover >= 1", covered at first by a
    variable of the user's model (which the master does not see); the pricer offers one path
    of cost 10 covering it while its dual is above 10 and the path is allowed.

    Before the path is in, the LP pays the user's variable; once it is, it costs 10.
    """

    def __init__(self, solver: ScriptedMasterSolver | None = None) -> None:
        self.solver = solver if solver else ScriptedMasterSolver()
        self.solver.make_rows(1, 1.0)
        self.pricer = PricerWithPath(self)
        self.path_allowed = True
        self.solver.on_solve = self.solve

    def loop(self, params: ColumnGenerationParams = ColumnGenerationParams()) -> ColumnGeneration:
        """A loop over the toy's master, with its pricer."""
        loop = ColumnGeneration(self.solver, params)
        loop.add_pricer(self.pricer)
        return loop

    @staticmethod
    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        has_path = len(lp.columns) > 0
        lp.objective_value = PATH_COST if has_path else START_COST
        lp.dual_values = [lp.objective_value]
        return SolverStatus.Optimal


class PricerWithPath(ScriptedPricer):
    """The pricer of CoverOneRow."""

    def __init__(self, toy: CoverOneRow) -> None:
        super().__init__(self.respond_with_path)
        self.toy = toy

    def respond_with_path(self, duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = proven_none()
        reduced_cost = PATH_COST - float(duals[0])

        if self.toy.path_allowed and reduced_cost < request.reduced_cost_threshold:
            result.columns = make_columns([make_path(PATH_COST, [(0, 1.0)], reduced_cost)])

        return result


class MisbehavingMasterSolver(ScriptedMasterSolver):
    """A scripted master solver whose duals can be replaced by a wrong answer."""

    def __init__(self) -> None:
        super().__init__()
        self.duals_answer: Any = None

    def duals(self) -> FloatArray:
        return super().duals() if self.duals_answer is None else self.duals_answer


def run_with_answer(answer: PricingResult) -> ColumnGenerationResult:
    """A run over one row whose pricer always gives `answer`."""
    solver = ScriptedMasterSolver()
    cg = ColumnGeneration(solver)
    solver.make_rows(1, 1.0)
    cg.add_pricer(ScriptedPricer(lambda duals, request: answer))
    return cg.run()


# MARK: The loop


def test_converges_to_the_path() -> None:
    toy = CoverOneRow()
    result = toy.loop().run()

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.number_of_iterations == 2
    assert result.objective == PATH_COST
    assert result.statistics.number_of_generated_columns == 1
    assert result.statistics.total_seconds >= 0.0

    # The rows are the model's; the columns came through add_columns.
    assert toy.solver.lower == [1.0] and toy.solver.upper == [math.inf]
    assert toy.solver.columns == [(0, PATH_COST, [(0, 1.0)])]

    # No convexity row: the threshold is minus the reduced-cost tolerance.
    assert len(toy.pricer.requests) == 2
    assert toy.pricer.requests[0].reduced_cost_threshold == -1e-9
    assert toy.pricer.seen_duals[0].dtype == np.float64
    assert toy.pricer.seen_duals[1].tolist() == [PATH_COST]


def test_threshold_includes_the_convexity_dual() -> None:
    solver = ScriptedMasterSolver()
    cg = ColumnGeneration(solver)
    solver.make_rows(1, 1.0)
    pricer = ScriptedPricer()
    assert cg.add_pricer(pricer, solver.convexity_row(4.0)) == 0
    assert solver.upper == [math.inf, 4.0]

    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        lp.dual_values = [12.0, 3.0]
        return SolverStatus.Optimal

    solver.on_solve = solve
    cg.run()

    assert pricer.requests[0].reduced_cost_threshold == pytest.approx(3.0 - 1e-9)
    assert pricer.seen_duals[0].tolist() == [12.0, 3.0]


def test_the_iteration_hook_keeps_what_it_is_given() -> None:
    toy = CoverOneRow()
    seen: list[IterationInfo] = []
    params = ColumnGenerationParams(on_iteration=seen.append)
    toy.loop(params).run()

    assert [info.iteration for info in seen] == [1, 2]
    assert [info.number_of_new_columns for info in seen] == [1, 0]
    assert [info.number_of_columns for info in seen] == [1, 1]
    assert seen[1].objective == PATH_COST
    assert seen[1].elapsed_seconds >= seen[0].elapsed_seconds >= 0.0

    with pytest.raises(AttributeError):
        seen[0].iteration = 5  # type: ignore[misc]


def test_the_iteration_hook_can_stop_the_run() -> None:
    # The hook stops the first run once; the second runs to the end.
    toy = CoverOneRow()
    stops = [True]
    loop = toy.loop(ColumnGenerationParams(on_iteration=lambda info: bool(stops and stops.pop())))
    result = loop.run()

    # Stopped after the first complete iteration: its column is in, not yet solved over.
    assert result.status == ColumnGenerationStatus.Stopped
    assert result.number_of_iterations == 1 and result.objective == START_COST
    assert len(loop.columns) == 1

    # Run again: it goes on from that column.
    result = loop.run()
    assert result.status == ColumnGenerationStatus.Optimal and result.objective == PATH_COST
    assert len(loop.columns) == 1


@pytest.mark.parametrize(
    ("proves", "status"),
    [(True, ColumnGenerationStatus.Optimal), (False, ColumnGenerationStatus.Stopped)],
)
def test_the_hook_stopping_the_iteration_without_columns_keeps_its_proof(
    proves: bool, status: ColumnGenerationStatus
) -> None:
    # The second iteration finds no column, and proves it or not; the hook stops it.
    toy = CoverOneRow()

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = toy.pricer.respond_with_path(duals, request)
        result.proven = result.proven and proves
        return result

    toy.pricer.respond = respond
    loop = toy.loop(
        ColumnGenerationParams(on_iteration=lambda info: info.number_of_new_columns == 0)
    )
    result = loop.run()

    assert result.status == status
    assert result.number_of_iterations == 2 and result.objective == PATH_COST


@pytest.mark.parametrize("answer", [True, np.True_])
def test_true_or_numpys_true_stops_the_run(answer: Any) -> None:
    # numpy's True is what a hook that compares the duals returns.
    toy = CoverOneRow()
    result = toy.loop(ColumnGenerationParams(on_iteration=lambda info: answer)).run()
    assert result.status == ColumnGenerationStatus.Stopped and result.number_of_iterations == 1


@pytest.mark.parametrize("answer", [None, False, np.False_, 1, "yes"])
def test_only_true_stops_the_run(answer: Any) -> None:
    toy = CoverOneRow()
    result = toy.loop(ColumnGenerationParams(on_iteration=lambda info: answer)).run()
    assert result.status == ColumnGenerationStatus.Optimal and result.number_of_iterations == 2


def test_the_iteration_limit_stops_the_run() -> None:
    toy = CoverOneRow()
    result = toy.loop(ColumnGenerationParams(max_iterations=1)).run()

    assert result.status == ColumnGenerationStatus.IterationLimit
    assert result.number_of_iterations == 1


def test_no_iteration_allowed_solves_nothing() -> None:
    toy = CoverOneRow()
    result = toy.loop(ColumnGenerationParams(max_iterations=0)).run()
    assert result.status == ColumnGenerationStatus.IterationLimit
    assert result.number_of_iterations == 0 and toy.solver.solve_calls == []


def test_timers_measure_the_lp_solves_and_the_pricing() -> None:
    def slow(lp: ScriptedMasterSolver) -> SolverStatus:
        time.sleep(0.02)
        return CoverOneRow.solve(lp)

    def slow_pricing(duals: FloatArray, request: PricingRequest) -> PricingResult:
        time.sleep(0.02)
        return toy.pricer.respond_with_path(duals, request)

    toy = CoverOneRow()
    toy.solver.on_solve = slow
    toy.pricer.respond = slow_pricing

    # Two iterations: each solves and prices once.
    statistics = toy.loop().run().statistics

    assert 0.04 <= statistics.master_seconds <= statistics.total_seconds
    assert 0.04 <= statistics.pricing_seconds <= statistics.total_seconds


def test_the_default_run_has_no_limit() -> None:
    params = ColumnGenerationParams()
    assert params.max_iterations == math.inf and params.timeout_s == math.inf
    toy = CoverOneRow()
    toy.loop().run()
    assert toy.solver.solve_calls[0] == math.inf
    assert toy.pricer.requests[0].timeout_s == math.inf


def test_the_time_left_caps_the_lp_solves_and_the_pricing() -> None:
    toy = CoverOneRow()
    toy.loop(ColumnGenerationParams(timeout_s=30.0)).run()

    assert 29.0 < toy.solver.solve_calls[0] <= 30.0
    assert 29.0 < toy.pricer.requests[0].timeout_s <= 30.0


def test_the_pricing_gets_the_time_the_lp_solve_left(monkeypatch: pytest.MonkeyPatch) -> None:
    # A clock that each LP solve moves 10 seconds on.
    clock = [0.0]

    def slow(lp: ScriptedMasterSolver) -> SolverStatus:
        clock[0] += 10.0
        return CoverOneRow.solve(lp)

    module = sys.modules[ColumnGeneration.__module__]
    monkeypatch.setattr(module, "time", SimpleNamespace(perf_counter=lambda: clock[0]))
    toy = CoverOneRow()
    toy.solver.on_solve = slow
    toy.loop(ColumnGenerationParams(timeout_s=30.0)).run()

    assert toy.solver.solve_calls[0] == 30.0
    assert toy.pricer.requests[0].timeout_s == 20.0


def test_a_run_without_time_stops_before_the_first_solve() -> None:
    toy = CoverOneRow()
    result = toy.loop(ColumnGenerationParams(timeout_s=0.0)).run()

    assert result.status == ColumnGenerationStatus.TimeLimit
    assert result.number_of_iterations == 0 and result.objective is None
    assert toy.solver.solve_calls == []


def test_pricing_cut_short_by_the_time_limit_is_a_time_limit() -> None:
    solver = ScriptedMasterSolver()
    cg = ColumnGeneration(solver, ColumnGenerationParams(timeout_s=0.05))
    solver.make_rows(1, 1.0)

    def out_of_time(duals: FloatArray, request: PricingRequest) -> PricingResult:
        time.sleep(request.timeout_s + 0.01)
        return PricingResult(status=PricingStatus.SolverLimit)

    cg.add_pricer(ScriptedPricer(out_of_time))
    result = cg.run()
    assert result.status == ColumnGenerationStatus.TimeLimit


@pytest.mark.parametrize(
    ("solver_status", "run_status"),
    [
        (SolverStatus.Infeasible, ColumnGenerationStatus.RestrictedMasterInfeasible),
        (SolverStatus.Unbounded, ColumnGenerationStatus.Unbounded),
        (SolverStatus.TimeLimit, ColumnGenerationStatus.TimeLimit),
        (SolverStatus.Other, ColumnGenerationStatus.SolverError),
    ],
)
def test_a_failed_lp_solve_ends_the_run(
    solver_status: SolverStatus, run_status: ColumnGenerationStatus
) -> None:
    toy = CoverOneRow()
    toy.solver.on_solve = lambda lp: solver_status
    result = toy.loop().run()

    assert result.status == run_status
    assert result.number_of_iterations == 0 and result.objective is None
    assert toy.pricer.requests == []


def test_a_status_that_is_not_a_solver_status_is_refused() -> None:
    toy = CoverOneRow()
    not_a_status: Any = 1
    toy.solver.on_solve = lambda lp: not_a_status
    message = "^MasterSolver.solve: expected a SolverStatus, got int$"

    with pytest.raises(TypeError, match=message):
        toy.loop().run()


def test_an_infeasible_start_is_left_as_it_is() -> None:
    solver = ScriptedMasterSolver()
    cg = ColumnGeneration(solver)
    solver.make_rows(1, 1.0)
    cg.add_pricer(ScriptedPricer())
    solver.on_solve = lambda lp: SolverStatus.Infeasible
    result = cg.run()

    assert result.status == ColumnGenerationStatus.RestrictedMasterInfeasible
    assert solver.columns == []


def test_a_starting_column_of_the_users_is_kept() -> None:
    # A variable of the user's model, cheaper than theirs at the start: not the loop's.
    toy = CoverOneRow()
    add_columns(toy.solver, [(12.0, [(0, 1.0)])])

    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        cheaper = len(lp.columns) > 1
        lp.objective_value = PATH_COST if cheaper else 12.0
        lp.dual_values = [lp.objective_value]
        return SolverStatus.Optimal

    toy.solver.on_solve = solve
    loop = toy.loop()
    result = loop.run()

    assert result.status == ColumnGenerationStatus.Optimal and result.objective == PATH_COST
    assert len(toy.solver.columns) == 2 and [column.column_id for column in loop.columns] == [1]


def test_the_reduced_cost_tolerance_is_never_below_the_solvers() -> None:
    toy = CoverOneRow()
    toy.solver.dual_tolerance_value = 1e-3
    toy.loop().run()
    assert toy.pricer.requests[0].reduced_cost_threshold == -1e-3

    # A tolerance above the solver's is kept.
    toy = CoverOneRow()
    toy.solver.dual_tolerance_value = 1e-6
    toy.loop(ColumnGenerationParams(reduced_cost_tolerance=1e-4)).run()
    assert toy.pricer.requests[0].reduced_cost_threshold == -1e-4


def test_the_default_params_are_filled_in() -> None:
    toy = CoverOneRow()
    loop = toy.loop()
    assert loop.params.reduced_cost_tolerance == 1e-9
    assert loop.params.on_iteration is None


def test_the_loop_keeps_the_params_it_was_given() -> None:
    toy = CoverOneRow()
    params = ColumnGenerationParams(max_iterations=1, reduced_cost_tolerance=1e-4)
    loop = toy.loop(params)

    # Frozen: a changed copy is another set of params, which the loop does not see.
    with pytest.raises(FrozenInstanceError):
        params.max_iterations = 5  # type: ignore[misc]

    assert replace(params, max_iterations=5).max_iterations == 5
    assert loop.params == params
    assert loop.run().status == ColumnGenerationStatus.IterationLimit
    assert toy.pricer.requests[0].reduced_cost_threshold == -1e-4


def test_the_master_solver_given_is_the_loops() -> None:
    toy = CoverOneRow()
    loop = toy.loop()
    assert loop.master_solver is toy.solver

    with pytest.raises(AttributeError):
        loop.master_solver = toy.solver  # type: ignore[misc]


def test_a_second_run_continues_from_the_columns_it_has() -> None:
    toy = CoverOneRow()
    loop = toy.loop()
    loop.run()
    result = loop.run()

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.number_of_iterations == 1 and result.statistics.number_of_generated_columns == 0
    assert len(toy.solver.columns) == 1


# MARK: What proves convergence


def test_proven_decides_whatever_the_status() -> None:
    assert run_with_answer(proven_none()).status == ColumnGenerationStatus.Optimal

    for status in PricingStatus:
        result = run_with_answer(PricingResult(proven=True, status=status))
        assert result.status == ColumnGenerationStatus.Optimal


@pytest.mark.parametrize(
    "answer",
    [
        PricingResult(proven=True, status=PricingStatus.Infeasible),
        PricingResult(proven=True, status=PricingStatus.NotApplicable),
    ],
)
def test_a_second_pricer_without_a_path_does_not_block_the_proof(answer: PricingResult) -> None:
    toy = CoverOneRow()
    loop = toy.loop()
    loop.add_pricer(ScriptedPricer(lambda duals, request: answer))
    result = loop.run()
    assert result.status == ColumnGenerationStatus.Optimal and result.objective == PATH_COST


@pytest.mark.parametrize(
    "answer",
    [PricingResult(status=status) for status in PricingStatus] + [PricingResult()],
)
def test_a_status_without_proven_proves_nothing(answer: PricingResult) -> None:
    result = run_with_answer(answer)
    assert result.status == ColumnGenerationStatus.NotProven


def proven_columns(proven: bool) -> ColumnArrays:
    """No column, and the columns' own flag."""
    return ColumnArrays([], [], [0], [], [], proven=proven)


@pytest.mark.parametrize(
    ("answer", "status"),
    [
        # Left at None, the result proves as its columns say.
        (PricingResult(columns=proven_columns(True)), ColumnGenerationStatus.Optimal),
        (PricingResult(columns=proven_columns(False)), ColumnGenerationStatus.NotProven),
        # Set, it overrides them, either way.
        (
            PricingResult(columns=proven_columns(True), proven=False),
            ColumnGenerationStatus.NotProven,
        ),
        (
            PricingResult(columns=proven_columns(False), proven=True),
            ColumnGenerationStatus.Optimal,
        ),
    ],
)
def test_the_columns_prove_unless_the_result_says_otherwise(
    answer: PricingResult, status: ColumnGenerationStatus
) -> None:
    assert run_with_answer(answer).status == status


def test_every_pricer_is_priced_and_all_must_prove() -> None:
    solver = ScriptedMasterSolver()
    cg = ColumnGeneration(solver)
    solver.make_rows(2, 1.0)
    proving, unproven = ScriptedPricer(), ScriptedPricer(lambda duals, request: PricingResult())
    cg.add_pricer(proving, solver.convexity_row(3.0))
    cg.add_pricer(unproven)
    solver.dual_values = [0.0, 0.0, 5.0]
    result = cg.run()

    assert result.status == ColumnGenerationStatus.NotProven
    assert len(proving.requests) == 1 and len(unproven.requests) == 1

    # Each pricer's threshold has its own convexity dual: the second has none.
    assert proving.requests[0].reduced_cost_threshold == pytest.approx(5.0 - 1e-9)
    assert unproven.requests[0].reduced_cost_threshold == pytest.approx(-1e-9)


def test_the_columns_found_go_to_the_pricer_that_found_them() -> None:
    solver = ScriptedMasterSolver()
    cg = ColumnGeneration(solver)
    solver.make_rows(2, 1.0)
    first_path, second_path = make_path(3.0, [(0, 1.0)], -1.0), make_path(4.0, [(1, 1.0)], -1.0)
    once = {"first": True, "second": True}

    def respond(name: str, path: Any) -> Any:
        def price(duals: FloatArray, request: PricingRequest) -> PricingResult:
            result = proven_none()

            if once[name]:
                once[name] = False
                result.columns = make_columns([path])

            return result

        return price

    cg.add_pricer(ScriptedPricer(respond("first", first_path)), solver.convexity_row(1.0))
    cg.add_pricer(ScriptedPricer(respond("second", second_path)))
    result = cg.run()

    assert result.number_of_iterations == 2 and result.statistics.number_of_generated_columns == 2

    # Only the first pricer has a convexity row, which the master fills in its columns.
    assert [(column.cost, column.entries) for column in solver.columns] == [
        (3.0, [(0, 1.0), (2, 1.0)]),
        (4.0, [(1, 1.0)]),
    ]
    assert [(column.pricer, column.column_id) for column in cg.columns] == [(0, 0), (1, 1)]


# MARK: Stabilization

CHEAP = 5.0
DEAR = 15.0

# The LP's dual before the cheap path is in; once it is, the dual is its cost.
FIRST_DUAL = 10.0

Stabilization = Callable[[StabilizationContext], Any]


class CoverWithTwoPaths:
    """One row "cover >= 1", and a pricer that offers two paths covering it, of cost 5
    and 15, whenever their reduced cost at the duals it receives is below the threshold.

    The LP's dual is 10 until the cheap path is in, 5 after: the cheap path improves at
    the first LP's duals, the dear one never does, but both do at duals doubled.
    """

    def __init__(self) -> None:
        self.solver = ScriptedMasterSolver()
        self.solver.make_rows(1, 1.0)
        self.solver.on_solve = self.solve
        self.pricer = ScriptedPricer(self.respond)
        self.contexts: list[StabilizationContext] = []
        self.seen: list[IterationInfo] = []

    def loop(self, stabilization: Stabilization, **options: Any) -> ColumnGeneration:
        """A loop over the toy with `stabilization`, which records each context it
        sees."""

        def recorded(context: StabilizationContext) -> Any:
            self.contexts.append(context)
            return stabilization(context)

        params = ColumnGenerationParams(
            stabilization=recorded, on_iteration=self.seen.append, **options
        )
        loop = ColumnGeneration(self.solver, params)
        loop.add_pricer(self.pricer)
        return loop

    @staticmethod
    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        has_cheap = any(column.cost == CHEAP for column in lp.columns)
        lp.dual_values = [CHEAP if has_cheap else FIRST_DUAL]
        lp.objective_value = lp.dual_values[0]
        return SolverStatus.Optimal

    @staticmethod
    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        paths = [make_path(cost, [(0, 1.0)], cost - float(duals[0])) for cost in (CHEAP, DEAR)]
        result = proven_none()
        result.columns = make_columns(
            [path for path in paths if path.reduced_cost < request.reduced_cost_threshold]
        )
        return result


def doubled_until_a_mispricing(context: StabilizationContext) -> FloatArray | None:
    """Twice the LP's duals, then the LP's own after a mispricing."""
    return None if context.number_of_mispricings > 0 else 2.0 * context.lp_duals


def test_a_stabilized_round_adds_only_the_columns_improving_at_the_lp_duals() -> None:
    toy = CoverWithTwoPaths()
    loop = toy.loop(doubled_until_a_mispricing)
    result = loop.run()

    # Priced at 20: both paths returned, the dear one dropped, since 15 - 10 > 0.
    assert toy.pricer.seen_duals[0].tolist() == [2 * FIRST_DUAL]
    assert toy.solver.columns == [(0, CHEAP, [(0, 1.0)])]
    assert toy.solver.add_columns_calls == 1

    # The column's path came along with it.
    assert loop.columns[0].path_node_ids == (0, 1) and loop.columns[0].path_arc_ids == (0,)

    # What the pricer did: one column added, its best reduced cost at the duals priced.
    (first,) = toy.seen[0].pricers
    assert first.number_of_new_columns == 1
    assert first.min_reduced_cost == CHEAP - 2 * FIRST_DUAL
    assert result.statistics.number_of_generated_columns == 1


def test_a_round_that_adds_nothing_is_a_mispricing_without_an_lp_solve() -> None:
    toy = CoverWithTwoPaths()
    result = toy.loop(doubled_until_a_mispricing).run()

    # Iteration 2 prices at 10: the cheap path is returned, but at the LP's 5 its reduced
    # cost is 0. The same LP is priced again, at its own duals, which proves it optimal.
    assert result.status == ColumnGenerationStatus.Optimal
    assert result.number_of_iterations == 2 and len(toy.solver.solve_calls) == 2
    assert [duals.tolist() for duals in toy.pricer.seen_duals] == [[20.0], [10.0], [5.0]]
    assert result.statistics.number_of_mispricings == 1

    # The stabilization saw the same LP twice, the mispricings counted up.
    contexts = toy.contexts
    assert [context.iteration for context in contexts] == [1, 2, 2]
    assert [context.number_of_mispricings for context in contexts] == [0, 0, 1]
    assert [context.lp_duals.tolist() for context in contexts] == [[10.0], [5.0], [5.0]]
    assert [context.lp_objective for context in contexts] == [10.0, 5.0, 5.0]

    # Each saw the last round priced, the iteration before's at first.
    assert contexts[0].priced_duals is None and contexts[0].pricers == ()
    assert contexts[1].priced_duals is not None and contexts[1].priced_duals.tolist() == [20.0]
    assert contexts[1].pricers[0].number_of_new_columns == 1
    assert contexts[2].priced_duals is not None and contexts[2].priced_duals.tolist() == [10.0]
    assert contexts[2].pricers[0].number_of_new_columns == 0


def test_the_context_sees_the_last_rounds_columns_and_its_number() -> None:
    toy = CoverWithTwoPaths()
    toy.loop(doubled_until_a_mispricing).run()
    contexts = toy.contexts

    # Three rounds, the first two at stabilized duals: 20, then 10.
    assert [context.pricing_round for context in contexts] == [1, 2, 3]
    assert [context.stabilized for context in contexts] == [False, True, True]

    # The columns as the pricer returned them: at 20 both paths, the dear one not added; at
    # 10 the cheap one, which the LP's duals then rejected.
    assert contexts[0].columns == ()
    assert [columns.column_costs.tolist() for columns in contexts[1].columns] == [[CHEAP, DEAR]]
    assert [columns.column_costs.tolist() for columns in contexts[2].columns] == [[CHEAP]]


def test_duals_equal_to_the_lps_are_not_stabilized() -> None:
    toy = CoverWithTwoPaths()
    toy.loop(lambda context: context.lp_duals.copy()).run()

    assert [context.stabilized for context in toy.contexts] == [False, False]


def test_the_hook_sees_each_lp_solve_once_with_its_mispricings() -> None:
    toy = CoverWithTwoPaths()
    result = toy.loop(doubled_until_a_mispricing).run()

    assert [info.iteration for info in toy.seen] == [1, 2]
    assert [info.number_of_mispricings for info in toy.seen] == [0, 1]
    assert result.statistics.number_of_mispricings == sum(
        info.number_of_mispricings for info in toy.seen
    )

    # The LP's duals, not those priced; the pricers of the last round, at the LP's duals,
    # which returned nothing (the first round returned the cheap path, of reduced cost -5).
    assert [info.duals.tolist() for info in toy.seen] == [[10.0], [5.0]]
    (last,) = toy.seen[1].pricers
    assert last.proven and last.number_of_new_columns == 0
    assert last.min_reduced_cost is None


def test_the_log_shows_the_mispricings(caplog: pytest.LogCaptureFixture) -> None:
    toy = CoverWithTwoPaths()

    with caplog.at_level(logging.INFO, logger="rcspp.column_generation"):
        toy.loop(doubled_until_a_mispricing, log_frequency=1).run()

    _, first, second, end = (record.getMessage() for record in caplog.records)
    assert "mispricings" not in first
    assert second.endswith("  mispricings 1")
    assert end.endswith(", mispricings 1")


def test_the_threshold_is_at_the_duals_priced_with_their_convexity_dual() -> None:
    solver = ScriptedMasterSolver()
    solver.make_rows(1, 1.0)
    pricer = ScriptedPricer()
    params = ColumnGenerationParams(
        stabilization=lambda context: None if context.number_of_mispricings else [5.0, 1.0]
    )
    cg = ColumnGeneration(solver, params)
    cg.add_pricer(pricer, solver.convexity_row(4.0))

    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        lp.dual_values = [12.0, 3.0]
        return SolverStatus.Optimal

    solver.on_solve = solve
    result = cg.run()

    assert pricer.seen_duals[0].tolist() == [5.0, 1.0]
    assert pricer.requests[0].reduced_cost_threshold == pytest.approx(1.0 - 1e-9)
    assert pricer.requests[1].reduced_cost_threshold == pytest.approx(3.0 - 1e-9)
    assert result.status == ColumnGenerationStatus.Optimal


def test_the_check_counts_the_convexity_dual_at_the_lp_duals() -> None:
    # LP duals 10 on the row, -4 on the convexity row: a path of cost 8 improves by 2 without
    # the convexity dual, and not with it. Priced at 20 and 0, it is returned and dropped.
    solver = ScriptedMasterSolver()
    solver.make_rows(1, 1.0)
    convexity_row = solver.convexity_row(1.0)

    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        lp.dual_values = [FIRST_DUAL, -4.0]
        return SolverStatus.Optimal

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = proven_none()
        reduced_cost = 8.0 - float(duals[0])

        if reduced_cost < request.reduced_cost_threshold:
            result.columns = make_columns([make_path(8.0, [(0, 1.0)], reduced_cost)])

        return result

    solver.on_solve = solve
    params = ColumnGenerationParams(
        stabilization=lambda context: None if context.number_of_mispricings else [20.0, 0.0]
    )
    cg = ColumnGeneration(solver, params)
    cg.add_pricer(ScriptedPricer(respond), convexity_row)
    result = cg.run()

    assert solver.columns == []
    assert result.status == ColumnGenerationStatus.Optimal
    assert result.statistics.number_of_mispricings == 1


def test_the_lp_duals_returned_by_value_make_an_exact_round() -> None:
    # A round at the LP's duals is not checked: the engine's answer is added as it is, even a
    # column whose own reduced cost is not negative at the LP's duals.
    toy = CoverWithTwoPaths()

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = CoverWithTwoPaths.respond(duals, request)

        if len(toy.pricer.requests) == 1:
            result.columns = make_columns([make_path(DEAR, [(0, 1.0)], -1.0)])

        return result

    toy.pricer.respond = respond
    result = toy.loop(lambda context: 0.0 * context.lp_duals + 1.0 * context.lp_duals).run()

    # The dear column first, then the cheap one, which the dear one did not price out.
    assert [column.cost for column in toy.solver.columns] == [DEAR, CHEAP]
    assert result.status == ColumnGenerationStatus.Optimal
    assert result.statistics.number_of_mispricings == 0 and len(toy.contexts) == 3


def test_after_ten_mispricings_the_loop_prices_the_lp_duals_and_warns_once(
    caplog: pytest.LogCaptureFixture,
) -> None:
    # Zero duals never find a column; each iteration falls back to the LP's duals.
    toy = CoverWithTwoPaths()

    with caplog.at_level(logging.WARNING, logger="rcspp.column_generation"):
        result = toy.loop(lambda context: np.zeros(1)).run()

    assert result.status == ColumnGenerationStatus.Optimal
    assert result.number_of_iterations == 2 and result.statistics.number_of_mispricings == 20
    assert [info.number_of_mispricings for info in toy.seen] == [10, 10]

    # Eleven rounds per iteration, the last one at the LP's duals, found without asking.
    assert len(toy.pricer.seen_duals) == 22 and len(toy.contexts) == 20
    assert toy.pricer.seen_duals[10].tolist() == [FIRST_DUAL]
    assert toy.pricer.seen_duals[21].tolist() == [CHEAP]

    (warning,) = caplog.records
    assert warning.levelno == logging.WARNING
    assert warning.getMessage() == (
        "iteration 1: 10 mispricings in a row, pricing at the LP's duals; the stabilization "
        "should return None sooner, or max_mispricings_per_iteration be higher"
    )


def test_the_mispricings_per_iteration_are_an_option() -> None:
    toy = CoverWithTwoPaths()
    result = toy.loop(lambda context: np.zeros(1), max_mispricings_per_iteration=3).run()

    # Four rounds per iteration, the last one at the LP's duals.
    assert result.status == ColumnGenerationStatus.Optimal
    assert [info.number_of_mispricings for info in toy.seen] == [3, 3]
    assert len(toy.pricer.seen_duals) == 8 and len(toy.contexts) == 6


@pytest.mark.parametrize("limit", [1.5, True, "3"], ids=["float", "bool", "str"])
def test_a_mispricing_limit_that_is_not_an_integer_is_refused(limit: object) -> None:
    with pytest.raises(TypeError, match="max_mispricings_per_iteration must be an integer"):
        ColumnGenerationParams(max_mispricings_per_iteration=limit)  # type: ignore[arg-type]


def test_a_mispricing_limit_below_one_is_refused() -> None:
    with pytest.raises(ValueError, match="max_mispricings_per_iteration must be at least 1"):
        ColumnGenerationParams(max_mispricings_per_iteration=0)


def test_a_time_limit_during_mispricings(monkeypatch: pytest.MonkeyPatch) -> None:
    # A clock that each pricing call moves 10 seconds on: the time is up after the third
    # round, each a mispricing that the pricer proved, which is no proof about the LP.
    clock = [0.0]
    toy = CoverWithTwoPaths()

    def slow(duals: FloatArray, request: PricingRequest) -> PricingResult:
        clock[0] += 10.0
        return CoverWithTwoPaths.respond(duals, request)

    module = sys.modules[ColumnGeneration.__module__]
    monkeypatch.setattr(module, "time", SimpleNamespace(perf_counter=lambda: clock[0]))
    toy.pricer.respond = slow
    result = toy.loop(lambda context: np.zeros(1), timeout_s=25.0).run()

    assert result.status == ColumnGenerationStatus.TimeLimit
    assert result.number_of_iterations == 1 and len(toy.pricer.seen_duals) == 3
    assert [info.number_of_mispricings for info in toy.seen] == [3]
    assert result.statistics.number_of_mispricings == 3

    # The pricing time is every round's.
    assert toy.seen[0].pricing_seconds == 30.0
    assert result.statistics.pricing_seconds == 30.0


def test_the_hook_stopping_a_round_at_stabilized_duals_is_not_optimal(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    # The time is up after the third mispricing, each proved: the iteration ends on a round
    # at stabilized duals, which the hook stops. Its proof is not about the LP.
    clock = [0.0]
    toy = CoverWithTwoPaths()

    def slow(duals: FloatArray, request: PricingRequest) -> PricingResult:
        clock[0] += 10.0
        return CoverWithTwoPaths.respond(duals, request)

    module = sys.modules[ColumnGeneration.__module__]
    monkeypatch.setattr(module, "time", SimpleNamespace(perf_counter=lambda: clock[0]))
    toy.pricer.respond = slow
    params = ColumnGenerationParams(
        stabilization=lambda context: np.zeros(1), on_iteration=lambda info: True, timeout_s=25.0
    )
    loop = ColumnGeneration(toy.solver, params)
    loop.add_pricer(toy.pricer)
    result = loop.run()

    assert result.status == ColumnGenerationStatus.Stopped
    assert result.number_of_iterations == 1 and result.statistics.number_of_mispricings == 3


def test_a_pricer_that_never_proves_ends_not_proven_after_the_fallback() -> None:
    toy = CoverWithTwoPaths()

    def unproven(duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = CoverWithTwoPaths.respond(duals, request)
        result.proven = False
        return result

    toy.pricer.respond = unproven
    result = toy.loop(lambda context: np.zeros(1)).run()

    # Each iteration falls back to the LP's duals; the second adds nothing, unproven.
    assert result.status == ColumnGenerationStatus.NotProven
    assert result.number_of_iterations == 2 and result.statistics.number_of_mispricings == 20


def test_the_context_is_read_only() -> None:
    toy = CoverWithTwoPaths()
    toy.loop(doubled_until_a_mispricing).run()
    context = toy.contexts[1]

    with pytest.raises(ValueError, match="read-only"):
        context.lp_duals[0] = 1.0

    assert context.priced_duals is not None

    with pytest.raises(ValueError, match="read-only"):
        context.priced_duals[0] = 1.0

    with pytest.raises(FrozenInstanceError):
        context.iteration = 5  # type: ignore[misc]


@pytest.mark.parametrize("stabilization", ["none", "lp duals", "doubled"])
def test_a_pricer_cannot_change_the_duals_it_prices(stabilization: str) -> None:
    # Without a stabilization, at the LP's duals and at stabilized ones: the next
    # stabilization sees what was priced.
    toy = CoverWithTwoPaths()

    def writing(duals: FloatArray, request: PricingRequest) -> PricingResult:
        duals[0] = -1.0
        return proven_none()

    toy.pricer.respond = writing

    if stabilization == "none":
        loop = ColumnGeneration(toy.solver)
        loop.add_pricer(toy.pricer)
    elif stabilization == "lp duals":
        loop = toy.loop(lambda context: None)
    else:
        loop = toy.loop(doubled_until_a_mispricing)

    with pytest.raises(ValueError, match="read-only"):
        loop.run()

    priced = 2 * FIRST_DUAL if stabilization == "doubled" else FIRST_DUAL
    assert toy.pricer.seen_duals[0].tolist() == [priced]


def test_the_duals_returned_are_copied() -> None:
    # The stabilization changes its array once returned: the loop priced its own copy.
    toy = CoverWithTwoPaths()
    kept: list[FloatArray] = []

    def stabilization(context: StabilizationContext) -> FloatArray | None:
        if kept:
            kept[0][0] = -1.0
            return None

        kept.append(2.0 * context.lp_duals)
        return kept[0]

    toy.loop(stabilization).run()
    assert toy.pricer.seen_duals[0].tolist() == [2 * FIRST_DUAL]
    priced = toy.contexts[1].priced_duals
    assert priced is not None and priced.tolist() == [2 * FIRST_DUAL]


class OneBufferMasterSolver(ScriptedMasterSolver):
    """A master solver whose duals are always the same array, filled again at each
    read."""

    def __init__(self) -> None:
        super().__init__()
        self.buffer = np.zeros(0)

    def duals(self) -> FloatArray:
        duals = super().duals()

        if len(self.buffer) != len(duals):
            self.buffer = np.zeros(len(duals))

        self.buffer[:] = duals
        return self.buffer


def test_the_context_keeps_its_duals_when_the_master_solver_reuses_its_array() -> None:
    # The LP's dual falls by one per column, from 10; the pricer returns one path at a time.
    solver = OneBufferMasterSolver()
    solver.make_rows(1, 1.0)

    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        lp.dual_values = [max(1.0, FIRST_DUAL - len(lp.columns))]
        return SolverStatus.Optimal

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        paths = [make_path(cost, [(0, 1.0)], cost - float(duals[0])) for cost in range(1, 11)]
        result = proven_none()
        improving = [path for path in paths if path.reduced_cost < request.reduced_cost_threshold]
        result.columns = make_columns(improving[:1])
        return result

    contexts: list[StabilizationContext] = []

    def smoothed(context: StabilizationContext) -> FloatArray | None:
        contexts.append(context)

        if context.priced_duals is None or context.number_of_mispricings >= 3:
            return None

        return 0.5 * context.priced_duals + 0.5 * context.lp_duals

    solver.on_solve = solve
    cg = ColumnGeneration(solver, ColumnGenerationParams(stabilization=smoothed))
    cg.add_pricer(ScriptedPricer(respond))
    result = cg.run()

    # Iteration 2 sees the duals priced at iteration 1, not those of its own LP.
    assert contexts[1].iteration == 2
    assert contexts[1].priced_duals is not None
    assert contexts[1].priced_duals.tolist() == [FIRST_DUAL]
    assert contexts[1].lp_duals.tolist() == [FIRST_DUAL - 1.0]
    assert contexts[0].lp_duals.tolist() == [FIRST_DUAL]

    # So the duals were smoothed, which a mispricing shows.
    assert result.status == ColumnGenerationStatus.Optimal
    assert result.statistics.number_of_mispricings > 0


# The start of the message for an answer that is not numbers.
NOT_NUMBERS = "expected None or an array of floats, got "


@pytest.mark.parametrize(
    ("answer", "error", "message"),
    [
        (object(), TypeError, re.escape(NOT_NUMBERS + "object (dtype object)")),
        (["1.5"], TypeError, re.escape(NOT_NUMBERS + "list (dtype <U3)")),
        ([None], TypeError, re.escape(NOT_NUMBERS + "list (dtype object)")),
        ([True], TypeError, re.escape(NOT_NUMBERS + "list (dtype bool)")),
        ([1.0 + 2.0j], TypeError, re.escape(NOT_NUMBERS + "list (dtype complex128)")),
        ([[1.0], [1.0, 2.0]], TypeError, re.escape(NOT_NUMBERS + "list") + "$"),
        ([1.0, 2.0], ValueError, re.escape("expected one dual per row (1), got shape (2,)")),
        ([[1.0]], ValueError, re.escape("expected one dual per row (1), got shape (1, 1)")),
        ([math.nan], ValueError, "the duals must be finite"),
        ([math.inf], ValueError, "the duals must be finite"),
    ],
)
def test_bad_duals_from_the_stabilization_are_refused(
    answer: object, error: type[Exception], message: str
) -> None:
    toy = CoverWithTwoPaths()

    with pytest.raises(error, match=f"ColumnGenerationParams.stabilization: {message}"):
        toy.loop(lambda context: answer).run()

    assert toy.pricer.seen_duals == []


def test_integer_duals_from_the_stabilization_are_numbers() -> None:
    toy = CoverWithTwoPaths()
    result = toy.loop(lambda context: None if context.number_of_mispricings else [20]).run()

    assert toy.pricer.seen_duals[0].dtype == np.float64
    assert toy.pricer.seen_duals[0].tolist() == [20.0]
    assert result.status == ColumnGenerationStatus.Optimal


def test_a_stabilization_exception_leaves_run() -> None:
    def broken(context: StabilizationContext) -> None:
        raise RuntimeError("broken")

    with pytest.raises(RuntimeError, match="broken"):
        CoverWithTwoPaths().loop(broken).run()


def test_a_second_run_starts_the_context_afresh() -> None:
    toy = CoverWithTwoPaths()
    loop = toy.loop(doubled_until_a_mispricing)
    loop.run()
    first_of_second = len(toy.contexts)
    loop.run()

    context = toy.contexts[first_of_second]
    assert context.iteration == 1 and context.pricing_round == 1
    assert context.priced_duals is None and context.pricers == () and context.columns == ()
    assert not context.stabilized


def test_columns_without_paths_go_through_the_check() -> None:
    # A pricer of the user's builds its columns from numpy arrays, without paths: at duals
    # doubled it returns both, and the dear one is dropped.
    toy = CoverWithTwoPaths()

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        costs = np.array([CHEAP, DEAR])
        reduced_costs = costs - float(duals[0])
        kept = reduced_costs < request.reduced_cost_threshold
        count = int(kept.sum())
        columns = ColumnArrays(
            costs[kept],
            reduced_costs[kept],
            np.arange(count + 1),
            np.zeros(count, dtype=np.int64),
            np.ones(count),
        )
        return PricingResult(columns=columns, proven=True)

    toy.pricer.respond = respond
    loop = toy.loop(doubled_until_a_mispricing)
    result = loop.run()

    assert result.status == ColumnGenerationStatus.Optimal
    assert [column.cost for column in loop.columns] == [CHEAP]
    assert loop.columns[0].path_arc_ids == () and loop.columns[0].path_node_ids == ()


def test_a_column_without_rows_goes_through_the_check() -> None:
    # A path that covers no row, of cost -1: it improves at any duals.
    toy = CoverWithTwoPaths()

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = CoverWithTwoPaths.respond(duals, request)

        if len(toy.pricer.requests) == 1:
            path = make_path(-1.0, [], -1.0)
            result.columns = make_columns([path, make_path(DEAR, [(0, 1.0)], DEAR - 20.0)])

        return result

    toy.pricer.respond = respond
    toy.loop(doubled_until_a_mispricing).run()
    assert toy.solver.columns[0] == (0, -1.0, [])
    assert DEAR not in [column.cost for column in toy.solver.columns]


# Three columns over four rows, each with its own entries, arcs and nodes, of different
# lengths (as many arcs as entries in all, cut otherwise): at the LP's duals, 1 on every
# row, each improves by 1.
THREE_COSTS = [2.0, 2.0, 1.0]
THREE_ENTRIES = [[(0, 1.0), (1, 2.0)], [(1, 1.0), (2, 1.0), (3, 1.0)], [(3, 2.0)]]
THREE_ARCS = [[10, 11, 12], [20], [30, 31]]
THREE_NODES = [[1, 2, 3], [4, 5, 6, 7, 8], [9, 10]]


def three_columns(costs: list[float], reduced_costs: list[float]) -> ColumnArrays:
    """The three columns, with `costs` and `reduced_costs`."""

    def starts(lists: list[list[Any]]) -> IntArray:
        return np.cumsum([0] + [len(items) for items in lists])

    entries = [entry for column in THREE_ENTRIES for entry in column]
    return ColumnArrays(
        costs,
        reduced_costs,
        starts(THREE_ENTRIES),
        np.array([row for row, _ in entries], dtype=np.int64),
        np.array([value for _, value in entries]),
        path_arc_starts=starts(THREE_ARCS),
        path_arc_ids=np.concatenate(THREE_ARCS),
        path_node_starts=starts(THREE_NODES),
        path_node_ids=np.concatenate(THREE_NODES),
    )


def run_three_columns(columns: ColumnArrays) -> tuple[ColumnGeneration, ScriptedMasterSolver]:
    """A run over four rows whose duals are always 1, stabilized at twice them, whose
    pricer returns `columns` at its first call."""
    solver = ScriptedMasterSolver()
    solver.make_rows(4, 1.0)

    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        lp.dual_values = [1.0] * 4
        return SolverStatus.Optimal

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = proven_none()

        if len(pricer.requests) == 1:
            result.columns = columns

        return result

    pricer = ScriptedPricer(respond)
    solver.on_solve = solve
    cg = ColumnGeneration(solver, ColumnGenerationParams(stabilization=doubled_until_a_mispricing))
    cg.add_pricer(pricer)
    return cg, solver


@pytest.mark.parametrize("dropped", [0, 1, 2])
def test_a_partial_drop_keeps_each_column_whole(dropped: int) -> None:
    # The dropped column costs 3 more: it no longer improves at the LP's duals. The last
    # column's reduced cost from the pricer is off by 100, which the check must not read.
    costs = list(THREE_COSTS)
    costs[dropped] += 3.0
    cg, solver = run_three_columns(three_columns(costs, [-6.0, -6.0, 100.0]))
    cg.run()
    kept = [column for column in range(3) if column != dropped]

    # Only the kept columns, in their order, each with its own entries, arcs and nodes.
    assert solver.add_columns_calls == 1
    assert [column.cost for column in solver.columns] == [costs[column] for column in kept]
    assert [column.entries for column in solver.columns] == [
        THREE_ENTRIES[column] for column in kept
    ]
    assert [column.path_arc_ids for column in cg.columns] == [
        tuple(THREE_ARCS[column]) for column in kept
    ]
    assert [column.path_node_ids for column in cg.columns] == [
        tuple(THREE_NODES[column]) for column in kept
    ]


def test_a_column_on_its_convexity_row_is_refused_even_when_dropped() -> None:
    # A path of cost 12 on row 0 that also enters its convexity row: priced at 20 it is
    # returned, at the LP's 10 it would be dropped. It is refused at once, before that.
    solver = ScriptedMasterSolver()
    solver.make_rows(1, 1.0)
    convexity_row = solver.convexity_row(1.0)

    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        lp.dual_values = [FIRST_DUAL, 0.0]
        return SolverStatus.Optimal

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = proven_none()
        reduced_cost = 12.0 - float(duals[0]) - float(duals[convexity_row])

        if reduced_cost < request.reduced_cost_threshold:
            path = make_path(12.0, [(0, 1.0), (convexity_row, 1.0)], reduced_cost)
            result.columns = make_columns([path])

        return result

    solver.on_solve = solve
    params = ColumnGenerationParams(
        stabilization=lambda context: None if context.number_of_mispricings else [20.0, 0.0]
    )
    cg = ColumnGeneration(solver, params)
    cg.add_pricer(ScriptedPricer(respond), convexity_row)

    with pytest.raises(ValueError, match="already has an entry in its pricer's convexity row"):
        cg.run()

    assert solver.add_columns_calls == 0


def test_a_row_out_of_range_at_a_stabilized_round_is_the_master_solvers_to_refuse() -> None:
    # Row 4 of a four-row master: the check leaves it to the master solver's own message.
    columns = ColumnArrays([1.0], [-1.0], [0, 2], np.array([0, 4]), [1.0, 1.0])
    cg, _ = run_three_columns(columns)

    with pytest.raises(IndexError, match="add_columns: a column enters a row that does not exist"):
        cg.run()


# MARK: The final MIP


class WithoutIntegerSolve(ScriptedMasterSolver):
    """A scripted master solver that keeps MasterSolver's solve_integer, which has
    none."""

    solve_integer = MasterSolver.solve_integer


class SlowIntegerSolve(ScriptedMasterSolver):
    """A scripted master solver whose integer solve takes :attr:`SECONDS`."""

    SECONDS = 0.05

    def solve_integer(self) -> SolverStatus:
        time.sleep(self.SECONDS)
        return super().solve_integer()


def test_the_time_of_the_integer_solve_is_counted() -> None:
    toy = CoverOneRow(SlowIntegerSolve())
    start = time.perf_counter()
    result = toy.loop().run(end_with_mip=True)
    wall_seconds = time.perf_counter() - start
    statistics = result.statistics

    # In its own time, beside the loop's: the total leaves the final MIP out.
    assert statistics.final_mip_seconds >= SlowIntegerSolve.SECONDS
    loop_seconds = statistics.master_seconds + statistics.column_add_seconds
    assert statistics.total_seconds >= loop_seconds + statistics.pricing_seconds
    assert statistics.master_seconds < SlowIntegerSolve.SECONDS
    assert statistics.total_seconds + statistics.final_mip_seconds <= wall_seconds


def test_without_the_flag_there_is_no_integer_solve() -> None:
    toy = CoverOneRow()
    result = toy.loop().run()

    assert toy.solver.integer_calls == 0
    assert result.final_mip_status is None and result.final_mip_objective is None
    assert result.statistics.final_mip_seconds == 0.0


def test_the_integer_solve_follows_the_loop() -> None:
    toy = CoverOneRow()
    toy.solver.integer_objective = 12.0
    result = toy.loop().run(end_with_mip=True)

    # The loop's result is the LP's; the final MIP's comes beside it.
    assert result.status == ColumnGenerationStatus.Optimal and result.objective == PATH_COST
    assert result.final_mip_status == SolverStatus.Optimal and result.final_mip_objective == 12.0
    assert toy.solver.integer_calls == 1 and len(toy.solver.solve_calls) == 2


def test_the_integer_solve_runs_however_the_loop_ended() -> None:
    toy = CoverOneRow()
    result = toy.loop(ColumnGenerationParams(max_iterations=0)).run(end_with_mip=True)

    assert result.status == ColumnGenerationStatus.IterationLimit
    assert result.final_mip_status == SolverStatus.Optimal and toy.solver.integer_calls == 1


def test_an_integer_solve_stopped_by_its_time_limit_gives_its_best_solution() -> None:
    toy = CoverOneRow()
    toy.solver.integer_status = SolverStatus.TimeLimit
    toy.solver.integer_objective = 12.0
    result = toy.loop().run(end_with_mip=True)

    assert result.final_mip_status == SolverStatus.TimeLimit and result.final_mip_objective == 12.0


@pytest.mark.parametrize("status", [SolverStatus.TimeLimit, SolverStatus.Infeasible])
def test_an_integer_solve_without_a_solution_gives_no_objective(status: SolverStatus) -> None:
    # The master solver's objective is +inf without a solution, the minimum over nothing.
    toy = CoverOneRow()
    toy.solver.integer_status = status
    toy.solver.integer_objective = math.inf
    result = toy.loop().run(end_with_mip=True)

    assert result.final_mip_status == status and result.final_mip_objective is None


def test_the_flag_without_an_integer_solve_fails_before_the_loop() -> None:
    toy = CoverOneRow(WithoutIntegerSolve())
    message = (
        "^ColumnGeneration.run: end_with_mip=True needs an integer solve, and "
        "WithoutIntegerSolve does not override MasterSolver.solve_integer$"
    )

    with pytest.raises(NotImplementedError, match=message):
        toy.loop().run(end_with_mip=True)

    assert toy.solver.solve_calls == []


def test_an_integer_status_that_is_not_a_solver_status_is_refused() -> None:
    toy = CoverOneRow()
    toy.solver.integer_status = cast(Any, "Optimal")
    message = "^MasterSolver.solve_integer: expected a SolverStatus, got str$"

    with pytest.raises(TypeError, match=message):
        toy.loop().run(end_with_mip=True)


def test_the_log_shows_the_integer_solve_start_and_end(caplog: pytest.LogCaptureFixture) -> None:
    toy = CoverOneRow()
    toy.solver.integer_objective = 12.0

    with caplog.at_level(logging.INFO, logger="rcspp.column_generation"):
        toy.loop(ColumnGenerationParams(log_frequency=1)).run(end_with_mip=True)

    # The end of the loop, then the final MIP's start and end.
    *_, end, started, ended = (record.getMessage() for record in caplog.records)
    assert end.startswith("Optimal after 2 iterations")
    assert started == "final MIP started: 1 generated columns"
    assert re.fullmatch(r"final MIP Optimal, \d+\.\d\d s, value 12", ended)


# MARK: Errors


def test_a_python_exception_leaves_run() -> None:
    toy = CoverOneRow()

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        raise ValueError("pricing failed")

    toy.pricer.respond = respond

    with pytest.raises(ValueError, match="pricing failed"):
        toy.loop().run()


def test_a_pricer_that_returns_something_else_is_refused() -> None:
    not_a_result: Any = None

    with pytest.raises(TypeError, match="^Pricer.price: expected a PricingResult, got NoneType$"):
        run_with_answer(not_a_result)


def test_a_master_solver_that_returns_no_column_index_is_refused(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    solver = solver_with_rows(1)

    def without_index(*arrays: Any) -> None:
        return None

    monkeypatch.setattr(solver, "add_columns", without_index)
    loop = ColumnGeneration(solver, ColumnGenerationParams(max_iterations=1))
    loop.add_pricer(offering(make_columns([make_path(1.0, [(0, 1.0)], 0.0)])))
    message = "^MasterSolver.add_columns: expected the first new column's index, got NoneType$"

    with pytest.raises(TypeError, match=message):
        loop.run()

    assert loop.columns == []


def test_a_hook_exception_leaves_run() -> None:
    toy = CoverOneRow()

    def on_iteration(info: IterationInfo) -> None:
        raise KeyError("hook")

    with pytest.raises(KeyError):
        toy.loop(ColumnGenerationParams(on_iteration=on_iteration)).run()


def test_ctrl_c_in_pricing_stops_the_run() -> None:
    toy = CoverOneRow()

    def interrupted(duals: FloatArray, request: PricingRequest) -> PricingResult:
        raise KeyboardInterrupt

    toy.pricer.respond = interrupted

    with pytest.raises(KeyboardInterrupt):
        toy.loop().run()


def test_ctrl_c_in_an_lp_solve_stops_the_run() -> None:
    toy = CoverOneRow()

    def interrupted(lp: ScriptedMasterSolver) -> SolverStatus:
        raise KeyboardInterrupt

    toy.solver.on_solve = interrupted

    with pytest.raises(KeyboardInterrupt):
        toy.loop().run()


def test_duals_of_the_wrong_shape_are_refused() -> None:
    solver = MisbehavingMasterSolver()
    toy = CoverOneRow(solver)
    solver.duals_answer = np.zeros((1, 1))

    with pytest.raises(ValueError, match="^MasterSolver.duals: expected one value per row$"):
        toy.loop().run()


@pytest.mark.parametrize("dual", [math.nan, math.inf, -math.inf])
def test_duals_that_are_not_finite_are_refused(dual: float) -> None:
    # A NaN dual makes the reduced costs NaN: the search would keep no path and still prove.
    solver = MisbehavingMasterSolver()
    toy = CoverOneRow(solver)
    solver.duals_answer = [dual]

    with pytest.raises(ValueError, match="^MasterSolver.duals: the duals must be finite$"):
        toy.loop().run()


def test_duals_that_are_not_numbers_are_refused() -> None:
    solver = MisbehavingMasterSolver()
    toy = CoverOneRow(solver)
    solver.duals_answer = ["not a number"]

    with pytest.raises(ValueError, match="could not convert"):
        toy.loop().run()


def test_duals_as_a_list_reach_the_pricers_as_an_array() -> None:
    solver = MisbehavingMasterSolver()
    toy = CoverOneRow(solver)
    solver.duals_answer = [PATH_COST]
    toy.loop().run()
    assert toy.pricer.seen_duals[0].dtype == np.float64


def test_wrong_types_are_refused() -> None:
    not_a_solver: Any = object()

    with pytest.raises(
        TypeError, match="expected a highspy.Highs, a gurobipy.Model or a MasterSolver, got object"
    ):
        ColumnGeneration(not_a_solver)

    with pytest.raises(TypeError, match="expected ColumnGenerationParams"):
        ColumnGeneration(ScriptedMasterSolver(), None)  # type: ignore[arg-type]


def test_the_loop_keeps_its_master_solver_and_pricers_alive() -> None:
    calls: list[str] = []

    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        calls.append("solve")
        return SolverStatus.Optimal

    def price(duals: FloatArray, request: PricingRequest) -> PricingResult:
        calls.append("price")
        return proven_none()

    def build() -> ColumnGeneration:
        solver = ScriptedMasterSolver()
        solver.on_solve = solve
        cg = ColumnGeneration(solver)
        solver.make_rows(1, 1.0)
        cg.add_pricer(ScriptedPricer(price))
        return cg

    loop = build()
    gc.collect()
    result = loop.run()
    assert result.status == ColumnGenerationStatus.Optimal
    assert calls == ["solve", "price"]


# MARK: Params and results


def test_params_read_back_and_change_by_copy() -> None:
    params = ColumnGenerationParams(max_iterations=5, timeout_s=60.0)
    assert (params.max_iterations, params.timeout_s) == (5, 60.0)
    seen: list[IterationInfo] = []
    changed = replace(
        params,
        max_iterations=7,
        reduced_cost_tolerance=1e-6,
        on_iteration=seen.append,
    )
    assert changed.max_iterations == 7 and changed.timeout_s == 60.0
    assert changed.reduced_cost_tolerance == 1e-6
    assert callable(changed.on_iteration)
    assert params.max_iterations == 5 and params.on_iteration is None


def test_the_defaults_of_the_params() -> None:
    params = ColumnGenerationParams()
    assert params.max_iterations == math.inf and params.timeout_s == math.inf
    assert params.reduced_cost_tolerance == 1e-9
    assert params.on_iteration is None

    with pytest.raises(TypeError):
        ColumnGenerationParams(5)  # type: ignore[call-arg]  # pyright: ignore[reportCallIssue]


@pytest.mark.parametrize("name", ["max_iterations", "timeout_s", "reduced_cost_tolerance"])
def test_a_nan_option_is_refused(name: str) -> None:
    # A NaN tolerance would end a run Optimal without its columns: no reduced cost is below it.
    options: dict[str, Any] = {name: math.nan}

    with pytest.raises(ValueError, match=f"^ColumnGenerationParams: {name} must"):
        ColumnGenerationParams(**options)


@pytest.mark.parametrize("tolerance", [-1e-9, math.inf])
def test_a_negative_or_infinite_tolerance_is_refused(tolerance: float) -> None:
    with pytest.raises(ValueError, match="reduced_cost_tolerance must be finite and at least 0"):
        ColumnGenerationParams(reduced_cost_tolerance=tolerance)


def test_the_statistics_and_the_result_are_frozen_records() -> None:
    result = ColumnGenerationResult(
        status=ColumnGenerationStatus.Optimal,
        objective=3.0,
        number_of_iterations=2,
        statistics=Statistics(
            number_of_generated_columns=1,
            total_seconds=0.5,
            master_seconds=0.25,
            column_add_seconds=0.0625,
            pricing_seconds=0.125,
            search_seconds=0.03125,
        ),
    )
    assert result.status == ColumnGenerationStatus.Optimal and result.number_of_iterations == 2
    assert (
        result.statistics.number_of_generated_columns == 1
        and result.statistics.total_seconds == 0.5
    )

    with pytest.raises(TypeError):
        ColumnGenerationResult()  # type: ignore[call-arg]  # pyright: ignore[reportCallIssue]

    with pytest.raises(AttributeError):
        result.number_of_iterations = 1  # type: ignore[misc]

    with pytest.raises(AttributeError):
        result.statistics.number_of_generated_columns = 1  # type: ignore[misc]


def test_the_statuses() -> None:
    assert list(ColumnGenerationStatus.__members__) == [
        "Optimal",
        "NotProven",
        "RestrictedMasterInfeasible",
        "Unbounded",
        "TimeLimit",
        "IterationLimit",
        "Stopped",
        "SolverError",
    ]


# MARK: The graph pricer in the loop

# Path A, 0 -> 1 -> 3, costs 3 and covers row 0; path B, 0 -> 2 -> 3, costs 5 and covers row 1.
COST_A = 3.0
COST_B = 5.0


def two_path_graph() -> ResourceGraph:
    """Two paths from the source 0 to the sink 3, each covering one master row."""
    graph = ResourceGraph()
    graph.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    graph.add_node(0, source=True)
    graph.add_node(1)
    graph.add_node(2)
    graph.add_node(3, sink=True)
    graph.add_arc(COST_A, 0, 1, cost=COST_A, rows=[(0, 1.0)])
    graph.add_arc(0.0, 1, 3, cost=0.0)
    graph.add_arc(COST_B, 0, 2, cost=COST_B, rows=[(1, 1.0)])
    graph.add_arc(0.0, 2, 3, cost=0.0)
    return graph


@pytest.mark.parametrize("given", ["pricer", "graph", "graph and stages"])
def test_column_generation_from_scratch_with_a_graph_pricer(given: str) -> None:
    # Rows "cover row 0 >= 1" and "cover row 1 >= 1", each covered at first by a variable of the
    # user's model, which the master does not see.
    solver = ScriptedMasterSolver()
    cg = ColumnGeneration(solver)
    solver.make_rows(2, 1.0)

    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        # The LP's answer: each row is covered by its path once found, else by the user's
        # variable; its dual is the cost of what covers it.
        covering = {row: column.cost for column in lp.columns for row, _ in column.entries}
        lp.dual_values = [covering.get(row, START_COST) for row in range(2)]
        lp.objective_value = sum(lp.dual_values)
        return SolverStatus.Optimal

    solver.on_solve = solve

    # A GraphPricer, or the graph add_graph_pricer makes one of.
    if given == "pricer":
        assert cg.add_pricer(GraphPricer(two_path_graph())) == 0
    elif given == "graph":
        assert cg.add_graph_pricer(two_path_graph()) == 0
    else:
        assert cg.add_graph_pricer(two_path_graph(), ["simple"]) == 0

    result = cg.run()

    # A first (it dominates B while both rows are covered at the start cost), then B, then the
    # proof.
    assert result.status == ColumnGenerationStatus.Optimal
    assert result.number_of_iterations == 3
    assert result.objective == COST_A + COST_B
    assert result.statistics.number_of_generated_columns == 2
    assert [column.cost for column in solver.columns] == [COST_A, COST_B]


# MARK: The columns


def offering(columns: Any) -> ScriptedPricer:
    """A pricer that returns `columns` at each call, proving nothing."""
    return ScriptedPricer(lambda duals, request: PricingResult(columns=columns))


def one_iteration(
    solver: ScriptedMasterSolver, *pricers: tuple[Any, int | None]
) -> ColumnGeneration:
    """A loop over `solver` whose pricers, each with its convexity row, offer their columns
    once: one LP solve, one pricing call each."""
    loop = ColumnGeneration(solver, ColumnGenerationParams(max_iterations=1))

    for columns, convexity_row in pricers:
        loop.add_pricer(offering(columns), convexity_row)

    loop.run()
    return loop


def solver_with_rows(rows: int) -> ScriptedMasterSolver:
    """A scripted master solver whose model holds `rows` rows `>= 1`."""
    solver = ScriptedMasterSolver()
    solver.make_rows(rows, 1.0)
    return solver


def test_the_pricers_are_numbered_as_added() -> None:
    loop = ColumnGeneration(solver_with_rows(1))
    assert [loop.add_pricer(ScriptedPricer()) for _ in range(3)] == [0, 1, 2]
    assert loop.columns == []


def test_bad_pricers_and_convexity_rows_are_refused() -> None:
    loop = ColumnGeneration(solver_with_rows(1))
    not_a_pricer: Any = object()

    with pytest.raises(TypeError, match="expected a Pricer"):
        loop.add_pricer(not_a_pricer)

    with pytest.raises(TypeError, match="must be an integer"):
        loop.add_pricer(ScriptedPricer(), 0.0)  # pyright: ignore[reportArgumentType]

    # A graph pricer's stages and row are checked as GraphPricer and add_pricer check them.
    with pytest.raises(ValueError, match="^Unknown algorithm 'gredy'"):
        loop.add_graph_pricer(two_path_graph(), "gredy")

    float_row: Any = 0.0

    with pytest.raises(TypeError, match="must be an integer"):
        loop.add_graph_pricer(two_path_graph(), convexity_row=float_row)

    # A numpy integer is one.
    numpy_row: Any = np.int64(0)
    assert loop.add_pricer(ScriptedPricer(), numpy_row) == 0
    assert loop.run().status == ColumnGenerationStatus.Optimal

    # A row beyond the model's: refused at the first solve, which tells the number of rows.
    loop.add_pricer(ScriptedPricer(), 1)

    with pytest.raises(IndexError, match="the convexity row 1 is not a row of the master"):
        loop.run()


def test_a_batch_is_one_call_with_the_convexity_entry() -> None:
    solver = solver_with_rows(3)
    convexity = solver.convexity_row(2.0)  # row 3
    batch = make_columns(
        [make_path(7.0, [(0, 1.0)], 0.0), make_path(9.0, [(1, 1.0), (2, 2.0)], -4.0)]
    )
    later = make_columns([make_path(1.0, [(2, 1.0)], 0.0)])
    loop = one_iteration(solver, (batch, convexity), (later, None))

    # One call per pricer; the second pricer's column goes on from the first's.
    assert solver.add_columns_calls == 2
    first, second, third = solver.columns
    assert (first.column_id, first.cost, first.entries) == (0, 7.0, [(0, 1.0), (3, 1.0)])
    assert (second.column_id, second.entries) == (1, [(1, 1.0), (2, 2.0), (3, 1.0)])
    assert (third.column_id, third.entries) == (2, [(2, 1.0)])

    columns = loop.columns
    assert [(column.column_id, column.pricer, column.cost) for column in columns] == [
        (0, 0, 7.0),
        (1, 0, 9.0),
        (2, 1, 1.0),
    ]
    assert columns[1].path_node_ids == (0, 1) and columns[1].path_arc_ids == (0,)


def test_the_generated_columns_as_arrays() -> None:
    # Three pricers: one with a convexity row, one without, one whose column has no path.
    solver = solver_with_rows(3)
    convexity = solver.convexity_row(2.0)  # row 3
    batch = make_columns(
        [make_path(7.0, [(0, 1.0)], 0.0), make_path(9.0, [(1, 1.0), (2, 2.0)], -4.0)]
    )
    later = make_columns([make_path(1.0, [(2, 1.0)], 0.0)])
    pathless = ColumnArrays([5.0], [-1.0], [0, 1], [0], [1.0])
    loop = one_iteration(solver, (batch, convexity), (later, None), (pathless, None))

    generated = loop.column_arrays()
    columns = generated.columns
    assert generated.column_ids.tolist() == [0, 1, 2, 3]
    assert generated.pricers.tolist() == [0, 0, 1, 2]
    assert columns.column_costs.tolist() == [7.0, 9.0, 1.0, 5.0]
    assert columns.reduced_costs.tolist() == [0.0, -4.0, 0.0, -1.0]

    # The rows as the pricers gave them, without the convexity row's 1.
    assert columns.column_starts.tolist() == [0, 1, 3, 4, 5]
    assert columns.row_indices.tolist() == [0, 1, 2, 2, 0]
    assert columns.row_coefficients.tolist() == [1.0, 1.0, 2.0, 1.0, 1.0]

    # The paths, the last column's empty: as loop.columns gives them.
    for position, column in enumerate(loop.columns):
        nodes = columns.path_node_starts[position : position + 2]
        arcs = columns.path_arc_starts[position : position + 2]
        assert tuple(columns.path_node_ids[nodes[0] : nodes[1]].tolist()) == column.path_node_ids
        assert tuple(columns.path_arc_ids[arcs[0] : arcs[1]].tolist()) == column.path_arc_ids
        assert (generated.column_ids[position], generated.pricers[position]) == (
            column.column_id,
            column.pricer,
        )

    assert loop.columns[3].path_node_ids == ()

    # Read-only, as the columns' own arrays.
    with pytest.raises(ValueError):
        generated.column_ids[0] = 5

    with pytest.raises(ValueError):
        generated.pricers[0] = 1


def test_the_columns_are_built_once() -> None:
    loop = ColumnGeneration(solver_with_rows(1), ColumnGenerationParams(max_iterations=1))
    loop.add_pricer(offering(make_columns([make_path(1.0, [(0, 1.0)], 0.0)])))
    loop.run()
    first = loop.columns

    # A new list each time, of the same columns: changing it changes nothing in the loop.
    again = loop.columns
    assert again == first and again is not first and again[0] is first[0]
    first.clear()
    assert len(loop.columns) == 1

    # The next run's column comes after them; the others are kept.
    loop.run()
    columns = loop.columns
    assert [column.column_id for column in columns] == [0, 1] and columns[0] is again[0]


def test_the_column_arrays_are_kept_until_new_columns_come() -> None:
    loop = ColumnGeneration(solver_with_rows(1), ColumnGenerationParams(max_iterations=1))
    empty = loop.column_arrays()
    assert len(empty.columns) == 0 and empty.columns.column_starts.tolist() == [0]
    assert empty.column_ids.tolist() == [] and empty.pricers.tolist() == []
    assert loop.column_arrays() is empty

    # Each run adds the pricer's column once more: a new object, then the same again.
    loop.add_pricer(offering(make_columns([make_path(1.0, [(0, 1.0)], 0.0)])))
    loop.run()
    first = loop.column_arrays()
    assert first is not empty and loop.column_arrays() is first
    loop.run()
    second = loop.column_arrays()
    assert second is not first and second.column_ids.tolist() == [0, 1]
    assert len(first.columns) == 1


def test_a_column_id_is_its_index_in_the_model() -> None:
    # Two variables of the user's come first: the generated columns follow them.
    solver = solver_with_rows(1)
    add_columns(solver, [(1.0, [(0, 1.0)]), (1.0, [(0, 1.0)])])
    batch = make_columns([make_path(1.0, [(0, 1.0)], 0.0), make_path(2.0, [(0, 1.0)], 0.0)])
    loop = one_iteration(solver, (batch, None))
    assert [column.column_id for column in loop.columns] == [2, 3]


def test_a_column_without_entries() -> None:
    solver = solver_with_rows(1)
    batch = make_columns([make_path(2.0, [], 0.0), make_path(3.0, [(0, 1.0)], 0.0)])
    one_iteration(solver, (batch, solver.convexity_row(1.0)))
    assert [column.entries for column in solver.columns] == [[(1, 1.0)], [(0, 1.0), (1, 1.0)]]


def test_a_row_listed_twice_gets_the_sum() -> None:
    # A hand-built column, out of order and with row 1 twice; one in order; one out of order
    # only: every master solver gets them merged and sorted.
    solver = solver_with_rows(2)
    batch = make_columns(
        [
            make_path(1.0, [(1, 0.5), (0, 2.0), (1, 0.5)], 0.0),
            make_path(2.0, [(0, 1.0), (1, 1.0)], 0.0),
            make_path(1.0, [(1, 3.0), (0, 4.0)], 0.0),
        ]
    )
    one_iteration(solver, (batch, None))
    assert [column.entries for column in solver.columns] == [
        [(0, 2.0), (1, 1.0)],
        [(0, 1.0), (1, 1.0)],
        [(0, 4.0), (1, 3.0)],
    ]


@pytest.mark.parametrize("convexity", [False, True])
def test_random_columns_reach_the_solver_sorted_and_summed(convexity: bool) -> None:
    generator = np.random.default_rng(7)
    solver = solver_with_rows(6)
    convexity_row = solver.convexity_row(4.0) if convexity else None

    # Columns of any length (none included), in any order, with rows repeated.
    paths: list[Path] = []
    expected: list[list[tuple[int, float]]] = []

    for _ in range(40):
        rows = generator.integers(0, 6, size=generator.integers(0, 9)).tolist()
        values = generator.integers(1, 5, size=len(rows)).astype(float).tolist()
        paths.append(make_path(float(len(rows)), list(zip(rows, values)), 0.0))
        summed: dict[int, float] = {}

        for row, value in zip(rows, values):
            summed[row] = summed.get(row, 0.0) + value

        expected.append(sorted(summed.items()) + ([(6, 1.0)] if convexity else []))

    one_iteration(solver, (make_columns(paths), convexity_row))

    assert [column.entries for column in solver.columns] == expected
    assert [column.cost for column in solver.columns] == [float(len(path.rows)) for path in paths]
    assert [column.column_id for column in solver.columns] == list(range(40))


def test_bad_columns_are_refused_and_add_nothing() -> None:
    # A row that does not exist, then the convexity row; each after a good column.
    good = make_path(1.0, [(0, 1.0)], 0.0)

    for bad, error in [((2, 1.0), IndexError), ((1, 1.0), ValueError)]:
        solver = solver_with_rows(1)
        loop = ColumnGeneration(solver)
        loop.add_pricer(offering(make_columns([good, make_path(1.0, [bad], 0.0)])), 1)
        solver.convexity_row(1.0)  # row 1

        with pytest.raises(error):
            loop.run()

        assert solver.add_columns_calls == 0 and loop.columns == []


def test_a_refused_batch_records_no_column(monkeypatch: pytest.MonkeyPatch) -> None:
    solver = solver_with_rows(1)

    def refuse(*arrays: Any) -> int:
        raise ValueError("the solver refuses")

    monkeypatch.setattr(solver, "add_columns", refuse)
    loop = ColumnGeneration(solver)
    loop.add_pricer(offering(make_columns([make_path(1.0, [(0, 1.0)], 0.0)])))

    with pytest.raises(ValueError, match="the solver refuses"):
        loop.run()

    assert loop.columns == []


def test_the_columns_are_plain_records_and_a_copy() -> None:
    loop = one_iteration(
        solver_with_rows(1), (make_columns([make_path(4.0, [(0, 1.0)], 0.0)]), None)
    )
    column = loop.columns[0]

    for name in ("id", "pricer"):
        with pytest.raises(AttributeError):
            setattr(column, name, 5)

    loop.columns.clear()
    assert len(loop.columns) == 1


def test_a_batch_reaches_the_master_solver_as_arrays(monkeypatch: pytest.MonkeyPatch) -> None:
    received: list[Any] = []
    solver = solver_with_rows(2)

    def record(*arrays: Any) -> int:
        received.append(arrays)
        return 0

    monkeypatch.setattr(solver, "add_columns", record)
    batch = make_columns([make_path(2.5, [(0, 1.0), (1, 2.0)], 0.0)])
    one_iteration(solver, (batch, solver.convexity_row(1.0)))

    ((costs, starts, row_indices, values),) = received
    assert costs.dtype == values.dtype == np.float64
    assert starts.dtype == row_indices.dtype == np.int64
    assert costs.tolist() == [2.5] and starts.tolist() == [0, 3]
    assert row_indices.tolist() == [0, 1, 2] and values.tolist() == [1.0, 2.0, 1.0]


def test_the_columns_are_column_arrays() -> None:
    with pytest.raises(TypeError, match="expected a ColumnArrays, got list"):
        one_iteration(solver_with_rows(1), ([make_path(1.0, [(0, 1.0)], 0.0)], None))

    # Columns built from numpy arrays, without paths.
    solver = solver_with_rows(1)
    columns = ColumnArrays(np.array([2.0]), np.array([-1.0]), [0, 1], [0], [1.0])
    loop = one_iteration(solver, (columns, None))
    assert solver.columns[0].entries == [(0, 1.0)]
    assert loop.columns[0].path_node_ids == () and loop.columns[0].path_arc_ids == ()
