#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""A pricing schedule as plain tables: what a TOML or JSON file holds.

Each element is a table of its own, named; an element with children names them::

    elements = {
        "main": {"type": "sequence", "children": ["tabu", "exact"]},
        "tabu": {"type": "search", "algorithm": "tabu", "params": {"max_iterations": 50}},
        "exact": {"type": "search", "algorithm": "simple"},
    }
    schedule = schedule_from_tables(elements, "main")

The tables of each type of element:

- every element: ``type`` (``"search"``, ``"delegate"``, ``"sequence"``), and ``limits``
  (``{"seconds": 5.0, "columns": 100}``, each optional);
- ``search``: ``algorithm`` by name, ``params`` (fields of ``AlgorithmParams``, ``direction``
  by name, a set as a list), ``direction`` by name, ``exact``;
- ``sequence``: ``children``, the names of its children in order; ``stop``, a rule's table
  (``{"type": "found_columns", "children": 2}``); ``merge``, a list of rule tables. Rules are
  named in the :mod:`~rcspp.column_generation.registry`, a rule of one's own once registered.

A file holds nested tables badly (TOML's inline tables fit on one line), so elements are
referenced by name rather than nested. An element named by two parents is built once and
shared.
"""

from __future__ import annotations

import dataclasses
from collections.abc import Mapping
from typing import Any, cast

from .._core.graph import AlgorithmParams, SearchDirection
from ..graph import ALGORITHMS
from .pricing_rules import FoundColumns, KeepAll
from .pricing_schedule import (
    PricingDelegate,
    PricingElement,
    PricingLimits,
    PricingSearch,
    PricingSequence,
    algorithm_name,
    element_name,
)
from .registry import (
    make_merge_rule,
    make_stop_rule,
    merge_rule_name,
    stop_rule_name,
)

#: The keys each type of element takes.
_KEYS: dict[str, tuple[str, ...]] = {
    "search": ("type", "algorithm", "params", "direction", "exact", "limits"),
    "delegate": ("type", "limits"),
    "sequence": ("type", "children", "stop", "merge", "limits"),
}

#: The fields of ``AlgorithmParams`` that can be set, in their order.
_PARAMS_FIELDS = tuple(
    name
    for name, member in vars(AlgorithmParams).items()
    if isinstance(member, property) and member.fset is not None
)

_DIRECTIONS = ("forward", "backward", "bidirectional")


def schedule_from_tables(elements: Mapping[str, Mapping[str, Any]], root: str) -> PricingElement:
    """The schedule whose root is the element named ``root`` in ``elements``.

    Each element is built through its constructor, so that it checks its values as when
    built in code.

    Args:
        elements: The tables of the elements, by name.
        root: The name of the root.

    Raises:
        TypeError: For a value of the wrong type.
        ValueError: For an unknown type, key or name, a cycle, an element the root does not
            reach, or a value its element refuses. The message names the element.
    """
    if not isinstance(elements, Mapping):  # pyright: ignore[reportUnnecessaryIsInstance]
        raise TypeError("pricing elements must be a table of tables, by name")

    reader = _Reader(elements)
    schedule = reader.element(root, ())
    unused = [name for name in elements if name not in reader.built]

    if unused:
        raise ValueError(
            f"pricing elements that {root!r} never reaches: {', '.join(map(repr, unused))}"
        )

    return schedule


def schedule_to_tables(schedule: PricingElement, root: str = "main") -> dict[str, dict[str, Any]]:
    """The tables of ``schedule``, as :func:`schedule_from_tables` reads them back.

    The root is named ``root``, every other element by its path from it
    (``"main.children.1"``); an element shared by two parents is written once. Values equal
    to their defaults are left out, but a search's ``algorithm``.

    Raises:
        TypeError: For what has no table: an element of one's own, a search of one's own, a
            rule whose class is not registered, params other than ``AlgorithmParams``.
    """
    writer = _Writer()
    writer.element(schedule, root)
    return writer.tables


# MARK: Reading


class _Reader:
    """Builds the elements by name, each once."""

    def __init__(self, elements: Mapping[str, Mapping[str, Any]]) -> None:
        self._elements = elements
        self.built: dict[str, PricingElement] = {}

    def element(self, name: str, parents: tuple[str, ...]) -> PricingElement:
        """The element named ``name``, reached through ``parents``."""
        if name in parents:
            cycle = (*parents[parents.index(name) :], name)
            raise ValueError(f"pricing elements form a cycle: {' -> '.join(cycle)}")

        if name in self.built:
            return self.built[name]

        if name not in self._elements:
            where = f"pricing element {parents[-1]!r}" if parents else "the schedule"
            raise ValueError(f"{where} names {name!r}, which is not a pricing element")

        table = cast(object, self._elements[name])

        try:
            kind, table = _shape(table)
            children = _names(table.get("children")) if kind == "sequence" else []
        except (TypeError, ValueError) as error:
            raise type(error)(f"pricing element {name!r}: {error}") from None

        # Outside the try: a child's error names the child.
        built = [self.element(child, (*parents, name)) for child in children]

        try:
            element = _built(kind, table, built)
        except (TypeError, ValueError) as error:
            raise type(error)(f"pricing element {name!r}: {error}") from None

        self.built[name] = element
        return element


def _shape(table: object) -> tuple[str, Mapping[str, Any]]:
    """The element's type and table, its keys checked."""
    if not isinstance(table, Mapping):
        raise TypeError("an element must be a table")

    table = cast(Mapping[str, Any], table)
    kind = table.get("type")

    if kind not in _KEYS:
        raise ValueError(f"type {kind!r} is not one of {', '.join(_KEYS)}")

    unknown = [key for key in table if key not in _KEYS[kind]]

    if unknown:
        raise ValueError(
            f"a {kind} takes no {', '.join(map(repr, unknown))}; it takes "
            f"{', '.join(_KEYS[kind][1:])}"
        )

    return kind, table


def _names(children: object) -> list[str]:
    """A sequence's children, by name."""
    if not isinstance(children, list) or not all(
        isinstance(child, str) for child in cast(list[object], children)
    ):
        raise TypeError("children must be a list of element names")

    names = cast(list[str], children)

    if not names:
        raise ValueError("a sequence needs a child")

    return names


def _built(kind: str, table: Mapping[str, Any], children: list[PricingElement]) -> PricingElement:
    """The element of type ``kind`` from its table, its children built already."""
    limits = _limits(table.get("limits", {}))

    if kind == "delegate":
        return PricingDelegate(limits=limits)

    if kind == "search":
        algorithm = table.get("algorithm", "simple")

        if algorithm not in ALGORITHMS:
            raise ValueError(f"algorithm {algorithm!r} is not one of {', '.join(ALGORITHMS)}")

        params = table.get("params")
        direction = table.get("direction")
        exact = table.get("exact")

        if exact is not None and not isinstance(exact, bool):
            raise TypeError("exact must be true or false")

        return PricingSearch(
            algorithm,
            None if params is None else _params(params),
            None if direction is None else _direction_checked(direction),
            exact,
            limits=limits,
        )

    stop = _rule(table["stop"], "stop", make_stop_rule) if "stop" in table else None
    merge = table.get("merge")

    if merge is not None and not isinstance(merge, list):
        raise TypeError("merge must be a list of rule tables")

    rules = [
        _rule(rule, f"merge[{index}]", make_merge_rule)
        for index, rule in enumerate(cast(list[object], merge or []))
    ]
    first, *rest = children
    given: dict[str, Any] = {"limits": limits}

    if stop is not None:
        given["stop"] = stop

    if merge is not None:
        given["merge"] = rules

    return PricingSequence(first, *rest, **given)


def _limits(table: object) -> PricingLimits:
    if not isinstance(table, Mapping):
        raise TypeError("limits must be a table")

    table = cast(Mapping[str, Any], table)
    unknown = [key for key in table if key not in ("seconds", "columns")]

    if unknown:
        raise ValueError(f"limits take seconds and columns, not {', '.join(map(repr, unknown))}")

    return PricingLimits(**table)


def _params(table: object) -> AlgorithmParams:
    if not isinstance(table, Mapping):
        raise TypeError("params must be a table")

    params = AlgorithmParams()

    for name, value in cast(Mapping[str, Any], table).items():
        if name not in _PARAMS_FIELDS:
            raise ValueError(f"params: {name!r} is not a field of AlgorithmParams")

        if name == "direction":
            value = _direction(value)
        elif isinstance(getattr(params, name), set) and isinstance(value, list):
            value = set(cast(list[Any], value))

        try:
            setattr(params, name, value)
        except (TypeError, ValueError) as error:
            raise TypeError(f"params: {name} = {value!r} is refused ({error})") from None

    return params


def _direction_checked(name: object) -> str:
    """A direction's name, kept as given: a search takes it by name."""
    if name not in _DIRECTIONS:
        raise ValueError(f"direction {name!r} is not one of {', '.join(_DIRECTIONS)}")

    return cast(str, name)


def _direction(name: object) -> SearchDirection:
    return getattr(SearchDirection, _direction_checked(name).capitalize())


def _rule(table: object, where: str, make: Any) -> Any:
    """The rule a table names, built with the table's other keys."""
    if not isinstance(table, Mapping):
        raise TypeError(f"{where} must be a rule's table")

    fields = dict(cast(Mapping[str, Any], table))
    name = fields.pop("type", None)

    if not isinstance(name, str):
        raise ValueError(f"{where} needs a type, the rule's name")

    try:
        return make(name, **fields)
    except TypeError as error:
        raise TypeError(f"{where}: {error}") from None
    except ValueError as error:
        raise ValueError(f"{where}: {error}") from None


# MARK: Writing


class _Writer:
    """Writes each element once, named by its first path."""

    def __init__(self) -> None:
        self.tables: dict[str, dict[str, Any]] = {}
        # By identity: equal elements written twice stay two tables, as the user wrote them.
        self._names: dict[int, str] = {}
        # Kept alive while writing, so that no id is reused.
        self._kept: list[PricingElement] = []

    def element(self, element: PricingElement, name: str) -> str:
        """Writes ``element`` as ``name`` unless written already; its name."""
        if id(element) in self._names:
            return self._names[id(element)]

        self._names[id(element)] = name
        self._kept.append(element)
        table: dict[str, Any] = {"type": _type(element)}
        # Its place first: the root comes first, each parent before its children.
        self.tables[name] = table

        if isinstance(element, PricingSearch):
            table.update(_search_table(element))
        elif isinstance(element, PricingSequence):
            table["children"] = [
                self.element(child, f"{name}.children.{index}")
                for index, child in enumerate(element.children)
            ]

            if element.stop != FoundColumns():
                table["stop"] = _rule_table(element.stop, stop_rule_name(element.stop), "stop")

            if element.merge != (KeepAll(),):
                table["merge"] = [
                    _rule_table(rule, merge_rule_name(rule), "merge") for rule in element.merge
                ]

        limits = _limits_table(element.limits)

        if limits:
            table["limits"] = limits

        return name


def _type(element: PricingElement) -> str:
    if type(element) not in (PricingSearch, PricingDelegate, PricingSequence):
        raise TypeError(f"an element of one's own has no table: {type(element).__name__}")

    return element_name(element)


def _search_table(search: PricingSearch) -> dict[str, Any]:
    if search.search is not None:
        raise TypeError("a search of one's own (search=...) has no table")

    table: dict[str, Any] = {"algorithm": algorithm_name(search.algorithm)}

    if search.params is not None:
        if not isinstance(search.params, AlgorithmParams):
            raise TypeError(f"{type(search.params).__name__} have no table yet")

        table["params"] = _params_table(search.params)

    if search.direction is not None:
        table["direction"] = _direction_name(search.direction)

    if search.exact is not None:
        table["exact"] = search.exact

    return table


def _params_table(params: AlgorithmParams) -> dict[str, Any]:
    """The fields that differ from the defaults."""
    defaults = AlgorithmParams()
    table: dict[str, Any] = {}

    for name in _PARAMS_FIELDS:
        value = getattr(params, name)

        if value == getattr(defaults, name):
            continue

        if isinstance(value, SearchDirection):
            value = _direction_name(value)
        elif isinstance(value, set):
            value = sorted(cast(set[Any], value))

        table[name] = value

    return table


def _direction_name(direction: str | SearchDirection) -> str:
    return direction if isinstance(direction, str) else direction.name.lower()


def _rule_table(rule: object, name: str | None, where: str) -> dict[str, Any]:
    if name is None:
        register = f"register_{where}_rule"
        raise TypeError(
            f"the {where} rule {type(rule).__name__} has no name: give its class one "
            f"with {register}"
        )

    table: dict[str, Any] = {"type": name}

    if dataclasses.is_dataclass(rule):
        for field in dataclasses.fields(rule):
            table[field.name] = getattr(rule, field.name)

    return table


def _limits_table(limits: PricingLimits) -> dict[str, Any]:
    defaults = PricingLimits()
    return {
        field.name: getattr(limits, field.name)
        for field in dataclasses.fields(limits)
        if getattr(limits, field.name) != getattr(defaults, field.name)
    }
