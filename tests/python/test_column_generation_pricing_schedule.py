#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""A pricing schedule's elements, their limits and the rules they take: how each is
built, checked and compared."""

import math
import os
import sys
from dataclasses import FrozenInstanceError
from typing import Any, cast

import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

from rcspp._core.graph import Solution  # noqa: E402
from rcspp.column_generation import (  # noqa: E402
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
)


def path(nodes: list[int], cost: float = -1.0) -> Solution:
    """A column on a path through ``nodes``."""
    solution = Solution()
    solution.cost = cost
    solution.path_node_ids = nodes
    return solution


def found(columns: int) -> PricingResult:
    """A child's answer with ``columns`` columns."""
    return PricingResult(columns=[path([0, index, 9]) for index in range(columns)])


# MARK: Limits


def test_limits_default_to_none() -> None:
    limits = PricingLimits()
    assert limits.seconds == math.inf and limits.columns is None


def test_limits_take_seconds_and_columns() -> None:
    limits = PricingLimits(seconds=2, columns=10)
    assert limits.seconds == 2 and limits.columns == 10
    assert PricingLimits(seconds=0.0).seconds == 0.0


@pytest.mark.parametrize(
    "arguments, error",
    [
        ({"seconds": -1.0}, ValueError),
        ({"seconds": math.nan}, ValueError),
        ({"seconds": "1"}, TypeError),
        ({"seconds": True}, TypeError),
        ({"columns": 0}, ValueError),
        ({"columns": 1.5}, TypeError),
        ({"columns": True}, TypeError),
    ],
)
def test_limits_refuse_nonsense(arguments: dict[str, Any], error: type[Exception]) -> None:
    with pytest.raises(error, match="PricingLimits"):
        PricingLimits(**arguments)


def test_limits_are_frozen_and_keyword_only() -> None:
    limits = PricingLimits()

    with pytest.raises(FrozenInstanceError):
        limits.seconds = 1.0  # type: ignore[misc]

    with pytest.raises(TypeError):
        PricingLimits(1.0)  # type: ignore[misc]


# MARK: Leaves


def test_a_search_is_a_leaf_with_limits() -> None:
    search = PricingSearch("simple")
    assert isinstance(search, PricingElement)
    assert search.children == () and search.limits == PricingLimits()

    limited = PricingSearch("greedy", limits=PricingLimits(seconds=1.0, columns=5))
    assert limited.limits.columns == 5


def test_a_search_refuses_limits_of_another_kind() -> None:
    with pytest.raises(TypeError, match="PricingSearch: limits"):
        PricingSearch("simple", limits=cast(Any, {"seconds": 1.0}))


def test_a_delegate_is_a_leaf_with_limits() -> None:
    delegate = PricingDelegate()
    assert isinstance(delegate, PricingElement)
    assert delegate.children == () and delegate.limits == PricingLimits()
    assert PricingDelegate(limits=PricingLimits(columns=3)).limits.columns == 3
    assert PricingDelegate() == PricingDelegate()

    with pytest.raises(TypeError, match="PricingDelegate: limits"):
        PricingDelegate(limits=cast(Any, 3.0))


# MARK: Sequence


def test_a_sequence_keeps_its_children_in_order() -> None:
    tabu, exact = PricingSearch("greedy"), PricingSearch("simple")
    sequence = PricingSequence(tabu, exact)

    assert sequence.children == (tabu, exact)
    assert sequence.stop == FoundColumns()
    assert sequence.merge == (KeepAll(),)
    assert sequence.limits == PricingLimits()


def test_a_sequence_of_one_and_sequences_nest() -> None:
    inner = PricingSequence(PricingSearch("greedy"))
    outer = PricingSequence(inner, PricingDelegate(), stop=WaitForAll())

    assert outer.children[0] is inner and inner.children == (PricingSearch("greedy"),)
    assert outer.stop == WaitForAll()


def test_a_sequence_takes_its_rules_and_limits() -> None:
    sequence = PricingSequence(
        PricingDelegate(),
        stop=FoundColumns(children=2),
        merge=[Deduplicated(), KeepAll()],
        limits=PricingLimits(seconds=5.0),
    )

    assert sequence.stop == FoundColumns(2)
    assert sequence.merge == (Deduplicated(), KeepAll())
    assert sequence.limits.seconds == 5.0


@pytest.mark.parametrize(
    "children, arguments, error, message",
    [
        ((), {}, TypeError, None),
        (("simple",), {}, TypeError, "children"),
        ((PricingDelegate(), None), {}, TypeError, "children"),
        ((PricingDelegate(),), {"stop": KeepAll()}, TypeError, "stop"),
        ((PricingDelegate(),), {"merge": KeepAll()}, TypeError, "merge"),
        ((PricingDelegate(),), {"merge": "KeepAll"}, TypeError, "merge"),
        ((PricingDelegate(),), {"merge": [WaitForAll()]}, TypeError, "merge"),
        ((PricingDelegate(),), {"merge": []}, ValueError, "merge needs a rule"),
        ((PricingDelegate(),), {"limits": 5.0}, TypeError, "limits"),
        ((PricingDelegate(),), {"limits": PricingLimits(columns=1)}, ValueError, "columns"),
    ],
)
def test_a_sequence_refuses_nonsense(
    children: tuple[Any, ...],
    arguments: dict[str, Any],
    error: type[Exception],
    message: str | None,
) -> None:
    with pytest.raises(error, match=message):
        PricingSequence(*children, **arguments)


def test_a_sequence_is_frozen() -> None:
    sequence = PricingSequence(PricingDelegate())

    with pytest.raises(AttributeError):
        sequence.stop = WaitForAll()  # type: ignore[misc]

    with pytest.raises(AttributeError):
        sequence.anything = 1  # type: ignore[attr-defined]


def test_sequences_compare_by_content() -> None:
    first = PricingSequence(PricingDelegate(), stop=WaitForAll())
    same = PricingSequence(PricingDelegate(), stop=WaitForAll())
    other = PricingSequence(PricingDelegate())

    assert first == same and hash(first) == hash(same)
    assert first != other
    assert first != PricingDelegate()
    assert "PricingSequence(PricingDelegate(" in repr(first) and "WaitForAll()" in repr(first)


# MARK: Stop rules


def test_found_columns_stops_once_enough_children_found_some() -> None:
    assert not FoundColumns().stops([])
    assert not FoundColumns().stops([found(0)])
    assert FoundColumns().stops([found(0), found(2)])

    two = FoundColumns(children=2)
    assert not two.stops([found(3), found(0)])
    assert two.stops([found(3), found(0), found(1)])


@pytest.mark.parametrize("children, error", [(0, ValueError), (1.0, TypeError), (True, TypeError)])
def test_found_columns_refuses_nonsense(children: Any, error: type[Exception]) -> None:
    with pytest.raises(error, match="FoundColumns"):
        FoundColumns(children)


def test_wait_for_all_never_stops() -> None:
    assert not WaitForAll().stops([found(5), found(5)])


# MARK: Merge rules


def test_keep_all_keeps_every_column() -> None:
    columns = ((path([0, 1, 9]), path([0, 1, 9])), (path([0, 2, 9]),))
    assert KeepAll().merge(columns) == columns


def test_deduplicated_keeps_the_first_column_of_each_path() -> None:
    first, again, other, later = path([0, 1, 9]), path([0, 1, 9]), path([0, 2, 9]), path([0, 1, 9])
    merged = Deduplicated().merge(((first, again, other), (later,)))

    assert merged == ((first, other), ())


def test_deduplicated_keeps_columns_without_a_path() -> None:
    first, second = Solution(), Solution()
    assert Deduplicated().merge(((first, second),)) == ((first, second),)


def test_rules_of_ones_own_subclass_the_protocols() -> None:
    class Never(StopRule):
        def stops(self, outcomes: Any) -> bool:
            return False

    class Nothing(MergeRule):
        def merge(self, columns: Any) -> Any:
            return tuple(() for _ in columns)

    sequence = PricingSequence(PricingDelegate(), stop=Never(), merge=[Nothing()])
    assert isinstance(sequence.stop, Never)
    assert sequence.merge[0].merge(((path([0, 9]),),)) == ((),)
