"""One call per resource kind, registering a coherent set of four function objects.

Each preset is sugar over the four-object ``add_<type>_resource`` form and documents what it
expands to. :func:`add_cost_resource` must be called first, since ``ResourceGraph`` requires the
first resource to be a ``"real"`` cost resource.

:func:`add_window_resource` and :func:`add_range_resource` also take **soft** sides: a
:mod:`rcspp.penalty` penalty, what a violation costs, in place of the default ``None`` (hard).
Switching a side between hard and soft changes that argument only. A soft side registers a
penalised resource, through the C++ shortcuts (``rcspp::add_penalized_window_resource`` and
``rcspp::add_penalized_range_resource``), and makes the graph a **total-cost** one: a solution's
cost is then the objective plus every penalty the path pays. A model with hard sides only keeps
today's graph.

Four presets register a **rule on the sequence** of a path's arcs, read by a finite-state
machine (``"finite_state"``): bounded runs (:func:`add_bounded_runs_resource`), a count of periods
(:func:`add_period_count_resource`), runs of periods (:func:`add_period_runs_resource`) and a
forbidden sequence (:func:`add_forbidden_sequence_resource`), hard or soft. Each returns its
**letters**, a named tuple: each arc's value for the resource is one of them. They register
through the C++ builders and ``rcspp::add_finite_state_resource``, always on a total-cost graph.
An arc that stands for several letters (a word) needs the C++ library.
"""

from __future__ import annotations

from collections.abc import Iterable, Mapping, Sequence
from typing import TYPE_CHECKING, Literal, NamedTuple

from . import _core as _ext
from ._resource_types import PENALIZED_OF
from .penalty import Penalty, _make_side
from .resource import (
    AdditionExtensionFunction,
    CapacityExtensionFunction,
    IntersectionFeasibilityFunction,
    MinMaxDominanceFunction,
    MinMaxFeasibilityFunction,
    NgPathExtensionFunction,
    SubsetDominanceFunction,
    TimeWindowExtensionFunction,
    TimeWindowFeasibilityFunction,
    TrivialCostFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

if TYPE_CHECKING:
    from .graph import ResourceGraph

__all__ = [
    "PeriodLetters",
    "RunLetters",
    "SequenceLetters",
    "add_bounded_runs_resource",
    "add_capacity_resource",
    "add_cost_resource",
    "add_elementary_resource",
    "add_forbidden_sequence_resource",
    "add_ng_path_resource",
    "add_period_count_resource",
    "add_period_runs_resource",
    "add_range_resource",
    "add_window_resource",
]

#: The resource types a threshold preset accepts: backward extension subtracts, so it needs a
#: signed type.
SignedResourceType = Literal["real", "int"]

#: The resource types a memory preset accepts: a container. ``"bitset"`` is the compact one.
ContainerResourceType = Literal["bitset", "int_set", "real_set"]


def add_cost_resource(graph: ResourceGraph, resource_type: Literal["real"] = "real") -> None:
    """Register the cost slot: an unbounded accumulation whose value *is* the objective.

    Expands to ``graph.add_<resource_type>_resource(AdditionExtensionFunction(),
    TrivialFeasibilityFunction(), ValueCostFunction(), ValueDominanceFunction())``.

    Must be called **first**, and with ``"real"``: ``ResourceGraph`` rejects any other type as the
    first registered resource.

    Args:
        graph: The graph to register on.
        resource_type: The resource type; must be ``"real"``, because the graph requires its
            first resource, the cost, to be ``"real"`` (it raises ``ValueError`` otherwise).
    """
    add = getattr(graph, f"add_{resource_type}_resource")
    add(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )


def add_window_resource(
    graph: ResourceGraph,
    resource_type: SignedResourceType,
    windows: Mapping[int, tuple[float, float]],
    default_max: float | None = None,
    late: Penalty | None = None,
) -> None:
    """Register a resource with a window ``[earliest, latest]`` at each node.

    Typically an arrival time: a path that arrives before ``earliest`` waits until then, and
    one that arrives after ``latest`` is infeasible; or, with a *late* penalty (a soft window),
    pays ``late(arrival - latest)`` at each node it arrives at late.

    Expands to ``graph.add_<resource_type>_resource(TimeWindowExtensionFunction(windows,
    default_max), TimeWindowFeasibilityFunction(windows, default_max), TrivialCostFunction(),
    ValueDominanceFunction())``.

    The window costs nothing, as a capacity does: a model whose objective is the arrival time
    uses the four-object form.

    The window map is passed once, to both the extension and the feasibility function.

    **A soft window** (*late* given) registers the ``"penalized_<resource_type>"`` type with
    ``rcspp::add_penalized_window_resource``: ``PenaltyExtensionFunction``,
    ``MinMaxFeasibilityFunction`` (refusing the late arrivals beyond the penalty's limit),
    ``PenaltyCostFunction`` and ``MinMaxDominanceFunction``, on a total-cost graph. It is
    **forward only**: a backward or bidirectional solve raises ``RuntimeError`` (see
    ``ResourceGraph.check_model``). Each arc's value is still its travel time.

    Call :func:`add_cost_resource` before this one.

    Args:
        graph: The graph to register on.
        resource_type: The resource type slot; must be signed (``"real"`` or ``"int"``),
            because backward extension subtracts.
        windows: ``{node_id: (earliest, latest)}``.
        default_max: Bound used at nodes absent from the map; ``None`` keeps the C++ default.
        late: What a late arrival costs, by how late it is; ``None`` (the default) for a hard
            window.

    Raises:
        TypeError: *late* is not a :class:`~rcspp.penalty.Penalty`.
        ValueError: The C++ library refuses the penalty.
    """
    if late is not None:
        handle = _make_side(late, resource_type, "late")
        penalized = PENALIZED_OF[resource_type]
        by_node = {node_id: tuple(window) for node_id, window in windows.items()}

        def register(cpp_graph):
            getattr(cpp_graph, f"_add_penalized_window_{penalized}")(by_node, handle, default_max)

        graph._add_registrar(penalized, register, "add_window_resource")
        return
    add = getattr(graph, f"add_{resource_type}_resource")
    add(
        TimeWindowExtensionFunction(windows, default_max),
        TimeWindowFeasibilityFunction(windows, default_max),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )


def add_capacity_resource(
    graph: ResourceGraph, resource_type: SignedResourceType, capacity: float
) -> None:
    """Register a bounded accumulation -- capacity, duration, any limit.

    Expands to ``graph.add_<resource_type>_resource(CapacityExtensionFunction(capacity),
    MinMaxFeasibilityFunction(0, capacity), TrivialCostFunction(), ValueDominanceFunction())``.

    Uniform capacity only; per-node capacities need the C++
    ``rcspp::presets::add_capacity_resource``.
    The minimum is 0, and arc loads must be non-negative: a backward or bidirectional solve can
    only enforce the minimum when they are, so its model checks refuse a negative load before
    the search starts.

    Call :func:`add_cost_resource` before this one.

    Args:
        graph: The graph to register on.
        resource_type: The resource type slot; must be signed (``"real"`` or ``"int"``).
        capacity: The upper bound, at every node.
    """
    add = getattr(graph, f"add_{resource_type}_resource")
    add(
        CapacityExtensionFunction(capacity),
        MinMaxFeasibilityFunction(0, capacity),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )


def add_range_resource(
    graph: ResourceGraph,
    resource_type: SignedResourceType,
    maximum: float,
    minimum: float = 0,
    min_at: Iterable[int] = (),
    below: Penalty | None = None,
    above: Penalty | None = None,
) -> None:
    """Register a total in a range: at most *maximum* at every node, at least *minimum*
    at the nodes of *min_at* (usually the sinks) -- the hard range; or, with a *below*
    or *above* penalty, a soft range.

    Expands to ``graph.add_<resource_type>_resource(CapacityExtensionFunction(maximum),
    MinMaxFeasibilityFunction(0, maximum, bounds), TrivialCostFunction(),
    MinMaxDominanceFunction(0, maximum, bounds))``, where ``bounds`` is ``{v: (minimum,
    maximum)}`` for each node ``v`` of *min_at*. ``MinMaxDominanceFunction``, not
    ``ValueDominanceFunction``: a smaller total is the one less able to reach the minimum, and
    value dominance may drop the only path that reaches it.

    With a minimum of 0 this is :func:`add_capacity_resource`, and solves in every direction. A
    minimum above 0 makes the model **forward only**: a backward label cannot check a floor, so a
    backward or bidirectional solve raises ``RuntimeError`` (see ``ResourceGraph.check_model``).
    Arc loads must be at least 0.

    The C++ counterpart is ``rcspp::add_penalized_range_resource`` with its default hard sides,
    which also takes soft ones.

    **A soft range** (*below* or *above* given) registers the ``"penalized_<resource_type>"``
    type with ``rcspp::add_penalized_range_resource``, on a total-cost graph: a shortfall below
    the minimum at a node of *min_at* costs ``below(minimum - total)``, and an excess above the
    maximum costs ``above(total - maximum)``, once, for the largest. A side left ``None`` stays
    hard. A soft range **solves in every direction** when *min_at* is every sink of the graph and
    no total is refused for being too small: the minimum is 0, or *below* allows the whole
    minimum's shortfall (no limit, or one of at least the minimum). The shortfall is then charged
    where the halves of a bidirectional search join. A floor (a hard minimum above 0, or *below*'s
    limit short of the minimum) makes it forward only: a backward or bidirectional solve raises
    ``RuntimeError``. With a soft minimum, **min_at must be every sink** for those searches: the
    model checks compare, on the arcs into a sink, the forward cost with the backward and joined
    ones, which tells a sink left out, but only on the arcs they probe. Arc loads must be at
    least 0.

    Call :func:`add_cost_resource` before this one.

    Args:
        graph: The graph to register on.
        resource_type: The resource type slot; must be signed (``"real"`` or ``"int"``).
        maximum: The upper bound, at every node.
        minimum: The lower bound, at the nodes of *min_at*.
        min_at: The nodes where the minimum applies, usually the sinks.
        below: What a shortfall costs; ``None`` (the default) for a hard minimum.
        above: What an excess costs; ``None`` (the default) for a hard maximum.

    Raises:
        ValueError: If *minimum* is above 0 and *min_at* is empty, or above *maximum*; or the
            C++ library refuses a penalty.
        TypeError: *below* or *above* is not a :class:`~rcspp.penalty.Penalty`.
    """
    nodes = set(min_at)
    if minimum > 0 and not nodes:
        raise ValueError(
            "add_range_resource: a minimum needs the nodes where it applies (min_at), "
            "usually the sinks"
        )
    if minimum > maximum:
        raise ValueError("add_range_resource: the minimum is above the maximum")
    if below is not None or above is not None:
        below_handle = _make_side(below, resource_type, "below")
        above_handle = _make_side(above, resource_type, "above")
        penalized = PENALIZED_OF[resource_type]

        def register(cpp_graph):
            getattr(cpp_graph, f"_add_penalized_range_{penalized}")(
                minimum, below_handle, maximum, above_handle, nodes
            )

        graph._add_registrar(penalized, register, "add_range_resource")
        return
    if minimum <= 0:
        add_capacity_resource(graph, resource_type, maximum)
        return
    bounds = dict.fromkeys(nodes, (minimum, maximum))
    add = getattr(graph, f"add_{resource_type}_resource")
    add(
        CapacityExtensionFunction(maximum),
        MinMaxFeasibilityFunction(0, maximum, bounds),
        TrivialCostFunction(),
        MinMaxDominanceFunction(0, maximum, bounds),
    )


def add_ng_path_resource(
    graph: ResourceGraph,
    resource_type: ContainerResourceType,
    neighborhoods: Mapping[int, Iterable[int]],
) -> None:
    """Register an ng-path memory: a path may not revisit a node it still remembers.

    Expands to ``graph.add_<resource_type>_resource(NgPathExtensionFunction(neighborhoods),
    IntersectionFeasibilityFunction({v: {v}}), TrivialCostFunction(),
    SubsetDominanceFunction())``, the forbidden set ``{v}`` being derived for every node the
    neighbourhoods mention, as a key or a member.

    The memory is read from the arcs' endpoints, so each arc's value for this resource is ignored:
    pass an empty set.

    Call :func:`add_cost_resource` before this one.

    Args:
        graph: The graph to register on.
        resource_type: A container resource type; ``"bitset"`` is the compact one.
        neighborhoods: ``{node_id: ng-neighbourhood}``. A node absent from the map forgets every
            previously visited node on arrival, so give every node a neighbourhood.
    """
    forbidden: dict[int, set[int]] = {}
    for node_id, neighborhood in neighborhoods.items():
        forbidden[node_id] = {node_id}
        for member in neighborhood:
            forbidden[member] = {member}
    add = getattr(graph, f"add_{resource_type}_resource")
    add(
        NgPathExtensionFunction(neighborhoods),
        IntersectionFeasibilityFunction(forbidden, forbidden=True),
        TrivialCostFunction(),
        SubsetDominanceFunction(),
    )


def add_elementary_resource(
    graph: ResourceGraph,
    resource_type: ContainerResourceType,
    node_ids: Iterable[int],
) -> None:
    """Register an elementary-path memory: no node may be visited twice.

    Expands to :func:`add_ng_path_resource` with every node's neighbourhood set to every node.

    Call :func:`add_cost_resource` before this one.

    Args:
        graph: The graph to register on.
        resource_type: A container resource type; ``"bitset"`` is the compact one.
        node_ids: Every node id of the model. A node left out gets no neighbourhood, and
            elementarity stops holding through it.
    """
    nodes = set(node_ids)
    add_ng_path_resource(graph, resource_type, dict.fromkeys(nodes, nodes))


# ── Rules on sequences: the finite-state presets ─────────────────────────────


class RunLetters(NamedTuple):
    """The letters of :func:`add_bounded_runs_resource`: each arc's value for the
    resource."""

    count: int  #: the run grows by one (a day of the counted shift)
    reset: int  #: the run ends, and its minimum is checked (a day off it; the arcs into the sink)
    keep: int  #: no change (an arc the rule does not see)


class PeriodLetters(NamedTuple):
    """The letters of :func:`add_period_count_resource` and
    :func:`add_period_runs_resource`."""

    work: int  #: a worked day of the period under way
    close: int  #: the period ends (after its last day)
    end: int  #: the path ends: the minimum is checked (the arcs into the sink)
    keep: int  #: no change (a day off; a day outside every period)


class SequenceLetters(NamedTuple):
    """The letters of :func:`add_forbidden_sequence_resource`."""

    symbols: list[int]  #: ``symbols[s]``: the letter of symbol ``s``
    keep: int  #: no change (an arc the rule does not see; it does not break an occurrence)


def _add_machine(graph, built, caller, corrected_dominance, letters_left, sources):
    """Queue a builder's machine for the total-cost graph, and return its letters."""
    machine, letters = built
    left = {} if letters_left is None else dict(letters_left)
    if left and not corrected_dominance:
        raise ValueError(
            f"{caller}: letters_left is for the corrected dominance; set " "corrected_dominance"
        )
    for node_id, count in left.items():
        if count < 0:
            raise ValueError(f"{caller}: node {node_id} has a negative number of letters left")
    starts = set(sources)

    def register(cpp_graph):
        cpp_graph._add_finite_state(machine, corrected_dominance, left, starts)

    graph._add_registrar("finite_state", register, caller)
    return letters


def add_bounded_runs_resource(
    graph: ResourceGraph,
    maximum: int | None = None,
    minimum: int = 0,
    *,
    below: Penalty | None = None,
    above: Penalty | None = None,
    enforce_minimum_at_start: bool = True,
    initial_length: int = 0,
    corrected_dominance: bool = False,
    letters_left: Mapping[int, int] | None = None,
    sources: Iterable[int] = (),
) -> RunLetters:
    """Register bounds on the length of each run of a counted letter (at most 5 days in
    a row, at least 2), hard or soft.

    Give each arc one of the returned letters as its value for this resource: ``count`` grows
    the run, ``reset`` ends it, ``keep`` changes nothing. Give the arcs into the sink ``reset``
    for the last run to be checked too.

    - **Maximum:** each unit a run grows by beyond *maximum* costs *above*'s increment as it
      grows; a hard maximum (*above* ``None``) forbids it.
    - **Minimum:** a run of at least one that ``reset`` ends with fewer than *minimum* pays
      *below* for the shortfall, or is forbidden (*below* ``None``).

    Builds the machine with ``rcspp::make_bounded_runs`` and registers it with
    ``rcspp::add_finite_state_resource``, on a total-cost graph (a ``"finite_state"`` resource
    exists there only, so a hard rule makes one too; with no soft side its cost is the
    objective). An excess penalty whose cost per unit keeps growing (a
    :class:`~rcspp.penalty.QuadraticPenalty`) needs a limit (``up_to``).

    Call :func:`add_cost_resource` before this one.

    Args:
        graph: The graph to register on.
        maximum: The longest run; ``None`` (the default) for none.
        minimum: The shortest run, at least 0.
        below: What a shortfall costs; ``None`` (the default) for a hard minimum.
        above: What an excess costs; ``None`` (the default) for a hard maximum.
        enforce_minimum_at_start: Whether the run under way when the path starts must meet
            the minimum; when not, that first run is exempt from it (not from the maximum).
        initial_length: The length of the run under way when the path starts (a history), at
            least 0. What it has already exceeded is not charged; each unit it grows by is.
        corrected_dominance: Compare labels in different states, by the machine's
            corrections, rather than labels in the same state only.
        letters_left: With *corrected_dominance*: ``{node_id: the most letters a path from the
            node may still read}``, for tighter corrections near the end of a horizon.
        sources: The graph's sources, to read the machine backward (backward and bidirectional
            solves); empty, the default, for forward only.

    Returns:
        The letters.

    Raises:
        ValueError: The bounds are not ``0 <= minimum <= maximum``, *initial_length* is
            negative, *letters_left* is given without *corrected_dominance* or holds a negative
            number, or the C++ library refuses a penalty. When the graph is built, with
            *sources*: the machine read backward needs more states than the C++ library
            allows (``FiniteStateReversal::kDefaultMaxBackStates``).
        TypeError: *below* or *above* is not a :class:`~rcspp.penalty.Penalty`.
    """
    built = _ext.resource._make_bounded_runs(
        minimum,
        _make_side(below, "int", "below"),
        maximum,
        _make_side(above, "int", "above"),
        enforce_minimum_at_start,
        initial_length,
    )
    letters = _add_machine(
        graph, built, "add_bounded_runs_resource", corrected_dominance, letters_left, sources
    )
    return RunLetters(*letters)


def add_period_count_resource(
    graph: ResourceGraph,
    maximum: int | None = None,
    minimum: int = 0,
    *,
    below: Penalty | None = None,
    above: Penalty | None = None,
    corrected_dominance: bool = False,
    letters_left: Mapping[int, int] | None = None,
    sources: Iterable[int] = (),
) -> PeriodLetters:
    """Register bounds on the number of periods with a worked day (at most 2 weekends
    worked of 4), hard or soft; a period counts once, at its first worked day.

    Give each arc one of the returned letters: ``work`` for a worked day of the period under
    way, ``close`` where the period ends, ``end`` on the arcs into the sink (the minimum is
    checked there), ``keep`` otherwise (a day off, a day outside every period).

    - **Maximum:** each period counted beyond *maximum* costs *above*'s increment when it is
      counted; a hard maximum forbids it.
    - **Minimum:** ``end`` pays *below* for the shortfall below *minimum* (a count of 0
      included), or forbids it. ``end`` also starts the count over.

    Builds the machine with ``rcspp::make_period_count``; the rest as
    :func:`add_bounded_runs_resource`, whose arguments of the same names this takes.

    Returns:
        The letters.

    Raises:
        ValueError: As :func:`add_bounded_runs_resource`.
        TypeError: As :func:`add_bounded_runs_resource`.
    """
    built = _ext.resource._make_period_count(
        minimum, _make_side(below, "int", "below"), maximum, _make_side(above, "int", "above")
    )
    letters = _add_machine(
        graph, built, "add_period_count_resource", corrected_dominance, letters_left, sources
    )
    return PeriodLetters(*letters)


def add_period_runs_resource(
    graph: ResourceGraph,
    maximum: int | None = None,
    minimum: int = 0,
    *,
    below: Penalty | None = None,
    above: Penalty | None = None,
    enforce_minimum_at_start: bool = True,
    initial_length: int = 0,
    corrected_dominance: bool = False,
    letters_left: Mapping[int, int] | None = None,
    sources: Iterable[int] = (),
) -> PeriodLetters:
    """Register bounds on each run of consecutive periods with a worked day (at most 2
    weekends worked in a row), hard or soft.

    The letters as :func:`add_period_count_resource`: ``work``, ``close`` (which also ends the
    run when the period was not worked), ``end`` (ends the run), ``keep``.

    - **Maximum:** each period the run grows by beyond *maximum* costs *above*'s increment
      when it is counted; a hard maximum forbids it.
    - **Minimum:** a run of at least one period that ends with fewer than *minimum* pays
      *below* for the shortfall, or is forbidden.

    Builds the machine with ``rcspp::make_period_runs``; the rest as
    :func:`add_bounded_runs_resource`, whose arguments of the same names this takes, counted in
    periods.

    Returns:
        The letters.

    Raises:
        ValueError: As :func:`add_bounded_runs_resource`.
        TypeError: As :func:`add_bounded_runs_resource`.
    """
    built = _ext.resource._make_period_runs(
        minimum,
        _make_side(below, "int", "below"),
        maximum,
        _make_side(above, "int", "above"),
        enforce_minimum_at_start,
        initial_length,
    )
    letters = _add_machine(
        graph, built, "add_period_runs_resource", corrected_dominance, letters_left, sources
    )
    return PeriodLetters(*letters)


def add_forbidden_sequence_resource(
    graph: ResourceGraph,
    elements: Sequence[Iterable[int]],
    alphabet_size: int,
    penalty: Penalty | None = None,
    *,
    corrected_dominance: bool = False,
    letters_left: Mapping[int, int] | None = None,
    sources: Iterable[int] = (),
) -> SequenceLetters:
    """Register a sequence of symbols to avoid (no early shift right after a night),
    hard or soft.

    The sequence is a list of **elements**, each a set of symbols ``0 .. alphabet_size - 1``:
    it occurs wherever consecutive symbols lie in its elements, in order. Every occurrence
    counts, overlapping ones too (with the elements ``[{2}, {2}]``, three symbols 2 in a row
    hold two). The number of occurrences is charged by *penalty*, as an excess over 0:
    ``LinearPenalty(5.0)`` charges 5 for each; ``None``, the default, forbids the first.

    Give each arc the letter of its symbol, ``symbols[s]``, or ``keep`` for an arc the rule
    does not see (unlike a symbol in no element, ``keep`` does not break an occurrence under
    way).

    Builds the machine with ``rcspp::make_forbidden_sequence``; the rest as
    :func:`add_bounded_runs_resource`, whose arguments of the same names this takes.

    Args:
        graph: The graph to register on.
        elements: The sequence: 1 to 30 elements, each a non-empty set of symbols.
        alphabet_size: The number of symbols, at least 1.
        penalty: What the occurrences cost; ``None`` (the default) forbids them.
        corrected_dominance: As :func:`add_bounded_runs_resource`.
        letters_left: As :func:`add_bounded_runs_resource`.
        sources: As :func:`add_bounded_runs_resource`.

    Returns:
        The letters.

    Raises:
        ValueError: The sequence is empty or longer than 30, the alphabet is empty, an element
            is empty or holds a symbol out of range, the penalty grows per unit without a
            limit; or as :func:`add_bounded_runs_resource`.
        TypeError: *penalty* is not a :class:`~rcspp.penalty.Penalty`.
    """
    built = _ext.resource._make_forbidden_sequence(
        [set(element) for element in elements],
        alphabet_size,
        _make_side(penalty, "int", "penalty"),
    )
    letters = _add_machine(
        graph,
        built,
        "add_forbidden_sequence_resource",
        corrected_dominance,
        letters_left,
        sources,
    )
    return SequenceLetters(*letters)
