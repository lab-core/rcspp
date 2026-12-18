#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Penalties: what a violation of a bound costs, for the soft sides of the presets.

A penalty is a function ``f`` of the **excess** ``e`` (how far past the bound a value is), and
the largest excess allowed (its **limit**: beyond it, the value is infeasible). Pass one to a
preset's side to make that side soft; leave the side ``None`` for a hard bound::

    presets.add_window_resource(rg, "real", windows, late=LinearPenalty(10.0))
    presets.add_range_resource(rg, "int", 8, minimum=5, min_at=sinks,
                               below=LinearPenalty(3.0), above=QuadraticPenalty(1.0))

======================================================  =====================================
Penalty                                                 an excess ``e`` costs
======================================================  =====================================
``LinearPenalty(10.0)``                                 ``10 e``
``LinearPenalty(10.0, up_to=30)``                       ``10 e``, refused beyond 30
``PiecewiseLinearPenalty([(2.0, 1), (3.0, None)])``     ``2 e`` up to 1, then 3 per unit
``QuadraticPenalty(2.0, 1.0, up_to=4)``                 ``2 e² + e``, refused beyond 4
======================================================  =====================================

A penalty must be **convex**, 0 at 0 and non-decreasing: the slopes are at least 0 and never
decrease. The C++ library checks it, and a refused penalty raises ``ValueError`` when the preset
is called. A penalty does not know its value type: the preset gives it (``"int"`` or
``"real"``), and an integer resource's limits must be integers.

These are descriptions, made into the C++ penalties (``rcspp::LinearPenalty`` and the others,
``make``) by the presets; there are no others. For a shape of one's own on an integer resource,
:meth:`PiecewiseLinearPenalty.from_function` samples a function at every unit.
"""

from __future__ import annotations

from collections.abc import Callable, Iterable
from typing import Literal

from . import _core as _ext

__all__ = ["LinearPenalty", "Penalty", "PiecewiseLinearPenalty", "QuadraticPenalty"]

#: The value types a penalty is made for: the preset's resource type.
ValueType = Literal["real", "int"]


def _limit(value: float | None, value_type: str, what: str) -> float | int | None:
    """*value*, as the C++ penalty of *value_type* takes it: an integer for
    ``"int"``."""
    if value is None or value_type == "real":
        return value
    if isinstance(value, float):
        if not value.is_integer():
            raise ValueError(f"{what}: an int resource's limits must be integers, got {value}")
        return int(value)
    return value


def _maker(kind: str, value_type: str):
    """The bound C++ make of a penalty of *kind* for *value_type*."""
    if value_type not in ("real", "int"):
        raise ValueError(f"a penalty is made for 'real' or 'int', got {value_type!r}")
    return getattr(_ext.resource, f"_{kind}_penalty_{value_type}")


class Penalty:
    """What a violation of a bound costs: the base of the penalties.

    Not used directly: :class:`LinearPenalty`, :class:`PiecewiseLinearPenalty` and
    :class:`QuadraticPenalty` are the penalties, and ``None`` is the hard side.
    """

    __slots__ = ()

    def _make(self, value_type: ValueType):
        """The C++ penalty for a resource of *value_type*: a ``Penalty_real`` or
        ``Penalty_int``.

        Raises:
            ValueError: The C++ library refuses the penalty.
        """
        raise NotImplementedError  # pragma: no cover

    def _key(self) -> tuple:
        raise NotImplementedError  # pragma: no cover

    def __eq__(self, other: object) -> bool:
        """Equal when of the same class, with the same parameters."""
        if type(self) is not type(other):
            return False
        return self._key() == other._key()  # type: ignore[attr-defined]

    def __hash__(self) -> int:
        """A hash consistent with ``==``."""
        return hash((type(self), self._key()))


class LinearPenalty(Penalty):
    """Each unit of excess costs the same, *slope*, up to an optional limit.

    Args:
        slope: The cost per unit; finite and at least 0.
        up_to: The largest excess allowed; ``None`` (the default) for no limit. 0 makes the
            side hard.
    """

    __slots__ = ("slope", "up_to")

    def __init__(self, slope: float, up_to: float | None = None):
        """Each unit of excess costs *slope*, up to *up_to*."""
        self.slope = slope
        self.up_to = up_to

    def _make(self, value_type: ValueType):
        return _maker("linear", value_type)(self.slope, _limit(self.up_to, value_type, "up_to"))

    def _key(self) -> tuple:
        return (self.slope, self.up_to)

    def __repr__(self) -> str:
        """The call that makes this penalty."""
        limit = "" if self.up_to is None else f", up_to={self.up_to!r}"
        return f"LinearPenalty({self.slope!r}{limit})"


class PiecewiseLinearPenalty(Penalty):
    """A convex piecewise-linear penalty: a slope per piece, each piece given by where
    it ends.

    Each piece is ``(slope, up_to)``: each unit of excess costs *slope*, from where the previous
    piece ends (0 for the first) up to *up_to*. Only the last piece may end at ``None`` (no
    limit); otherwise the last end is the limit. The slopes must not decrease.

    Args:
        pieces: The pieces, in order, as ``(slope, up_to)`` pairs.
    """

    __slots__ = ("_integers_only", "pieces")

    def __init__(self, pieces: Iterable[tuple[float, float | None]]):
        """A penalty given by its pieces, as an instance file would list them."""
        self.pieces = tuple((slope, up_to) for slope, up_to in pieces)
        self._integers_only = False

    @classmethod
    def from_function(cls, f: Callable[[int], float], up_to: int) -> PiecewiseLinearPenalty:
        """The penalty that costs ``f(e)`` for an excess ``e`` of 0 to *up_to*, refused
        beyond: a shape of one's own, for an **int** resource only.

        ``f`` is sampled at every unit, ``0, 1, ..., up_to``: the pieces are ``f(1) - f(0)``,
        ``f(2) - f(1)``... Between two integers an int resource takes no value, so the penalty
        is exactly ``f`` there; a real resource would be charged the line between the samples,
        which is not ``f``, so it is refused.

        Args:
            f: The cost of each excess; ``f(0)`` must be 0, and ``f`` convex and non-decreasing
                on the integers (checked when the preset makes it).
            up_to: The largest excess allowed; an integer, at least 1.

        Returns:
            The penalty.

        Raises:
            ValueError: ``f(0)`` is not 0, or *up_to* is not an integer of at least 1.
        """
        if isinstance(up_to, bool) or not isinstance(up_to, int) or up_to < 1:
            raise ValueError(f"from_function: up_to must be an integer of at least 1, got {up_to}")
        values = [f(e) for e in range(up_to + 1)]
        if values[0] != 0:
            raise ValueError(f"from_function: f(0) must be 0, got {values[0]}")
        penalty = cls((values[e] - values[e - 1], e) for e in range(1, up_to + 1))
        penalty._integers_only = True
        return penalty

    def _make(self, value_type: ValueType):
        if self._integers_only and value_type != "int":
            raise ValueError(
                "PiecewiseLinearPenalty.from_function samples a function at the integers: "
                f"for an int resource only, not {value_type!r}"
            )
        pieces = [
            (slope, _limit(up_to, value_type, "a piece's up_to")) for slope, up_to in self.pieces
        ]
        return _maker("piecewise_linear", value_type)(pieces)

    def _key(self) -> tuple:
        return (self.pieces, self._integers_only)

    def __repr__(self) -> str:
        """The call that makes this penalty."""
        return f"PiecewiseLinearPenalty({list(self.pieces)!r})"


class QuadraticPenalty(Penalty):
    """A quadratic penalty, ``a e² + b e``, up to an optional limit.

    Args:
        a: The quadratic coefficient; finite and at least 0.
        b: The linear coefficient; finite and at least 0.
        up_to: The largest excess allowed; ``None`` (the default) for no limit.
    """

    __slots__ = ("a", "b", "up_to")

    def __init__(self, a: float, b: float = 0.0, up_to: float | None = None):
        """The penalty ``a e² + b e``, up to *up_to*."""
        self.a = a
        self.b = b
        self.up_to = up_to

    def _make(self, value_type: ValueType):
        return _maker("quadratic", value_type)(
            self.a, self.b, _limit(self.up_to, value_type, "up_to")
        )

    def _key(self) -> tuple:
        return (self.a, self.b, self.up_to)

    def __repr__(self) -> str:
        """The call that makes this penalty."""
        limit = "" if self.up_to is None else f", up_to={self.up_to!r}"
        return f"QuadraticPenalty({self.a!r}, {self.b!r}{limit})"


def _make_side(penalty: Penalty | None, value_type: ValueType, side: str):
    """The C++ penalty of a preset's *side*: ``None`` (hard) stays ``None``.

    Raises:
        TypeError: *penalty* is not a :class:`Penalty`.
        ValueError: The C++ library refuses it.
    """
    if penalty is None:
        return None
    if not isinstance(penalty, Penalty):
        raise TypeError(f"{side}: a Penalty or None (hard), got {type(penalty).__name__}")
    return penalty._make(value_type)
