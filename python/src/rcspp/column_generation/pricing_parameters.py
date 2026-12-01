#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""A pricing schedule's numbers and choices as a flat table, for a tuner.

:func:`parameters` lists them, keyed by the element's path and the field
(``"sequence[0].search.limits.seconds"``); :func:`with_parameters` returns a new schedule with
some of them changed. The tree's shape is not a parameter: a tuner chooses between shapes the
user wrote, each with its own parameters.
"""

from __future__ import annotations

import dataclasses
from collections.abc import Mapping
from dataclasses import dataclass
from enum import Enum, auto
from typing import Any, TypeVar, cast

from .._core.graph import AlgorithmParams
from ..graph import ALGORITHMS, _algorithm  # pyright: ignore[reportPrivateUsage]
from .graph_pricer import copied_params
from .pricing_schedule import (
    PricingDelegate,
    PricingElement,
    PricingSearch,
    PricingSequence,
    child_path,
    element_name,
)

_Record = TypeVar("_Record")

# The limits an element takes: a leaf's columns too.
_LIMIT_FIELDS = {True: ("seconds", "columns"), False: ("seconds",)}


class ParameterKind(Enum):
    """What values a parameter takes."""

    #: A real number.
    Number = auto()
    #: An integer.
    Integer = auto()
    #: ``True`` or ``False``.
    Flag = auto()
    #: One of :attr:`Parameter.choices`.
    Category = auto()


@dataclass(frozen=True, kw_only=True)
class Parameter:
    """A number or a choice of a pricing schedule, and its value there."""

    value: object
    kind: ParameterKind
    #: The values a ``Category`` takes; empty otherwise.
    choices: tuple[str, ...] = ()


def parameters(schedule: PricingElement) -> dict[str, Parameter]:
    """The schedule's numbers and choices, keyed ``path.field``: each element's limits
    (``limits.seconds``; ``limits.columns`` for a leaf), a search's ``algorithm`` and
    the fields of its ``params`` when it has them (an ``AlgorithmParams``), the fields
    of a sequence's stop and merge rules (``stop.children``, ``merge[0]...``).

    Raises:
        TypeError: For an element of one's own.
    """
    found: dict[str, Parameter] = {}
    _collect(schedule, element_name(schedule), found)
    return found


def with_parameters(schedule: PricingElement, values: Mapping[str, object]) -> PricingElement:
    """A new schedule: ``schedule`` with ``values`` in place of its own, keyed as
    :func:`parameters` gives them. Each element checks its new values as when built.

    Raises:
        KeyError: For a key that :func:`parameters` does not give.
        TypeError, ValueError: For a value its element refuses.
    """
    unknown = sorted(set(values) - set(parameters(schedule)))

    if unknown:
        raise KeyError(f"with_parameters: no such parameters: {', '.join(unknown)}")

    return _rebuilt(schedule, element_name(schedule), values)


# MARK: Listing


def _collect(element: PricingElement, path: str, found: dict[str, Parameter]) -> None:
    for name in _LIMIT_FIELDS[_leaf_or_not(element)]:
        value = getattr(element.limits, name)
        kind = ParameterKind.Number if name == "seconds" else ParameterKind.Integer
        found[f"{path}.limits.{name}"] = Parameter(value=value, kind=kind)

    if isinstance(element, PricingSearch) and element.search is None:
        found[f"{path}.algorithm"] = Parameter(
            value=_algorithm_name(element.algorithm),
            kind=ParameterKind.Category,
            choices=tuple(ALGORITHMS),
        )

        for name, value in _params_fields(element.params).items():
            found[f"{path}.params.{name}"] = Parameter(value=value, kind=_kind(value))

    if isinstance(element, PricingSequence):
        for name, value in _rule_fields(element.stop).items():
            found[f"{path}.stop.{name}"] = Parameter(value=value, kind=_kind(value))

        for index, rule in enumerate(element.merge):
            for name, value in _rule_fields(rule).items():
                found[f"{path}.merge[{index}].{name}"] = Parameter(value=value, kind=_kind(value))

    for index, child in enumerate(element.children):
        _collect(child, child_path(path, index, child), found)


def _leaf_or_not(element: PricingElement) -> bool:
    """Whether the element takes a columns limit: a leaf."""
    return isinstance(element, PricingSearch | PricingDelegate)


def _algorithm_name(algorithm: object) -> str:
    """The name of an algorithm given by name or as an ``Algorithm``."""
    if isinstance(algorithm, str):
        return algorithm

    return next(name for name in ALGORITHMS if _algorithm(name) == algorithm)


def _params_fields(params: object) -> dict[str, object]:
    """The numbers and flags of an ``AlgorithmParams`` that can be set; none for other
    params (``BucketAlgorithmParams`` shows none)."""
    if not isinstance(params, AlgorithmParams):
        return {}

    return {
        name: value
        for name in dir(params)
        if not name.startswith("_")
        and isinstance(value := getattr(params, name), bool | int | float)
        and _settable(params, name)
    }


def _settable(params: object, name: str) -> bool:
    attribute = getattr(type(params), name, None)
    return not (isinstance(attribute, property) and attribute.fset is None)


def _rule_fields(rule: object) -> dict[str, object]:
    """A rule's numbers and flags: the fields of a dataclass rule."""
    if not dataclasses.is_dataclass(rule):
        return {}

    return {
        field.name: value
        for field in dataclasses.fields(rule)
        if isinstance(value := getattr(rule, field.name), bool | int | float)
    }


def _kind(value: object) -> ParameterKind:
    if isinstance(value, bool):
        return ParameterKind.Flag

    return ParameterKind.Integer if isinstance(value, int) else ParameterKind.Number


# MARK: Rebuilding


def _rebuilt(element: PricingElement, path: str, values: Mapping[str, object]) -> PricingElement:
    """``element`` with its values from ``values``, its children rebuilt too."""
    prefix = f"{path}."
    mine = {key[len(prefix) :]: value for key, value in values.items() if key.startswith(prefix)}
    limits = _changed(element.limits, _under(mine, "limits"))

    if isinstance(element, PricingSearch):
        changes: dict[str, Any] = {"limits": limits}

        if "algorithm" in mine:
            changes["algorithm"] = mine["algorithm"]

        params = _under(mine, "params")

        if params:
            copy = copied_params(element.params)

            for name, value in params.items():
                setattr(copy, name, value)

            changes["params"] = copy

        return dataclasses.replace(element, **changes)

    if isinstance(element, PricingDelegate):
        return dataclasses.replace(element, limits=limits)

    if isinstance(element, PricingSequence):
        children = [
            _rebuilt(child, child_path(path, index, child), values)
            for index, child in enumerate(element.children)
        ]
        merge = [
            _changed(rule, _under(mine, f"merge[{index}]"))
            for index, rule in enumerate(element.merge)
        ]
        return PricingSequence(
            *children, stop=_changed(element.stop, _under(mine, "stop")), merge=merge, limits=limits
        )

    raise TypeError(f"with_parameters: no parameters for {type(element).__name__}")


def _under(values: Mapping[str, object], name: str) -> dict[str, object]:
    """The values under ``name.``, keyed by what follows."""
    prefix = f"{name}."
    return {key[len(prefix) :]: value for key, value in values.items() if key.startswith(prefix)}


def _changed(record: _Record, changes: dict[str, object]) -> _Record:
    """A frozen dataclass with some fields changed, checked again; itself when none."""
    if not changes:
        return record

    return cast(_Record, dataclasses.replace(cast(Any, record), **changes))
