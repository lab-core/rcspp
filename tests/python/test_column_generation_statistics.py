#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""What the pure-Python column generation loop tells about a run and each iteration: the
statistics, where each time is counted, and the progress log."""

import logging
import os
import sys
from types import SimpleNamespace
from typing import Any

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from column_generation_fakes import (  # noqa: E402
    ScriptedMasterSolver,
    ScriptedPricer,
    add_columns,
    make_columns,
    make_path,
    proven_none,
)

from rcspp._core.graph import AlgorithmStatus, ColumnArrays  # noqa: E402
from rcspp.column_generation import (  # noqa: E402
    ColumnGeneration,
    ColumnGenerationParams,
    ColumnGenerationResult,
    ColumnGenerationStatus,
    GraphPricer,
    HighspyMasterSolver,
    IterationInfo,
    PricingRequest,
    PricingResult,
    PricingStageInfo,
    PricingStatus,
    SolverStatus,
)
from rcspp.column_generation.types import FloatArray  # noqa: E402
from rcspp.graph import ResourceGraph  # noqa: E402
from rcspp.resource import (  # noqa: E402
    AdditionExtensionFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

PATH_COST = 10.0
START_COST = 100.0
CONVEXITY_DUAL = 2.0


class Toy:
    """One row "cover >= 1" with a starting column of cost 100, and a pricer with a
    convexity row (at most 1 path) that offers a path of cost 10 while its reduced cost
    is negative.

    First LP: the starting column, value 100; second: the path, value 10. The convexity
    dual is 2 in both.
    """

    def __init__(self) -> None:
        self.solver = ScriptedMasterSolver()
        self.solver.make_rows(1, 1.0)
        self.pricer = ScriptedPricer(self.respond)
        self.convexity_row = self.solver.convexity_row(1.0)

        # The starting column is a variable of the user's model.
        add_columns(self.solver, [(START_COST, [(0, 1.0), (self.convexity_row, 1.0)])])
        self.solver.on_solve = self.solve

    def loop(self, params: ColumnGenerationParams) -> ColumnGeneration:
        """A loop over the toy's master, with its pricer."""
        loop = ColumnGeneration(self.solver, params)
        loop.add_pricer(self.pricer, self.convexity_row)
        return loop

    @staticmethod
    def solve(lp: ScriptedMasterSolver) -> SolverStatus:
        has_path = len(lp.columns) > 1
        lp.objective_value = PATH_COST if has_path else START_COST
        # With the path, its reduced cost is 0: 10 - (10 - 2) - 2.
        lp.dual_values = [
            PATH_COST - CONVEXITY_DUAL if has_path else START_COST,
            CONVEXITY_DUAL,
        ]
        return SolverStatus.Optimal

    @staticmethod
    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = proven_none()
        reduced_cost = PATH_COST - float(duals[0])

        if reduced_cost < request.reduced_cost_threshold:
            result.columns = make_columns([make_path(PATH_COST, [(0, 1.0)], reduced_cost)])

        return result


def run(**options: object) -> tuple[Toy, ColumnGenerationResult, list[IterationInfo]]:
    """A run of the toy with `options`, and the iterations seen."""
    toy = Toy()
    seen: list[IterationInfo] = []
    params = ColumnGenerationParams(on_iteration=seen.append, **options)  # type: ignore[arg-type]
    return toy, toy.loop(params).run(), seen


# MARK: What an iteration shows


def test_an_iteration_shows_its_times_its_pricers_and_its_duals() -> None:
    toy, result, seen = run()

    assert result.number_of_iterations == 2 and len(seen) == 2

    for info, duals in zip(seen, toy.pricer.seen_duals, strict=True):
        assert info.master_seconds >= 0.0 and info.column_add_seconds >= 0.0
        assert info.pricing_seconds >= 0.0
        assert len(info.pricers) == 1
        assert info.duals.tolist() == duals.tolist()


def test_the_times_of_an_iteration_add_up_to_the_runs() -> None:
    _, result, seen = run()
    master = sum(info.master_seconds for info in seen)
    adds = sum(info.column_add_seconds for info in seen)
    pricing = sum(info.pricing_seconds for info in seen)

    assert master == pytest.approx(result.statistics.master_seconds)
    assert adds == pytest.approx(result.statistics.column_add_seconds)
    assert pricing == pytest.approx(result.statistics.pricing_seconds)


def test_each_time_is_counted_where_it_is_spent(monkeypatch: pytest.MonkeyPatch) -> None:
    # A scripted clock: an LP solve takes 1 s, adding columns 5 s, a pricing call 3 s, and
    # nothing else any time.
    clock = [0.0]
    module = sys.modules[ColumnGeneration.__module__]
    monkeypatch.setattr(module, "time", SimpleNamespace(perf_counter=lambda: clock[0]))
    toy = Toy()
    add = toy.solver.add_columns

    def slow_solve(lp: ScriptedMasterSolver) -> SolverStatus:
        clock[0] += 1.0
        return Toy.solve(lp)

    def slow_add(*arguments: Any) -> int:
        clock[0] += 5.0
        return add(*arguments)

    def slow_respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        clock[0] += 3.0
        return Toy.respond(duals, request)

    toy.solver.on_solve = slow_solve
    toy.solver.add_columns = slow_add  # type: ignore[method-assign]
    toy.pricer.respond = slow_respond
    seen: list[IterationInfo] = []
    statistics = toy.loop(ColumnGenerationParams(on_iteration=seen.append)).run().statistics

    # One batch of columns, added at the first iteration, and not counted in the LP's time;
    # two LP solves and two pricing calls.
    assert [info.column_add_seconds for info in seen] == [5.0, 0.0]
    assert [info.master_seconds for info in seen] == [1.0, 1.0]
    assert [info.pricing_seconds for info in seen] == [3.0, 3.0]
    assert (statistics.master_seconds, statistics.column_add_seconds) == (2.0, 5.0)
    assert (statistics.pricing_seconds, statistics.total_seconds) == (6.0, 13.0)


def test_the_search_is_the_sum_of_the_stages_without_a_hook() -> None:
    # Each call runs one stage of 0.25 s, as a graph pricer reports it: two calls.
    toy = Toy()

    def respond_with_a_stage(duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = Toy.respond(duals, request)
        result.stages = (
            PricingStageInfo(
                stage=0,
                status=AlgorithmStatus.Complete,
                number_of_columns_returned=len(result.columns),
                seconds=0.25,
            ),
        )
        return result

    toy.pricer.respond = respond_with_a_stage
    statistics = toy.loop(ColumnGenerationParams()).run().statistics

    assert statistics.search_seconds == 0.5


def test_a_pricer_without_stages_has_no_search() -> None:
    _, result, _ = run()

    assert result.statistics.search_seconds == 0.0


def test_each_pricer_says_what_it_did() -> None:
    _, _, seen = run()
    first, second = (info.pricers for info in seen)

    assert first[0].status == PricingStatus.Optimal
    assert first[0].proven
    assert first[0].number_of_new_columns == 1
    # The path's reduced cost 10 - 100, minus the convexity dual.
    assert first[0].min_reduced_cost == PATH_COST - START_COST - CONVEXITY_DUAL
    assert first[0].seconds >= 0.0
    # A pricer without stages lists none.
    assert first[0].stages == ()
    assert second[0].number_of_new_columns == 0
    assert second[0].min_reduced_cost is None


def test_the_best_reduced_cost_is_that_of_the_columns_returned() -> None:
    # A pricer's best_reduced_cost may be another number, a bound over the paths it did not
    # return: the statistics read the columns' reduced costs.
    toy = Toy()

    def respond(duals: FloatArray, request: PricingRequest) -> PricingResult:
        result = Toy.respond(duals, request)
        found = result.columns

        if len(found) > 0:
            result.columns = ColumnArrays(
                found.column_costs,
                found.reduced_costs,
                found.column_starts,
                found.row_indices,
                found.row_coefficients,
                best_reduced_cost=-500.0,
            )

        return result

    toy.pricer.respond = respond
    seen: list[IterationInfo] = []
    toy.loop(ColumnGenerationParams(on_iteration=seen.append)).run()
    assert seen[0].pricers[0].min_reduced_cost == PATH_COST - START_COST - CONVEXITY_DUAL


def test_each_pricer_says_whether_it_proved() -> None:
    # A second pricer that finds nothing and proves nothing: the run cannot end Optimal.
    toy = Toy()
    seen: list[IterationInfo] = []
    loop = toy.loop(ColumnGenerationParams(on_iteration=seen.append))
    loop.add_pricer(ScriptedPricer(lambda duals, request: PricingResult()))
    result = loop.run()

    assert result.status == ColumnGenerationStatus.NotProven

    for info in seen:
        proving, unproving = info.pricers
        assert proving.proven and not unproving.proven
        assert unproving.status == PricingStatus.Unknown


def test_the_duals_are_the_ones_priced_and_a_copy() -> None:
    toy, _, seen = run()

    np.testing.assert_array_equal(seen[0].duals, [START_COST, CONVEXITY_DUAL])
    np.testing.assert_array_equal(seen[0].duals, toy.pricer.seen_duals[0])
    assert seen[0].duals is not toy.pricer.seen_duals[0]


# MARK: The log


def logged(caplog: pytest.LogCaptureFixture, frequency: int) -> list[str]:
    """The lines a run of the toy logs at `frequency`."""
    caplog.clear()

    with caplog.at_level(logging.INFO, logger="rcspp.column_generation"):
        run(log_frequency=frequency)

    return [record.getMessage() for record in caplog.records]


def test_the_log_has_the_start_every_nth_iteration_the_last_one_and_the_end(
    caplog: pytest.LogCaptureFixture,
) -> None:
    every = logged(caplog, 1)
    assert len(every) == 4
    assert every[0] == "run started: 1 pricers, 0 generated columns so far, no time limit"
    assert every[1].startswith("iteration 1 ")
    assert every[2].startswith("iteration 2 ")
    assert every[3].startswith("Optimal after 2 iterations")

    # The start, only the last iteration, then the end.
    rare = logged(caplog, 5)
    assert len(rare) == 3
    assert rare[1].startswith("iteration 2 ")

    assert logged(caplog, 0) == []


def test_a_log_line_shows_the_lp_value(caplog: pytest.LogCaptureFixture) -> None:
    _, first, second, _ = logged(caplog, 1)
    assert first.endswith("LP value 100") and second.endswith("LP value 10")


def test_a_run_without_an_iteration_logs_its_end(caplog: pytest.LogCaptureFixture) -> None:
    toy = Toy()

    with caplog.at_level(logging.INFO, logger="rcspp.column_generation"):
        toy.loop(ColumnGenerationParams(log_frequency=1, max_iterations=0, timeout_s=60.0)).run()

    start, end = (record.getMessage() for record in caplog.records)
    assert start.endswith("time limit 60 s")
    assert end.startswith("IterationLimit after 0 iterations") and "LP value -" in end


@pytest.mark.parametrize("frequency", [1.5, True, "1"])
def test_a_log_frequency_that_is_not_an_integer_is_refused(frequency: object) -> None:
    with pytest.raises(TypeError, match="log_frequency"):
        ColumnGenerationParams(log_frequency=frequency)  # type: ignore[arg-type]


def test_a_negative_log_frequency_is_refused() -> None:
    with pytest.raises(ValueError, match="log_frequency"):
        ColumnGenerationParams(log_frequency=-1)


# MARK: A graph pricer in the loop


def covering_run() -> tuple[ColumnGenerationResult, list[IterationInfo]]:
    """Two rows "cover >= 1", each covered at first by a variable of the user's at cost
    100, then by one path of a graph pricer; the result and the iterations seen."""
    graph = ResourceGraph()
    graph.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )

    for node in range(4):
        graph.add_node(node, source=node == 0, sink=node == 3)

    graph.add_arc(3.0, 0, 1, cost=3.0, rows=[(0, 1.0)])
    graph.add_arc(0.0, 1, 3, cost=0.0)
    graph.add_arc(5.0, 0, 2, cost=5.0, rows=[(1, 1.0)])
    graph.add_arc(0.0, 2, 3, cost=0.0)

    highspy = pytest.importorskip("highspy")
    model = highspy.Highs()
    model.setOptionValue("output_flag", False)

    for row in range(2):
        model.addRow(1.0, highspy.kHighsInf, 0, [], [])
        model.addCol(START_COST, 0.0, highspy.kHighsInf, 1, [row], [1.0])

    seen: list[IterationInfo] = []
    params = ColumnGenerationParams(on_iteration=seen.append)
    cg = ColumnGeneration(HighspyMasterSolver(model), params)
    cg.add_pricer(GraphPricer(graph))
    result = cg.run()
    assert result.status == ColumnGenerationStatus.Optimal
    return result, seen


def test_a_graph_pricer_gives_its_stages_and_their_counts() -> None:
    result, seen = covering_run()

    for info in seen:
        (pricer,) = info.pricers
        (stage,) = pricer.stages
        assert stage.stage == 0
        assert stage.number_of_columns_returned == pricer.number_of_new_columns
        assert stage.number_of_extended_labels is not None
        assert stage.bidirectional is None

    # The first search finds a path, so it extends labels; the last one, where no path beats
    # the threshold, may find nothing to extend once the graph is reduced.
    first = seen[0].pricers
    assert first[0].number_of_new_columns > 0
    labels = first[0].stages[0].number_of_extended_labels
    assert labels is not None and labels > 0

    # The run's search is its stages' time, within the pricing's.
    search = sum(
        stage.seconds for info in seen for pricer in info.pricers for stage in pricer.stages
    )
    assert result.statistics.search_seconds == pytest.approx(search)
    assert 0.0 < result.statistics.search_seconds <= result.statistics.pricing_seconds
