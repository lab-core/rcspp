"""
Graph-related classes
"""

from __future__ import annotations

import collections.abc
import typing

import numpy
import numpy.typing

import rcspp._core.resource
from rcspp.graph import ResourceGraph

__all__: list[str] = [
    "AdmissionRule",
    "Algorithm",
    "AlgorithmParams",
    "AlgorithmStatus",
    "Arc",
    "BidirectionalStats",
    "BucketAlgorithmParams",
    "Column",
    "ColumnArrays",
    "Graph",
    "LabelContainer",
    "Node",
    "ResourceGraph",
    "Row",
    "SearchDirection",
    "Solution",
    "SolveResult",
    "check_interrupted",
]

class Solution:
    column: Column
    def __init__(self) -> None: ...
    def get_hash(self) -> int: ...
    def to_arrays(self) -> tuple:
        """
        Return (cost, node_ids, row_indices, row_coefficients) as numpy arrays. Avoids per-Row Python object overhead during column extraction.
        """

    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def path_arc_ids(self) -> list[int]: ...
    @path_arc_ids.setter
    def path_arc_ids(
        self, arg1: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> None: ...
    @property
    def path_node_ids(self) -> list[int]: ...
    @path_node_ids.setter
    def path_node_ids(
        self, arg0: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> None: ...

class Node:
    def __init__(
        self, arg0: typing.SupportsInt | typing.SupportsIndex, arg1: bool, arg2: bool
    ) -> None: ...
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def pos(self) -> int: ...
    @property
    def id(self) -> int: ...
    @property
    def in_arcs(self) -> list[Arc]: ...
    @in_arcs.setter
    def in_arcs(self, arg0: collections.abc.Sequence[Arc]) -> None: ...
    @property
    def out_arcs(self) -> list[Arc]: ...
    @out_arcs.setter
    def out_arcs(self, arg0: collections.abc.Sequence[Arc]) -> None: ...
    @property
    def sink(self) -> bool: ...
    @property
    def source(self) -> bool: ...

class Arc:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def destination(self) -> Node: ...
    def origin(self) -> Node: ...
    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def id(self) -> int: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class Algorithm:
    """
    The algorithm ResourceGraph.solve runs; solve also accepts its name in snake_case. Simple, Pushing, Pulling and AStar are the exact labelling algorithms, and search in every direction. Simple takes labels first in, first out. Pushing goes node by node, in sweep order. Pulling visits node by node, pulling labels from the neighbours. AStar takes first the label with the lowest cost plus a lower bound on the cost still to pay. Greedy, BoundGuidedGreedy and Tabu are heuristics, which search forward or backward. Greedy dives depth first, cheapest child first; with no max_iterations, it tries every path. BoundGuidedGreedy is Greedy's dive with the children taken by cost plus that lower bound; use it with prune_by_threshold. Tabu repeats Greedy's dive in episodes, each stopping at its first path, whose arcs are then tabu for the next episodes. Its max_iterations counts episodes and must be set: with no limit, Tabu runs nothing. DominanceDive is Greedy's order with dominance: it keeps the labels at their nodes and compares them there, so it reads admission_rule. With no max_iterations and the exact rule it finds the optimum, in every direction; under a budget, it returns the paths it found so far. DominanceTabu is Tabu with the same dominance, within each episode, and DominanceImprovingTabu is ImprovingTabu (the C++ strategy, with a tenure that adapts) with it; they search forward or backward, and their max_iterations counts episodes and must be set.

    Members:

      Simple

      Pushing

      Pulling

      Greedy

      Tabu

      AStar

      BoundGuidedGreedy

      DominanceDive

      DominanceTabu

      DominanceImprovingTabu
    """

    AStar: typing.ClassVar[Algorithm]
    BoundGuidedGreedy: typing.ClassVar[Algorithm]
    DominanceDive: typing.ClassVar[Algorithm]
    DominanceImprovingTabu: typing.ClassVar[Algorithm]
    DominanceTabu: typing.ClassVar[Algorithm]
    Greedy: typing.ClassVar[Algorithm]
    Pulling: typing.ClassVar[Algorithm]
    Pushing: typing.ClassVar[Algorithm]
    Simple: typing.ClassVar[Algorithm]
    Tabu: typing.ClassVar[Algorithm]
    __members__: typing.ClassVar[dict[str, Algorithm]]
    def __eq__(self, other: typing.Any) -> bool: ...
    def __getstate__(self) -> int: ...
    def __hash__(self) -> int: ...
    def __index__(self) -> int: ...
    def __init__(self, value: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __int__(self) -> int: ...
    def __ne__(self, other: typing.Any) -> bool: ...
    def __repr__(self) -> str: ...
    def __setstate__(self, state: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __str__(self) -> str: ...
    @property
    def name(self) -> str: ...
    @property
    def value(self) -> int: ...

class SearchDirection:
    """
    Which way a search runs: Forward from the sources, Backward from the sinks, or Bidirectional (both at once, joined in the middle). The exact labelling algorithms (simple, pushing, pulling, astar) and dominance_dive search in all three; the heuristics (greedy, bound_guided_greedy, tabu, dominance_tabu, dominance_improving_tabu) search Forward or Backward.

    Members:

      Forward

      Backward

      Bidirectional
    """

    Backward: typing.ClassVar[SearchDirection]
    Bidirectional: typing.ClassVar[SearchDirection]
    Forward: typing.ClassVar[SearchDirection]
    __members__: typing.ClassVar[dict[str, SearchDirection]]
    def __eq__(self, other: typing.Any) -> bool: ...
    def __getstate__(self) -> int: ...
    def __hash__(self) -> int: ...
    def __index__(self) -> int: ...
    def __init__(self, value: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __int__(self) -> int: ...
    def __ne__(self, other: typing.Any) -> bool: ...
    def __repr__(self) -> str: ...
    def __setstate__(self, state: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __str__(self) -> str: ...
    @property
    def name(self) -> str: ...
    @property
    def value(self) -> int: ...

class AdmissionRule:
    """
    The rule that decides whether a new label is kept at its node: Exact (dominance, the default), Relaxed (dominance over the resources not in dominance_ignored_components) or KBest (dominance, then at most max_admitted_labels_per_node labels at each node, the cheapest). Relaxed and KBest are heuristics: a solve with either is not proven, unless the rule is at its limit (Relaxed with no resource left out, KBest with max_admitted_labels_per_node at its default).

    Members:

      Exact

      Relaxed

      KBest
    """

    Exact: typing.ClassVar[AdmissionRule]
    KBest: typing.ClassVar[AdmissionRule]
    Relaxed: typing.ClassVar[AdmissionRule]
    __members__: typing.ClassVar[dict[str, AdmissionRule]]
    def __eq__(self, other: typing.Any) -> bool: ...
    def __getstate__(self) -> int: ...
    def __hash__(self) -> int: ...
    def __index__(self) -> int: ...
    def __init__(self, value: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __int__(self) -> int: ...
    def __ne__(self, other: typing.Any) -> bool: ...
    def __repr__(self) -> str: ...
    def __setstate__(self, state: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __str__(self) -> str: ...
    @property
    def name(self) -> str: ...
    @property
    def value(self) -> int: ...

class LabelContainer:
    """
    Where a search keeps the labels at each node (AlgorithmParams.label_container): List (LabelList, the default: in the order they were stored) or CostOrdered (LabelList in cost order: sorted by cost). Both find the same paths and keep the same labels. CostOrdered skips the dominance tests the costs rule out when the graph's dominance implies an order on the costs, which the default component-wise dominance does; otherwise it tests every label, as List does, but in cost order. Solutions of equal cost may come in another order. BucketAlgorithmParams use their own container.

    Members:

      List

      CostOrdered
    """

    CostOrdered: typing.ClassVar[LabelContainer]
    List: typing.ClassVar[LabelContainer]
    __members__: typing.ClassVar[dict[str, LabelContainer]]
    def __eq__(self, other: typing.Any) -> bool: ...
    def __getstate__(self) -> int: ...
    def __hash__(self) -> int: ...
    def __index__(self) -> int: ...
    def __init__(self, value: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __int__(self) -> int: ...
    def __ne__(self, other: typing.Any) -> bool: ...
    def __repr__(self) -> str: ...
    def __setstate__(self, state: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __str__(self) -> str: ...
    @property
    def name(self) -> str: ...
    @property
    def value(self) -> int: ...

class AlgorithmStatus:
    """
    Members:

      Complete

      Timeout

      MaxSolutions

      Truncated

      Interrupted

      MemoryLimit
    """

    Complete: typing.ClassVar[AlgorithmStatus]
    Interrupted: typing.ClassVar[AlgorithmStatus]
    MaxSolutions: typing.ClassVar[AlgorithmStatus]
    MemoryLimit: typing.ClassVar[AlgorithmStatus]
    Timeout: typing.ClassVar[AlgorithmStatus]
    Truncated: typing.ClassVar[AlgorithmStatus]
    __members__: typing.ClassVar[dict[str, AlgorithmStatus]]
    def __eq__(self, other: typing.Any) -> bool: ...
    def __getstate__(self) -> int: ...
    def __hash__(self) -> int: ...
    def __index__(self) -> int: ...
    def __init__(self, value: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __int__(self) -> int: ...
    def __ne__(self, other: typing.Any) -> bool: ...
    def __repr__(self) -> str: ...
    def __setstate__(self, state: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __str__(self) -> str: ...
    @property
    def name(self) -> str: ...
    @property
    def value(self) -> int: ...

class BidirectionalStats:
    """
    What a bidirectional solve reports: whether the half-way point was in force, why it was off if it was, and how many paths the join produced. Read it from SolveResult.bidirectional.
    """

    def __repr__(self) -> str: ...
    @property
    def half_way_off_reason(self) -> str:
        """
        Why the half-way point was off for this solve; empty when it was in force.
        """

    @property
    def half_way_used(self) -> bool:
        """
        Whether the half-way point was in force. When it is off (see half_way_off_reason), both searches run in full and the solve is slower than a forward one, so check this rather than assume it.
        """

    @property
    def number_of_joined_paths(self) -> int:
        """
        How many distinct complete paths came only from the join, that is, paths neither search completed on its own. Zero means every solution came from the forward search reaching a sink or the backward one reaching a source.
        """

class ColumnArrays:
    """
    A solve's paths below a threshold as arrays (SolveResult.column_arrays), the columns one after the other in compressed sparse column form. Every *_starts array has one entry per column plus one, from 0, and cuts the array it goes with: column j's rows are row_indices[column_starts[j]:column_starts[j + 1]] with the coefficients row_coefficients[column_starts[j]:column_starts[j + 1]], its arcs path_arc_ids[path_arc_starts[j]:path_arc_starts[j + 1]] and its nodes path_node_ids[path_node_starts[j]:path_node_starts[j + 1]]. The arrays are read-only. A ColumnArrays cannot be pickled: send its arrays and build it again with the constructor.
    """

    def __init__(
        self,
        column_costs: numpy.typing.ArrayLike,
        reduced_costs: numpy.typing.ArrayLike,
        column_starts: numpy.typing.ArrayLike,
        row_indices: numpy.typing.ArrayLike,
        row_coefficients: numpy.typing.ArrayLike,
        *,
        path_arc_starts: numpy.typing.ArrayLike | None = None,
        path_arc_ids: numpy.typing.ArrayLike | None = None,
        path_node_starts: numpy.typing.ArrayLike | None = None,
        path_node_ids: numpy.typing.ArrayLike | None = None,
        best_reduced_cost: float | None = None,
        proven: bool = False,
    ) -> None:
        """
        Columns built in Python, as SolveResult.column_arrays gives them: one cost and one reduced cost per column, its rows row_indices[column_starts[j]:column_starts[j + 1]] with the matching row_coefficients. The paths are optional: path_arc_starts with path_arc_ids, path_node_starts with path_node_ids, each pair given together; without them, no column has a path. Every array is checked and copied, and each column's rows put in order, a row listed twice given the sum of its entries. best_reduced_cost defaults to the lowest of reduced_costs (+inf without columns); proven says whether no path is cheaper than the best of these columns or, without columns, whether no path is below the threshold asked for. Raises ValueError on arrays that do not fit together.
        """

    def __len__(self) -> int: ...
    @property
    def column_costs(self) -> numpy.typing.NDArray[numpy.float64]:
        """
        Each column's cost in the master (Column.cost), one entry per column.
        """

    @property
    def reduced_costs(self) -> numpy.typing.NDArray[numpy.float64]:
        """
        Each column's reduced cost (Solution.cost), one entry per column.
        """

    @property
    def column_starts(self) -> numpy.typing.NDArray[numpy.int64]:
        """
        Where each column's rows begin in row_indices and row_coefficients: one entry per column plus one, from 0, ending at the length of row_indices.
        """

    @property
    def row_indices(self) -> numpy.typing.NDArray[numpy.int64]:
        """
        The master rows of every column, one after the other, each column's in increasing order and without repeats; cut by column_starts.
        """

    @property
    def row_coefficients(self) -> numpy.typing.NDArray[numpy.float64]:
        """
        The coefficient of each entry of row_indices.
        """

    @property
    def path_arc_starts(self) -> numpy.typing.NDArray[numpy.int64]:
        """
        Where each column's arcs begin in path_arc_ids: one entry per column plus one, from 0. All 0 when the columns have no path.
        """

    @property
    def path_arc_ids(self) -> numpy.typing.NDArray[numpy.int64]:
        """
        The arc ids of every column's path, in path order, one column after the other; cut by path_arc_starts.
        """

    @property
    def path_node_starts(self) -> numpy.typing.NDArray[numpy.int64]:
        """
        Where each column's nodes begin in path_node_ids: one entry per column plus one, from 0. All 0 when the columns have no path.
        """

    @property
    def path_node_ids(self) -> numpy.typing.NDArray[numpy.int64]:
        """
        The node ids of every column's path, in path order, one column after the other; cut by path_node_starts.
        """

    @property
    def best_reduced_cost(self) -> float:
        """
        The lowest reduced cost. From SolveResult.column_arrays(threshold), that of the columns, or the threshold when no path is below it. From the constructor, the value given, by default the lowest of reduced_costs, or +inf without columns.
        """

    @property
    def proven(self) -> bool:
        """
        Whether no path is cheaper than the best column. Without columns, whether no path is below the threshold, for a solve whose upper bound is at least the threshold. It does not say that every path below the threshold is here: a search drops the paths others dominate. From SolveResult.column_arrays, the solve's SolveResult.proven; from the constructor, the value given.
        """

class SolveResult:
    status: AlgorithmStatus
    def __bool__(self) -> bool: ...
    def __getitem__(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> Solution: ...
    def __init__(self) -> None: ...
    def __iter__(self) -> collections.abc.Iterator[Solution]: ...
    def __len__(self) -> int: ...
    def __repr__(self) -> str: ...
    def status_string(self) -> str: ...
    def column_arrays(self, threshold: typing.SupportsFloat) -> ColumnArrays:
        """
        The paths whose reduced cost (Solution.cost) is below threshold, as the columns of a ColumnArrays, built in one call. Each column's rows are in order, and a row listed twice gets the sum of its entries.
        """

    @property
    def bidirectional(self) -> BidirectionalStats | None:
        """
        Statistics of a bidirectional solve (a BidirectionalStats): whether the half-way point was in force, and what the join produced. None unless the search ran bidirectionally.
        """

    @property
    def number_of_extended_labels(self) -> int:
        """
        How many labels this solve extended (each extension that drew a label), a measure of work that does not depend on the machine. Every algorithm counts, in every direction; a bidirectional solve adds its two searches, not the join's pairs.
        """

    @property
    def memory_pressure_triggered(self) -> bool:
        """
        Whether memory pressure dropped labels during this solve. If so, the result may not be optimal, even when status is 'complete': 'complete' then means only that the labels that were kept were all processed. Reported by every algorithm.
        """

    @property
    def proof_lost_by(self) -> str:
        """
        Why the result is not a proof; empty when it is. When the search did not finish: the status's name ('truncated', 'timeout', 'max_solutions', 'interrupted', 'memory_limit'). Otherwise, the first loss: 'relaxed_admission' (admission_rule), 'heuristic_driver' (a tabu search made an arc tabu), 'incumbent_prune' (prune_by_incumbent with no valid completion bound) or 'memory_pressure'. ('arcs_masked' comes only from the C++ arc masks.)
        """

    @property
    def proven(self) -> bool:
        """
        Whether the result is a proof of optimality: no path is cheaper than the cheapest one returned. When none is returned, no path costs less than the upper bound (no path exists, with no upper bound). It requires status 'complete', an exact admission rule, no memory-pressure trim, no tabu arc, and, with prune_by_incumbent, a valid completion bound (an additive cost whose arcs each add their share). A tabu solve is therefore a proof only when its first episode found no path. proof_lost_by says why the result is not a proof.
        """

    @property
    def solutions(self) -> list[Solution]: ...
    @solutions.setter
    def solutions(self, arg0: collections.abc.Sequence[Solution]) -> None: ...

class _Solver:
    """
    The C++ side of rcspp.graph.Solver: an algorithm kept for one graph.
    """

    def solve(
        self,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex,
        preprocess: bool,
        cost_index: typing.SupportsInt | typing.SupportsIndex,
        timeout_s: typing.SupportsFloat | typing.SupportsIndex | None = None,
        max_solutions: typing.SupportsInt | typing.SupportsIndex | None = None,
    ) -> SolveResult: ...
    @property
    def number_of_created_labels(self) -> int: ...
    @property
    def number_of_extended_labels(self) -> int: ...
    @property
    def number_of_retained_labels(self) -> int: ...

class Row:
    @typing.overload
    def __init__(self) -> None: ...
    @typing.overload
    def __init__(
        self,
        index: typing.SupportsInt | typing.SupportsIndex,
        coefficient: typing.SupportsFloat | typing.SupportsIndex,
    ) -> None: ...
    @property
    def coefficient(self) -> float: ...
    @coefficient.setter
    def coefficient(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def index(self) -> int: ...
    @index.setter
    def index(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...

class AlgorithmParams:
    return_dominated_solutions: bool
    def __copy__(self) -> AlgorithmParams:
        """
        A copy of every field, independent of these params.
        """

    def __deepcopy__(self, memo: dict) -> AlgorithmParams:
        """
        A copy of every field, independent of these params: the same as __copy__.
        """

    def __init__(self) -> None: ...
    def check(self) -> None: ...
    def could_be_non_optimal(self) -> bool: ...
    @property
    def admission_rule(self) -> AdmissionRule:
        """
        Whether a new label is kept at its node: AdmissionRule.Exact (dominance, the default), Relaxed or KBest. Relaxed and KBest drop labels exact dominance keeps: every path returned is feasible and correctly priced, but the optimum may be missed, and result.proven is False (unless the rule is at its limit: nothing left out, no limit on k). Read by the exact labelling algorithms (simple, pushing, pulling, astar) and by dominance_dive, dominance_tabu and dominance_improving_tabu, in every direction they search; the other heuristics (greedy, bound_guided_greedy, tabu) keep every label and ignore it, and solve() then logs a warning. solve() still raises ValueError for a rule that cannot be honoured (a k of 0, a resource the graph does not have).
        """

    @admission_rule.setter
    def admission_rule(self, arg0: AdmissionRule) -> None: ...
    @property
    def critical_resource_index(self) -> int:
        """
        Which resource is the bidirectional clock, given as its index among the resources of the cost's type (e.g. 1 for the second 'real' resource). The clock must never decrease along an arc and must be a time window or a capacity, not a plain sum and never the cost. If it is not, the half-way point turns itself off: the answer stays correct, but the solve is slower. Used only by a bidirectional search (default 0).
        """

    @critical_resource_index.setter
    def critical_resource_index(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    @property
    def direction(self) -> SearchDirection:
        """
        Which way the search runs: SearchDirection.Forward (default), Backward or Bidirectional. The exact labelling algorithms (simple, pushing, pulling, astar) search in each; the heuristics (greedy, bound_guided_greedy, tabu) search Forward or Backward, and raise ValueError for Bidirectional. ResourceGraph.solve's `direction` argument overrides it for that call only.
        """

    @direction.setter
    def direction(self, arg0: SearchDirection) -> None: ...
    @property
    def dominance_ignored_components(self) -> frozenset:
        """
        The resources that admission_rule Relaxed leaves out of dominance, given by their position in the order they were registered (0 is the first, the cost's with the default cost_index). Two labels that differ only in these resources compare as equal there. Assign the whole set: the value read is a frozenset, a copy, with no add(). solve() raises ValueError for a position the graph does not have, whatever the rule. Leaving out the bidirectional clock turns the half-way point off. Note that messages from the search number resources another way, the C++ way (by type, then by registration order within a type): 'component N' in result.bidirectional.half_way_off_reason and in the model checks' messages uses that numbering, not this one.
        """

    @dominance_ignored_components.setter
    def dominance_ignored_components(
        self, arg1: collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]
    ) -> None: ...
    @property
    def half_way_point(self) -> float:
        """
        The clock value H where the two searches meet (the clock is chosen by critical_resource_index). The forward search drops labels whose clock is above H, the backward search drops those below H, and the join combines the rest. Set H to about half the clock's largest value. 0 (the default) turns this bound off; it does not choose one. Both searches then run in full, which is correct but slower than a forward solve. result.bidirectional.half_way_used says whether it was in force.
        """

    @half_way_point.setter
    def half_way_point(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def join_after_early_stop(self) -> bool:
        """
        Bidirectional only: whether the join still runs after a timeout or the memory limit (default True). An interrupt always skips it.
        """

    @join_after_early_stop.setter
    def join_after_early_stop(self, arg0: bool) -> None: ...
    @property
    def label_container(self) -> LabelContainer:
        """
        Where the search keeps the labels at each node: LabelContainer.List (the default) or CostOrdered, which skips the dominance tests the costs rule out when the dominance implies an order on the costs, as the default component-wise dominance does. The same paths either way. BucketAlgorithmParams keep LabelBuckets, and solve() raises ValueError for another choice there.
        """

    @label_container.setter
    def label_container(self, arg0: LabelContainer) -> None: ...
    @property
    def limit_to_available_ram(self) -> bool:
        """
        Derive limit from currently-available system RAM.
        """

    @limit_to_available_ram.setter
    def limit_to_available_ram(self, arg0: bool) -> None: ...
    @property
    def limit_to_total_ram(self) -> bool:
        """
        Derive limit from total physical RAM.
        """

    @limit_to_total_ram.setter
    def limit_to_total_ram(self, arg0: bool) -> None: ...
    @property
    def max_admitted_labels_per_node(self) -> int:
        """
        KBest: the most labels each node keeps, at least 1 (a KBest solve with 0 raises ValueError): at a full node, a new label takes the place of the costliest when it costs less, and is dropped otherwise. It holds at the sinks too (the sources, backward), so a solve returns at most this many paths for each. The default, 1073741823 (no limit), keeps every label dominance keeps.
        """

    @max_admitted_labels_per_node.setter
    def max_admitted_labels_per_node(
        self, arg0: typing.SupportsInt | typing.SupportsIndex
    ) -> None: ...
    @property
    def max_extended_labels_per_node(self) -> int: ...
    @max_extended_labels_per_node.setter
    def max_extended_labels_per_node(
        self, arg0: typing.SupportsInt | typing.SupportsIndex
    ) -> None: ...
    @property
    def max_iterations(self) -> int:
        """
        The most iterations of one main loop (default: no limit). For simple, pushing, astar, greedy, bound_guided_greedy and dominance_dive, an iteration is one label taken; for pulling, one node visited. The count starts again at each phase. For tabu and dominance_tabu, an iteration is one episode (a dive to a path), and max_iterations must be set: with no limit, or with 0, they run no episode. For dominance_improving_tabu, it counts the episodes after a first dive, which runs alone with 0. A solve it stops with labels still waiting ends 'truncated'.
        """

    @max_iterations.setter
    def max_iterations(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    @property
    def max_memory_gb(self) -> float:
        """
        Hard cap on process RSS in GiB (0 = unlimited). The solver stops early and returns whatever solutions have been found.
        """

    @max_memory_gb.setter
    def max_memory_gb(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def max_phases(self) -> int: ...
    @max_phases.setter
    def max_phases(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    @property
    def max_retained_labels(self) -> int:
        """
        The most labels a Solver (ResourceGraph.solver) keeps after a solve: a solve that ends with more releases them all. Default: no bound; 0 releases them after every solve.
        """

    @max_retained_labels.setter
    def max_retained_labels(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    @property
    def max_solutions(self) -> int: ...
    @max_solutions.setter
    def max_solutions(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    @property
    def memory_check_interval(self) -> int:
        """
        Main-loop iterations between RSS checks (default 50 000).
        """

    @memory_check_interval.setter
    def memory_check_interval(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    @property
    def memory_limit_fraction(self) -> float:
        """
        Fraction of RAM to use as limit (default 0.9).
        """

    @memory_limit_fraction.setter
    def memory_limit_fraction(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def memory_pressure_fraction(self) -> float:
        """
        RSS/limit fraction that triggers queue pruning (default 0.8).
        """

    @memory_pressure_fraction.setter
    def memory_pressure_fraction(
        self, arg0: typing.SupportsFloat | typing.SupportsIndex
    ) -> None: ...
    @property
    def memory_pressure_max_labels_per_node(self) -> int:
        """
        Max labels per node when under memory pressure (default 200).
        """

    @memory_pressure_max_labels_per_node.setter
    def memory_pressure_max_labels_per_node(
        self, arg0: typing.SupportsInt | typing.SupportsIndex
    ) -> None: ...
    @property
    def prune_by_incumbent(self) -> bool:
        """
        Whether a search drops a label that cannot lead to a path cheaper than the incumbent (default False). The incumbent is the cheapest path found so far, or the upper bound until one is found. A label is dropped when its cost plus its completion bound is at or above the incumbent. The prune never drops the cheapest path when the completion bound is valid, which needs an additive cost whose arcs each add their share, whatever the label; the solve tests this when it starts. Otherwise the cost alone is compared, which may drop the cheapest path, and result.proven is False ('incumbent_prune').
        """

    @prune_by_incumbent.setter
    def prune_by_incumbent(self, arg0: bool) -> None: ...
    @property
    def prune_by_threshold(self) -> bool:
        """
        Whether a search drops a label that cannot lead to a path cheaper than the solve's upper_bound (default False). A label is dropped when its cost plus a lower bound on the cost still to pay from its node is at or above upper_bound. The paths returned are the same; fewer labels are extended. With no upper_bound, only labels that cannot reach an end node are dropped. Every algorithm reads it, in every direction; bound_guided_greedy is meant to be used with it. The cost must be additive: every resource the cost reads uses TrivialCostFunction, or ValueCostFunction under an AdditionExtensionFunction with no min_value. Each arc must also add its share whatever the label, which the solve tests. If either fails, solve() raises ValueError when it starts.
        """

    @prune_by_threshold.setter
    def prune_by_threshold(self, arg0: bool) -> None: ...
    @property
    def release_after_solve(self) -> bool:
        """
        If true (default), release label memory after solve(). A Solver (ResourceGraph.solver) ignores it: it keeps its labels for its next solve, as many as max_retained_labels.
        """

    @release_after_solve.setter
    def release_after_solve(self, arg0: bool) -> None: ...
    @property
    def seed(self) -> int:
        """
        Seed of the random generator behind tabu_random_noise (default 0).
        """

    @seed.setter
    def seed(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    @property
    def tabu_exempt_node_ids(self) -> set[int]:
        """
        Nodes whose arcs tabu never makes tabu: an arc that starts or ends at one of them stays usable (default: none). Assign the whole set: the value read is a copy, so add() on it changes nothing.
        """

    @tabu_exempt_node_ids.setter
    def tabu_exempt_node_ids(
        self, arg0: collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]
    ) -> None: ...
    @property
    def tabu_random_noise(self) -> bool:
        """
        Whether each tabu tenure is moved at random by -1, 0 or +1 when an arc is made tabu (default True). The draws come from seed.
        """

    @tabu_random_noise.setter
    def tabu_random_noise(self, arg0: bool) -> None: ...
    @property
    def tabu_tenure(self) -> int:
        """
        The tabu searches' base tenure: an arc made tabu stays tabu for the next tabu_tenure - 1 episodes, plus an adaptive extra (default 5).
        """

    @tabu_tenure.setter
    def tabu_tenure(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    @property
    def timeout_s(self) -> float:
        """
        Wall-clock timeout in seconds; solve() returns early when elapsed >= timeout_s (default: inf).
        """

    @timeout_s.setter
    def timeout_s(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def tolerance(self) -> float:
        """
        Numerical tolerance for cost comparisons (default 1e-9).
        """

    @tolerance.setter
    def tolerance(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...

class BucketAlgorithmParams(AlgorithmParams):
    bucket_resource_type: str
    def __copy__(self) -> BucketAlgorithmParams:
        """
        A copy of every field, the bucket fields included, independent of these params.
        """

    def __deepcopy__(self, memo: dict) -> BucketAlgorithmParams:
        """
        A copy of every field, independent of these params: the same as __copy__.
        """

    def __init__(self) -> None: ...
    @property
    def bucket_resource_index(self) -> int: ...
    @bucket_resource_index.setter
    def bucket_resource_index(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    @property
    def bucket_width(self) -> int: ...
    @bucket_width.setter
    def bucket_width(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    @property
    def sort_resource_index(self) -> int: ...
    @sort_resource_index.setter
    def sort_resource_index(self, arg0: typing.SupportsInt | typing.SupportsIndex) -> None: ...

class Column:
    def __init__(self) -> None: ...
    def to_arrays(self) -> tuple:
        """
        Return (cost, row_indices, row_coefficients) as numpy arrays (int64 indices, float64 coefficients) — avoids per-Row Python overhead.
        """

    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class Graph:
    def __init__(self) -> None: ...
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def _add_rows_bulk(self, rows: typing.Annotated[numpy.typing.ArrayLike, numpy.float64]) -> None:
        """
        Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. The array must be sorted by arc_id (column 0).
        """

    def add_arc(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> Arc: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> Node: ...
    def add_rows_to_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex, rows: collections.abc.Sequence[Row]
    ) -> bool:
        """
        Append rows to an arc's rows. Returns false if arc_id is invalid.
        """

    def arc_ids(self) -> list[int]: ...
    @typing.overload
    def force_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    @typing.overload
    def force_arc(self, arc: Arc) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    def get_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> Arc | None:
        """
        The arc with this id, or None if there is none or it is removed.
        """

    def get_arcs(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> list[Arc]: ...
    def get_node(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> Node | None:
        """
        The node with this id, or None if there is none.
        """

    def get_removed_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> Arc | None:
        """
        The removed arc with this id, or None if no removed arc has it.
        """

    def is_sink(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def is_source(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def next_arc_id(self) -> int:
        """
        Return the next arc ID that will be assigned by add_arc().
        """

    def node_ids(self) -> list[int]: ...
    def number_of_arcs(self) -> int: ...
    def number_of_nodes(self) -> int: ...
    @typing.overload
    def remove_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def remove_arc(self, arc: Arc) -> bool: ...
    def remove_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def remove_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def removed_arc_ids(self) -> list[int]: ...
    def reserve(
        self,
        n_nodes: typing.SupportsInt | typing.SupportsIndex,
        n_arcs: typing.SupportsInt | typing.SupportsIndex,
    ) -> None:
        """
        Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.
        """

    @typing.overload
    def restore_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def restore_arc(self, arc: Arc) -> bool: ...
    def restore_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def restore_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def sink_node_ids(self) -> list[int]: ...
    @typing.overload
    def sort_nodes(self) -> None: ...
    @typing.overload
    def sort_nodes(self, comp: collections.abc.Callable) -> None: ...
    def source_node_ids(self) -> list[int]: ...
    def to_string(self, print_arcs: bool = False) -> str: ...

class _real_resource_graph(Graph):
    def __init__(self) -> None: ...
    def _add_arcs_bulk(
        self,
        consumptions: collections.abc.Sequence[
            tuple[collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]]]
        ],
        origin_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        destination_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        costs: collections.abc.Sequence[typing.SupportsFloat | typing.SupportsIndex],
        rows: collections.abc.Sequence[collections.abc.Sequence[Row]],
    ) -> None: ...
    def _add_nodes_bulk(
        self,
        nodes: collections.abc.Sequence[
            tuple[typing.SupportsInt | typing.SupportsIndex, bool, bool]
        ],
    ) -> None: ...
    def _make_solver(self, algorithm: Algorithm, params: AlgorithmParams) -> _Solver:
        """
        Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.
        """

    def add_arc(
        self,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]]
        ],
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> Arc: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> Node: ...
    def add_real_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real,
        cost_function: rcspp._core.resource.CostFunction_real,
        dominance_function: rcspp._core.resource.DominanceFunction_real,
    ) -> None: ...
    def check_model(self, direction: SearchDirection = SearchDirection.Bidirectional) -> list[str]:
        """
        Run, without solving, the model checks that a search in `direction` needs. Returns one string per problem found; empty when the model is ready for that search.
        """

    def clone(
        self, include_rows: bool = True, clone_removed_arcs: bool = False
    ) -> _real_resource_graph:
        """
        Clone this ResourceGraph. Arc IDs are stable across the clone. The clone has an independent remove/restore state.
        """

    def is_connected(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> bool: ...
    def remove_infeasible_arcs(self) -> None: ...
    def solve(
        self,
        algorithm: Algorithm = Algorithm.Simple,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex = ...,
        params: AlgorithmParams = ...,
        preprocess: bool = True,
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> SolveResult: ...
    def update_arc(
        self,
        arc: Arc,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]]
        ],
        cost: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...
    def update_reduced_costs(
        self,
        duals: typing.Annotated[numpy.typing.ArrayLike, numpy.float64],
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> None: ...

class _real_int_node:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    @property
    def id(self) -> int: ...
    @property
    def sink(self) -> bool: ...
    @property
    def source(self) -> bool: ...

class _real_int_arc:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def destination(self) -> _real_int_node: ...
    def origin(self) -> _real_int_node: ...
    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def id(self) -> int: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class _real_int_graph:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def _add_rows_bulk(self, rows: typing.Annotated[numpy.typing.ArrayLike, numpy.float64]) -> None:
        """
        Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. The array must be sorted by arc_id (column 0).
        """

    def add_rows_to_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex, rows: collections.abc.Sequence[Row]
    ) -> bool:
        """
        Append rows to an arc's rows. Returns false if arc_id is invalid.
        """

    def arc_ids(self) -> list[int]: ...
    @typing.overload
    def force_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    @typing.overload
    def force_arc(self, arc: _real_int_arc) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    def get_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> _real_int_arc | None:
        """
        The arc with this id, or None if there is none or it is removed.
        """

    def get_arcs(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> list[_real_int_arc]: ...
    def get_node(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> _real_int_node | None:
        """
        The node with this id, or None if there is none.
        """

    def get_removed_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_arc | None:
        """
        The removed arc with this id, or None if no removed arc has it.
        """

    def is_sink(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def is_source(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def next_arc_id(self) -> int:
        """
        Return the next arc ID that will be assigned by add_arc().
        """

    def node_ids(self) -> list[int]: ...
    def number_of_arcs(self) -> int: ...
    def number_of_nodes(self) -> int: ...
    @typing.overload
    def remove_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def remove_arc(self, arc: _real_int_arc) -> bool: ...
    def remove_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def remove_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def removed_arc_ids(self) -> list[int]: ...
    def reserve(
        self,
        n_nodes: typing.SupportsInt | typing.SupportsIndex,
        n_arcs: typing.SupportsInt | typing.SupportsIndex,
    ) -> None:
        """
        Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.
        """

    @typing.overload
    def restore_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def restore_arc(self, arc: _real_int_arc) -> bool: ...
    def restore_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def restore_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def sink_node_ids(self) -> list[int]: ...
    @typing.overload
    def sort_nodes(self) -> None: ...
    @typing.overload
    def sort_nodes(self, comp: collections.abc.Callable) -> None: ...
    def source_node_ids(self) -> list[int]: ...
    def to_string(self, print_arcs: bool = False) -> str: ...

class _real_int_resource_graph(_real_int_graph):
    def __init__(self) -> None: ...
    def _add_arcs_bulk(
        self,
        consumptions: collections.abc.Sequence[
            tuple[
                collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
                collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            ]
        ],
        origin_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        destination_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        costs: collections.abc.Sequence[typing.SupportsFloat | typing.SupportsIndex],
        rows: collections.abc.Sequence[collections.abc.Sequence[Row]],
    ) -> None: ...
    def _add_nodes_bulk(
        self,
        nodes: collections.abc.Sequence[
            tuple[typing.SupportsInt | typing.SupportsIndex, bool, bool]
        ],
    ) -> None: ...
    def _make_solver(self, algorithm: Algorithm, params: AlgorithmParams) -> _Solver:
        """
        Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.
        """

    def add_arc(
        self,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
        ],
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> _real_int_arc: ...
    def add_int_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_int,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_int,
        cost_function: rcspp._core.resource.CostFunction_int,
        dominance_function: rcspp._core.resource.DominanceFunction_int,
    ) -> None: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> _real_int_node: ...
    def add_real_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real,
        cost_function: rcspp._core.resource.CostFunction_real,
        dominance_function: rcspp._core.resource.DominanceFunction_real,
    ) -> None: ...
    def check_model(self, direction: SearchDirection = SearchDirection.Bidirectional) -> list[str]:
        """
        Run, without solving, the model checks that a search in `direction` needs. Returns one string per problem found; empty when the model is ready for that search.
        """

    def clone(
        self, include_rows: bool = True, clone_removed_arcs: bool = False
    ) -> _real_int_resource_graph:
        """
        Clone this ResourceGraph. Arc IDs are stable across the clone. The clone has an independent remove/restore state.
        """

    def is_connected(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> bool: ...
    def remove_infeasible_arcs(self) -> None: ...
    def solve(
        self,
        algorithm: Algorithm = Algorithm.Simple,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex = ...,
        params: AlgorithmParams = ...,
        preprocess: bool = True,
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> SolveResult: ...
    def update_arc(
        self,
        arc: _real_int_arc,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
        ],
        cost: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...
    def update_reduced_costs(
        self,
        duals: typing.Annotated[numpy.typing.ArrayLike, numpy.float64],
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> None: ...

class _real_real_set_node:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    @property
    def id(self) -> int: ...
    @property
    def sink(self) -> bool: ...
    @property
    def source(self) -> bool: ...

class _real_real_set_arc:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def destination(self) -> _real_real_set_node: ...
    def origin(self) -> _real_real_set_node: ...
    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def id(self) -> int: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class _real_real_set_graph:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def _add_rows_bulk(self, rows: typing.Annotated[numpy.typing.ArrayLike, numpy.float64]) -> None:
        """
        Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. The array must be sorted by arc_id (column 0).
        """

    def add_rows_to_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex, rows: collections.abc.Sequence[Row]
    ) -> bool:
        """
        Append rows to an arc's rows. Returns false if arc_id is invalid.
        """

    def arc_ids(self) -> list[int]: ...
    @typing.overload
    def force_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    @typing.overload
    def force_arc(self, arc: _real_real_set_arc) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    def get_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_real_set_arc | None:
        """
        The arc with this id, or None if there is none or it is removed.
        """

    def get_arcs(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> list[_real_real_set_arc]: ...
    def get_node(
        self, node_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_real_set_node | None:
        """
        The node with this id, or None if there is none.
        """

    def get_removed_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_real_set_arc | None:
        """
        The removed arc with this id, or None if no removed arc has it.
        """

    def is_sink(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def is_source(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def next_arc_id(self) -> int:
        """
        Return the next arc ID that will be assigned by add_arc().
        """

    def node_ids(self) -> list[int]: ...
    def number_of_arcs(self) -> int: ...
    def number_of_nodes(self) -> int: ...
    @typing.overload
    def remove_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def remove_arc(self, arc: _real_real_set_arc) -> bool: ...
    def remove_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def remove_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def removed_arc_ids(self) -> list[int]: ...
    def reserve(
        self,
        n_nodes: typing.SupportsInt | typing.SupportsIndex,
        n_arcs: typing.SupportsInt | typing.SupportsIndex,
    ) -> None:
        """
        Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.
        """

    @typing.overload
    def restore_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def restore_arc(self, arc: _real_real_set_arc) -> bool: ...
    def restore_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def restore_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def sink_node_ids(self) -> list[int]: ...
    @typing.overload
    def sort_nodes(self) -> None: ...
    @typing.overload
    def sort_nodes(self, comp: collections.abc.Callable) -> None: ...
    def source_node_ids(self) -> list[int]: ...
    def to_string(self, print_arcs: bool = False) -> str: ...

class _real_real_set_resource_graph(_real_real_set_graph):
    def __init__(self) -> None: ...
    def _add_arcs_bulk(
        self,
        consumptions: collections.abc.Sequence[
            tuple[
                collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
                ],
            ]
        ],
        origin_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        destination_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        costs: collections.abc.Sequence[typing.SupportsFloat | typing.SupportsIndex],
        rows: collections.abc.Sequence[collections.abc.Sequence[Row]],
    ) -> None: ...
    def _add_nodes_bulk(
        self,
        nodes: collections.abc.Sequence[
            tuple[typing.SupportsInt | typing.SupportsIndex, bool, bool]
        ],
    ) -> None: ...
    def _make_solver(self, algorithm: Algorithm, params: AlgorithmParams) -> _Solver:
        """
        Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.
        """

    def add_arc(
        self,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
            ],
        ],
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> _real_real_set_arc: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> _real_real_set_node: ...
    def add_real_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real,
        cost_function: rcspp._core.resource.CostFunction_real,
        dominance_function: rcspp._core.resource.DominanceFunction_real,
    ) -> None: ...
    def add_real_set_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real_set,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real_set,
        cost_function: rcspp._core.resource.CostFunction_real_set,
        dominance_function: rcspp._core.resource.DominanceFunction_real_set,
    ) -> None: ...
    def check_model(self, direction: SearchDirection = SearchDirection.Bidirectional) -> list[str]:
        """
        Run, without solving, the model checks that a search in `direction` needs. Returns one string per problem found; empty when the model is ready for that search.
        """

    def clone(
        self, include_rows: bool = True, clone_removed_arcs: bool = False
    ) -> _real_real_set_resource_graph:
        """
        Clone this ResourceGraph. Arc IDs are stable across the clone. The clone has an independent remove/restore state.
        """

    def is_connected(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> bool: ...
    def remove_infeasible_arcs(self) -> None: ...
    def solve(
        self,
        algorithm: Algorithm = Algorithm.Simple,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex = ...,
        params: AlgorithmParams = ...,
        preprocess: bool = True,
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> SolveResult: ...
    def update_arc(
        self,
        arc: _real_real_set_arc,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
            ],
        ],
        cost: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...
    def update_reduced_costs(
        self,
        duals: typing.Annotated[numpy.typing.ArrayLike, numpy.float64],
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> None: ...

class _real_int_set_node:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    @property
    def id(self) -> int: ...
    @property
    def sink(self) -> bool: ...
    @property
    def source(self) -> bool: ...

class _real_int_set_arc:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def destination(self) -> _real_int_set_node: ...
    def origin(self) -> _real_int_set_node: ...
    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def id(self) -> int: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class _real_int_set_graph:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def _add_rows_bulk(self, rows: typing.Annotated[numpy.typing.ArrayLike, numpy.float64]) -> None:
        """
        Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. The array must be sorted by arc_id (column 0).
        """

    def add_rows_to_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex, rows: collections.abc.Sequence[Row]
    ) -> bool:
        """
        Append rows to an arc's rows. Returns false if arc_id is invalid.
        """

    def arc_ids(self) -> list[int]: ...
    @typing.overload
    def force_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    @typing.overload
    def force_arc(self, arc: _real_int_set_arc) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    def get_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_set_arc | None:
        """
        The arc with this id, or None if there is none or it is removed.
        """

    def get_arcs(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> list[_real_int_set_arc]: ...
    def get_node(
        self, node_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_set_node | None:
        """
        The node with this id, or None if there is none.
        """

    def get_removed_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_set_arc | None:
        """
        The removed arc with this id, or None if no removed arc has it.
        """

    def is_sink(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def is_source(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def next_arc_id(self) -> int:
        """
        Return the next arc ID that will be assigned by add_arc().
        """

    def node_ids(self) -> list[int]: ...
    def number_of_arcs(self) -> int: ...
    def number_of_nodes(self) -> int: ...
    @typing.overload
    def remove_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def remove_arc(self, arc: _real_int_set_arc) -> bool: ...
    def remove_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def remove_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def removed_arc_ids(self) -> list[int]: ...
    def reserve(
        self,
        n_nodes: typing.SupportsInt | typing.SupportsIndex,
        n_arcs: typing.SupportsInt | typing.SupportsIndex,
    ) -> None:
        """
        Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.
        """

    @typing.overload
    def restore_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def restore_arc(self, arc: _real_int_set_arc) -> bool: ...
    def restore_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def restore_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def sink_node_ids(self) -> list[int]: ...
    @typing.overload
    def sort_nodes(self) -> None: ...
    @typing.overload
    def sort_nodes(self, comp: collections.abc.Callable) -> None: ...
    def source_node_ids(self) -> list[int]: ...
    def to_string(self, print_arcs: bool = False) -> str: ...

class _real_int_set_resource_graph(_real_int_set_graph):
    def __init__(self) -> None: ...
    def _add_arcs_bulk(
        self,
        consumptions: collections.abc.Sequence[
            tuple[
                collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
                ],
            ]
        ],
        origin_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        destination_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        costs: collections.abc.Sequence[typing.SupportsFloat | typing.SupportsIndex],
        rows: collections.abc.Sequence[collections.abc.Sequence[Row]],
    ) -> None: ...
    def _add_nodes_bulk(
        self,
        nodes: collections.abc.Sequence[
            tuple[typing.SupportsInt | typing.SupportsIndex, bool, bool]
        ],
    ) -> None: ...
    def _make_solver(self, algorithm: Algorithm, params: AlgorithmParams) -> _Solver:
        """
        Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.
        """

    def add_arc(
        self,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> _real_int_set_arc: ...
    def add_int_set_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_int_set,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_int_set,
        cost_function: rcspp._core.resource.CostFunction_int_set,
        dominance_function: rcspp._core.resource.DominanceFunction_int_set,
    ) -> None: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> _real_int_set_node: ...
    def add_real_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real,
        cost_function: rcspp._core.resource.CostFunction_real,
        dominance_function: rcspp._core.resource.DominanceFunction_real,
    ) -> None: ...
    def check_model(self, direction: SearchDirection = SearchDirection.Bidirectional) -> list[str]:
        """
        Run, without solving, the model checks that a search in `direction` needs. Returns one string per problem found; empty when the model is ready for that search.
        """

    def clone(
        self, include_rows: bool = True, clone_removed_arcs: bool = False
    ) -> _real_int_set_resource_graph:
        """
        Clone this ResourceGraph. Arc IDs are stable across the clone. The clone has an independent remove/restore state.
        """

    def is_connected(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> bool: ...
    def remove_infeasible_arcs(self) -> None: ...
    def solve(
        self,
        algorithm: Algorithm = Algorithm.Simple,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex = ...,
        params: AlgorithmParams = ...,
        preprocess: bool = True,
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> SolveResult: ...
    def update_arc(
        self,
        arc: _real_int_set_arc,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        cost: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...
    def update_reduced_costs(
        self,
        duals: typing.Annotated[numpy.typing.ArrayLike, numpy.float64],
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> None: ...

class _real_bitset_node:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    @property
    def id(self) -> int: ...
    @property
    def sink(self) -> bool: ...
    @property
    def source(self) -> bool: ...

class _real_bitset_arc:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def destination(self) -> _real_bitset_node: ...
    def origin(self) -> _real_bitset_node: ...
    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def id(self) -> int: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class _real_bitset_graph:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def _add_rows_bulk(self, rows: typing.Annotated[numpy.typing.ArrayLike, numpy.float64]) -> None:
        """
        Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. The array must be sorted by arc_id (column 0).
        """

    def add_rows_to_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex, rows: collections.abc.Sequence[Row]
    ) -> bool:
        """
        Append rows to an arc's rows. Returns false if arc_id is invalid.
        """

    def arc_ids(self) -> list[int]: ...
    @typing.overload
    def force_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    @typing.overload
    def force_arc(self, arc: _real_bitset_arc) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    def get_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> _real_bitset_arc | None:
        """
        The arc with this id, or None if there is none or it is removed.
        """

    def get_arcs(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> list[_real_bitset_arc]: ...
    def get_node(
        self, node_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_bitset_node | None:
        """
        The node with this id, or None if there is none.
        """

    def get_removed_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_bitset_arc | None:
        """
        The removed arc with this id, or None if no removed arc has it.
        """

    def is_sink(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def is_source(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def next_arc_id(self) -> int:
        """
        Return the next arc ID that will be assigned by add_arc().
        """

    def node_ids(self) -> list[int]: ...
    def number_of_arcs(self) -> int: ...
    def number_of_nodes(self) -> int: ...
    @typing.overload
    def remove_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def remove_arc(self, arc: _real_bitset_arc) -> bool: ...
    def remove_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def remove_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def removed_arc_ids(self) -> list[int]: ...
    def reserve(
        self,
        n_nodes: typing.SupportsInt | typing.SupportsIndex,
        n_arcs: typing.SupportsInt | typing.SupportsIndex,
    ) -> None:
        """
        Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.
        """

    @typing.overload
    def restore_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def restore_arc(self, arc: _real_bitset_arc) -> bool: ...
    def restore_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def restore_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def sink_node_ids(self) -> list[int]: ...
    @typing.overload
    def sort_nodes(self) -> None: ...
    @typing.overload
    def sort_nodes(self, comp: collections.abc.Callable) -> None: ...
    def source_node_ids(self) -> list[int]: ...
    def to_string(self, print_arcs: bool = False) -> str: ...

class _real_bitset_resource_graph(_real_bitset_graph):
    def __init__(self) -> None: ...
    def _add_arcs_bulk(
        self,
        consumptions: collections.abc.Sequence[
            tuple[
                collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
                ],
            ]
        ],
        origin_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        destination_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        costs: collections.abc.Sequence[typing.SupportsFloat | typing.SupportsIndex],
        rows: collections.abc.Sequence[collections.abc.Sequence[Row]],
    ) -> None: ...
    def _add_nodes_bulk(
        self,
        nodes: collections.abc.Sequence[
            tuple[typing.SupportsInt | typing.SupportsIndex, bool, bool]
        ],
    ) -> None: ...
    def _make_solver(self, algorithm: Algorithm, params: AlgorithmParams) -> _Solver:
        """
        Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.
        """

    def add_arc(
        self,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> _real_bitset_arc: ...
    def add_bitset_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_bitset,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_bitset,
        cost_function: rcspp._core.resource.CostFunction_bitset,
        dominance_function: rcspp._core.resource.DominanceFunction_bitset,
    ) -> None: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> _real_bitset_node: ...
    def add_real_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real,
        cost_function: rcspp._core.resource.CostFunction_real,
        dominance_function: rcspp._core.resource.DominanceFunction_real,
    ) -> None: ...
    def check_model(self, direction: SearchDirection = SearchDirection.Bidirectional) -> list[str]:
        """
        Run, without solving, the model checks that a search in `direction` needs. Returns one string per problem found; empty when the model is ready for that search.
        """

    def clone(
        self, include_rows: bool = True, clone_removed_arcs: bool = False
    ) -> _real_bitset_resource_graph:
        """
        Clone this ResourceGraph. Arc IDs are stable across the clone. The clone has an independent remove/restore state.
        """

    def is_connected(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> bool: ...
    def remove_infeasible_arcs(self) -> None: ...
    def solve(
        self,
        algorithm: Algorithm = Algorithm.Simple,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex = ...,
        params: AlgorithmParams = ...,
        preprocess: bool = True,
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> SolveResult: ...
    def update_arc(
        self,
        arc: _real_bitset_arc,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        cost: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...
    def update_reduced_costs(
        self,
        duals: typing.Annotated[numpy.typing.ArrayLike, numpy.float64],
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> None: ...

class _real_int_real_set_node:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    @property
    def id(self) -> int: ...
    @property
    def sink(self) -> bool: ...
    @property
    def source(self) -> bool: ...

class _real_int_real_set_arc:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def destination(self) -> _real_int_real_set_node: ...
    def origin(self) -> _real_int_real_set_node: ...
    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def id(self) -> int: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class _real_int_real_set_graph:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def _add_rows_bulk(self, rows: typing.Annotated[numpy.typing.ArrayLike, numpy.float64]) -> None:
        """
        Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. The array must be sorted by arc_id (column 0).
        """

    def add_rows_to_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex, rows: collections.abc.Sequence[Row]
    ) -> bool:
        """
        Append rows to an arc's rows. Returns false if arc_id is invalid.
        """

    def arc_ids(self) -> list[int]: ...
    @typing.overload
    def force_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    @typing.overload
    def force_arc(self, arc: _real_int_real_set_arc) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    def get_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_real_set_arc | None:
        """
        The arc with this id, or None if there is none or it is removed.
        """

    def get_arcs(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> list[_real_int_real_set_arc]: ...
    def get_node(
        self, node_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_real_set_node | None:
        """
        The node with this id, or None if there is none.
        """

    def get_removed_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_real_set_arc | None:
        """
        The removed arc with this id, or None if no removed arc has it.
        """

    def is_sink(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def is_source(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def next_arc_id(self) -> int:
        """
        Return the next arc ID that will be assigned by add_arc().
        """

    def node_ids(self) -> list[int]: ...
    def number_of_arcs(self) -> int: ...
    def number_of_nodes(self) -> int: ...
    @typing.overload
    def remove_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def remove_arc(self, arc: _real_int_real_set_arc) -> bool: ...
    def remove_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def remove_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def removed_arc_ids(self) -> list[int]: ...
    def reserve(
        self,
        n_nodes: typing.SupportsInt | typing.SupportsIndex,
        n_arcs: typing.SupportsInt | typing.SupportsIndex,
    ) -> None:
        """
        Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.
        """

    @typing.overload
    def restore_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def restore_arc(self, arc: _real_int_real_set_arc) -> bool: ...
    def restore_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def restore_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def sink_node_ids(self) -> list[int]: ...
    @typing.overload
    def sort_nodes(self) -> None: ...
    @typing.overload
    def sort_nodes(self, comp: collections.abc.Callable) -> None: ...
    def source_node_ids(self) -> list[int]: ...
    def to_string(self, print_arcs: bool = False) -> str: ...

class _real_int_real_set_resource_graph(_real_int_real_set_graph):
    def __init__(self) -> None: ...
    def _add_arcs_bulk(
        self,
        consumptions: collections.abc.Sequence[
            tuple[
                collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
                collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
                ],
            ]
        ],
        origin_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        destination_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        costs: collections.abc.Sequence[typing.SupportsFloat | typing.SupportsIndex],
        rows: collections.abc.Sequence[collections.abc.Sequence[Row]],
    ) -> None: ...
    def _add_nodes_bulk(
        self,
        nodes: collections.abc.Sequence[
            tuple[typing.SupportsInt | typing.SupportsIndex, bool, bool]
        ],
    ) -> None: ...
    def _make_solver(self, algorithm: Algorithm, params: AlgorithmParams) -> _Solver:
        """
        Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.
        """

    def add_arc(
        self,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
            ],
        ],
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> _real_int_real_set_arc: ...
    def add_int_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_int,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_int,
        cost_function: rcspp._core.resource.CostFunction_int,
        dominance_function: rcspp._core.resource.DominanceFunction_int,
    ) -> None: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> _real_int_real_set_node: ...
    def add_real_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real,
        cost_function: rcspp._core.resource.CostFunction_real,
        dominance_function: rcspp._core.resource.DominanceFunction_real,
    ) -> None: ...
    def add_real_set_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real_set,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real_set,
        cost_function: rcspp._core.resource.CostFunction_real_set,
        dominance_function: rcspp._core.resource.DominanceFunction_real_set,
    ) -> None: ...
    def check_model(self, direction: SearchDirection = SearchDirection.Bidirectional) -> list[str]:
        """
        Run, without solving, the model checks that a search in `direction` needs. Returns one string per problem found; empty when the model is ready for that search.
        """

    def clone(
        self, include_rows: bool = True, clone_removed_arcs: bool = False
    ) -> _real_int_real_set_resource_graph:
        """
        Clone this ResourceGraph. Arc IDs are stable across the clone. The clone has an independent remove/restore state.
        """

    def is_connected(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> bool: ...
    def remove_infeasible_arcs(self) -> None: ...
    def solve(
        self,
        algorithm: Algorithm = Algorithm.Simple,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex = ...,
        params: AlgorithmParams = ...,
        preprocess: bool = True,
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> SolveResult: ...
    def update_arc(
        self,
        arc: _real_int_real_set_arc,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
            ],
        ],
        cost: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...
    def update_reduced_costs(
        self,
        duals: typing.Annotated[numpy.typing.ArrayLike, numpy.float64],
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> None: ...

class _real_int_int_set_node:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    @property
    def id(self) -> int: ...
    @property
    def sink(self) -> bool: ...
    @property
    def source(self) -> bool: ...

class _real_int_int_set_arc:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def destination(self) -> _real_int_int_set_node: ...
    def origin(self) -> _real_int_int_set_node: ...
    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def id(self) -> int: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class _real_int_int_set_graph:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def _add_rows_bulk(self, rows: typing.Annotated[numpy.typing.ArrayLike, numpy.float64]) -> None:
        """
        Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. The array must be sorted by arc_id (column 0).
        """

    def add_rows_to_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex, rows: collections.abc.Sequence[Row]
    ) -> bool:
        """
        Append rows to an arc's rows. Returns false if arc_id is invalid.
        """

    def arc_ids(self) -> list[int]: ...
    @typing.overload
    def force_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    @typing.overload
    def force_arc(self, arc: _real_int_int_set_arc) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    def get_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_int_set_arc | None:
        """
        The arc with this id, or None if there is none or it is removed.
        """

    def get_arcs(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> list[_real_int_int_set_arc]: ...
    def get_node(
        self, node_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_int_set_node | None:
        """
        The node with this id, or None if there is none.
        """

    def get_removed_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_int_set_arc | None:
        """
        The removed arc with this id, or None if no removed arc has it.
        """

    def is_sink(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def is_source(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def next_arc_id(self) -> int:
        """
        Return the next arc ID that will be assigned by add_arc().
        """

    def node_ids(self) -> list[int]: ...
    def number_of_arcs(self) -> int: ...
    def number_of_nodes(self) -> int: ...
    @typing.overload
    def remove_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def remove_arc(self, arc: _real_int_int_set_arc) -> bool: ...
    def remove_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def remove_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def removed_arc_ids(self) -> list[int]: ...
    def reserve(
        self,
        n_nodes: typing.SupportsInt | typing.SupportsIndex,
        n_arcs: typing.SupportsInt | typing.SupportsIndex,
    ) -> None:
        """
        Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.
        """

    @typing.overload
    def restore_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def restore_arc(self, arc: _real_int_int_set_arc) -> bool: ...
    def restore_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def restore_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def sink_node_ids(self) -> list[int]: ...
    @typing.overload
    def sort_nodes(self) -> None: ...
    @typing.overload
    def sort_nodes(self, comp: collections.abc.Callable) -> None: ...
    def source_node_ids(self) -> list[int]: ...
    def to_string(self, print_arcs: bool = False) -> str: ...

class _real_int_int_set_resource_graph(_real_int_int_set_graph):
    def __init__(self) -> None: ...
    def _add_arcs_bulk(
        self,
        consumptions: collections.abc.Sequence[
            tuple[
                collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
                collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
                ],
            ]
        ],
        origin_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        destination_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        costs: collections.abc.Sequence[typing.SupportsFloat | typing.SupportsIndex],
        rows: collections.abc.Sequence[collections.abc.Sequence[Row]],
    ) -> None: ...
    def _add_nodes_bulk(
        self,
        nodes: collections.abc.Sequence[
            tuple[typing.SupportsInt | typing.SupportsIndex, bool, bool]
        ],
    ) -> None: ...
    def _make_solver(self, algorithm: Algorithm, params: AlgorithmParams) -> _Solver:
        """
        Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.
        """

    def add_arc(
        self,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> _real_int_int_set_arc: ...
    def add_int_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_int,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_int,
        cost_function: rcspp._core.resource.CostFunction_int,
        dominance_function: rcspp._core.resource.DominanceFunction_int,
    ) -> None: ...
    def add_int_set_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_int_set,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_int_set,
        cost_function: rcspp._core.resource.CostFunction_int_set,
        dominance_function: rcspp._core.resource.DominanceFunction_int_set,
    ) -> None: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> _real_int_int_set_node: ...
    def add_real_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real,
        cost_function: rcspp._core.resource.CostFunction_real,
        dominance_function: rcspp._core.resource.DominanceFunction_real,
    ) -> None: ...
    def check_model(self, direction: SearchDirection = SearchDirection.Bidirectional) -> list[str]:
        """
        Run, without solving, the model checks that a search in `direction` needs. Returns one string per problem found; empty when the model is ready for that search.
        """

    def clone(
        self, include_rows: bool = True, clone_removed_arcs: bool = False
    ) -> _real_int_int_set_resource_graph:
        """
        Clone this ResourceGraph. Arc IDs are stable across the clone. The clone has an independent remove/restore state.
        """

    def is_connected(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> bool: ...
    def remove_infeasible_arcs(self) -> None: ...
    def solve(
        self,
        algorithm: Algorithm = Algorithm.Simple,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex = ...,
        params: AlgorithmParams = ...,
        preprocess: bool = True,
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> SolveResult: ...
    def update_arc(
        self,
        arc: _real_int_int_set_arc,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        cost: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...
    def update_reduced_costs(
        self,
        duals: typing.Annotated[numpy.typing.ArrayLike, numpy.float64],
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> None: ...

class _real_int_set_bitset_node:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    @property
    def id(self) -> int: ...
    @property
    def sink(self) -> bool: ...
    @property
    def source(self) -> bool: ...

class _real_int_set_bitset_arc:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def destination(self) -> _real_int_set_bitset_node: ...
    def origin(self) -> _real_int_set_bitset_node: ...
    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def id(self) -> int: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class _real_int_set_bitset_graph:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def _add_rows_bulk(self, rows: typing.Annotated[numpy.typing.ArrayLike, numpy.float64]) -> None:
        """
        Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. The array must be sorted by arc_id (column 0).
        """

    def add_rows_to_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex, rows: collections.abc.Sequence[Row]
    ) -> bool:
        """
        Append rows to an arc's rows. Returns false if arc_id is invalid.
        """

    def arc_ids(self) -> list[int]: ...
    @typing.overload
    def force_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    @typing.overload
    def force_arc(self, arc: _real_int_set_bitset_arc) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    def get_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_set_bitset_arc | None:
        """
        The arc with this id, or None if there is none or it is removed.
        """

    def get_arcs(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> list[_real_int_set_bitset_arc]: ...
    def get_node(
        self, node_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_set_bitset_node | None:
        """
        The node with this id, or None if there is none.
        """

    def get_removed_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_set_bitset_arc | None:
        """
        The removed arc with this id, or None if no removed arc has it.
        """

    def is_sink(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def is_source(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def next_arc_id(self) -> int:
        """
        Return the next arc ID that will be assigned by add_arc().
        """

    def node_ids(self) -> list[int]: ...
    def number_of_arcs(self) -> int: ...
    def number_of_nodes(self) -> int: ...
    @typing.overload
    def remove_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def remove_arc(self, arc: _real_int_set_bitset_arc) -> bool: ...
    def remove_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def remove_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def removed_arc_ids(self) -> list[int]: ...
    def reserve(
        self,
        n_nodes: typing.SupportsInt | typing.SupportsIndex,
        n_arcs: typing.SupportsInt | typing.SupportsIndex,
    ) -> None:
        """
        Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.
        """

    @typing.overload
    def restore_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def restore_arc(self, arc: _real_int_set_bitset_arc) -> bool: ...
    def restore_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def restore_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def sink_node_ids(self) -> list[int]: ...
    @typing.overload
    def sort_nodes(self) -> None: ...
    @typing.overload
    def sort_nodes(self, comp: collections.abc.Callable) -> None: ...
    def source_node_ids(self) -> list[int]: ...
    def to_string(self, print_arcs: bool = False) -> str: ...

class _real_int_set_bitset_resource_graph(_real_int_set_bitset_graph):
    def __init__(self) -> None: ...
    def _add_arcs_bulk(
        self,
        consumptions: collections.abc.Sequence[
            tuple[
                collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
                ],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
                ],
            ]
        ],
        origin_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        destination_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        costs: collections.abc.Sequence[typing.SupportsFloat | typing.SupportsIndex],
        rows: collections.abc.Sequence[collections.abc.Sequence[Row]],
    ) -> None: ...
    def _add_nodes_bulk(
        self,
        nodes: collections.abc.Sequence[
            tuple[typing.SupportsInt | typing.SupportsIndex, bool, bool]
        ],
    ) -> None: ...
    def _make_solver(self, algorithm: Algorithm, params: AlgorithmParams) -> _Solver:
        """
        Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.
        """

    def add_arc(
        self,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> _real_int_set_bitset_arc: ...
    def add_bitset_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_bitset,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_bitset,
        cost_function: rcspp._core.resource.CostFunction_bitset,
        dominance_function: rcspp._core.resource.DominanceFunction_bitset,
    ) -> None: ...
    def add_int_set_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_int_set,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_int_set,
        cost_function: rcspp._core.resource.CostFunction_int_set,
        dominance_function: rcspp._core.resource.DominanceFunction_int_set,
    ) -> None: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> _real_int_set_bitset_node: ...
    def add_real_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real,
        cost_function: rcspp._core.resource.CostFunction_real,
        dominance_function: rcspp._core.resource.DominanceFunction_real,
    ) -> None: ...
    def check_model(self, direction: SearchDirection = SearchDirection.Bidirectional) -> list[str]:
        """
        Run, without solving, the model checks that a search in `direction` needs. Returns one string per problem found; empty when the model is ready for that search.
        """

    def clone(
        self, include_rows: bool = True, clone_removed_arcs: bool = False
    ) -> _real_int_set_bitset_resource_graph:
        """
        Clone this ResourceGraph. Arc IDs are stable across the clone. The clone has an independent remove/restore state.
        """

    def is_connected(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> bool: ...
    def remove_infeasible_arcs(self) -> None: ...
    def solve(
        self,
        algorithm: Algorithm = Algorithm.Simple,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex = ...,
        params: AlgorithmParams = ...,
        preprocess: bool = True,
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> SolveResult: ...
    def update_arc(
        self,
        arc: _real_int_set_bitset_arc,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        cost: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...
    def update_reduced_costs(
        self,
        duals: typing.Annotated[numpy.typing.ArrayLike, numpy.float64],
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> None: ...

class _real_int_real_set_int_set_bitset_node:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    @property
    def id(self) -> int: ...
    @property
    def sink(self) -> bool: ...
    @property
    def source(self) -> bool: ...

class _real_int_real_set_int_set_bitset_arc:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def destination(self) -> _real_int_real_set_int_set_bitset_node: ...
    def origin(self) -> _real_int_real_set_int_set_bitset_node: ...
    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def id(self) -> int: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class _real_int_real_set_int_set_bitset_graph:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def _add_rows_bulk(self, rows: typing.Annotated[numpy.typing.ArrayLike, numpy.float64]) -> None:
        """
        Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. The array must be sorted by arc_id (column 0).
        """

    def add_rows_to_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex, rows: collections.abc.Sequence[Row]
    ) -> bool:
        """
        Append rows to an arc's rows. Returns false if arc_id is invalid.
        """

    def arc_ids(self) -> list[int]: ...
    @typing.overload
    def force_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    @typing.overload
    def force_arc(self, arc: _real_int_real_set_int_set_bitset_arc) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    def get_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_real_set_int_set_bitset_arc | None:
        """
        The arc with this id, or None if there is none or it is removed.
        """

    def get_arcs(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> list[_real_int_real_set_int_set_bitset_arc]: ...
    def get_node(
        self, node_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_real_set_int_set_bitset_node | None:
        """
        The node with this id, or None if there is none.
        """

    def get_removed_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _real_int_real_set_int_set_bitset_arc | None:
        """
        The removed arc with this id, or None if no removed arc has it.
        """

    def is_sink(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def is_source(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def next_arc_id(self) -> int:
        """
        Return the next arc ID that will be assigned by add_arc().
        """

    def node_ids(self) -> list[int]: ...
    def number_of_arcs(self) -> int: ...
    def number_of_nodes(self) -> int: ...
    @typing.overload
    def remove_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def remove_arc(self, arc: _real_int_real_set_int_set_bitset_arc) -> bool: ...
    def remove_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def remove_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def removed_arc_ids(self) -> list[int]: ...
    def reserve(
        self,
        n_nodes: typing.SupportsInt | typing.SupportsIndex,
        n_arcs: typing.SupportsInt | typing.SupportsIndex,
    ) -> None:
        """
        Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.
        """

    @typing.overload
    def restore_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def restore_arc(self, arc: _real_int_real_set_int_set_bitset_arc) -> bool: ...
    def restore_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def restore_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def sink_node_ids(self) -> list[int]: ...
    @typing.overload
    def sort_nodes(self) -> None: ...
    @typing.overload
    def sort_nodes(self, comp: collections.abc.Callable) -> None: ...
    def source_node_ids(self) -> list[int]: ...
    def to_string(self, print_arcs: bool = False) -> str: ...

class _real_int_real_set_int_set_bitset_resource_graph(_real_int_real_set_int_set_bitset_graph):
    def __init__(self) -> None: ...
    def _add_arcs_bulk(
        self,
        consumptions: collections.abc.Sequence[
            tuple[
                collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
                collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
                ],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
                ],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
                ],
            ]
        ],
        origin_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        destination_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        costs: collections.abc.Sequence[typing.SupportsFloat | typing.SupportsIndex],
        rows: collections.abc.Sequence[collections.abc.Sequence[Row]],
    ) -> None: ...
    def _add_nodes_bulk(
        self,
        nodes: collections.abc.Sequence[
            tuple[typing.SupportsInt | typing.SupportsIndex, bool, bool]
        ],
    ) -> None: ...
    def _make_solver(self, algorithm: Algorithm, params: AlgorithmParams) -> _Solver:
        """
        Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.
        """

    def add_arc(
        self,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
            ],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> _real_int_real_set_int_set_bitset_arc: ...
    def add_bitset_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_bitset,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_bitset,
        cost_function: rcspp._core.resource.CostFunction_bitset,
        dominance_function: rcspp._core.resource.DominanceFunction_bitset,
    ) -> None: ...
    def add_int_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_int,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_int,
        cost_function: rcspp._core.resource.CostFunction_int,
        dominance_function: rcspp._core.resource.DominanceFunction_int,
    ) -> None: ...
    def add_int_set_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_int_set,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_int_set,
        cost_function: rcspp._core.resource.CostFunction_int_set,
        dominance_function: rcspp._core.resource.DominanceFunction_int_set,
    ) -> None: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> _real_int_real_set_int_set_bitset_node: ...
    def add_real_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real,
        cost_function: rcspp._core.resource.CostFunction_real,
        dominance_function: rcspp._core.resource.DominanceFunction_real,
    ) -> None: ...
    def add_real_set_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real_set,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real_set,
        cost_function: rcspp._core.resource.CostFunction_real_set,
        dominance_function: rcspp._core.resource.DominanceFunction_real_set,
    ) -> None: ...
    def check_model(self, direction: SearchDirection = SearchDirection.Bidirectional) -> list[str]:
        """
        Run, without solving, the model checks that a search in `direction` needs. Returns one string per problem found; empty when the model is ready for that search.
        """

    def clone(
        self, include_rows: bool = True, clone_removed_arcs: bool = False
    ) -> _real_int_real_set_int_set_bitset_resource_graph:
        """
        Clone this ResourceGraph. Arc IDs are stable across the clone. The clone has an independent remove/restore state.
        """

    def is_connected(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> bool: ...
    def remove_infeasible_arcs(self) -> None: ...
    def solve(
        self,
        algorithm: Algorithm = Algorithm.Simple,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex = ...,
        params: AlgorithmParams = ...,
        preprocess: bool = True,
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> SolveResult: ...
    def update_arc(
        self,
        arc: _real_int_real_set_int_set_bitset_arc,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
            ],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        cost: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...
    def update_reduced_costs(
        self,
        duals: typing.Annotated[numpy.typing.ArrayLike, numpy.float64],
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> None: ...

class _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_node:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    @property
    def id(self) -> int: ...
    @property
    def sink(self) -> bool: ...
    @property
    def source(self) -> bool: ...

class _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_arc:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def destination(
        self,
    ) -> _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_node: ...
    def origin(
        self,
    ) -> _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_node: ...
    @property
    def cost(self) -> float: ...
    @cost.setter
    def cost(self, arg0: typing.SupportsFloat | typing.SupportsIndex) -> None: ...
    @property
    def id(self) -> int: ...
    @property
    def rows(self) -> list[Row]: ...
    @rows.setter
    def rows(self, arg0: collections.abc.Sequence[Row]) -> None: ...

class _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_graph:
    def __repr__(self) -> str: ...
    def __str__(self) -> str: ...
    def _add_rows_bulk(self, rows: typing.Annotated[numpy.typing.ArrayLike, numpy.float64]) -> None:
        """
        Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. The array must be sorted by arc_id (column 0).
        """

    def add_rows_to_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex, rows: collections.abc.Sequence[Row]
    ) -> bool:
        """
        Append rows to an arc's rows. Returns false if arc_id is invalid.
        """

    def arc_ids(self) -> list[int]: ...
    @typing.overload
    def force_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    @typing.overload
    def force_arc(
        self,
        arc: _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_arc,
    ) -> list[int]:
        """
        Remove all other out-arcs from the arc's origin and all other in-arcs to its destination. Returns the ids of the removed arcs.
        """

    def get_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_arc | None:
        """
        The arc with this id, or None if there is none or it is removed.
        """

    def get_arcs(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> list[
        _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_arc
    ]: ...
    def get_node(
        self, node_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_node | None:
        """
        The node with this id, or None if there is none.
        """

    def get_removed_arc(
        self, arc_id: typing.SupportsInt | typing.SupportsIndex
    ) -> _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_arc | None:
        """
        The removed arc with this id, or None if no removed arc has it.
        """

    def is_sink(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def is_source(self, node_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    def next_arc_id(self) -> int:
        """
        Return the next arc ID that will be assigned by add_arc().
        """

    def node_ids(self) -> list[int]: ...
    def number_of_arcs(self) -> int: ...
    def number_of_nodes(self) -> int: ...
    @typing.overload
    def remove_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def remove_arc(
        self,
        arc: _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_arc,
    ) -> bool: ...
    def remove_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def remove_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def removed_arc_ids(self) -> list[int]: ...
    def reserve(
        self,
        n_nodes: typing.SupportsInt | typing.SupportsIndex,
        n_arcs: typing.SupportsInt | typing.SupportsIndex,
    ) -> None:
        """
        Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.
        """

    @typing.overload
    def restore_arc(self, arc_id: typing.SupportsInt | typing.SupportsIndex) -> bool: ...
    @typing.overload
    def restore_arc(
        self,
        arc: _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_arc,
    ) -> bool: ...
    def restore_arcs(
        self, arc_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex]
    ) -> list[int]: ...
    def restore_arcs_if(self, pred: collections.abc.Callable) -> list[int]: ...
    def sink_node_ids(self) -> list[int]: ...
    @typing.overload
    def sort_nodes(self) -> None: ...
    @typing.overload
    def sort_nodes(self, comp: collections.abc.Callable) -> None: ...
    def source_node_ids(self) -> list[int]: ...
    def to_string(self, print_arcs: bool = False) -> str: ...

class _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_resource_graph_base(
    _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_graph
):
    def _add_arcs_bulk(
        self,
        consumptions: collections.abc.Sequence[
            tuple[
                collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
                collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
                collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
                collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
                collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
                ],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
                ],
                collections.abc.Sequence[
                    tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
                ],
            ]
        ],
        origin_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        destination_ids: collections.abc.Sequence[typing.SupportsInt | typing.SupportsIndex],
        costs: collections.abc.Sequence[typing.SupportsFloat | typing.SupportsIndex],
        rows: collections.abc.Sequence[collections.abc.Sequence[Row]],
    ) -> None: ...
    def _add_nodes_bulk(
        self,
        nodes: collections.abc.Sequence[
            tuple[typing.SupportsInt | typing.SupportsIndex, bool, bool]
        ],
    ) -> None: ...
    def _make_solver(self, algorithm: Algorithm, params: AlgorithmParams) -> _Solver:
        """
        Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.
        """

    def add_arc(
        self,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
            ],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
        cost: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        rows: collections.abc.Sequence[Row] = [],
    ) -> _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_arc: ...
    def add_bitset_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_bitset,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_bitset,
        cost_function: rcspp._core.resource.CostFunction_bitset,
        dominance_function: rcspp._core.resource.DominanceFunction_bitset,
    ) -> None: ...
    def add_int_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_int,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_int,
        cost_function: rcspp._core.resource.CostFunction_int,
        dominance_function: rcspp._core.resource.DominanceFunction_int,
    ) -> None: ...
    def add_int_set_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_int_set,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_int_set,
        cost_function: rcspp._core.resource.CostFunction_int_set,
        dominance_function: rcspp._core.resource.DominanceFunction_int_set,
    ) -> None: ...
    def add_node(
        self,
        node_id: typing.SupportsInt | typing.SupportsIndex,
        source: bool = False,
        sink: bool = False,
    ) -> _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_node: ...
    def add_real_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real,
        cost_function: rcspp._core.resource.CostFunction_real,
        dominance_function: rcspp._core.resource.DominanceFunction_real,
    ) -> None: ...
    def add_real_set_resource(
        self,
        extension_function: rcspp._core.resource.ExtensionFunction_real_set,
        feasibility_function: rcspp._core.resource.FeasibilityFunction_real_set,
        cost_function: rcspp._core.resource.CostFunction_real_set,
        dominance_function: rcspp._core.resource.DominanceFunction_real_set,
    ) -> None: ...
    def check_model(self, direction: SearchDirection = SearchDirection.Bidirectional) -> list[str]:
        """
        Run, without solving, the model checks that a search in `direction` needs. Returns one string per problem found; empty when the model is ready for that search.
        """

    def clone(
        self, include_rows: bool = True, clone_removed_arcs: bool = False
    ) -> _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_resource_graph_base:
        """
        Clone this ResourceGraph. Arc IDs are stable across the clone. The clone has an independent remove/restore state.
        """

    def is_connected(
        self,
        origin_node_id: typing.SupportsInt | typing.SupportsIndex,
        destination_node_id: typing.SupportsInt | typing.SupportsIndex,
    ) -> bool: ...
    def remove_infeasible_arcs(self) -> None: ...
    def solve(
        self,
        algorithm: Algorithm = Algorithm.Simple,
        upper_bound: typing.SupportsFloat | typing.SupportsIndex = ...,
        params: AlgorithmParams = ...,
        preprocess: bool = True,
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> SolveResult: ...
    def update_arc(
        self,
        arc: _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_arc,
        resource_consumption: tuple[
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsFloat | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[tuple[typing.SupportsInt | typing.SupportsIndex]],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsFloat | typing.SupportsIndex]]
            ],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
            collections.abc.Sequence[
                tuple[collections.abc.Set[typing.SupportsInt | typing.SupportsIndex]]
            ],
        ],
        cost: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...
    def update_reduced_costs(
        self,
        duals: typing.Annotated[numpy.typing.ArrayLike, numpy.float64],
        cost_index: typing.SupportsInt | typing.SupportsIndex = 0,
    ) -> None: ...

class _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_resource_graph(
    _tc_real_int_penalized_real_penalized_int_finite_state_real_set_int_set_bitset_resource_graph_base
):
    def __init__(self) -> None: ...
    def _add_finite_state(
        self,
        machine: rcspp._core.resource.FiniteStateMachine,
        corrected_dominance: bool,
        letters_left: collections.abc.Mapping[
            typing.SupportsInt | typing.SupportsIndex, typing.SupportsInt | typing.SupportsIndex
        ],
        sources: collections.abc.Set[typing.SupportsInt | typing.SupportsIndex],
    ) -> None: ...
    def _add_penalized_range_penalized_int(
        self,
        minimum: typing.SupportsInt | typing.SupportsIndex,
        below: rcspp._core.resource.Penalty_int | None,
        maximum: typing.SupportsInt | typing.SupportsIndex,
        above: rcspp._core.resource.Penalty_int | None,
        min_at: collections.abc.Set[typing.SupportsInt | typing.SupportsIndex],
    ) -> None: ...
    def _add_penalized_window_penalized_int(
        self,
        windows: collections.abc.Mapping[
            typing.SupportsInt | typing.SupportsIndex,
            tuple[
                typing.SupportsInt | typing.SupportsIndex, typing.SupportsInt | typing.SupportsIndex
            ],
        ],
        late: rcspp._core.resource.Penalty_int | None,
        default_max: typing.SupportsInt | typing.SupportsIndex | None = None,
    ) -> None: ...
    def _add_penalized_range_penalized_real(
        self,
        minimum: typing.SupportsFloat | typing.SupportsIndex,
        below: rcspp._core.resource.Penalty_real | None,
        maximum: typing.SupportsFloat | typing.SupportsIndex,
        above: rcspp._core.resource.Penalty_real | None,
        min_at: collections.abc.Set[typing.SupportsInt | typing.SupportsIndex],
    ) -> None: ...
    def _add_penalized_window_penalized_real(
        self,
        windows: collections.abc.Mapping[
            typing.SupportsInt | typing.SupportsIndex,
            tuple[
                typing.SupportsFloat | typing.SupportsIndex,
                typing.SupportsFloat | typing.SupportsIndex,
            ],
        ],
        late: rcspp._core.resource.Penalty_real | None,
        default_max: typing.SupportsFloat | typing.SupportsIndex | None = None,
    ) -> None: ...

def check_interrupted() -> None:
    """
    Raise KeyboardInterrupt if a SIGINT was received since the last solve.
    """
