#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Resource-constrained shortest-path graph abstraction.

Provides the Python-side :class:`ResourceGraph` factory and the
:class:`BucketAlgorithmParams` helper.  The heavy lifting is done by a
generated C++ extension (``rcspp._core.graph``); this module handles lazy
construction, resource registration, buffered node/arc insertion, and
NetworkX integration.
"""

from __future__ import annotations

import contextlib
import copy
import math
from collections.abc import Sequence
from typing import TYPE_CHECKING, Any

import networkx as nx

from . import _core as _ext
from ._resource_types import ALL, PENALIZED, canonical
from .resource import _GenericFunctionDescriptor

if TYPE_CHECKING:
    import numpy as np

# String → Algorithm enum mapping (populated lazily after _ext is imported)
_ALGORITHM_MAP = {
    "simple": lambda: _ext.graph.Algorithm.Simple,
    "pushing": lambda: _ext.graph.Algorithm.Pushing,
    "pulling": lambda: _ext.graph.Algorithm.Pulling,
    "greedy": lambda: _ext.graph.Algorithm.Greedy,
    "tabu": lambda: _ext.graph.Algorithm.Tabu,
    "astar": lambda: _ext.graph.Algorithm.AStar,
    "bound_guided_greedy": lambda: _ext.graph.Algorithm.BoundGuidedGreedy,
    "dominance_dive": lambda: _ext.graph.Algorithm.DominanceDive,
    "dominance_tabu": lambda: _ext.graph.Algorithm.DominanceTabu,
    "dominance_improving_tabu": lambda: _ext.graph.Algorithm.DominanceImprovingTabu,
}

# Kept for backward compatibility
ALGORITHMS = tuple(_ALGORITHM_MAP)

# String → SearchDirection mapping (populated lazily after _ext is imported)
_DIRECTIONS = {
    "forward": lambda: _ext.graph.SearchDirection.Forward,
    "backward": lambda: _ext.graph.SearchDirection.Backward,
    "bidirectional": lambda: _ext.graph.SearchDirection.Bidirectional,
}


def _search_direction(direction):
    """The ``SearchDirection`` that *direction* names, a string or the enum itself."""
    if isinstance(direction, str):
        factory = _DIRECTIONS.get(direction)
        if factory is None:
            raise ValueError(
                f"Unknown direction {direction!r}. Choose from: {', '.join(_DIRECTIONS)}"
            )
        return factory()
    return direction


def _algorithm(algorithm: Any) -> Any:
    """The ``Algorithm`` that *algorithm* names, a string or the enum itself."""
    if isinstance(algorithm, str):
        factory = _ALGORITHM_MAP.get(algorithm)
        if factory is None:
            raise ValueError(
                f"Unknown algorithm {algorithm!r}. Choose from: {', '.join(ALGORITHMS)}"
            )
        return factory()
    return algorithm


def _chosen_direction(params: Any, direction: Any) -> Any:
    """The direction a search runs in: *direction* when given, else ``params.direction``."""
    return params.direction if direction is None else _search_direction(direction)


# Canonical resource type names exposed through add_<type>_resource methods.
_ALL_RESOURCE_TYPES = ALL

# ── Type-signature → C++ class-name lookup table ─────────────────────────────
# Built by scanning _ext.graph for _*_resource_graph classes and parsing their
# names back to canonical Python-type tuples.  Adding a new combination to
# graph.cpp automatically makes it available here — no Python changes needed.

# Sorted longest-first so the greedy parser never confuses "real" with "real_set".
_TYPE_NAMES: list[str] = sorted(ALL + PENALIZED, key=len, reverse=True)


def _parse_rg_class(attr: str) -> tuple[str, ...] | None:
    """Parse a _*_resource_graph attribute name into a canonical Python-type tuple.

    A total-cost graph's name starts with ``_tc_``: the graph of soft constraints, the only one
    to hold the penalised types, so the smallest class that holds a model's types is a total-cost
    one exactly when the model has a penalised type.

    Returns None when the name contains a C++ type not in the Python registry
    """
    suffix = "_resource_graph"
    if not (attr.startswith("_") and attr.endswith(suffix)):
        return None
    inner = attr[1 : -len(suffix)]
    if inner.startswith("tc_"):
        inner = inner[len("tc_") :]
    py_types: list[str] = []
    while inner:
        for name in _TYPE_NAMES:
            if inner == name:
                py_types.append(name)
                inner = ""
                break
            if inner.startswith(name + "_"):
                py_types.append(name)
                inner = inner[len(name) + 1 :]
                break
        else:
            return None
    return canonical(*py_types) if py_types else None


_RG_CLASS: dict[tuple[str, ...], str] = {}

_py_type_set = set(ALL + PENALIZED)
for _attr in dir(_ext.graph):
    _types = _parse_rg_class(_attr)
    if _types is not None and all(t in _py_type_set for t in _types):
        _RG_CLASS[_types] = _attr


class ResourceGraph:
    """Factory that defers C++ ResourceGraph instantiation until the first graph
    operation, picking the right template from the resources added via
    :meth:`add_real_resource` / :meth:`add_int_resource` / etc.

    Nodes and arcs added via :meth:`add_node` / :meth:`add_arc` are buffered in
    Python and sent to C++ in one batch when the graph is first used (solve,
    get_node, get_arc, …) or when :meth:`update` is called explicitly.  This
    eliminates per-call Python→C++ overhead and allows the C++ hash-maps to be
    pre-allocated with a single ``reserve`` call.
    """

    def __init__(self):
        """Initialise an empty ResourceGraph.

        Register the resources first, then add nodes and arcs, or import a NetworkX graph
        with :meth:`from_networkx`.
        """
        # (canonical_type, ext, feas, cost, dom), or (canonical_type, registrar) for a preset that
        # registers through the C++ graph itself (_add_registrar).
        self._pending: list[tuple] = []
        self._refs: list = []  # keep Python wrappers alive against GC
        self._graph = None  # actual C++ object, created lazily
        self._build_error: Exception | None = None  # why building the C++ graph failed
        # Set after _ensure_graph():
        #   _graph_canonical    – full slot tuple of the chosen C++ class (canonical order)
        #   _registered_order   – types in the order the user called add_<type>_resource()
        self._graph_canonical: tuple[str, ...] = ()
        self._registered_order: tuple[str, ...] = ()
        self._full_registration_order: list[str] = []  # per-instance, incl. duplicates
        # Buffers for deferred node/arc insertion
        self._node_buffer: list = []  # list of (id, source, sink)
        self._arc_buffer: list = []  # list of (raw_consumption, origin, dest, cost, rows)
        self._rows_buffer: list = []  # list of (arc_id, row_index, coeff) triples
        self._reserve_hint: tuple[int, int] = (
            0,
            0,
        )  # (n_nodes, n_arcs) hint from reserve()
        self._next_arc_id: int = 0  # mirrors C++ next_arc_id_; returned by add_arc

    # ── Resource registration ─────────────────────────────────────────────────

    @staticmethod
    def _resolve(fn, canonical_type: str):
        """Instantiate a typed C++ function object if *fn* is a generic descriptor."""
        if isinstance(fn, _GenericFunctionDescriptor):
            return fn.create(canonical_type)
        return fn

    def _add_registrar(self, resource_type: str, registrar, caller: str) -> None:
        """Queue a registration that *registrar* makes on the built C++ graph.

        For the presets of a penalised type: they call the C++ shortcuts, bound on the total-cost
        graph, which pick the functions. The registration keeps its place among the others, and
        so does its component in each arc's consumption.

        Args:
            resource_type: The type the registrar registers, such as ``"penalized_int"``.
            registrar: Called with the C++ graph.
            caller: The preset's name, for the errors.

        Raises:
            RuntimeError: The graph is already built.
            ValueError: No resource is registered yet: the cost comes first.
        """
        if self._graph is not None:
            raise RuntimeError(
                f"Cannot call {caller} after the graph has been initialized (i.e. after the "
                "first solve / update / get_node call). Add all resources before using the graph."
            )
        if not self._pending:
            raise ValueError(
                f"{caller}: the first registered resource must be the cost (add_cost_resource)."
            )
        self._pending.append((resource_type, registrar))

    # ── Lazy construction ─────────────────────────────────────────────────────

    def _ensure_graph(self):
        if self._graph is not None:
            return
        if self._build_error is not None:
            # The function objects already moved into the failed graph: it cannot be rebuilt.
            raise RuntimeError(
                f"The graph could not be built ({self._build_error}); make a new ResourceGraph."
            ) from self._build_error

        # Preserve registration order (first occurrence of each type in _pending).
        reg_order: list[str] = []
        seen_set: set[str] = set()
        for r in self._pending:
            if r[0] not in seen_set:
                reg_order.append(r[0])
                seen_set.add(r[0])

        full_reg_order = [r[0] for r in self._pending]

        # The first registered resource must be a real-valued cost resource.
        if not full_reg_order:
            raise ValueError("At least one resource must be registered before using the graph.")
        if full_reg_order[0] != "real":  # pragma: no cover
            raise ValueError(
                f"The first registered resource must be a real resource for the cost, "
                f"got {full_reg_order[0]!r}. Register a real resource before any other type."
            )

        requested = frozenset(reg_order)
        types = canonical(*requested)

        cls_name = _RG_CLASS.get(types)
        selected_combo = types

        if cls_name is None:
            # Find the smallest C++ class that is a superset of the requested types.
            candidates = sorted(
                ((combo, cls) for combo, cls in _RG_CLASS.items() if requested <= frozenset(combo)),
                key=lambda x: len(x[0]),
            )
            if not candidates:  # pragma: no cover
                raise ValueError(
                    f"No C++ ResourceGraph is bound for resource combination {types!r}. "
                    f"Available combinations: {sorted(_RG_CLASS)}"
                )
            selected_combo, cls_name = candidates[0]

        self._graph_canonical = selected_combo
        self._registered_order = tuple(reg_order)
        self._full_registration_order = full_reg_order

        graph = getattr(_ext.graph, cls_name)()
        refs: list = []
        try:
            for entry in self._pending:
                if len(entry) == 2:
                    _, registrar = entry
                    registrar(graph)
                    continue
                r_type, ext, feas, cost, dom = entry
                getattr(graph, f"add_{r_type}_resource")(ext, feas, cost, dom)
                refs.extend([ext, feas, cost, dom])
        except Exception as error:
            # A refusal (a registrar's C++ shortcut): no graph with part of the model is kept.
            self._build_error = error
            raise
        self._graph = graph
        self._refs.extend(refs)
        self._pending.clear()

    def _flush(self):
        """Flush buffered nodes and arcs to C++, creating the graph if needed.

        Calls ``reserve`` once with the total expected counts so the C++ hash-maps
        are allocated in a single shot instead of rehashing on every insert.
        """
        self._ensure_graph()
        if not self._node_buffer and not self._arc_buffer and not self._rows_buffer:
            return
        n_nodes = max(
            self._reserve_hint[0],
            self._graph.number_of_nodes() + len(self._node_buffer),
        )
        n_arcs = max(self._reserve_hint[1], self._graph.number_of_arcs() + len(self._arc_buffer))
        self._graph.reserve(n_nodes, n_arcs)
        self._reserve_hint = (0, 0)
        if self._node_buffer:
            self._graph._add_nodes_bulk(self._node_buffer)
            self._node_buffer.clear()
        if self._arc_buffer:
            consumptions, origins, dests, costs, all_rows = [], [], [], [], []
            for raw_cons, origin_id, dest_id, cost, rows in self._arc_buffer:
                consumptions.append(self._normalize_consumption(raw_cons))
                origins.append(origin_id)
                dests.append(dest_id)
                costs.append(cost)
                all_rows.append(rows)
            self._arc_buffer.clear()
            try:
                self._graph._add_arcs_bulk(consumptions, origins, dests, costs, all_rows)
            except Exception:
                # C++ checks the whole batch before adding any arc, so a refused arc adds none
                # of them. Drop the batch, and the rows buffered for its arcs, and hand out ids
                # from where C++ stands again, so later arcs keep matching their C++ ids.
                self._next_arc_id = self._graph.next_arc_id()
                self._rows_buffer = [
                    row for row in self._rows_buffer if int(row[0]) < self._next_arc_id
                ]
                raise
        if self._rows_buffer:
            import numpy as np

            arr = np.array(self._rows_buffer, dtype=np.float64)
            self._graph._add_rows_bulk(arr)
            self._rows_buffer.clear()

    # ── Normalisation helper ──────────────────────────────────────────────────

    def _normalize_consumption(self, consumption):
        """Normalise a resource-consumption argument into canonical-ordered per-type
        lists.

        Returns a tuple with one list per canonical C++ slot, ready to pass to C++.
        Reordering is always applied.

        **Flat style** — one element per registered *instance* in the exact order
        ``add_<type>_resource`` was called (duplicates included).  A tuple value is
        passed as-is (multi-component initialiser); any other value is wrapped in a
        1-tuple::

            (1, 5.0, (3, 5), {4})
            # add_int / add_real / add_int / add_set were called in that order
            # → ([(1,), (3,5)], [(5.0,)], [({4},)]) after canonical reordering
        """
        if not isinstance(consumption, tuple):
            consumption = (consumption,)
        if len(consumption) != len(self._full_registration_order):
            raise ValueError(
                f"Expected {len(self._full_registration_order)} resource components in "
                f"consumption, got {len(consumption)}. The number of components must "
                f"match the number of registered resources (including duplicates) and "
                f"their order must match the order in which add_<type>_resource() was "
                f"called."
            )
        result: list = [[] for _ in self._graph_canonical]
        for i, item in enumerate(consumption):
            rt = self._full_registration_order[i]
            slot = self._graph_canonical.index(rt)
            result[slot].append(item if isinstance(item, tuple) else (item,))
        return tuple(result)

    @staticmethod
    def _normalize_rows(rows) -> list:
        """Normalise rows to a list of Row objects.

        Args:
            rows: None, a single ``(index, coeff)`` tuple, a list of such tuples,
                  or a list of :class:`Row` objects (passed through unchanged).

        Returns:
            A list of :class:`Row` objects.
        """
        if rows is None:
            return []
        _Row = _ext.graph.Row
        if isinstance(rows, tuple) and len(rows) == 2:
            return [_Row(int(rows[0]), float(rows[1]))]
        result = []
        for r in rows:
            result.append(_Row(int(r[0]), float(r[1])) if isinstance(r, tuple) else r)
        return result

    # ── Graph mutation (buffered) ─────────────────────────────────────────────

    def add_node(self, node_id: int, source: bool = False, sink: bool = False):
        """Buffer a node for insertion.

        The node is not sent to C++ immediately; call :meth:`update` or any read
        operation to flush the buffer.
        """
        self._node_buffer.append((int(node_id), bool(source), bool(sink)))

    def add_arc(
        self,
        resource_consumption: Any,
        origin_node_id: int,
        destination_node_id: int,
        cost: float = 0.0,
        rows: Any = None,
    ) -> int:
        """Buffer an arc for insertion.

        The arc is not sent to C++ immediately; call :meth:`update` or any read
        operation to flush the buffer.  Arc resource normalization happens at flush
        time so resources must be registered before :meth:`update` is called.

        An arc into a source or out of a sink is refused when the buffer is flushed,
        with a ``ValueError``: a path starts at a source and ends at a sink, so no path
        could use it. The flush then adds none of the buffered arcs: they are dropped,
        with the rows buffered for them, and the next ``add_arc`` returns the id C++ would
        assign, so ids keep matching after the error.
        """
        rows = self._normalize_rows(rows)
        arc_id = self._next_arc_id
        self._next_arc_id += 1
        self._arc_buffer.append(
            (
                resource_consumption,
                int(origin_node_id),
                int(destination_node_id),
                float(cost),
                rows,
            )
        )
        return arc_id

    def remove_arcs(self, arc_ids):
        """Remove a batch of arcs by id.

        Args:
            arc_ids: list of arc ids **or** a 1-D numpy integer array.

        Returns:
            List of ids that were actually removed (ids not found in the graph
            are silently skipped).
        """
        self._flush()
        if hasattr(arc_ids, "tolist"):
            arc_ids = arc_ids.tolist()
        return self._graph.remove_arcs(arc_ids)

    def restore_arcs(self, arc_ids):
        """Restore a batch of previously removed arcs by id.

        Args:
            arc_ids: list of arc ids **or** a 1-D numpy integer array.

        Returns:
            List of ids that were actually restored (ids not in the removed-arc
            pool are silently skipped).
        """
        self._flush()
        if hasattr(arc_ids, "tolist"):
            arc_ids = arc_ids.tolist()
        return self._graph.restore_arcs(arc_ids)

    def update(self):
        """Flush all buffered nodes and arcs to the C++ graph.

        Call this explicitly after bulk insertions if you need the graph to be
        up-to-date before inspecting it (e.g. ``get_node``, ``get_arc``, …).
        All read operations flush the buffer automatically, so this call is
        optional but can be useful for explicit control.
        """
        self._flush()

    def reserve(self, n_nodes: int, n_arcs: int):
        """Pre-allocate capacity for *n_nodes* nodes and *n_arcs* arcs.

        When called before the graph has been flushed, the hint is stored and applied at
        flush time so the C++ hash-maps are allocated in one shot. When called after the
        graph is already populated, the reservation is forwarded to C++ immediately.
        """
        if self._graph is not None:
            self._graph.reserve(n_nodes, n_arcs)
        else:
            self._reserve_hint = (
                max(self._reserve_hint[0], n_nodes),
                max(self._reserve_hint[1], n_arcs),
            )

    # ── Graph read operations (flush first) ───────────────────────────────────

    def get_node(self, node_id):
        """Return the node with the given ID, flushing pending buffers first.

        Args:
            node_id: Integer node identifier.

        Returns:
            The C++ node object for *node_id*, or ``None`` if there is none.
        """
        self._flush()
        return self._graph.get_node(node_id)

    def get_arc(self, arc_id):
        """Return the arc with the given ID, flushing pending buffers first.

        Args:
            arc_id: Integer arc identifier.

        Returns:
            The C++ arc object for *arc_id*, or ``None`` if there is none or it
            is removed.
        """
        self._flush()
        return self._graph.get_arc(arc_id)

    def get_arcs(self, origin_node_id: int, destination_node_id: int):
        """Return the arcs from *origin_node_id* to *destination_node_id*."""
        self._flush()
        return self._graph.get_arcs(origin_node_id, destination_node_id)

    def update_arc(self, arc, resource_consumption, *args, **kwargs):
        """Update an arc's resource consumption in place.

        Flushes all pending buffers before modifying the arc so the C++ object
        is fully built.  The *resource_consumption* argument follows the same
        flat-style convention as :meth:`add_arc`.

        Args:
            arc: Arc object or arc ID to update.
            resource_consumption: New resource consumption values, in the same
                order as the original :meth:`add_arc` call.
            *args: Extra positional arguments forwarded to the C++ ``update_arc``.
            **kwargs: Extra keyword arguments forwarded to the C++ ``update_arc``.

        Returns:
            Whatever the C++ ``update_arc`` returns.
        """
        self._flush()
        norm_res_cons = self._normalize_consumption(resource_consumption)
        return self._graph.update_arc(arc, norm_res_cons, *args, **kwargs)

    def add_rows_to_arc(self, arc_id: int, rows) -> None:
        """Buffer rows to be appended to arc *arc_id*; applied at next flush/solve.

        Args:
            arc_id: Target arc ID.
            rows: Single ``(index, coeff)`` tuple, a list of such tuples, or a
                  list of :class:`Row` objects.
        """
        arc_id = int(arc_id)
        if isinstance(rows, tuple) and len(rows) == 2:
            rows = [rows]
        for r in rows:
            if isinstance(r, tuple):
                self._rows_buffer.append((arc_id, int(r[0]), float(r[1])))
            else:
                self._rows_buffer.append((arc_id, int(r.index), float(r.coefficient)))

    def add_rows(self, data) -> None:
        """Buffer rows for multiple arcs at once; applied at next flush/solve.

        Args:
            data: Either a list of ``(arc_id, row_index, coeff)`` tuples or a
                  2-D numpy array with shape ``(N, 3)`` and columns
                  ``[arc_id, row_index, coeff]``.
        """
        if hasattr(data, "tolist"):
            self._rows_buffer.extend(data.tolist())
        else:
            self._rows_buffer.extend(data)

    def clone(self, include_rows: bool = True, clone_removed_arcs: bool = False) -> ResourceGraph:
        """Return a deep clone of this ResourceGraph with stable arc IDs.

        Flushes all pending buffers before cloning so the clone reflects the
        complete current state.  The returned graph has an independent
        remove/restore state and its own resource factory copy.

        Args:
            include_rows: Copy arc rows into the clone (set *False* for a
                topology-only clone to be populated via :meth:`add_rows`).
            clone_removed_arcs: Also clone arcs currently removed from the
                graph (they will be re-removed in the clone).

        Returns:
            A new :class:`ResourceGraph` wrapping the cloned C++ object.
        """
        self._flush()
        cpp_clone = self._graph.clone(include_rows, clone_removed_arcs)
        cloned = ResourceGraph.__new__(ResourceGraph)
        cloned._pending = []
        cloned._refs = list(self._refs)
        cloned._graph = cpp_clone
        cloned._graph_canonical = self._graph_canonical
        cloned._registered_order = self._registered_order
        cloned._full_registration_order = list(self._full_registration_order)
        cloned._node_buffer = []
        cloned._arc_buffer = []
        cloned._rows_buffer = []
        cloned._reserve_hint = (0, 0)
        cloned._next_arc_id = cpp_clone.next_arc_id()
        return cloned

    def clone_topology(self) -> ResourceGraph:
        """Clone topology only (arc rows are empty in the clone).

        Use :meth:`add_rows` or :meth:`add_rows_to_arc` to populate rows per
        (demand, time) slice after cloning.

        Returns:
            A new :class:`ResourceGraph` with no rows on arcs.
        """
        return self.clone(include_rows=False)

    def sort_nodes(self, comp=None):
        """Sort graph nodes in place.

        Args:
            comp: Optional callable ``(node1, node2) -> bool`` returning True when
                *node1* should come before *node2*.  When omitted, nodes are sorted
                by ascending ``node.id``.
        """
        self._flush()
        if comp is None:
            self._graph.sort_nodes()
        else:
            self._graph.sort_nodes(comp)

    # ── Algorithm dispatch ────────────────────────────────────────────────────

    def solve(
        self,
        algorithm: str | _ext.graph.Algorithm = "simple",
        upper_bound: float = math.inf,
        params: _ext.graph.AlgorithmParams | BucketAlgorithmParams | None = None,
        preprocess: bool = True,
        cost_index: int = 0,
        direction: str | _ext.graph.SearchDirection | None = None,
    ) -> _ext.graph.SolveResult:
        """Solve the RCSPP.

        Args:
            algorithm: an ``Algorithm``, or its name: ``'simple'`` (default),
                ``'pushing'``, ``'pulling'``, ``'astar'`` (the exact labelling algorithms),
                ``'greedy'``, ``'bound_guided_greedy'``, ``'tabu'``, ``'dominance_dive'``,
                ``'dominance_tabu'``, ``'dominance_improving_tabu'`` (the heuristics, whose
                budget is ``max_iterations``). See :class:`Algorithm` and
                :doc:`the algorithms guide </advanced/algorithms>`.
            upper_bound: Prune paths with cost ≥ this value.
            params: :class:`AlgorithmParams` (defaults to ``AlgorithmParams()``).
            preprocess: Run preprocessing before solving.
            cost_index: Index within the cost resource type (the first ``real``
                or ``int`` slot in canonical order that the user registered).
                Defaults to 0.
            direction: ``'forward'``, ``'backward'`` or ``'bidirectional'`` (or a
                ``SearchDirection``). The exact labelling algorithms (``'simple'``,
                ``'pushing'``, ``'pulling'``, ``'astar'``) and ``'dominance_dive'`` search in
                each; the other heuristics (``'greedy'``, ``'bound_guided_greedy'``,
                ``'tabu'``, ``'dominance_tabu'``, ``'dominance_improving_tabu'``) search forward
                or backward, and raise ``ValueError`` for
                ``'bidirectional'``. A bidirectional search goes forward from the sources and
                backward from the sinks, and joins the two halves in the middle: set
                ``params.critical_resource_index`` (the clock)
                and ``params.half_way_point`` (where the halves meet; with 0, the
                default, the solve is correct but slower than a forward one), and
                see :doc:`the algorithms guide </advanced/algorithms>`.
                ``None`` (the default) uses ``params.direction`` (forward unless
                set). The direction applies to this call only: ``params.direction`` is
                left unchanged. A backward or bidirectional solve runs the model
                checks first and raises ``RuntimeError`` on a model that fails
                them (see :meth:`check_model`).

        Returns:
            :class:`SolveResult` with a ``solutions`` list and an
            ``AlgorithmStatus`` indicating why the solver stopped.

            A ``complete`` status alone does not prove the answer optimal: the
            search may have finished after dropping labels (memory pressure, an
            ``admission_rule`` other than ``Exact``, ``prune_by_incumbent`` with
            no valid completion bound) or after making arcs tabu.
            ``result.proven`` says whether the answer is a proof, and
            ``result.proof_lost_by`` why not -- see
            :doc:`the algorithms guide </advanced/algorithms>`.
        """
        if cost_index < 0:
            raise ValueError(f"cost_index must be non-negative, got {cost_index}")
        _ext.graph.check_interrupted()
        algorithm, params = self._algorithm_and_params(algorithm, params)
        with self._params_for_call(params, direction):
            return self._graph.solve(algorithm, upper_bound, params, preprocess, cost_index)

    def solver(self, algorithm="simple", params=None, direction=None) -> "Solver":
        """Build a :class:`Solver`: one algorithm that solves this graph repeatedly.

        Each :meth:`solve` does what one :meth:`solve` of the graph does, but the
        algorithm is built once, and each solve reuses the labels of the solves
        before it instead of allocating new ones. Use it for a problem solved many
        times, such as the pricing problem of a column generation, between
        changes of the reduced costs (:meth:`update_reduced_costs`).

        Args:
            algorithm: As in :meth:`solve`.
            params: As in :meth:`solve`, read once, here. A solver keeps its labels
                for its next solve whatever ``params.release_after_solve`` says;
                ``params.max_retained_labels`` bounds how many (0 releases them
                after every solve). Each solve may take its own ``timeout_s`` and
                ``max_solutions``.
            direction: As in :meth:`solve`.

        Returns:
            A :class:`Solver` of this graph. It keeps the graph alive.

        Raises:
            ValueError: for an unknown algorithm or direction, or a direction the
                algorithm does not search.
        """
        algorithm, params = self._algorithm_and_params(algorithm, params)
        with self._params_for_call(params, direction):
            return Solver(self, self._graph._make_solver(algorithm, params))

    def _algorithm_and_params(self, algorithm, params):
        """The C++ algorithm enum and params that *algorithm* and *params* name.

        Flushes the buffers first: bucket params are resolved against the
        registered resources.
        """
        if params is None:
            params = _ext.graph.AlgorithmParams()
        self._flush()
        if isinstance(params, BucketAlgorithmParams):
            params = params._to_cpp(self._full_registration_order)
        return _algorithm(algorithm), params

    @contextlib.contextmanager
    def _params_for_call(self, params, direction):
        """Set two fields of *params* for the block, and restore them afterwards.

        The two fields: the direction (None keeps ``params.direction``), and
        dominance_ignored_components, which the caller gives as registration positions
        and C++ reads as component indices (type slot, then registration order: see
        _component_index). The positions are translated before either field changes,
        so a position the graph does not have raises ValueError with the caller's
        params untouched. A solve reads them during the call; a solver, when it is
        built.
        """
        chosen = _chosen_direction(params, direction)
        previous = params.direction
        previous_ignored = params.dominance_ignored_components
        ignored = {self._component_index(position) for position in previous_ignored}
        params.direction = chosen
        params.dominance_ignored_components = ignored
        try:
            yield
        finally:
            params.direction = previous
            params.dominance_ignored_components = previous_ignored

    def _component_index(self, position: int) -> int:
        """The C++ component index of the resource registered at *position*.

        C++ numbers components by type slot, in the order of the graph class's types, then in
        registration order within a type.

        Raises:
            ValueError: *position* names no registered resource.
        """
        registered = self._full_registration_order
        if position >= len(registered):
            raise ValueError(
                f"dominance_ignored_components names resource {position}, but the graph has "
                f"{len(registered)} registered resource(s) (valid: 0-{len(registered) - 1})."
            )
        resource_type = registered[position]
        slot = self._graph_canonical.index(resource_type)
        before = sum(1 for r in registered if self._graph_canonical.index(r) < slot)
        return before + registered[:position].count(resource_type)

    def check_model(self, direction="bidirectional") -> list:
        """Run the model checks a search in *direction* needs, without solving.

        A forward search needs no checks. A backward search checks that every
        resource can be extended backward consistently with its forward
        definition; a bidirectional search also checks that forward and backward
        labels can be joined. A solve in that direction runs the same checks
        first and raises ``RuntimeError`` listing every problem.

        Args:
            direction: ``'forward'``, ``'backward'`` or ``'bidirectional'`` (the
                default), or a ``SearchDirection``.

        Returns:
            One string per problem; empty when the model is ready for that search.
        """
        self._flush()
        return list(self._graph.check_model(_search_direction(direction)))

    # ── Dual-based reduced-cost update ───────────────────────────────────────

    def update_reduced_costs(
        self,
        duals: dict[int, float] | Sequence[float] | np.ndarray[Any, Any],
        cost_index: int = 0,
    ) -> None:
        """Recompute arc extender costs from dual values without rebuilding the graph.

        For each arc, computes::

            reduced_cost = arc.cost - sum(row.coefficient * duals[row.index]
                                          for row in arc.rows)

        and writes ``reduced_cost`` to extender resource slot *cost_index*.
        ``arc.cost`` (base cost) is never modified, so repeated calls with
        different duals are correct across iterations.

        Args:
            duals: ``dict`` mapping row-index → dual value, **or** a ``list``
                   (or any sequence) where ``duals[i]`` is the dual for row *i*.
                   An empty dict is silently ignored.
            cost_index: Resource slot to update (default 0).
        """
        if cost_index < 0:
            raise ValueError(f"cost_index must be non-negative, got {cost_index}")
        self._flush()
        # The pybind binding only registers update_reduced_costs on graph
        # specialisations that include RealResource (see graph_impl.hpp). Without
        # this guard, int-only graphs raise a cryptic AttributeError referencing
        # the internal _core type name. Surface the real requirement instead.
        if not hasattr(self._graph, "update_reduced_costs"):  # pragma: no cover
            raise TypeError(
                "update_reduced_costs requires a graph with a RealResource cost "
                "slot; this graph has none."
            )

        if isinstance(duals, dict):
            if not duals:
                return  # honor the docstring: empty dict ⇒ leave reduced costs unchanged
            import numpy as np

            max_idx = max(duals.keys())
            duals_arr = np.zeros(max_idx + 1, dtype=np.float64)
            for k, v in duals.items():
                duals_arr[k] = v
        else:
            import numpy as np

            # ascontiguousarray is a no-op when duals is already a C-contiguous
            # float64 ndarray (the common hot-path case), avoiding tolist() overhead.
            duals_arr = np.ascontiguousarray(duals, dtype=np.float64)
        self._graph.update_reduced_costs(duals_arr, cost_index)

    # ── String representation ─────────────────────────────────────────────────

    def to_string(self, print_arcs: bool = False) -> str:
        """Return a human-readable string representation of the graph.

        Args:
            print_arcs: Include arc details in the output (default ``False``).

        Returns:
            Multi-line string describing the graph, or an empty string when the
            graph has not been initialised yet.
        """
        if self._graph is None and not self._node_buffer and not self._arc_buffer:
            return ""
        self._flush()
        return self._graph.to_string(print_arcs)

    def __str__(self) -> str:
        """Return a human-readable string representation of the graph."""
        return self.to_string()

    def __repr__(self) -> str:
        """Return a one-line summary of the graph, without flushing the buffers.

        A repr must not fail: flushing could raise, for example when a buffered arc is
        refused, so this reads the counts as they stand.
        """
        nodes = arcs = 0
        if self._graph is not None:
            nodes = self._graph.number_of_nodes()
            arcs = self._graph.number_of_arcs()
        resources = self._registered_order or tuple(r[0] for r in self._pending)
        return (
            f"<ResourceGraph: {nodes} nodes, {arcs} arcs, "
            f"{len(self._node_buffer)} nodes and {len(self._arc_buffer)} arcs buffered, "
            f"resources={list(resources)}>"
        )

    # ── Transparent delegation for everything else ────────────────────────────

    def __getattr__(self, name: str):
        """Delegate unknown attribute lookups to the underlying C++ graph.

        Called only when normal attribute lookup fails.  Flushes pending
        buffers so the C++ object is up-to-date before the attribute is read.

        Args:
            name: Attribute name to look up on the C++ graph.

        Returns:
            The attribute value from the C++ graph object.
        """
        # Called only when normal lookup fails — flushes the buffer and forwards
        # to the C++ graph.
        self._flush()
        return getattr(self._graph, name)

    # ── NetworkX integration ──────────────────────────────────────────────────

    def from_networkx(self, nx_graph: nx.DiGraph):
        """Populate the graph from a NetworkX DiGraph.

        Nodes and arcs are buffered and flushed to C++ in a single batch.
        At least one node must be marked ``source=True`` and one ``sink=True``.
        When resources have already been registered, every edge must carry a
        ``'resource'`` attribute.

        Args:
            nx_graph: Directed NetworkX graph.  Each node may have ``source``
                and ``sink`` boolean attributes.  Each edge must have a
                ``'resource'`` attribute (tuple of consumption values) and may
                have a ``'cost'`` float and a ``'rows'`` list.

        Raises:
            ValueError: If no source or sink node is found, or if a required
                ``'resource'`` edge attribute is missing.
        """
        # ── Structural validation ─────────────────────────────────────────────
        source_nodes = [n for n, d in nx_graph.nodes(data=True) if d.get("source") is True]
        sink_nodes = [n for n, d in nx_graph.nodes(data=True) if d.get("sink") is True]
        if not source_nodes:
            raise ValueError(
                "NetworkX graph has no source node. "
                "Set source=True on at least one node:\n"
                "  G.nodes[node_id]['source'] = True\n"
                "  or G.add_node(node_id, source=True)"
            )
        if not sink_nodes:
            raise ValueError(
                "NetworkX graph has no sink node. "
                "Set sink=True on at least one node:\n"
                "  G.nodes[node_id]['sink'] = True\n"
                "  or G.add_node(node_id, sink=True)"
            )

        # ── Arc resource validation ───────────────────────────────────────────
        # If resources have been registered every arc must carry a 'resource' tuple;
        # otherwise the C++ binding would be called with the wrong argument types.
        resources_registered = bool(self._pending) or (self._graph is not None)
        if resources_registered:
            missing = [(u, v) for u, v, d in nx_graph.edges(data=True) if "resource" not in d]
            if missing:
                n_res = len(self._pending) or len(self._full_registration_order)
                pairs = ", ".join(f"({u} → {v})" for u, v in missing[:5])
                if len(missing) > 5:
                    pairs += f" … ({len(missing) - 5} more)"
                raise ValueError(
                    f"{len(missing)} arc(s) are missing a 'resource' attribute, "
                    f"but {n_res} resource(s) are registered: {pairs}.\n"
                    f"Provide resource consumption for every arc:\n"
                    f"  G.add_edge(u, v, resource=(val1, val2, ...))"
                )

        # ── Buffer nodes and arcs — flushed as one batch when graph is used ───
        for node_id, data in nx_graph.nodes(data=True):
            source = data.get("source", False) is True
            sink = data.get("sink", False) is True
            self.add_node(int(node_id), source, sink)

        for u, v, data in nx_graph.edges(data=True):
            if "resource" not in data:
                raise ValueError(
                    f"Arc ({u} → {v}) is missing 'resource' attribute. Provide resource "
                    f"consumption for every arc:\n  G.add_edge(u, v, resource=(val1, val2, ...))"
                )

            resource_init = tuple(data["resource"])
            cost = data.get("cost", 0.0)
            rows = data.get("rows", [])
            self.add_arc(resource_init, int(u), int(v), cost, rows)

        # Update the graph once everything is buffered
        self.update()


# ── Solver ────────────────────────────────────────────────────────────────────


class Solver:
    """One algorithm that solves one graph again and again, reusing its labels.

    Built by :meth:`ResourceGraph.solver`. Each :meth:`solve` returns what
    :meth:`ResourceGraph.solve` would with the same algorithm and params, but the
    labels of a solve are kept for the next one instead of being released and
    allocated again: in column generation, keep one solver per pricing problem
    across the iterations.

    A solver solves the graph it was built for, as it stands at each solve: nodes
    and arcs added since, and reduced costs updated since, are taken into account.
    It keeps the graph alive. It is not thread-safe: do not solve its graph from
    two threads at once.
    """

    def __init__(self, graph: ResourceGraph, cpp_solver):
        """Wrap the C++ solver that :meth:`ResourceGraph.solver` built for *graph*."""
        self._graph = graph
        self._cpp = cpp_solver

    @property
    def graph(self) -> ResourceGraph:
        """The graph this solver solves."""
        return self._graph

    def solve(
        self,
        upper_bound: float = math.inf,
        preprocess: bool = True,
        cost_index: int = 0,
        timeout_s: float | None = None,
        max_solutions: int | None = None,
    ):
        """Solve the graph, reusing the labels of the solves before.

        Args:
            upper_bound: As in :meth:`ResourceGraph.solve`.
            preprocess: As in :meth:`ResourceGraph.solve`.
            cost_index: As in :meth:`ResourceGraph.solve`.
            timeout_s: This solve's time limit in seconds, in place of
                ``params.timeout_s``; None keeps the params'.
            max_solutions: This solve's number of solutions, in place of
                ``params.max_solutions``; None keeps the params'.

        Returns:
            :class:`SolveResult`, as :meth:`ResourceGraph.solve` returns.
        """
        if cost_index < 0:
            raise ValueError(f"cost_index must be non-negative, got {cost_index}")
        _ext.graph.check_interrupted()
        self._graph._flush()
        return self._cpp.solve(upper_bound, preprocess, cost_index, timeout_s, max_solutions)

    @property
    def number_of_extended_labels(self) -> int:
        """How many labels the last solve extended: a machine-independent work measure."""
        return self._cpp.number_of_extended_labels

    @property
    def number_of_retained_labels(self) -> int:
        """How many labels the solver holds for its next solve."""
        return self._cpp.number_of_retained_labels

    @property
    def number_of_created_labels(self) -> int:
        """How many labels the solver has allocated since it was built.

        A solve that needs no more labels than one before it allocates none.
        """
        return self._cpp.number_of_created_labels

    def __repr__(self) -> str:
        """Return a one-line summary of the solver."""
        return f"<Solver: {self.number_of_retained_labels} labels retained>"


# ── Generate add_<type>_resource methods ─────────────────────────────────────


def _make_add_resource_method(canonical_type: str):
    def add_resource_method(
        self,
        extension_function,
        feasibility_function,
        cost_function,
        dominance_function,
    ):
        if self._graph is not None:
            raise RuntimeError(
                f"Cannot call add_{canonical_type}_resource after the graph has been "
                "initialized (i.e. after the first solve / update / get_node call). "
                "Add all resources before using the graph."
            )
        if len(self._pending) == 0 and canonical_type != "real":
            raise ValueError(
                f"The first registered resource must be a cost resource ('real'), "
                f"got {canonical_type!r}. Register a real resource before any other type."
            )
        ext = self._resolve(extension_function, canonical_type)
        feas = self._resolve(feasibility_function, canonical_type)
        cost = self._resolve(cost_function, canonical_type)
        dom = self._resolve(dominance_function, canonical_type)
        self._pending.append((canonical_type, ext, feas, cost, dom))

    add_resource_method.__name__ = f"add_{canonical_type}_resource"
    return add_resource_method


for _rt in _ALL_RESOURCE_TYPES:
    setattr(ResourceGraph, f"add_{_rt}_resource", _make_add_resource_method(_rt))


# Re-export all public graph submodule symbols (Row, AlgorithmParams, Solution, …)
for _k in dir(_ext.graph):
    if not _k.startswith("_") and _k != "ResourceGraph":
        globals()[_k] = getattr(_ext.graph, _k)

# Patch the C++ submodule so `from rcspp._core.graph import ResourceGraph` resolves correctly
_ext.graph.ResourceGraph = ResourceGraph

# ── BucketAlgorithmParams Python wrapper ─────────────────────────────────────
# Keep a reference to the raw C++ class so the wrapper can instantiate it.
_CppBucketAlgorithmParams = _ext.graph.BucketAlgorithmParams


class BucketAlgorithmParams:
    """AlgorithmParams variant using a bucket-partitioned label container.

    Pass ``bucket_resource_pos`` and/or ``sort_resource_pos`` to identify
    resources by their registration order (0 = first ``add_<type>_resource()``
    call, 1 = second, etc.).  Python resolves the position to the correct C++
    resource type and within-type index at solve time.

    When a position is not given (``None``), the corresponding C++ field
    (``bucket_resource_type`` / ``sort_resource_index``) is used as-is,
    preserving backward compatibility with code that sets those fields directly.

    Args:
        bucket_width: Width of each bucket along the bucket resource axis.
        bucket_resource_pos: Registration-order position of the resource used
            to partition labels into buckets.  ``None`` (default) keeps the
            C++ default (empty ``bucket_resource_type`` → cost resource).
        sort_resource_pos: Registration-order position of the resource used to
            sort labels within each bucket.  Must be a numerical resource
            (``real`` or ``int``).  ``None`` (default) keeps the C++ default
            (``sort_resource_index=0``).
        **kwargs: Additional :class:`AlgorithmParams` fields
            (e.g. ``max_solutions``, ``timeout_s``, ``max_memory_gb``).
    """

    def __init__(
        self,
        bucket_width: int = 100,
        bucket_resource_pos=None,
        sort_resource_pos=None,
        **kwargs,
    ):
        """Create BucketAlgorithmParams with optional resource-position hints.

        Args:
            bucket_width: Width of each bucket partition along the bucket
                resource axis.
            bucket_resource_pos: Zero-based registration-order index of the
                resource used to partition labels into buckets.  ``None``
                keeps the C++ default.
            sort_resource_pos: Zero-based registration-order index of the
                numerical resource used to sort labels within each bucket.
                ``None`` keeps the C++ default.
            **kwargs: Additional :class:`AlgorithmParams` fields forwarded
                directly to the C++ object (e.g. ``max_solutions``,
                ``timeout_s``, ``max_memory_gb``).
        """
        self._bucket_resource_pos = (
            None if bucket_resource_pos is None else int(bucket_resource_pos)
        )
        self._sort_resource_pos = None if sort_resource_pos is None else int(sort_resource_pos)
        self._cpp = _CppBucketAlgorithmParams()
        self._cpp.bucket_width = int(bucket_width)
        for k, v in kwargs.items():
            setattr(self._cpp, k, v)

    def __getattr__(self, name: str):
        """Forward public attribute reads to the underlying C++ params object.

        Args:
            name: Attribute name.

        Returns:
            The attribute value from the C++ ``BucketAlgorithmParams``.

        Raises:
            AttributeError: For private names (starting with ``_``).
        """
        if name.startswith("_"):
            raise AttributeError(name)
        return getattr(self._cpp, name)

    def __setattr__(self, name: str, value):
        """Forward public attribute writes to the underlying C++ params object.

        Private names (starting with ``_``) are stored on the Python instance
        via the default ``object.__setattr__`` mechanism.

        Args:
            name: Attribute name.
            value: Value to assign.
        """
        if name.startswith("_"):
            super().__setattr__(name, value)
        else:
            setattr(self._cpp, name, value)

    def __copy__(self) -> BucketAlgorithmParams:
        """A copy of these params, independent of them: the C++ params are copied too,
        where Python's default copy would share them.

        Returns:
            The copy.
        """
        params = BucketAlgorithmParams.__new__(BucketAlgorithmParams)
        params._bucket_resource_pos = self._bucket_resource_pos
        params._sort_resource_pos = self._sort_resource_pos
        params._cpp = copy.copy(self._cpp)
        return params

    def _to_cpp(self, full_registration_order: list[str]) -> Any:
        """Resolve resource positions and return the underlying C++ params object.

        Args:
            full_registration_order: Per-instance list of canonical resource type
                names in the order ``add_<type>_resource()`` was called
                (from :attr:`ResourceGraph._full_registration_order`).

        Returns:
            The configured C++ ``BucketAlgorithmParams`` ready for ``solve()``.
        """
        reg = full_registration_order
        n = len(reg)

        def resolve(pos: int, label: str) -> tuple:
            if pos < 0 or pos >= n:
                raise ValueError(
                    f"{label}={pos} out of range; graph has {n} registered "
                    f"resource(s) (valid: 0–{n - 1})."
                )
            t = reg[pos]
            idx = sum(1 for r in reg[:pos] if r == t)
            return t, idx

        if self._bucket_resource_pos is not None:
            bucket_type, bucket_idx = resolve(self._bucket_resource_pos, "bucket_resource_pos")
            self._cpp.bucket_resource_type = bucket_type
            self._cpp.bucket_resource_index = bucket_idx

        if self._sort_resource_pos is not None:
            _, sort_idx = resolve(self._sort_resource_pos, "sort_resource_pos")
            self._cpp.sort_resource_index = sort_idx

        return self._cpp
