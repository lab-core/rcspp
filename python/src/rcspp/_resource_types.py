#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Resource type constants and utilities for the Python RCSPP API.

Defines the set of resource types exposed to Python users and helpers for mapping them
to the underlying C++ template naming conventions.
"""

# ── Python-meaningful resource types ─────────────────────────────────────────
# The bindings register exactly these names (python/bindings/resource_types.hpp): "bitset" is
# the C++ UIntBitsetResource.
NUMERICAL = ["real", "int"]
CONTAINER = ["real_set", "int_set", "bitset"]
ALL = NUMERICAL + CONTAINER

# ── Canonical ordering ────────────────────────────────────────────────────────
# Matches the C++ ResourceGraph<...> template-parameter order.
_ORDER: dict[str, int] = {name: i for i, name in enumerate(ALL)}


def add_type(name: str) -> None:
    """Add a resource type from an extension, after every type known so far.

    An extension's graph classes put the built-in types first (``ResourceGraph<RealResource,
    MyFloatResource>``), so its types come after them in the canonical order.

    Raises:
        ValueError: If a type of that name is already known.
    """
    if name in _ORDER:
        raise ValueError(f"Resource type {name!r} is already registered")

    ALL.append(name)
    _ORDER[name] = len(_ORDER)


def canonical(*types: str) -> tuple[str, ...]:
    """Return types sorted into canonical C++ template-slot order.

    The order matches the ResourceGraph<...> template-parameter sequence used
    in the C++ library, ensuring consistent type-key construction.

    Args:
        *types: One or more resource type names (e.g. ``"real"``,
            ``"int_set"``, ``"bitset"``).

    Returns:
        A tuple of the supplied type names in canonical order.
    """
    return tuple(sorted(types, key=lambda t: _ORDER[t]))
