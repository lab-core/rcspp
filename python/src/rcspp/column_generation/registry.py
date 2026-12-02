#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Components by name, for configurations and benchmark grids.

A name stands for a component built with its defaults, or with the params given:
``make_tolerances("relative", reduced_cost=1e-6)``. :class:`ColumnGenerationParams`
takes a name wherever it takes a tolerances or initialization object (built, and an unknown
name refused, by :class:`ColumnGeneration`), and a
:class:`~rcspp.column_generation.PricingSearch` takes an algorithm by name. A pricing
schedule's stop and merge rules have names too, for the schedule's plain tables
(:func:`~rcspp.column_generation.schedule_from_tables`). Master solvers have no name: each
wraps a model, so a name alone cannot build one.
"""

from __future__ import annotations

from collections.abc import Callable
from typing import Any

from ..graph import ALGORITHMS
from .master_initialization import ArtificialColumns, MasterInitialization, NoInitialization
from .pricing_rules import Deduplicated, FoundColumns, KeepAll, MergeRule, StopRule, WaitForAll
from .tolerances import AbsoluteTolerances, RelativeTolerances, Tolerances

_TOLERANCES: dict[str, Callable[..., Tolerances]] = {
    "absolute": AbsoluteTolerances,
    "relative": RelativeTolerances,
}
_INITIALIZATIONS: dict[str, Callable[..., MasterInitialization]] = {
    "artificial_columns": ArtificialColumns,
    "none": NoInitialization,
}
_STOP_RULES: dict[str, Callable[..., StopRule]] = {
    "found_columns": FoundColumns,
    "wait_for_all": WaitForAll,
}
_MERGE_RULES: dict[str, Callable[..., MergeRule]] = {
    "keep_all": KeepAll,
    "deduplicated": Deduplicated,
}


def _register(kind: str, names: dict[str, Any], name: str, factory: Any) -> None:
    if name in names:
        raise ValueError(f"{kind} {name!r} is already registered")

    names[name] = factory


def _make(
    kind: str, names: dict[str, Callable[..., Any]], name: str, params: dict[str, Any]
) -> Any:
    factory = names.get(name)

    if factory is None:
        raise ValueError(f"Unknown {kind} {name!r}. Choose from: {', '.join(names)}")

    return factory(**params)


def register_tolerances(name: str, factory: Callable[..., Tolerances]) -> None:
    """Gives `factory` a name; it is called with the params given to
    :func:`make_tolerances`.

    Raises:
        ValueError: When the name is taken.
    """
    _register("tolerances", _TOLERANCES, name, factory)


def register_initialization(name: str, factory: Callable[..., MasterInitialization]) -> None:
    """Gives `factory` a name; it is called with the params given to
    :func:`make_initialization`.

    Raises:
        ValueError: When the name is taken.
    """
    _register("initialization", _INITIALIZATIONS, name, factory)


def register_stop_rule(name: str, factory: Callable[..., StopRule]) -> None:
    """Gives `factory`, a stop rule's class, a name; it is called with the params given
    to :func:`make_stop_rule`. A schedule is written to plain tables only with rules
    whose class is registered.

    Raises:
        ValueError: When the name is taken.
    """
    _register("stop rule", _STOP_RULES, name, factory)


def register_merge_rule(name: str, factory: Callable[..., MergeRule]) -> None:
    """Gives `factory`, a merge rule's class, a name; it is called with the params given
    to :func:`make_merge_rule`. A schedule is written to plain tables only with rules
    whose class is registered.

    Raises:
        ValueError: When the name is taken.
    """
    _register("merge rule", _MERGE_RULES, name, factory)


def make_tolerances(name: str, **params: Any) -> Tolerances:
    """The tolerances named `name`, built with `params`.

    Raises:
        ValueError: For an unknown name.
    """
    tolerances: Tolerances = _make("tolerances", _TOLERANCES, name, params)
    return tolerances


def make_initialization(name: str, **params: Any) -> MasterInitialization:
    """The initialization named `name`, built with `params`.

    Raises:
        ValueError: For an unknown name.
    """
    initialization: MasterInitialization = _make("initialization", _INITIALIZATIONS, name, params)
    return initialization


def make_stop_rule(name: str, **params: Any) -> StopRule:
    """The stop rule named `name`, built with `params`.

    Raises:
        ValueError: For an unknown name.
    """
    rule: StopRule = _make("stop rule", _STOP_RULES, name, params)
    return rule


def make_merge_rule(name: str, **params: Any) -> MergeRule:
    """The merge rule named `name`, built with `params`.

    Raises:
        ValueError: For an unknown name.
    """
    rule: MergeRule = _make("merge rule", _MERGE_RULES, name, params)
    return rule


def stop_rule_name(rule: StopRule) -> str | None:
    """The name the rule's class is registered under; ``None`` when it is not."""
    return _name_of(_STOP_RULES, rule)


def merge_rule_name(rule: MergeRule) -> str | None:
    """The name the rule's class is registered under; ``None`` when it is not."""
    return _name_of(_MERGE_RULES, rule)


def _name_of(names: dict[str, Any], component: object) -> str | None:
    return next((name for name, factory in names.items() if factory is type(component)), None)


def tolerance_names() -> list[str]:
    """Every tolerances name, the registered ones included."""
    return list(_TOLERANCES)


def initialization_names() -> list[str]:
    """Every initialization name, the registered ones included."""
    return list(_INITIALIZATIONS)


def stop_rule_names() -> list[str]:
    """Every stop rule name, the registered ones included."""
    return list(_STOP_RULES)


def merge_rule_names() -> list[str]:
    """Every merge rule name, the registered ones included."""
    return list(_MERGE_RULES)


def algorithm_names() -> list[str]:
    """Every name a :class:`~rcspp.column_generation.PricingSearch` takes as its
    algorithm."""
    return list(ALGORITHMS)
