# Changelog

Notable changes to rcspp. There has been no release yet, so everything below is **Unreleased**.
Each entry says what an existing model or caller sees differently.
New features are summarised, with a pointer to where they are documented.

## Unreleased

### Behaviour changes

- **Greedy runs on the labelling kernel**, as a dive: depth first, the cheapest child first,
  keeping every feasible label until it is extended, and storing none at the nodes
  (`parts::DepthFirstSchedule`, `AdmitAll`, `KeepWhileWaiting`). It
  draws the same labels, in the same order, and returns the same paths as before, with these
  differences:
  - **`max_iterations` counts the labels taken**, as in every labelling search; it counted dives.
    A Greedy budget of 5 now takes 5 labels, a fraction of one dive, and returns fewer paths, often
    none.
  - It applies **`max_extended_labels_per_node`** (with `max_phases`), **`prune_by_incumbent`**,
    memory pressure, and drops a label of infinite cost, as every labelling search does; Greedy
    ignored them.
  - A dive whose last path reaches `max_solutions` ends `Complete`, as every labelling search does,
    not `MaxSolutions`: it has tried every path.
  - The second, empty extension of a dive's last label at a dead end is gone.
  - `strategy::Diversification<>` gives its inner search 20 iterations a solve for each node of
    the graph, and never fewer than 1000, which a labelling search counts in labels taken, instead
    of 20 (dives, for Greedy). On the golden instances it returns what it did; where 20 dives ran
    out, the inner search now goes further, and a path longer than 1000 arcs is still found.
  - An inner solve takes fewer labels than `memory_check_interval` on any graph under 2,500 nodes,
    so it does not read the memory itself: `strategy::Diversification<>` reads it after each inner
    solve, and stops at the limit (`MemoryLimit`). The old Greedy read it every 4096 steps.

  `GreedyAlgorithm` and `rcspp/algorithm/greedy.hpp` are gone, with no alias: `strategy::Greedy` is
  a descriptor of the kernel's parts, solved as before (`graph.solve<strategy::Greedy>(params)`,
  `create_algorithm<strategy::Greedy>`); in Python, `algorithm="greedy"` is unchanged.
- **The tabu searches run on the labelling kernel**: Greedy's dive, with a child filter that drops
  a child reached along a tabu arc unless every child is (`parts::TabuChildFilter`), run episode
  after episode by a driver (`parts::TabuEpisodes`, `parts::ImprovingTabuEpisodes`) that makes each
  path's arcs tabu, as soft arcs of the search's mask. They draw the same labels, in the same
  order, and return the same paths and status as before; `max_iterations` still counts episodes.
  Like every labelling search, they now apply `max_extended_labels_per_node`, `prune_by_incumbent`
  and memory pressure, read a mask set with `Algorithm::set_arc_mask`, and look at the stop
  conditions before each label they take (every 4096 steps before). The memory is read every
  `memory_check_interval` labels the solve's episodes take together (50,000 by default), so
  episodes shorter than that still reach a check. With `max_iterations = 0`, Improving Tabu runs
  its construction alone and returns its path, as documented; it ran nothing, since the solve's
  loop read 0 as a budget spent before the first run (Tabu still runs no episode). A solve that
  made an arc tabu
  is not a proof (`ProofLoss::HeuristicDriver`), and `is_optimal()` of Improving Tabu now answers
  `proven`, true only when its first dive proves that no path exists below the upper bound (none
  at all, with no upper bound). `TabuSearchAlgorithm`,
  `ImprovingTabuSearch`, `BacktrackingDiveAlgorithm` and their headers are gone, with no alias:
  `strategy::Tabu` and `strategy::ImprovingTabu` are descriptors, solved as before; in Python,
  `algorithm="tabu"` is unchanged.
- **Diversification leaves arcs out through an arc mask**, not by removing them from a copy of the
  graph: the inner algorithm reads a mask whose tabu arcs are hard. No copy is made, and an arc
  whose tenure runs out keeps its place among its node's arcs; before, it was put back last, so
  later dives tried a node's arcs in another order. The golden runs return what they did. Each
  solve now starts with no arc tabu and no extra tenure; before, both carried over from one solve
  on the same object to the next. A mask set with `Algorithm::set_arc_mask` is now read too.
- **No path passes through a source or continues past a sink, in any algorithm.** A path starts
  at a source and ends at a sink, with neither strictly inside it. Before, every algorithm could
  extend a label into a source, and `pulling` and `greedy` (with the tabu and diversification
  searches) could extend one out of a sink. On a graph with several sources, answers can change.
  See "What every algorithm returns" in `docs/advanced/algorithms.md`.
- **`add_arc` refuses an arc into a source or out of a sink**, which no path could use:
  `std::invalid_argument` in C++ (`Graph::add_arc`, and so `ResourceGraph::add_arc`), `ValueError`
  in Python when the buffered arcs are sent to the graph, which then adds none of the arcs
  buffered with it and keeps later arc ids matching. A model with such an arc used to build,
  and now fails when it is built. Model a depot that a route passes through as separate source and
  sink nodes, as the VRP example does.
- **Breaking: a strategy is a descriptor, not a class.** A solve names a struct of
  `rcspp::strategy`: `graph.solve<strategy::Simple>(params)`, likewise `strategy::AStar`,
  `Pushing`, `Pulling`, `Greedy`, `Tabu`, `ImprovingTabu` and `Diversification<Inner>` (Greedy by
  default). `SimpleDominanceAlgorithm`, `AStarDominanceAlgorithm`, `PushingDominanceAlgorithm` and
  `PullingDominanceAlgorithm` are gone, with no alias, and so are the heuristics' classes but
  `DiversificationSearch` (see the Greedy and tabu entries above), which
  `strategy::Diversification` names as its `algorithm`. `ResourceGraph::create_algorithm<Strategy, LabelContainerType,
  CostResourceType, CriticalResourceType>(params)` returns
  `std::unique_ptr<Algorithm<ResourceType, LabelContainerType>>`, built for `params.direction`
  from the strategy's parts; `solve` takes its template parameters in the same order, so the
  container now comes before the cost type. `create_algorithm` takes no constructor arguments
  besides the params: `DiversificationSearch` gets its inner strategy from its descriptor. In
  Python, `algorithm="bidirectional"` and `Algorithm.Bidirectional` are gone: use
  `direction="bidirectional"` with any labelling algorithm.
- **A bidirectional search runs one phase, whatever `max_phases` is.** With a finite
  `max_iterations`, one that stopped with labels waiting used to start another phase, which only
  restarted the iteration count and ran the join again; `max_iterations` now caps the whole
  bidirectional search. The warning on `max_phases > 1` already said it runs one phase.
- **`preprocess` only says whether a solve may reduce the graph.** A backward or bidirectional
  search runs the model checks its direction needs before any preprocessing, whatever `preprocess`
  says, and also when `Algorithm::solve` is called directly; a model that fails them is refused
  with `ModelRefused`. Forward solves are unchanged: they need no check.
- **`NgPathExtensionFunction` reads the node it adds from the arc's endpoints, and ignores the
  arc's value. This is a breaking change outside the ng-route case.** Before, it added the arc's
  value, normally `{origin}`, to the memory. It also stores the memory already narrowed by the node
  arrived at, which makes dominance stronger: on R101 with ng(8) the forward search extends 34 475
  labels instead of 190 339.
  - For the ng-route condition (`forbidden(v) = {v}` on `IntersectionFeasibilityFunction`) with
    arcs carrying `{origin}`, the optimum is unchanged. The set of columns a forward ng pricing
    solve returns can differ.
  - Otherwise results can change. An arc value other than `{origin}` is now ignored, including an
    empty one, which used to leave the memory empty and ng inert. A forbidden set other than `{v}`
    now tests a memory already narrowed by the node arrived at, so a node forgotten on arrival no
    longer counts: in the example in `tests/cpp/test_ng_forward.hpp`, -1 becomes -10.
- **`MinMaxFeasibilityFunction(min, max, merge_by_increasing_value)` is removed.** The flag only
  chose the direction of `can_be_merged`, which no algorithm called before this release; the join
  test now follows the extension the function is paired with. Drop the third argument:
  `MinMaxFeasibilityFunction(min, max)`.
- **`AlgorithmBaseParams::diversification_tenure` is now `non_improving_episodes_before_growth`**
  (C++ only): the number of episodes in a row that do not improve the best cost before
  `strategy::ImprovingTabu` grows its adaptive tabu tenure. `DiversificationSearch` never read it.
- **`can_be_merged` is now `can_be_joined`**, on feasibility functions, resources and
  compositions, to match the join it serves. An override of your own must be renamed; it is only
  called when the function's `join_rule()` is `JoinRule::Custom`. `TrivialFeasibilityFunction`
  and `TimeWindowFeasibilityFunction` no longer override it: their rules, `AlwaysTrue` and
  `ValueOrder`, decide without it.
- **`TimeWindowExtensionFunction::extend_back` returns a deadline.** It computes
  `min(latest[origin], deadline - arc_time)`, the latest time a label can leave the arc's origin
  and still meet the deadline it carries. Before, it added the travel time. No algorithm called
  it before this release.
- **Renamed, with no alias.** Code that names the old spelling, or overrides it, no longer
  compiles; Python code that passes an old keyword or reads an old attribute raises.
  - `Preprocessor::remove_arc` is `should_remove_arc`: it only answers, where
    `Graph::remove_arc` removes.
  - The values of `AlgorithmStatus` are in CapWords, as in Python: `Complete`, `Timeout`,
    `MaxSolutions`, `Interrupted` and `MemoryLimit`. `MAX_PHASES` is `Truncated` (`to_string`:
    `"truncated"`): a solve that left labels unextended, because it used up its phases, a
    bidirectional search abandoned labels, or a heuristic spent its budget.
  - `Algorithm::prepareNextPhase` is `prepare_next_phase`. Rename your overrides.
  - `Algorithm::get_labels_at_sinks` is `labels_at_end_nodes`: going backward, it returns
    the labels at the sources.
  - `Graph::track_modifications` is `mark_unmodified`: it clears the modified flag.
  - `ResourceGraph::process_feasibility` is `remove_infeasible_arcs`, in C++ and in Python, where
    it was `preprocess_feasibility`.
  - Fields of `AlgorithmBaseParams`, in C++ and in Python: `stop_after_X_solutions` is
    `max_solutions` and `num_max_phases` is `max_phases`, after the statuses they cause;
    `num_labels_to_extend_by_node` is `max_extended_labels_per_node`, a cap that applies in each
    phase; `forbidden_tabu` is `tabu_exempt_node_ids`: it lists the nodes whose arcs are never made
    tabu. In C++ only, `prune_based_on_upper_bound_` is `prune_by_incumbent`.
  - `range_buckets` is `bucket_width`, on `BucketAlgorithmParams` in Python and on the
    `LabelBuckets` constructor, and `LabelBuckets::suggest_range` is `suggest_bucket_width`: it is
    the width of a bucket along its resource, not a number of buckets.
  - `ContainDominanceFunction` is `SupersetDominanceFunction`, `InclusionDominanceFunction` is
    `SubsetDominanceFunction`, and `SubtractExtensionFunction` is `DifferenceExtensionFunction`,
    in C++ and in Python, with their headers. The first two names were synonyms for opposite
    rules; the new ones say which set dominates.
  - Python keywords: `id` is `node_id`, `arc_id` or `column_id` (`add_node`, `get_node`,
    `get_arc`, and the pool's `get`, `get_activity` and `get_entry`); `origin_id` and
    `destination_id` are `origin_node_id` and `destination_node_id` (`add_arc`, `get_arcs`), as
    on `ResourceGraph`; the pool's `col_ids` is `column_ids`, and `update_activity(basis_ids)` is
    `update_activity(basis_column_ids)`.
  - The LP arrays have one vocabulary: `column_costs`, `column_starts`, `row_indices` and
    `row_coefficients`. That changes the keywords of `SharedPricingPool.add_from_lp_arrays`,
    which were `col_costs`, `row_starts`, `col_indices` and `col_values`, and its views
    (`column_costs_view`, `column_starts_view`, `row_indices_view`, `row_coefficients_view`).
  - `ComponentTypeIndex_v` is `component_type_index_v`, and `ComponentInitializerTypeTuple_t` is
    `component_initializer_type_tuple_t`: a trait's `_v` and `_t` are in snake_case, as in the
    standard library. The traits `ComponentTypeIndex` and `ComponentInitializerTypeTuple` keep
    their names.
  - `Algorithm`'s members and hooks, which a subclass overrides or reads: `number_of_labels` is
    `number_of_waiting_labels`, `extract_remaining_solutions` is `record_remaining_solutions`,
    `extract_solution(label)` is `record_solution` and `extract_solution(cost, arc_ids, end)` is
    `record_path`, `memory_limit_reached` is `check_memory`; `best_cost_upper_bound_` is
    `incumbent_`, `cost_upper_bound_` is `upper_bound_` and `effective_max_labels_per_node_` is
    `quota_`; `should_stop(iteration)` is `should_end_loop`, `num_extended_labels_` is
    `number_of_extended_labels_` and `last_solve_complete_` is `last_solve_proven_`.
    `initialize` is protected: only `solve` calls it.
  - The params' "no limit", `MAX_INT`, is `kNoLimit`.
  - The direction policies' `arcs`, `terminals`, `is_terminal` and `apply_start` are `out_arcs`,
    `end_nodes`, `is_end_node` and `set_start`, named for what they are in the direction's own
    sense.
  - `split_off_excess_labels` is `detail::split_off_excess`.
  - Headers moved: `rcspp/algorithm/label_buckets.hpp` is `rcspp/label/label_buckets.hpp`, with
    `LabelList` in `rcspp/label/label_list.hpp`; `rcspp/algorithm/tabu_list.hpp` is
    `rcspp/algorithm/tabu/tabu_list.hpp`.
- **Removed: API that did nothing, could not be used, or duplicated another name.**
  - `AlgorithmBaseParams::use_pool`, in C++ and Python: nothing read it, so setting it to `false`
    changed nothing.
  - `ReachableCompositionExtensionFunction`, whose constructor always threw.
  - `Graph::get_nodes_size()` and `get_arcs_size()`: use `get_number_of_nodes()` and
    `get_number_of_arcs()`, which return the same values.
  - Python `ResourceGraph.get_nodes_size()` and `get_arcs_size()`: use `number_of_nodes()` and
    `number_of_arcs()`, which flush the buffers first and so count every node and arc.
  - `FilteredSolutionPool.size()` in Python: use `len()`.
  - `Algorithm::all_labels_processed()`, `is_resource_base_composition_v` and
    `ResourceCompositionTypeConcept`, which nothing used.
  - `Algorithm::path_to_string()`, `print_`, `nb_dominated_labels_` and `total_full_extend_time_`,
    which nothing called or read.
- **`FilteredSolutionPool::price` keeps only reduced costs below `-1e-9` by default**, in C++ and
  in the binding, where it used to be `0.0`. The Python pools already used `-1e-9`. The value is
  now one constant, `kDefaultPriceThreshold`, bound to Python as
  `rcspp._core.solution_pool.DEFAULT_PRICE_THRESHOLD`. A column whose reduced cost is negative
  only by rounding is no longer returned as improving.
- **Python `ResourceGraph.to_string()` leaves the arcs out by default**, as in C++. `repr()` of a
  `ResourceGraph` is now a one-line summary that does not flush the buffers, so it no longer
  raises when a buffered arc would be refused. `str()` is still `to_string()`.
- **Python `ResourceGraph()` takes no arguments.** `ResourceGraph(nx_graph)` imported the graph
  before any resource could be registered, so it always raised; the unused `**kwargs` go too.
  Register the resources, then call `from_networkx(G)`.
- **Removed from Python: `ResourceGraph.get_resource_factory()`, `Node.resource` and
  `Arc.extender`.** Their types are not bound, so they could only raise `TypeError`.
- **Python names each resource type once.** The bitset type is `"bitset"` everywhere, as
  `add_bitset_resource` already said: the function classes are `…_bitset`, and
  `create("bitset")` works. It used to be `"uint_bitset"` in some places, which no longer
  works. The types no bound graph uses (`uint`, `uint_set`, `size_t_set`, `size_t_bitset`) are
  no longer exported, nor are their function classes, which could not be used. Neither are the
  three graph classes whose first type is `int`, which a `ResourceGraph` could never pick: its
  first resource is real.
- **A\* bounds the objective, as the bidirectional search does.** Its lower bound on the cost
  still to pay is one Bellman–Ford run over each arc's share of the cost the labels carry, so it
  holds whichever components the cost function reads; it used to relax one cost slot,
  `heuristic_cost_index` of type `CostResourceType`, or `arc.cost` when that type was not in the
  composition. Where the objective is that slot, as in every model built in Python, nothing
  changes. On a negative-cost cycle A\* still orders by cost alone.
- **Removed with it:** `AStarAlgoBound<C>::Algo` (name `strategy::AStar`), A\*'s
  `CostResourceType` parameter and `AlgorithmBaseParams::heuristic_cost_index`.
- **Pulling checks whether a label ends at a sink before whether its cost is infinite**, as
  Simple and Pushing do. A label of infinite cost at a sink now stays in its container instead of
  being released. It is still never a solution, so no result changes.
- **A bidirectional search no longer spends an iteration on a label it drops** (dominated, or
  over the per-node quota), so `max_iterations` counts labels taken, as in the other searches. A
  search stopped by `max_iterations` does more work before it stops, and the memory checks, every
  `memory_check_interval` iterations, fall at other labels.
- **Removed: the strategy classes' hooks, and `DominanceAlgorithm`.** Simple, A\*, Pushing and
  Pulling, in every direction, are built from the labelling kernel's parts: a schedule, an
  admission rule, a retention and an observer, which a strategy's descriptor names (see "How the
  labelling algorithms are built" and "A strategy of one's own" in the algorithms guide). There is
  no `extend`, `extend_label`, `update_non_dominated_labels`, `remove_label`,
  `add_new_unprocessed_label` or `next_label_iterator` to override, no
  `non_dominated_labels_by_node_pos_`, and no class to derive from: a search of one's own is a
  descriptor, from the public parts of `rcspp::parts` or from parts of one's own. What the four
  strategies return, and the labels they extend, do not change. Gone with them:
  `DominanceAlgorithm` and its body, `NodeUnprocessedLabelsManager`, `LabelIteratorPair`,
  `HalfWayPolicy`, `Joiner`, `JoinOptions` (now internal, in `rcspp::detail`), and
  `DominanceAlgorithm`'s write-only counters
  (`nb_infeasible_labels_`, `nb_update_non_dom_iter_`, `nb_extend_iter_`, `total_extend_time_`,
  `total_update_non_dom_time_`).
- **A plain `cmake --install` installs the C++ library alone**: the library, its headers and the
  CMake package `find_package(rcspp)` reads. It no longer installs the Python extension and
  package, which the wheel build installs (`pip install .`), nor GoogleTest.
- **The Python VRP example (`examples/python/`) runs on `rcspp.column_generation`** instead of its
  own loop over a python-mip master: python-mip is no longer used. `solve_vrp.py` needs
  `--master highspy` or `--master gurobipy`, and solves the integer plan after the LP unless
  `--no-integer` is given; `python -m vrp` is gone, and so are the example's `VRP` class and
  `InstanceReader`. See `examples/python/vrp/README.md`.
- **The C++ VRP example (`examples/cpp/`) runs on the C++ column generation example**
  (`examples/column_generation/`) instead of its own loop over its own Gurobi master, and reads like
  the Python one. Its program is `rcspp-vrp`, which needs `--master highs` or `--master gurobi` and
  chooses the route relaxation at run time (`--relaxation none|ng|elementary`, `--ng-size`); it
  builds with `USE_COLUMN_GENERATION_EXAMPLE` and one of its master solvers. **`USE_VRP` is gone**,
  and so are the example's `VRP` class, `InstanceReader` and the engine benchmarks built on them
  (`rcspp-vrp-benchmark`, `rcspp-vrp-benchmark-large`, `rcspp-ng-cg-comparison`, the Boost
  subproblem) with their workflow. See `examples/cpp/vrp/README.md`.

### Added

- **How the labelling algorithms are built** (`docs/advanced/algorithms.md`) covers the heuristics,
  drivers, arc masks, the admission rules, the threshold prune and the proof record, with every
  strategy as an assembly of parts; `AGENT.md`'s file map lists the kernel's files.
- **A dive with dominance**: `strategy::DominanceDive` (`algorithm="dominance_dive"` in Python,
  `Algorithm.DominanceDive` is 8) is Greedy's order with the exact searches' admission and
  retention: the labels are kept at their nodes and compared there. It is the dive that reads
  `admission_rule`, so `KBest` or `Relaxed` make it keep fewer labels per node; with no budget
  and the exact rule it finds the optimum, in every direction. On fixed duals, at Greedy's budget
  of 20,000 labels, its best column was never dearer than Greedy's, and cheaper on 18 of 25 pricing
  graphs; it returns far fewer columns.
- **Tabu searches with dominance**: `strategy::DominanceTabu` and `strategy::DominanceImprovingTabu`
  (`algorithm="dominance_tabu"` and `"dominance_improving_tabu"` in Python, `Algorithm` values 9
  and 10) are Tabu and Improving Tabu with the exact searches' admission and retention, so they
  read `admission_rule`. Dominance holds within one episode; an episode still stops at its first
  path, and also returns the paths of the other labels then at the end nodes. A child reached
  along a tabu arc is admitted before the tabu filter drops it, so it can evict a sibling it
  dominates. On fixed duals, with 100 episodes, each beat its plain counterpart on all 25
  pricing graphs: a cheaper best column on 3 or 4, the same one with more columns per second on
  the others.
- **A warning when the admission rule is ignored**: building a strategy whose admission does not
  read `admission_rule` (Greedy, BoundGuidedGreedy, Tabu, ImprovingTabu: they keep every feasible
  label) under `Relaxed` or `KBest` logs a warning that names the dives that read it. An admission
  part says it reads the rule with `static constexpr bool reads_admission_rule = true`
  (`parts::reads_admission_rule_v`); a part of one's own that does not say reads as not reading it.
- **Bound-guided Greedy**: `strategy::BoundGuidedGreedy` (`algorithm="bound_guided_greedy"` in Python) is
  Greedy's dive with the children taken by cost plus completion bound (`parts::CostPlusBoundKey`),
  meant with `prune_by_threshold`. On fixed duals its best column was never dearer than plain
  Greedy's, and cheaper on four of 25 pricing graphs.
- **Greedy and the tabu searches search backward**: `strategy::Greedy`, `Tabu` and
  `ImprovingTabu` dive from the sinks when `direction` is `Backward` (`direction="backward"` in
  Python), with the model's backward semantics, as the labelling searches do; they still refuse a
  bidirectional search. On fixed duals, backward Tabu and Improving Tabu found cheaper best
  columns than forward ones on four of the five R2 and RC2 pricing graphs.
- **Threshold pruning**: `AlgorithmBaseParams::prune_by_threshold` (default off; in Python too)
  has a labelling search drop a label whose cost plus its completion bound (a Bellman–Ford run
  over the arcs' shares of the cost, from the end nodes) is at or above the solve's upper bound,
  with a margin of `tolerance`. The paths returned are unchanged; fewer labels are extended. Every
  labelling search reads it, the heuristics included, in every direction. It needs an additive
  cost (a floored addition is not one) on which every arc adds at least its share, as the solve
  tests on pairs of the model's arcs; another throws `std::invalid_argument` (`ValueError`) when the
  solve starts.
- **Relaxed and k-best admission**: `AlgorithmBaseParams::admission_rule` (`AdmissionRule` in
  Python) chooses how a labelling search keeps a new label at its node: `Exact` (dominance, the
  default), `Relaxed` (dominance over the components not in `dominance_ignored_components`) or
  `KBest` (dominance, then at most `max_admitted_labels_per_node` labels at each node, the cheapest). Every
  labelling search reads it, in every direction, and both sides of a bidirectional one. A relaxed
  or k-best solve is not proven (`proof_lost_by` is `relaxed_admission`), except at the rule's
  limit; `could_be_non_optimal()` says so. A component the model does not have, or a k of 0,
  throws `std::invalid_argument` (`ValueError`) when the solve starts. Leaving the bidirectional
  clock out of dominance turns the half-way point off (`HalfWayOff::ClockRelaxed`). In Python, a
  resource is named by its registration position.
- **Dominance over some components**: `DominanceMask` (`rcspp/algorithm/dominance_mask.hpp`)
  names components to leave out, numbered as the model checks number them; `LabelList` and
  `LabelBuckets` gain `is_dominated(label, mask)` and `remove_dominated_labels(label, mask)`,
  which compare component by component over the others, each by its own rule, in the
  container's direction. The exact tests are unchanged.
- **Drivers**: a descriptor may name a `driver` (`parts::Driver`), which runs its search several
  times in one solve, each run up to `max_phases` phases: it decides at the start whether to run,
  and after each run, reading how it ended (`parts::RunEnd`: a path recorded, no label left, or
  labels stored aside left after the last phase), whether to run again; between runs it may
  mask arcs, end each run at its first path, and start again from the start labels. A driven run
  counts no iterations (`max_iterations` is the driver's to read). A driver that changes the
  search records `ProofLoss::HeuristicDriver`. Forward and backward; not bidirectionally. See "A
  strategy of one's own" in `docs/advanced/algorithms.md`.
- **`SolveResult::proven` and `proof_lost_by`** (C++ and Python): whether the result is a proof
  that no better path exists, and why not. It is a proof when the status is `Complete` and nothing
  a finished search can still lose was lost (`ProofLoss`, in `rcspp/algorithm/proof_record.hpp`):
  no arc masked, an exact admission rule, no arc made tabu by a driver, no memory pressure, and
  no incumbent prune on a cost that is not additive. `proof_lost_by` names the status
  when the search did not finish, otherwise the first loss. A quota that cut nothing leaves the
  proof. `Algorithm::is_optimal()` now answers the same, so a masked solve, one with a relaxed
  admission rule, or one memory pressure trimmed is no longer reported optimal. See "Is the
  result a proof? `status` and `proven`" in `docs/advanced/algorithms.md`.
- **Arc masks** (`rcspp/algorithm/arc_mask.hpp`): `ArcMask` marks arcs, by id, hard (never used)
  or soft (to be avoided, which a child filter reads); `Algorithm::set_arc_mask` has every later
  solve leave the hard arcs out, as if they were not in the graph, without editing it, so arc ids
  and the bounds computed on the whole graph stay valid. `Graph::get_arc_id_bound` sizes a mask;
  an extension along a hard arc ends `parts::ExtensionOutcome::Masked` and draws no label. C++
  only. See "Leaving arcs out of a solve" in `docs/advanced/algorithms.md`.
- **The parts of a dive**, in `rcspp::parts`: `DepthFirstSchedule<ResourceType, KeyType, FilterType>` takes labels depth
  first, placing each label's children together, cheapest first (`CostKey`), after a filter
  (`KeepAllChildren` by default, or a `ChildFilter` of one's own); `AdmitAll` keeps every feasible
  label; `KeepWhileWaiting` stores none at the nodes, records a solution when its label at the sink
  is taken, and releases each label once it is extended (`releases_taken_labels`). `Retain<RetentionTemplate>`
  names a retention template in a descriptor. See "A strategy of one's own" in
  `docs/advanced/algorithms.md`.
- **`PathEvaluator`** (`rcspp/algorithm/path_evaluator.hpp`) replays a path, or a returned
  `Solution`, through the graph's resources as a forward search extends a label, and reports the
  first fault (`PathFault`): no arc, an arc the graph does not have, arcs that do not meet, not
  from a source or not to a sink, an arc the look-ahead refuses, an infeasible label, node ids or
  a cost that disagree with the path. It checks what any search returns, a heuristic's included.
  See "Checking a path" in `docs/cpp/beginner_api.md`.
- **A strategy of one's own**: a descriptor that names its schedule, and optionally its
  admission rule, retention, observer and interleave, from `rcspp::parts` or of one's own, solves
  as a built-in strategy does, in every direction it does not refuse (`backward = false`,
  `bidirectional = false`). `create_algorithm` checks each part against its concept
  (`parts::Schedule`, `Admission`, `Retention`, `Observer`, `Interleave`) and names the first that
  fails. `rcspp::test_support::optimum_problem<Strategy>(graph, params)`
  (`rcspp/test_support/optimum_problem.hpp`) checks an exact strategy against forward Simple, in
  every direction it searches. See "A strategy of one's own" in `docs/advanced/algorithms.md`.
- **Backward A\*, Pushing and Pulling**: `direction = SearchDirection::Backward` now works with
  `strategy::AStar`, `strategy::Pushing` and `strategy::Pulling` (in Python, `direction="backward"`
  with `astar`, `pushing` and `pulling`), as with Simple. Each finds the forward optimum; backward,
  Pushing and Pulling sweep the nodes in descending order, and A\* bounds the cost from a source.
  See "Search directions" in `docs/advanced/algorithms.md`.
- **Bidirectional A\*, Pushing and Pulling**: `direction = SearchDirection::Bidirectional` now
  works with `strategy::AStar`, `strategy::Pushing` and `strategy::Pulling` (in Python,
  `direction="bidirectional"` with `astar`, `pushing` and `pulling`), as with Simple.
  Each runs its own order on both halves, with the same half-way point and join, and finds the
  forward optimum: A\* takes each half's labels by cost plus that half's completion bound, and
  Pushing and Pulling sweep forward on one half and backward on the other. As in Simple's, a label
  the per-node quota or memory pressure cuts is abandoned, never extended; see "Quotas in a
  bidirectional search" in `docs/advanced/algorithms.md`.
- **A search direction**: `AlgorithmBaseParams::direction` (`SearchDirection::Forward` by
  default, `Backward`, `Bidirectional`), read through `Algorithm::direction()`.
  `strategy::Simple` searches backward, from the sinks; `create_algorithm` and `solve` build the
  class that does it.
  In Python, `solve(direction="forward" | "backward" | "bidirectional")`; an unsupported
  direction raises `ValueError`.
  An algorithm asked for a direction it does not search (`Algorithm::supported_directions()`)
  throws `std::invalid_argument` when it is created or solved, as does a backward search with a
  label container that declares no `with_direction<TargetDirection>()` (`LabelList` and
  `LabelBuckets` both do).
  A backward search returns complete paths in forward order. See "Search directions" in
  `docs/advanced/algorithms.md`.
- **Bidirectional labelling**: `strategy::Simple` with
  `direction = SearchDirection::Bidirectional`, the clock's type being the last template parameter
  of `solve` and `create_algorithm`, after the cost's, and defaulting to it.
  In Python, `simple` with `direction="bidirectional"`.
  Give it a `critical_resource_index` and a `half_way_point`: with the default `half_way_point = 0`
  the half-way point is off, and the solve does more work than a forward one and logs a warning
  saying so. A bidirectional search runs one phase, and its two searches interleave: the next label
  comes from whichever has tried fewer extensions. After a timeout or the memory limit it still runs
  its join, with the incumbent cutoff on, so it returns the improving paths the two halves hold;
  `join_after_early_stop = false` skips it, and so does an interrupt. With
  `prune_by_incumbent`, it prunes on lower bounds of the cost still to come, computed from
  the cost function itself, so they hold whichever components the objective reads. What it
  reports about its bound and its join is in `SolveResult::bidirectional`, a
  `BidirectionalStats`, empty from every other algorithm. See "Bidirectional search" in `docs/advanced/algorithms.md`.

- **Model checks for a backward and a bidirectional search** (`cpp/rcspp/validation/`):
  `BackwardExtensionCheck` and `JoinCheck`, which find a model whose backward semantics are
  missing or incoherent before any label exists. They read the whole model, removed arcs included.
  `ResourceGraph::check_model(direction)` runs the checks a search in that direction needs without
  solving and returns every problem. A `PreSolvePlan` built from a direction holds the checks that
  direction needs; its `enforce()` refuses a failing model with `ModelRefused` (a
  `std::runtime_error`) listing them.
  In Python, `check_model(direction="bidirectional")` returns the problems, and a refused solve
  raises `RuntimeError`.
  A check and a `Preprocessor` are both a `PreSolveStage`: a check only inspects the graph, a
  preprocessor runs on it and is undone after the search. See "Model checks" in
  `docs/advanced/algorithms.md`.
- **`CapacityExtensionFunction`** (C++ and Python, signed types only): additive forward and a
  threshold backward, which is what a bounded accumulation such as a capacity needs in a backward
  or bidirectional solve. It takes its capacity, `CapacityExtensionFunction(capacity)`, or in C++
  the per-node caps as a `NodeBounds` shared with its feasibility function.
- **`NodeBounds`** (C++, `rcspp/resource/functions/node_bounds.hpp`): per-node `[lower, upper]`
  bounds that a threshold extension and its feasibility function share, so the two cannot disagree.
  Build one with `make_node_bounds`. `MinMaxFeasibilityFunction`, `TimeWindowFeasibilityFunction`
  and `TimeWindowExtensionFunction` gain a constructor that takes one and a `bounds()` accessor;
  their other constructors are unchanged. The model checks refuse a threshold extension whose
  backward clamp at a node, or whose backward start at a sink, is not the largest value the
  feasibility function admits there, or that does not clamp or start at all. The clamps are
  observed, not declared: the checks run the extension on values beyond every bound, so a
  threshold extension of your own is checked however it is written, and must accept any value of
  its type. A feasibility function's floor is checked the same way, by asking its backward test.
- **Backward-semantics declarations** for custom functions, each with a default that keeps existing
  code compiling: `ExtensionFunction::directional_resource_kind()` and `start_back()`; on
  `FeasibilityFunction` `join_rule()` and `requires_nondecreasing()`; and
  `CostFunction::cost_kind()`. A composition `DominanceFunction` gains a `check_back_dominance()`
  whose default refuses, and a composition `CostFunction` an `is_additive()` whose default refuses:
  a backward label's cost is its suffix's, and the join adds the two halves' costs, so a cost that
  reads a threshold's value is refused. An accumulation whose halves the join adds, through its cost
  or its join test, must be a sum, which the checks verify by running the extension. The model
  checks refuse a model whose declarations are missing or incoherent, naming the component. A
  backward or bidirectional search is also refused a constraint a backward label cannot check
  exactly, a test of what the path has collected up to a node such as per-node caps on
  `SizeFeasibilityFunction` or per-node windows on an accumulating `MinMaxFeasibilityFunction`; and
  a backward search a source whose window opens after the value a forward label starts with. See
  "Model checks" in `docs/advanced/algorithms.md`.
- **`SolveResult.bidirectional`** (C++ and Python): a bidirectional solve's diagnostics,
  `half_way_used`, `half_way_off_reason` and `number_of_joined_paths`, as a
  `BidirectionalStats`; empty (`None` in Python) from every other algorithm.
- **ng-path in bidirectional solves.** `NgPathExtensionFunction` joins exactly with an
  `IntersectionFeasibilityFunction` that forbids `{v}` at each node; a visited set built with
  `UnionExtensionFunction` is refused by the model checks, naming the fix.
- **Presets**, one call per resource kind, each building its four function objects so that they
  agree (`rcspp/resource/presets.hpp`): `add_cost_resource`, `add_window_resource`,
  `add_capacity_resource`, `add_ng_path_resource` and `add_elementary_resource`, also in Python, in
  `rcspp.presets`. Only the cost preset prices its resource; a window or a capacity costs nothing.
  Each asserts at compile time that its extension declares a directional resource kind; C++ callers
  can assert the same of their own extensions with
  `rcspp::declares_directional_resource_kind_v<ExtensionFunctionType>`. The rest of a pairing is
  checked by the model checks.
- **`SolveResult.memory_pressure_triggered`** (C++ and Python), and
  `Algorithm::memory_pressure_was_triggered()`: whether memory pressure trimmed the solve, which a
  `complete` status does not rule out.
- **`Algorithm::get_number_of_extended_labels()`**: the labels the last solve extended, a
  machine-independent measure of work.
- **`SolveResult.extended_labels`** (C++ and Python): the same count on the result, so Python can
  read it. Every algorithm counts, in every direction; a bidirectional solve adds its two searches.
  C++'s `DiversificationSearch` reports 0.
- **The C++ pool classes have a public Python home**: `SolutionPool`, `FilteredSolutionPool`,
  `ColumnActivity` and `PricedColumn` are importable from `rcspp.pricing_pool`, with
  `DEFAULT_PRICE_THRESHOLD`. The docs no longer import from the private `rcspp._core`.
- **`AlgorithmParams.prune_by_incumbent` in Python.** The C++ field was not bound, so Python
  users could not turn pruning by the incumbent on.
- **Column generation, `rcspp.column_generation`**, in Python over rcspp's pricing search: a
  master problem over a master solver (`HighspyMasterSolver` or `GurobipyMasterSolver` on the
  user's own model, or a subclass of `MasterSolver`), a `GraphPricer` that prices a
  `ResourceGraph` through stages from heuristic to exact, and the `ColumnGeneration` loop with
  tolerances, initializations, statistics and hooks. The master solvers need their LP solver's
  package: `pip install rcspp[highspy]` or `rcspp[gurobipy]`.
- **A C++ column generation example** (`examples/column_generation/`), built with
  `-DUSE_COLUMN_GENERATION_EXAMPLE=ON` (off by default) and kept tested, not part of the library:
  nothing of it is installed, and the wheel does not have it. A column generation layer over the
  pricing engine: a master problem over a swappable master solver, a loop with statistics and
  hooks, tolerances and initializations. A master solver over Gurobi
  (`-DUSE_COLUMN_GENERATION_EXAMPLE_GUROBI=ON`), and a self-test that checks any master solver.
  `FindGUROBI.cmake` moves to `cmake/`, shared by the examples. A graph pricer that prices a
  `ResourceGraph` through stages, from the cheapest search to an exact one. A master solver over
  HiGHS (`-DUSE_COLUMN_GENERATION_EXAMPLE_HIGHS=ON`; HiGHS found installed, or else fetched).
  With `USE_PYTHON`, its bindings in `rcspp._core.cpp_column_generation` and the Python package
  `cpp_column_generation` over them (in the example's folder, not in rcspp), with master solvers
  over a user's highspy or gurobipy model. It also builds on its own over an installed rcspp; see
  `examples/column_generation/README.md`.
- **A column generation benchmark** (`benchmarks/column_generation/`), in the source tree only:
  not installed, not in the wheel. A runner per layer (`rcspp.column_generation`; when it is built,
  the C++ example through its bindings, and the same example in a C++ program of the benchmark,
  `cpp-native-solver`, with HiGHS or Gurobi from C++) does one run from options or a TOML file and
  writes its folder: the options, a record of the source, build, versions and machine, the result
  and the solution. A run picks its routes (`graph.relaxation`: none, ng-routes with `ng_size`,
  or elementary), its pricing stages, with label buckets by resource name (`bucket_width`,
  `bucket_resource`, `sort_resource`), and whether the searches preprocess the graph
  (`pricing.preprocess`); the options check refuses, before any run, a stage the search cannot run
  (a `tabu` stage without `max_iterations`, `greedy` or `tabu` in another direction than forward or
  with buckets). `benchmark.py` makes many runs from a benchmark file (named blocks, one or several
  matrices, rounds), each in its own process, and can resume, stop and time out runs. `summary.py`
  summarises a benchmark folder, and `analysis.py compare` compares two runs with an optional time rule.
  See `benchmarks/column_generation/README.md`.
- **The analysis of the benchmark's output** (`benchmarks/column_generation/analysis.py`, its own
  requirements: pandas and matplotlib): commands that read run folders and never run a solve.
  `compare` compares two runs; `convergence` draws runs' objective and best bound iteration after
  iteration, from their recorded iterations; `sweep` draws result fields against an option's values,
  a line per instance, with a table; `draw` draws a Solomon instance, alone or with a run's integer
  routes and their time windows, or its LP's flow on each arc. Each analysis writes a folder with
  its figures, their data, and a record of what it read and the command that makes it again. See
  `benchmarks/column_generation/ANALYSIS.md`.
- **A Python VRP example with several vehicle types** (`examples/python/solve_vehicle_types.py`):
  one pricing graph and one pricer per type, each type with its capacity, fixed cost per route,
  cost per distance, and optionally a longest route and a vehicle limit; the integer plan says how
  many vehicles of each type to use. `pricing_graph` in the VRP example takes a vehicle's capacity
  and costs; its defaults build the same graph as before. See `examples/python/vrp/README.md`.
- **A lower bound and early stops in column generation.** Each iteration of
  `rcspp.column_generation` gives the Lagrangian bound (`IterationInfo.lower_bound`), built from
  the pricers' `min_reduced_cost_bound` and their convexity rows; `ColumnGenerationResult.lower_bound`
  is the best of the run. `ColumnGenerationParams` stops a run on `cutoff`, `absolute_gap`,
  `relative_gap` or `integer_objective`, all off by default, each with its own status (`Cutoff`,
  `AbsoluteGapLimit`, `RelativeGapLimit`, `IntegerObjectiveGap`). The C++ column generation
  example has the same, in C++ and through its bindings. The column generation benchmark takes the
  four as `column_generation` options, with `instance.vehicles`, the row limiting the routes that
  the bound needs, and records `lower_bound` in `result.json`. See "The lower bound and early
  stops" in `docs/advanced/column-generation.md`.
- **What each column generation iteration did, and a progress log.** `IterationInfo` gains the
  iteration's LP and pricing times, and, each behind its own `StatisticsParams` switch (all off by
  default), what each pricer did (`pricers`: a `PricerIterationInfo` with its status, columns, best
  reduced cost, time and, for a `GraphPricer`, the stages it ran), the engine's counts in each
  stage (`search`), the duals (`duals`), the LP solution's nonzero values (`master_values`) and the
  columns added (`columns`). A pricer written in Python may fill `PricingResult.search_details`
  when `PricingRequest.search_details` asks. `ColumnGenerationParams.log_frequency` logs a line
  every that many iterations to the logger `rcspp.column_generation`. The C++ column generation
  example has the same, in C++ and through its bindings, its log through the engine's logger. The
  column generation benchmark records them in `iterations.jsonl`, one line per iteration written as
  the run goes, with the groups `statistics.iterations` lists, and takes
  `column_generation.log_frequency`. See "What each iteration did" in
  `docs/advanced/column-generation.md`.
- **Debug checks of a column generation run.** `ColumnGenerationParams.debug_checks` takes a
  `DebugChecks`, whose switches (all off by default) check each new column's reduced cost against
  its cost, its rows and the duals (`pricer_reduced_costs`), the duals' signs against their rows'
  bounds (`dual_signs`), the reduced cost of every column of the master (`master_reduced_costs`),
  and the LP value against its columns' values (`objective`). The first check that fails raises
  `DebugCheckError`. An artificial column's `MasterColumn.solution` now holds its column (its cost
  and its one entry) instead of nothing. The C++ column generation example has the same, in C++
  (`DebugCheckError` derives from `std::runtime_error`) and through its bindings, and the column
  generation benchmark takes `column_generation.debug_checks`, a list of the checks' names, in its
  three layers. See "Checking a master solver or a pricer" in
  `docs/advanced/column-generation.md`.
- **Replays of a run's duals in the column generation benchmark**, to compare pricing setups on
  the same duals. `analysis.py duals` writes the duals a run recorded (the `duals` group), iteration
  after iteration, into a dual file, `<run>.duals.json`, with the instance's digest and the source
  run's options. A run with a `[replay]` block (`duals`, the file; `first`, `last`, `every`, the
  iterations it keeps) builds its pricer as any run, then calls it once per dual vector with the
  request the loop would have sent, with no master, on every layer. It records a line per call
  (the columns found, the call's bound) and ends with the status `Replayed`. `analysis.py replay`
  checks replays against their source and against each other, from their route relaxations
  (no column where an exact search proved none, the same best reduced cost with the same
  relaxation), and gives their pricing times with a ratio to a reference. See "replay" in
  `benchmarks/column_generation/OPTIONS.md` and "Duals" and "Replay" in
  `benchmarks/column_generation/ANALYSIS.md`.
- **A pricing schedule for column generation.** `ColumnGenerationParams.pricing_schedule` says how
  each pricing call runs, as a tree of elements: `PricingSearch` (a graph pricer's search; the
  stage `PricingStage` is renamed `PricingSearch`, with no alias), `PricingDelegate` (the pricer's
  own `price()`, the default) and `PricingSequence`, with stop rules (`FoundColumns`,
  `WaitForAll`), merge rules (`KeepAll`, `Deduplicated`) and `PricingLimits` (seconds, columns) on
  every element. `ColumnGeneration` checks the schedule when built and warns
  (`PricingScheduleWarning`) when a run may end unproven, e.g. with heuristic searches only;
  `explain` gives each pricer's report, `parameters` and `with_parameters` the schedule's numbers
  for a tuner, `schedule_from_tables` and `schedule_to_tables` the schedule as plain tables. A
  search stopped by its time or column limit ends `PricingStatus.TimeLimit` or `ColumnLimit`
  instead of `SolverLimit`. The column generation benchmark takes `pricing.schedule` and
  `pricing.elements` on the package layer, and records each stage's `path`. See "A pricing
  schedule" in `docs/advanced/column-generation.md`.

### Fixed

- **`Algorithm(n)` with a value no algorithm has raises `ValueError`** in Python. It returned an
  empty result with status `complete`. Value 6, the retired `Algorithm.Bidirectional`, is one of
  them: use `direction="bidirectional"`. `Algorithm.BoundGuidedGreedy` is 7.
- **`prune_by_incumbent` no longer drops the cheapest path when arcs have negative costs** (Simple,
  A\*, Pushing and Pulling, forward and backward). The prune now compares a label's cost
  plus its completion bound with the incumbent, as a bidirectional side always did; before, it
  compared the cost alone, and a label whose path goes on to a negative arc could be dropped. Under
  a cost that is not additive there is no valid bound, and the prune compares the cost alone, as
  before, and the result is not reported as a proof (`proof_lost_by == "incumbent_prune"`). A
  solve with the prune on runs one Bellman–Ford pass more, to compute the bound.
- **A floored `AdditionExtensionFunction` makes a priced component's cost not additive, by
  declaration.** `ExtensionFunction::is_clamped()` (new, `false` unless overridden) says an
  extension clamps what it computes; `AdditionExtensionFunction` answers `true` when it has a
  `min_value`, and `Resource::is_cost_additive()` is then `false`. Before, only a run of the
  extension on a sample of arc pairs caught the floor: on a model where the sample missed it,
  `prune_by_incumbent` added a completion bound that is not a lower bound, and could drop a path.
  A backward or bidirectional search refuses a floored cost as before, now with a message that
  names the clamp.
- **The completion bound is no longer trusted on a cost that only declares itself additive.**
  The bound measures each arc's share of the cost once, from the start value, so it holds only if
  no arc ever adds less than that. A floor (`AdditionExtensionFunction` with a `min_value`), a
  ceiling or a maximum in a priced extension breaks this, though it declares an accumulation:
  the bound then overestimated, and `prune_by_incumbent` and `prune_by_threshold` could drop the
  cheapest path and report the result as a proof. The solve now runs the extension on pairs of
  the model's arcs before a prune reads the bound. Where an arc adds less than its share, the
  incumbent prune compares the cost alone and the result is not a proof (`incumbent_prune`), and
  the threshold prune raises `ValueError` (`std::invalid_argument`) naming the arcs.
- **A backward search refuses a cost that totals a path differently from its two ends.** A floor
  or a ceiling on an addition is met at the start of a forward label and at the end of a backward
  one, so a backward search returned a path at the wrong cost, or lost it, with a `complete`
  status. `BackwardExtensionCheck` now runs the extension both ways on pairs of the model's arcs,
  and refuses the model (`the model's cost is not the same read backward`), for a bidirectional
  search too. A maximum (a bottleneck) reads the same in either order and is still accepted. The
  join's sum check reads the same pairs, which now put every arc second at least once.
- **A second memory-pressure event no longer erases a label twice.** Each event after the first
  releases the labels the quota or the memory trim stored aside, erasing each from its node
  through the position it was stored with. A label stored aside stays at its node, and when a
  later label dominated it there, dominance had already erased it: the release then erased
  through a dangling position, undefined behaviour, which could remove another label, corrupt
  the node's label list or crash. Simple, A\*, Pushing and Pulling, since memory pressure was
  added; the bidirectional search stores nothing aside.
- **A truncated run that uses up its phases reports `Truncated`, not `Complete`**, in C++ and in
  Python. With `release_after_solve`, the default, the labels a phase stored aside (truncated
  labelling, memory pressure) were not counted when the status was read, so such a run reported
  `Complete` although labels were never extended; with `release_after_solve = false` it already
  reported `Truncated`. The status no longer depends on that setting.
- **`Algorithm::is_optimal()` answers for the last solve**: whether it ended `Complete`. It used to
  read the label queues, which `release_after_solve` empties when the solve ends, so it answered
  `true` after a timeout or any other early stop. It answers `false` before the first solve.
- **A second solve on the same Simple, Pushing or Pulling object no longer reads labels the first
  one left queued.** With `release_after_solve = false`, a solve that stored labels aside
  (`max_extended_labels_per_node`, memory pressure) or stopped early left them in its queues; the
  next solve recycled those labels and then took them from the queue, which could return wrong
  solutions or crash. Each solve now starts with empty queues. A\* already did.
- **A bidirectional search that abandons labels reports `Truncated`, not `Complete`**, and
  `is_optimal()` answers `false`. It runs one phase, so the labels that
  `max_extended_labels_per_node` or memory pressure takes off its frontiers are never extended;
  its frontiers could still end empty, which read as a finished search.
- **A tabu search stopped during a dive reports why it stopped.** `TabuSearchAlgorithm` and
  `ImprovingTabuSearch` took a dive that a timeout, an interrupt or the memory limit cut short,
  with no arc tabu yet, for a proof that no feasible path exists: the status was `Complete`, and
  `TabuSearchAlgorithm::is_optimal()` answered `true`. Only a dive that runs out of paths is that
  proof now.
- **`ImprovingTabuSearch` reports `Truncated` when it spends `max_iterations`**, as
  `TabuSearchAlgorithm` does, and `MaxSolutions` when it reaches `max_solutions`. It reported
  `Complete`.
- **`GreedyAlgorithm` records a sink it reaches by backtracking.** When a dive ended at a dead end
  and Greedy switched to a sibling at a sink, it went on backtracking without recording that path,
  so a path ending at a sink that was not its parent's cheapest feasible child was never returned. A
  solve could then end `Complete`, with `is_optimal()` `true`, having missed feasible paths, or with
  none at all. It also changes what `strategy::Diversification<>`, which solves Greedy each time,
  returns.
- `ResourceCompositionFactory::clone()` copies the per-type sub-factories too. The inherited
  `ResourceFactory::clone()` it used to fall back on copied only the composed prototype.
- **A node or arc added to a cloned `ResourceGraph` is priced as in the original**, in C++ and in
  Python. The clone's factory was rebuilt with the default composition functions, whose cost sums
  every resource's, while a default graph's cost is its first resource's alone; a graph built
  with custom composition functions lost them too. Nodes and arcs present when the graph was
  cloned were not affected, so a clone that is only solved, or whose arcs are only removed and
  restored (as diversification does), gave the same results.
- **A cloned graph lists its sources and sinks in the original's order**, in C++ and in Python.
  The clone added the nodes in the order of the graph's node map, a hash map, so its sources and
  sinks came in the standard library's order, not the order they were added. A search starts from
  the sources in their order, so on a graph with several sources a solve of a clone could start
  from another one than a solve of the original: `DiversificationSearch`, which solves a clone,
  could return other paths with GCC's library than with MSVC's.
- `ResourceGraph::is_connected()` no longer makes the next solve skip the feasibility reduction.
  It cleared the modified flag that a solve reads to decide whether to run it, so arcs no feasible
  path uses stayed in the graph. Results were the same, but the search was slower. The
  connectivity matrix now tracks its own staleness, through `Graph::get_modification_count()`.
- **The type stubs of `rcspp._core` match the extension.** They were written by hand and had
  drifted: they named members that do not exist (`LogLevel.Off`, `Graph.update`) and missed
  others, and mypy rejected them. They are now generated (`scripts/generate_stubs.py`), with a
  new `solution_pool.pyi`, and CI checks them with `mypy.stubtest`. Signatures in Python's
  `help()` name Python types where they showed C++ ones (`rcspp::Solution`, `rcspp::Arc<…>`),
  and a binding signature that was not valid Python is fixed: the extension's `solve` overload
  for `BucketAlgorithmParams` takes `algorithm` and `upper_bound` without defaults, since they come
  before the required `params`.
- `PricingPool.populate_from_cpp_pool()` no longer copies all of the C++ pool's LP data, which it
  did not use. The docs of `SharedPricingPool.add_from_lp_arrays` no longer promise zero copy: it
  converts the index arrays to int32.
- Simple (forward and backward) and A\* no longer release a label twice or extend one over the
  per-node quota. When a search's queue ran out
  while it was skipping dominated or over-quota labels, the last of them went back to the main
  loop. A dominated one was then released a second time, so the label pool could hand the same
  label out twice; an over-quota one was extended anyway. Under `max_extended_labels_per_node`
  these searches now extend fewer labels and can return fewer solutions, as the quota asks; on a
  40-node graph with three phases, A* no longer runs out of memory.
- `ResourceGraph::solve` restores the arcs its preprocessing removed even when the solve throws.
  Before, any exception out of a solve (a user function's error, say) left those arcs deleted from
  the caller's graph, so a fallback solve priced on a smaller graph.
- Memory pressure no longer loosens a per-node label quota the caller set tighter than
  `memory_pressure_max_labels_per_node`, in any labelling algorithm. It used to replace the quota
  outright, so under pressure a quota of 5 became 200.
- The Python bindings hold the GIL while they release the array `_add_rows_bulk` returns.
- The Windows wheel build no longer pins the "Visual Studio 17 2022" generator, which the current
  GitHub runner image does not have.
- **`cmake --install` installs a usable package** (#79): the headers were not installed, and
  there was no package file for `find_package(rcspp)`. `rcspp::rcspp` is also the target's name
  in a build.
- **numpy is a dependency** (`numpy>=1.24`): `rcspp.pricing_pool` imports it, so an install
  without numpy could not import that module.
