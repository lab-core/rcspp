#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""A pricing schedule to and from plain tables, and the rules registered by name."""

from __future__ import annotations

import os
import sys
from collections.abc import Sequence
from dataclasses import dataclass
from typing import Any

import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

from rcspp._core.graph import AlgorithmParams  # noqa: E402
from rcspp.column_generation import (  # noqa: E402
    ChildColumns,
    Deduplicated,
    FoundColumns,
    KeepAll,
    MergeRule,
    PricingDelegate,
    PricingElement,
    PricingLimits,
    PricingResult,
    PricingSearch,
    PricingSequence,
    StopRule,
    WaitForAll,
    make_merge_rule,
    make_stop_rule,
    merge_rule_names,
    register_merge_rule,
    register_stop_rule,
    registry,
    schedule_from_tables,
    schedule_to_tables,
    stop_rule_names,
)
from rcspp.graph import BucketAlgorithmParams  # noqa: E402

EXACT = PricingSearch()


def tabu() -> PricingSearch:
    params = AlgorithmParams()
    params.max_iterations = 50
    params.tabu_exempt_node_ids = {3, 1}
    return PricingSearch("tabu", params, limits=PricingLimits(seconds=2.0, columns=20))


# MARK: Reading


def test_a_schedule_read_from_its_tables() -> None:
    elements: dict[str, dict[str, Any]] = {
        "main": {
            "type": "sequence",
            "children": ["tabu", "exact"],
            "stop": {"type": "found_columns", "children": 2},
            "merge": [{"type": "deduplicated"}],
            "limits": {"seconds": 30},
        },
        "tabu": {
            "type": "search",
            "algorithm": "tabu",
            "params": {"max_iterations": 50, "tabu_exempt_node_ids": [1, 3]},
            "limits": {"seconds": 2.0, "columns": 20},
        },
        "exact": {"type": "search", "algorithm": "pulling", "direction": "backward"},
    }
    schedule = schedule_from_tables(elements, "main")

    assert isinstance(schedule, PricingSequence)
    assert schedule.stop == FoundColumns(children=2)
    assert schedule.merge == (Deduplicated(),)
    assert schedule.limits == PricingLimits(seconds=30)
    first, second = schedule.children
    assert isinstance(first, PricingSearch) and first.params is not None
    assert first.params.max_iterations == 50
    assert first.params.tabu_exempt_node_ids == {1, 3}
    assert first.limits == PricingLimits(seconds=2.0, columns=20)
    assert second == PricingSearch("pulling", direction="backward")

    # The defaults: a sequence's rules, a search's algorithm.
    assert schedule_from_tables(
        {"main": {"type": "sequence", "children": ["leaf"]}, "leaf": {"type": "search"}}, "main"
    ) == PricingSequence(EXACT)
    assert schedule_from_tables({"root": {"type": "delegate"}}, "root") == PricingDelegate()


def test_an_element_named_twice_is_built_once() -> None:
    elements = {
        "main": {"type": "sequence", "children": ["inner", "exact"]},
        "inner": {"type": "sequence", "children": ["exact"]},
        "exact": {"type": "search", "exact": True},
    }
    schedule = schedule_from_tables(elements, "main")
    inner, exact = schedule.children
    assert inner.children[0] is exact


@pytest.mark.parametrize(
    ("elements", "error", "message"),
    [
        ({}, ValueError, "the schedule names 'main', which is not a pricing element"),
        (
            {"main": {"type": "sequence", "children": ["gone"]}},
            ValueError,
            "pricing element 'main' names 'gone', which is not a pricing element",
        ),
        (
            {
                "main": {"type": "sequence", "children": ["inner"]},
                "inner": {"type": "sequence", "children": ["main"]},
            },
            ValueError,
            "pricing elements form a cycle: main -> inner -> main",
        ),
        (
            {"main": {"type": "search"}, "spare": {"type": "search"}},
            ValueError,
            "pricing elements that 'main' never reaches: 'spare'",
        ),
        ({"main": {"type": "parallel"}}, ValueError, "pricing element 'main': type 'parallel'"),
        ({"main": {}}, ValueError, "pricing element 'main': type None is not one of"),
        ({"main": ["search"]}, TypeError, "pricing element 'main': an element must be a table"),
        (
            {"main": {"type": "delegate", "algorithm": "tabu"}},
            ValueError,
            "pricing element 'main': a delegate takes no 'algorithm'; it takes limits",
        ),
        (
            {"main": {"type": "sequence", "children": []}},
            ValueError,
            "pricing element 'main': a sequence needs a child",
        ),
        (
            {"main": {"type": "sequence", "children": "exact"}},
            TypeError,
            "children must be a list of element names",
        ),
        (
            {"main": {"type": "search", "algorithm": "fast"}},
            ValueError,
            "pricing element 'main': algorithm 'fast' is not one of simple",
        ),
        (
            {"main": {"type": "search", "direction": "sideways"}},
            ValueError,
            "direction 'sideways' is not one of forward, backward, bidirectional",
        ),
        (
            {"main": {"type": "search", "params": {"labels": 5}}},
            ValueError,
            "params: 'labels' is not a field of AlgorithmParams",
        ),
        (
            {"main": {"type": "search", "params": {"max_iterations": "many"}}},
            TypeError,
            "params: max_iterations = 'many' is refused",
        ),
        (
            {"main": {"type": "search", "limits": {"seconds": -1}}},
            ValueError,
            "pricing element 'main': PricingLimits: seconds must be at least 0, got -1",
        ),
        (
            {"main": {"type": "search", "limits": {"labels": 5}}},
            ValueError,
            "limits take seconds and columns, not 'labels'",
        ),
        (
            {"main": {"type": "search", "exact": "yes"}},
            TypeError,
            "exact must be true or false",
        ),
        (
            {
                "main": {"type": "sequence", "children": ["leaf"], "limits": {"columns": 5}},
                "leaf": {"type": "search"},
            },
            ValueError,
            "pricing element 'main': PricingSequence: only a search or a delegate takes a columns",
        ),
        (
            {
                "main": {"type": "sequence", "children": ["leaf"], "stop": {"type": "first"}},
                "leaf": {"type": "search"},
            },
            ValueError,
            "pricing element 'main': stop: Unknown stop rule 'first'",
        ),
        (
            {
                "main": {
                    "type": "sequence",
                    "children": ["leaf"],
                    "stop": {"type": "found_columns", "children": 0},
                },
                "leaf": {"type": "search"},
            },
            ValueError,
            "pricing element 'main': stop: FoundColumns: children must be at least 1, got 0",
        ),
        (
            {
                "main": {"type": "sequence", "children": ["leaf"], "merge": [{"kept": 3}]},
                "leaf": {"type": "search"},
            },
            ValueError,
            r"pricing element 'main': merge\[0\] needs a type, the rule's name",
        ),
        (
            {
                "main": {"type": "sequence", "children": ["leaf"]},
                "leaf": {"type": "search", "limits": {"columns": 0}},
            },
            ValueError,
            "^pricing element 'leaf': PricingLimits: columns must be at least 1, got 0$",
        ),
    ],
)
def test_tables_refused_while_read(
    elements: dict[str, Any], error: type[Exception], message: str
) -> None:
    with pytest.raises(error, match=message):
        schedule_from_tables(elements, "main")


# MARK: Writing


def test_a_schedule_written_to_its_tables() -> None:
    schedule = PricingSequence(
        tabu(),
        PricingSequence(PricingDelegate(), EXACT, stop=WaitForAll()),
        merge=[Deduplicated(), KeepAll()],
        limits=PricingLimits(seconds=30.0),
    )

    assert schedule_to_tables(schedule) == {
        "main": {
            "type": "sequence",
            "children": ["main.children.0", "main.children.1"],
            "merge": [{"type": "deduplicated"}, {"type": "keep_all"}],
            "limits": {"seconds": 30.0},
        },
        "main.children.0": {
            "type": "search",
            "algorithm": "tabu",
            "params": {"max_iterations": 50, "tabu_exempt_node_ids": [1, 3]},
            "limits": {"seconds": 2.0, "columns": 20},
        },
        "main.children.1": {
            "type": "sequence",
            "children": ["main.children.1.children.0", "main.children.1.children.1"],
            "stop": {"type": "wait_for_all"},
        },
        "main.children.1.children.0": {"type": "delegate"},
        "main.children.1.children.1": {"type": "search", "algorithm": "simple"},
    }


def test_written_tables_read_back_as_the_schedule() -> None:
    shared = PricingSearch("astar", direction="bidirectional", exact=True)
    schedules: list[PricingElement] = [
        PricingDelegate(limits=PricingLimits(columns=5)),
        PricingSequence(
            PricingSearch("greedy"),
            PricingSequence(shared, PricingDelegate()),
            shared,
            stop=FoundColumns(children=2),
        ),
    ]

    for schedule in schedules:
        tables = schedule_to_tables(schedule, "root")
        assert schedule_from_tables(tables, "root") == schedule

    # Params compare by identity: their tables are compared instead.
    tables = schedule_to_tables(PricingSequence(tabu(), EXACT))
    assert schedule_to_tables(schedule_from_tables(tables, "main")) == tables

    # A shared element is written once, by its first path, and read back shared.
    tables = schedule_to_tables(schedules[1])
    assert tables["main"]["children"][2] == "main.children.1.children.0"
    read = schedule_from_tables(tables, "main")
    assert read.children[1].children[0] is read.children[2]


def test_what_has_no_table() -> None:
    own = PricingSearch(search=lambda graph, request: graph.solve("simple"), exact=True)

    with pytest.raises(TypeError, match="a search of one's own"):
        schedule_to_tables(own)

    with pytest.raises(TypeError, match="BucketAlgorithmParams have no table yet"):
        schedule_to_tables(PricingSearch("simple", BucketAlgorithmParams(bucket_width=10)))

    with pytest.raises(TypeError, match="the stop rule Never has no name.*register_stop_rule"):
        schedule_to_tables(PricingSequence(EXACT, stop=Never()))


# MARK: Rules by name


@dataclass(frozen=True)
class Never(StopRule):
    """A stop rule of one's own, not registered."""

    def stops(self, outcomes: Sequence[PricingResult]) -> bool:
        return False


@dataclass(frozen=True)
class AfterChildren(StopRule):
    """A stop rule of one's own, registered."""

    count: int = 1

    def stops(self, outcomes: Sequence[PricingResult]) -> bool:
        return len(outcomes) >= self.count


@dataclass(frozen=True)
class FirstOnly(MergeRule):
    """A merge rule of one's own, registered."""

    keep_rest: bool = False

    def merge(self, columns: ChildColumns) -> ChildColumns:
        return columns if self.keep_rest else columns[:1] + tuple(() for _ in columns[1:])


def test_rules_by_name() -> None:
    assert stop_rule_names()[:2] == ["found_columns", "wait_for_all"]
    assert merge_rule_names()[:2] == ["keep_all", "deduplicated"]
    assert make_stop_rule("found_columns", children=3) == FoundColumns(children=3)
    assert make_merge_rule("deduplicated") == Deduplicated()

    with pytest.raises(ValueError, match="Unknown merge rule 'best'. Choose from: keep_all"):
        make_merge_rule("best")


def test_rules_of_one_s_own_registered_go_to_and_from_tables(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    # Registered for this test only.
    for names in ("_STOP_RULES", "_MERGE_RULES"):
        monkeypatch.setattr(registry, names, dict(getattr(registry, names)))

    register_stop_rule("after_children", AfterChildren)
    register_merge_rule("first_only", FirstOnly)

    with pytest.raises(ValueError, match="stop rule 'after_children' is already registered"):
        register_stop_rule("after_children", AfterChildren)

    schedule = PricingSequence(
        PricingSearch("greedy"), EXACT, stop=AfterChildren(2), merge=[FirstOnly(keep_rest=True)]
    )
    tables = schedule_to_tables(schedule)

    assert tables["main"]["stop"] == {"type": "after_children", "count": 2}
    assert tables["main"]["merge"] == [{"type": "first_only", "keep_rest": True}]
    assert schedule_from_tables(tables, "main") == schedule
