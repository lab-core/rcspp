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
- **A composed resource keeps its cost until its components change.**
  `Resource<ResourceTypeComposition<...>>::get_cost()` evaluates the cost function once after a
  change and returns the kept value until the next one. A change is any mutable access to a
  component (a non-const `get_component`, `get_components`, `apply`, `for_each_component` or
  `add_component`, whether or not it writes), an extension into the resource (`Extender::extend`,
  `extend_back`, `start_back`), `reset`, a copy or a swap. A label's cost is read by every
  dominance test, the schedules and the take rule, and a `CompositionCostFunction` evaluates one
  virtual call per component, so a model whose cost sums several components (penalised resources,
  for instance) no longer pays that at every read. A cost function must now depend on the
  components only, and so must each component's own cost function, whose value a
  `CompositionCostFunction` adds into the kept one. Call the new `Resource::invalidate_cost()` when
  a cost function reads something else that changes, when a component is written through a const
  composition (a const `std::unique_ptr` still hands out a mutable component), and when it is
  written through a reference obtained before a later `get_cost()`: the change is recorded when a
  mutable component is handed out, not when it is written. Since `get_cost` may now store the value,
  two threads must not call it on the same resource at once. Built with `RCSPP_VERIFY_COST_CACHE`,
  as the Debug builds of the test suite are, a `get_cost` that would return the kept value first
  evaluates the cost function and throws `std::logic_error` when the two differ;
  `rcspp::kVerifyCostCache` tells whether the check is on; every translation unit and every shared
  library of a program must define the macro alike. See "Cost function" in `docs/cpp/concepts.md`.
- **`Label::get_resource()` on a const label returns a const resource**; a non-const label still
  returns a mutable one. Code that modified a label's resource through a const label no longer
  compiles. Reading a label through a const reference now leaves its kept cost valid.
- **A new label costs fewer allocations.** `LabelPool` constructs its labels in place, in blocks
  that never reallocate, instead of one heap object per label; a label still never moves. The
  blocks grow: the first holds `LabelPool::kFirstBlockLabels` (16) labels and each next one twice
  as many, up to `LabelPool::kMaxBlockLabels` (4096), so that a pool that makes a few labels takes
  little memory; `LabelPool::get_label_capacity()` tells how many labels they hold. A new pool
  reserves its free list for `DEFAULT_LABEL_POOL_SIZE` labels, now 16 instead of 10,000 (80 KB
  per algorithm before any solve). `LabelPool::clear()` destroys the labels but keeps the blocks'
  memory for the labels to come; `release()` frees it, as before. An algorithm with
  `release_after_solve` false therefore keeps the blocks of its largest solve from one solve to the
  next (`sizeof(Label)` per label; the labels' resources are freed). A composed resource reserves its
  component vectors when it creates or copies itself, instead of growing them one component at a
  time: a new label of a model with eight components of one type made six allocations for that
  vector, and now makes one. `LabelFactory::make_resource(node)` gives a new label's resource
  state alone, for a container that constructs its labels in place.
- **An algorithm with `release_after_solve` false reuses its labels at the next solve.** Before,
  the next solve destroyed the labels the last one kept and allocated new ones; now it hands them
  out again (`LabelPool::recycle`), unless the graph's resources have another number of components
  of some type, when they are destroyed as before. A pricing problem solved again and again, as in
  column generation, keeps one algorithm with `release_after_solve` false and stops allocating its
  labels at every solve. The labels a search stores at its nodes stay readable in its containers
  until the next solve, as before. New `AlgorithmBaseParams::max_retained_labels` (default: no limit): a solve
  that ends with more labels releases them all, as `release_after_solve` true does, which bounds
  the memory an algorithm holds between solves. The tabu searches and `Diversification`, which
  empty their tabu list at every solve, now also restart its random tenure jitter from
  `params.seed` (`TabuList::clear`): a kept tabu algorithm finds what a new one would, where it
  used to carry its generator on. `Diversification` over a tabu search keeps its inner algorithm,
  so each of its inner solves now draws the same jitter; the arcs it makes tabu still change from
  one inner solve to the next.
- **`Algorithm::solve` takes a third argument, `const SolveLimitParams&`** (default: none), which
  sets that solve's `timeout_s` and `max_solutions` in place of the params'. A class that
  overrode `solve(graph, upper_bound)` must take it too. The library's algorithms read the
  solve's limits, `Algorithm::max_solutions_` and `timeout_s_`, rather than the params'; an
  algorithm of one's own that reads `params_.max_solutions` or `params_.timeout_s`, or a driver of
  one's own that reads `params().max_solutions`, does not see a solve's own limits. `Diversification`
  gives each solve of its inner algorithm the time its own solve has left; before, each inner solve
  could take all of `timeout_s`. An inner solve that runs out of it without a path ends the solve
  with status `Timeout`.
- **An algorithm kept from solve to solve keeps the list nodes of its search.** The queues of the
  schedules (`NodeQueues`, Pulling's and Pushing's, and Simple's `FifoSchedule`) and `LabelList`
  keep the node of every label they take out, for the next label they queue or store
  (`detail::SpareNodes`), instead of freeing it. `KeepAtNodes` empties its containers for a solve
  with as many nodes as the last one instead of making new ones, when the container declares its
  own `clear()`: the new `LabelList::clear()` keeps the list's nodes, and the new
  `LabelBuckets::clear()` resets its buckets. The labelling algorithms record their end-node
  solutions without copying the end-node labels into a list, and without calling
  `labels_at_end_nodes()`: an override of it no longer filters them. With `release_after_solve`
  false and `LabelList`, a solve that needs no more labels than one before it allocates nothing per
  label (`LabelBuckets` still makes a list node for each label it stores): on the nurse pricing
  problems of rcspp-benchmark (real duals), the number of heap allocations of the solves falls from
  22.6 M to 10.0 M. A schedule's `clear()` may now keep the memory of its queues; when an algorithm
  releases its labels (`release_after_solve`, `max_retained_labels`), its search takes a new
  schedule, rather than clearing a schedule of your own, and destroys its containers, which frees
  that memory with the labels. `LabelList::clear()` is virtual, and a derived container gets
  `insert_label` and `remove_label`, which reuse the kept nodes; one that inserts into `labels_`
  itself must erase from it itself, and its own `clear()` must leave it as `copy()` would (see "A
  container of your own" in `docs/advanced/algorithms.md`).
- **A stored label is erased by the stored label, not by its list position.** A retention's
  `erase`, the `Retention` concept, `Search::erase`, `parts::IgnoreErase` and the erase callable a
  schedule's `release_stored_aside` and `place_children` are handed take a
  `const parts::StoredLabel&` (the label and its position at its node) instead of the position
  alone. A schedule of your own whose `release_stored_aside` called `erase(stored.position)` must
  call `erase(stored)`; one that only forwards the callable to `parts::StoredAsideLabels` is
  unchanged. `KeepAtNodes` finds the node through the label, and hands the stored label to a
  container that declares `erase_label(const parts::StoredLabel&)`; `LabelList` and `LabelBuckets`
  erase at the position, as before. No result changes: this lets a container keep its labels
  without list positions (see "A container of your own" in `docs/advanced/algorithms.md`).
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
- **A strategy's parts are checked against the container the search keeps**
  (`check_strategy<Strategy, R, LabelContainerType>`), not against `LabelList` whatever the params
  name.

### Added

- **A cost the join completes.** A cost function may declare `CostKind::Joined` and override
  `CostFunction::join_cost(forward, backward)`: each half of a path pays what it completes on its
  own, and the join what the pair owes on top (at least 0). Backward and bidirectional solves accept
  such a cost: the bidirectional join adds the pair's join cost (still pruning on the two halves,
  a lower bound), and a backward label at a source is priced joined with the source's forward start
  label, where it is recorded, where it lowers the incumbent, and in a driven run. The completion
  bound does not accept it (`prune_by_threshold` refuses the model; `prune_by_incumbent` compares
  the cost alone). `CompositionCostFunction` sums its components' join costs and
  `ComponentCostFunction` passes on its one component's, so the join adds only what the graph's cost
  counts; a composition cost function of your own adds nothing at the join and refuses such a
  component unless it overrides `is_joinable` and `join_cost`. Models whose cost is additive are
  solved as before. See "A cost the join completes" in `docs/cpp/concepts.md`.
- **Soft ranges read backward.** A rule that charges a total once for its largest excess
  (`Charge::Worst`), with the same upper bound and upper side at every node and at most one
  minimum, charged (`PenaltyBounds::reads_backward`, as `add_penalized_range_resource` makes with a
  soft side), is now accepted by backward and bidirectional searches: `PenaltyExtensionFunction`
  declares `DirectionalResourceKind::Accumulate` for it and, going backward, pays the growth of
  the suffix's own excess; the new `JoinedPenaltyCostFunction` (`CostKind::Joined`) charges at the
  join what the two totals owe together, the minimum's shortfall among it; the feasibility
  function's window is `PenaltyBounds::join_bounds()`. The minimum must apply at every sink and
  nowhere else. Other soft rules stay forward only. See "Soft and hard bounds" in
  `docs/cpp/concepts.md`.
- **`JoinCheck` probes a joined cost.** For a cost the join completes, a bidirectional solve's
  model checks compare, on the model's pairs of arcs into a sink, the forward cost of the path with
  its two halves joined where they meet ("the join does not cost what the forward search does"),
  which tells a soft minimum missing at a sink. `BackwardExtensionCheck`'s reversal probe no
  longer pairs an arc into a sink with itself for such a cost (a path through a sink, which no
  search builds, charged the sink twice).
- **Finite-state machines with penalties read backward.** Given the graph's sources
  (`FiniteStateOptions::sources`), a soft machine is now accepted by backward and bidirectional
  searches, as a hard one: `FiniteStateReversal` holds, for a backward label, what the rest of its
  path still owes from each forward state (the sets of states of a hard machine are the vectors of
  0 and infinity); the backward label pays the least of it as it goes
  (`FiniteStateReversal::move_back`), and the join what the forward state owes beyond it, through
  the new `FiniteStateCostFunction` (`CostKind::Joined`), which `add_finite_state_resource`
  registers for a soft machine given sources. A machine on which two states read arbitrarily long
  words at costs that drift apart has infinitely many backward states, and is refused
  (`std::length_error`); the builders' machines are not. `FiniteStateReversal` no longer refuses a
  machine with penalties, and the shortcut no longer refuses sources for one.
  `make_period_count`'s `end` now starts the count over: a word read after `end` counts afresh
  (paths that read `end` on their last arc only, as documented, cost what they did). Keeping the
  count gave its soft minimum infinitely many backward states.
- **Hard finite-state machines read backward.** A machine without penalties given the graph's
  sources (`FiniteStateOptions::sources`, on `add_finite_state_resource` and the builders'
  shortcuts) is accepted by backward and bidirectional searches: a backward label holds the set of
  states that may read the rest of its path (`FiniteStateReversal`, `make_finite_state_reversal`,
  built once from the machine), the join tests that the forward state is in it, and backward
  dominance is set inclusion. A new directional resource kind, `DirectionalResourceKind::Automaton`,
  which the extension declares then. Soft machines stay forward only. See "Backward and
  bidirectional" in `docs/cpp/concepts.md`.
- **The hard range from Python.** `presets.add_range_resource(rg, "int", maximum, minimum,
  min_at)`: a total of at most `maximum` at every node and at least `minimum` at the nodes of
  `min_at` (the sinks), on an `"int"` or `"real"` slot; with a minimum of 0, it is
  `add_capacity_resource`. A minimum above 0 makes the model forward only. Its pieces are bound
  too: `MinMaxDominanceFunction`, and per-node bounds (`min_max_by_node`) on
  `MinMaxFeasibilityFunction`. See the presets section of `docs/advanced/algorithms.md`.
- **Soft windows and soft ranges from Python.** `presets.add_window_resource(..., late=)` and
  `presets.add_range_resource(..., below=, above=)` take a penalty from the new `rcspp.penalty`
  (`LinearPenalty`, `PiecewiseLinearPenalty`, with `from_function` for a convex shape of one's own
  on an `"int"` resource, and `QuadraticPenalty`), made by the C++ `make`, which refuses a penalty
  that is not convex (`ValueError`). `None`, the default, keeps the side hard, and a model with hard
  sides only is solved as before, on the same graph. A soft side registers a penalised type through
  the C++ shortcuts (`add_penalized_window_resource`, `add_penalized_range_resource`), and
  `ResourceGraph` then builds a total-cost graph, the one bound class over every type, whose cost
  includes the penalties. A soft window is forward only; a soft range reads backward as in C++. The
  penalised types have no `add_<type>_resource`, and a total-cost graph's `clone()` is a plain one
  with its functions. See "Soft constraints" in `docs/python/quickstart.md`.
- **Rules on sequences from Python.** `presets.add_bounded_runs_resource`,
  `add_period_count_resource`, `add_period_runs_resource` and `add_forbidden_sequence_resource`
  register a finite-state rule, hard or soft (`below=`, `above=`; a sequence's `penalty`), through
  the C++ builders and `add_finite_state_resource`, and return its letters at once as a named tuple
  (`RunLetters`, `PeriodLetters`, `SequenceLetters`), each arc's value for the rule. A rule always
  makes a total-cost graph (the `"finite_state"` type is bound there only). `sources=` reads it
  backward, and `corrected_dominance=`, `letters_left=` compare labels across states, as
  `FiniteStateOptions` does. Words (an arc of several letters) stay C++ only. See "Rules on
  sequences" in `docs/python/quickstart.md`.
- **A `ResourceGraph` whose C++ graph could not be built stays unbuilt.** A registration refused
  while the C++ graph is built raises; any later use raises `RuntimeError` (the graph could not be
  built), where it would have used a graph without the registrations after the refused one.
- **Dominance between different states of a finite-state machine.** `FiniteStateCorrections`
  (`make_finite_state_corrections`) computes, for each pair of states, the most a label in one may
  still pay more than a label in the other on any word that follows (+∞ when it cannot follow it),
  over every word and over words of at most `L` letters. `CorrectedFiniteStateDominanceFunction`
  compares labels across states by it, per node over the letters a path may still read; through
  the total cost, only pairs whose correction is 0. Chosen with `FiniteStateOptions`
  (`corrected_dominance`, `letters_left`) on `add_finite_state_resource` and the builders'
  shortcuts. Forward only; C++ only. See "Dominance between different states" in
  `docs/cpp/concepts.md`.
- **Builders of common finite-state machines.** `make_bounded_runs` (the length of each run of a
  counted letter), `make_period_count` (periods with a worked day, each counted once),
  `make_period_runs` (runs of such periods) and `make_forbidden_sequence` (the occurrences of a
  sequence of sets of symbols, overlapping ones included) return the machine, minimised, and the
  ids of its letters (`BuiltMachine`). Bounds are a `CountBounds`, hard or soft by `Penalty<int>`
  on each side; `RunOptions` exempts the first run from the minimum and gives its history.
  `add_bounded_runs_resource`, `add_period_count_resource`, `add_period_runs_resource` and
  `add_forbidden_sequence_resource` build and register one in a call and return its letters.
  Forward only; from Python, the presets of the same names (below). See "Builders of common
  machines" in `docs/cpp/concepts.md`.
- **A state moved by a table: finite-state resources.** `FiniteStateMachine` (states, 0 the
  initial one; letters that move each state and charge a penalty, or forbid the move; `word` for an
  arc that stands for several letters; `minimized()`), `FiniteStateResource` (a label's state and
  its penalties; an arc's letter), `FiniteStateExtensionFunction`, `LiveStateFeasibilityFunction`,
  `FiniteStateDominanceFunction` (the same state, no more penalty), and
  `add_finite_state_resource`, which registers them with `PenaltyCostFunction`, or
  `TrivialCostFunction` for a machine that only forbids; a machine with penalties needs a graph
  from `make_total_cost_graph`, else it throws. Forward only; C++ only. See "Finite-state
  resources" in `docs/cpp/concepts.md`.
- **Soft and hard bounds with one rule, and a one-line switch between them.** `Penalty<V>` (what
  a violation costs, as a function of the excess, infeasible beyond a limit: an abstract class with
  the shapes `Penalty<V>::hard()`, `LinearPenalty<V>::make(slope, up_to)`,
  `PiecewiseLinearPenalty<V>::make(pieces)` and `QuadraticPenalty<V>::make(a, b, up_to)`; a shape
  of one's own derives from it, and the rules check on the integers that it is convex,
  `check_penalty`), `PenaltyBounds<V>` (per-node bounds; below,
  wait, charge or refuse; above, charge or refuse, at each visit or once for the worst),
  `PenaltyExtensionFunction` (the only soft-specific function), `MinMaxDominanceFunction`
  (`MinMaxFeasibilityFunction`'s pair: sound with a positive minimum, where
  `ValueDominanceFunction` loses feasible paths), `TotalCostDominanceFunction` and
  `make_total_cost_graph` (a label dominance on the total cost, penalties included, checked to be
  the sum of the components' costs), and the shortcuts `add_penalized_resource`,
  `add_penalized_window_resource` and `add_penalized_range_resource`, which refuse a rule that
  charges on a graph not made by `make_total_cost_graph`. With hard penalties the
  shortcuts register today's functions, so a hard model solves as with the presets, backward and
  bidirectionally; soft models are forward only. A hard minimum above 0 (the hard range: a total
  that must reach 3 at the sink) registers `MinMaxDominanceFunction` in place of
  `ValueDominanceFunction`, and makes the model forward only. From Python, the presets' soft
  sides (below). See "Soft and hard bounds" in `docs/cpp/concepts.md`.
- **A numerical resource that carries its penalties.** `PenalizedResource<R, Tag>` derives from
  the numerical resource `R` and adds `penalty()`, the penalties paid for it
  (`PenalizedIntResource`, `PenalizedRealResource`, `PenalizedUIntResource`), and
  `PenaltyCostFunction<ResourceType>` returns that penalty as the component's cost, so that a
  `CompositionCostFunction` adds the penalties of soft constraints to the label's cost. It is a
  numerical resource (`is_numerical_resource_v`): today's functions work on it unchanged and leave
  the penalty at 0, so a hard constraint on it solves as on `R`, backward and bidirectionally. Arcs
  and nodes give the value only (`std::tuple<T>`). A tag makes a type of its own with the same
  layout. The cost is not additive
  (`CostKind::Unspecified`): a model whose cost reads it is solved forward only, and gets no
  completion bound and no inferred cost order. A penalty must be at least 0: preprocessing and the
  pruning bounds read the other cost components only. A solution's cost includes the penalties,
  its column's (`Column::cost`, the sum of the arc costs) does not; in column generation the
  column's true cost is the solution's cost plus the duals of its rows. C++ only. See "Built-in
  resource types" in `docs/cpp/concepts.md`.
- **`LabelList` in cost order, and a cost order a dominance function can declare.** A
  composition dominance function may declare `cost_order_tolerance()` (and
  `back_cost_order_tolerance()` for backward labels): an `eps >= 0` such that a dominance implies
  `a.get_cost() <= b.get_cost() + eps`; both return `std::nullopt` by default, a promise of
  nothing. `LabelList` takes the order it keeps its labels in (`LabelOrder`, default `Storing`, as
  before): `LabelList<R>(LabelOrder::Cost)` keeps each node's labels in a vector sorted by cost,
  labels of equal cost in the order they were stored, and with a declaration tests a label only
  against the stored labels its cost allows: those costing at most its cost + `eps` can dominate
  it, those costing at least its cost − `eps` can be dominated; it looks for a dominating label
  from the costliest of the first down, since a dominating label usually costs about as much as the
  label it dominates. Without one it tests every stored label, as in storing order, in another
  order. A search takes it as its params' container
  (`AlgorithmParams<LabelList<R>>(LabelList<R>(LabelOrder::Cost))`), so the algorithm's type does
  not change; `copy()` and `with_direction()` keep the order. With a true declaration every node
  keeps the labels it keeps in storing order, and the searches extend the same labels. In cost
  order a label is stored at no list position (`add_label` returns none; it is erased by the
  label, `erase_label(const parts::StoredLabel&)`, which `LabelList` now declares, erasing at the
  position in storing order); `get_labels()` builds the list from the vector, cheapest first, when
  the labels changed since it last did, reusing its nodes, so an iterator into it may point at
  another label after the container changes. `size()` counts the labels without building it, and
  `NodeView::size()` calls a container's `size()` when it declares one. The bidirectional join
  reads a container whose `orders_by_cost()` is true without sorting it.
  The join now sorts the other containers' labels stably, so labels of equal cost are paired in
  their container's order (it was unspecified): a `LabelList` may return another of several
  equal-cost joined paths than before. A wrong declaration makes an exact search slower, never
  wrong (under a cap on the labels kept or extended, it may change which are kept); built with
  `RCSPP_VERIFY_COST_ORDER` (`rcspp::kVerifyCostOrder`; on in the Debug builds of the test suite),
  the container also tests the pairs it skips and throws on one that is a dominance. A negative
  tolerance is refused. `KeepAtNodes::labels_at` returns what the container's `get_labels()`
  returns. The masked and direction-aware dominance of the containers is
  shared in `rcspp/label/label_dominance.hpp`. See "Label lists in cost order" in
  `docs/advanced/algorithms.md`.
- **The cost order of component-wise dominance is inferred.** `CompositionDominanceFunction`
  declares `requires_component_dominance()`, and with no tolerance of its own its promise comes
  from the components and the cost function (`CostFunction::component_wise_cost_order_tolerance`):
  a zero cost gives 0; a cost that is the value gives its dominance's `value_order_tolerance()`,
  which `ValueDominanceFunction` declares (machine epsilon for a `double` value, 0 for an integer
  one) and which a backward dominance that swaps its comparison withholds; `ComponentCostFunction`
  passes on its component's, and `CompositionCostFunction` that of its one nonzero cost (none when
  two or more are nonzero, since the sum's rounding could break it). The default model, the VRP
  example and the Python graphs have it without a line of code, on a `LabelList` in cost order
  (storing order stays the default). A function derived from
  `CompositionDominanceFunction` infers nothing unless it overrides
  `requires_component_dominance()`, and a class derived from `ValueDominanceFunction`,
  `ComponentCostFunction` or `CompositionCostFunction` passes on no promise; a declaration comes
  first. `Resource<R>::component_cost_order_tolerance`
  says what one component's dominance implies for its cost, and the composition's
  `cost_order_source` names where its promise comes from, as the messages of a `LabelList` in cost
  order and of `RCSPP_VERIFY_COST_ORDER` now do.
- **Python chooses the label container**: `AlgorithmParams.label_container`, a
  `rcspp.graph.LabelContainer` (`List`, the default, or `CostOrdered`: a `LabelList` in storing or
  in cost order, so the module instantiates the searches once), read by `ResourceGraph.solve` and
  `ResourceGraph.solver`. `BucketAlgorithmParams` keep `LabelBuckets`,
  and a solve with them raises `ValueError` for another choice.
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
- **One solver per pricing problem.** `SolveLimitParams` gives one solve of a kept algorithm its own
  time limit or number of solutions (`Algorithm::solve`, and `ResourceGraph::solve` with an
  algorithm, as its last argument). In Python, `ResourceGraph.solver(algorithm, params,
  direction)` returns a `Solver` that keeps its algorithm, and its labels, across solves:
  `solver.solve(upper_bound, preprocess, cost_index, timeout_s, max_solutions)` returns what
  `ResourceGraph.solve` would, and `number_of_created_labels`, `number_of_retained_labels` and
  `number_of_extended_labels` report its labels. A solver keeps its labels whatever
  `release_after_solve` says; `AlgorithmParams.max_retained_labels`, now in Python too, bounds
  them. See "One solver per pricing problem" in `docs/advanced/column-generation.md`.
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
- **`SolveResult.number_of_extended_labels`** (C++ and Python): the same count on the result, so
  Python can read it. Every algorithm counts, in every direction; a bidirectional solve adds its two
  searches, and `DiversificationSearch` the work of its inner solves.
- **A solve's paths as column arrays, in one call** (Python): `SolveResult.column_arrays(threshold)`
  returns a `ColumnArrays` of the paths whose reduced cost is below `threshold`: their costs and
  reduced costs, their rows in CSC form (sorted, a repeated row summed), their arcs and nodes, the
  best reduced cost found and whether the solve proved it. No Python object per path, and no copy of
  the arrays. `ColumnArrays(...)` builds the same from numpy arrays, checked, for a pricer written
  in Python. The arrays are read-only, so the checks they passed hold.
- **Column generation in Python** (`rcspp.column_generation`): a loop that solves the master LP,
  prices its duals on resource graphs and adds the columns found, until no column improves. The
  master is the user's own model, a `highspy.Highs` or a `gurobipy.Model` holding the rows (and any
  starting columns or slacks of the user's), passed as is; another LP solver plugs in as a
  `MasterSolver` subclass of four methods (`add_columns`, `solve`, `duals`, `objective`).

  ```python
  from rcspp.column_generation import ColumnGeneration

  cg = ColumnGeneration(model)  # the user's highspy or gurobipy LP
  cg.add_graph_pricer(graph, ["greedy", "simple"], convexity_row=0)
  result = cg.run(end_with_mip=True)
  ```

  - **Pricers:** `GraphPricer` writes the reduced costs into a `ResourceGraph` whose arcs carry
    master rows and runs its stages, cheapest first, until one finds a path or proves none
    exists. A stage is a `PricingStage` (an algorithm, its params, a direction), an algorithm's
    name, or a function of the user's (`StageFunction`); one stage or a sequence of them
    (`add_graph_pricer(graph, stages)` builds the pricer); a stage proves when its search's
    result does (`SolveResult.proven`), which a heuristic does only when it tried every path.
    A pricer written in Python subclasses `Pricer`, gets the duals read-only, returns a
    `ColumnArrays` and decides its own proof. A pricer's convexity row (a fleet size, say)
    gets a 1 in each of its columns, and its dual is the pricer's threshold.
  - **The run** ends `Optimal` only when every pricer proved that no improving column exists;
    otherwise `NotProven`, or on a limit (`timeout_s`, `max_iterations`), an infeasible or
    unbounded master, or `on_iteration` returning `True` (`Stopped`, unless that iteration
    proved the LP optimal). `run()` again goes on from the columns it has.
    `run(end_with_mip=True)` then solves the model once more with the generated columns
    integer, under the model's own settings, and gives `final_mip_status` and
    `final_mip_objective`, the best solution's value (after a time limit too).
  - **What it gives:** the result's status, LP value, number of iterations and `Statistics`
    (columns, and the time of the loop, of the master solver's LP solves and of its adding the
    columns, of the pricers and of their searches, and of the final MIP, which the loop's time
    leaves out); `cg.columns`, each generated column's index in the model (`column_id`), its
    pricer, cost and path, and `cg.column_arrays()`, all of them as arrays; `cg.master_solver`;
    `on_iteration` and a log (`log_frequency`) that see each iteration's times, columns, duals
    and mispricings, and what each pricer and stage did, a pricer's proof included
    (`PricerInfo.proven`).
  - **Stabilization:** `ColumnGenerationParams.stabilization`, a function of the user's
    (`Stabilization`), chooses the duals to price before each round of pricing, from a
    `StabilizationContext` (the LP's duals and value, the round's number, and the last round's
    duals, whether they were stabilized, what each pricer did and the columns it returned); none
    is provided, and Neame's smoothing takes a few lines (the docs' example). The loop adds only
    the columns that improve at the LP's duals; a round that adds none is a mispricing, priced
    again without a new LP solve (`IterationInfo.number_of_mispricings`,
    `Statistics.number_of_mispricings`). Only a round at the LP's duals proves the LP optimal,
    and after `max_mispricings_per_iteration` mispricings in a row (10 by default) the loop
    prices them itself, so a run always ends.
  - **The master solvers** keep the model an LP (integer variables are refused, and an LP solve
    raises `ValueError` on a variable marked integer since: mark them after the last run), put
    the user's options back after each solve that changes some (its time limit, say), take
    maximizing models, and handle Ctrl-C. Install them with `pip install rcspp[highspy]` or
    `rcspp[gurobipy]`.

  The classes' docstrings document it.
- **The C++ pool classes have a public Python home**: `SolutionPool`, `FilteredSolutionPool`,
  `ColumnActivity` and `PricedColumn` are importable from `rcspp.pricing_pool`, with
  `DEFAULT_PRICE_THRESHOLD`. The docs no longer import from the private `rcspp._core`.
- **`AlgorithmParams.prune_by_incumbent` in Python.** The C++ field was not bound, so Python
  users could not turn pruning by the incumbent on.
- **Algorithm parameters can be copied** (Python): `copy.copy` and `copy.deepcopy` of
  `AlgorithmParams` and `BucketAlgorithmParams` copy every field, also those Python does not see
  (the C++ `should_stop` callback), and a bucket copy stays a `BucketAlgorithmParams`. A copy of
  `rcspp.graph.BucketAlgorithmParams` has C++ parameters of its own, where Python's default copy
  shared them.

### Fixed

- **The graph preprocessing no longer removes arcs that feasible paths take under a minimum.**
  With `preprocess=true` (the default), the feasibility reduction tested each arc from the values
  one arc from the nodes before it, the smallest a path brings, and removed an arc after which
  none was feasible; the removals are kept for every later solve. A minimum is hardest to meet
  there, so a `MinMaxFeasibilityFunction` with a positive minimum under an accumulating extension
  (at a node or everywhere), a `SizeFeasibilityFunction` with a minimum size, and an
  `IntersectionFeasibilityFunction` with required values lost feasible paths: on the path 0-1-2-3
  loading 1 per arc with at least 3 at the sink, the reduction removed arc 2-3 and the solve found
  nothing. The reduction now asks `FeasibilityFunction::is_feasible_for_reduction` (new; defaults
  to `is_feasible`), which must be downward closed (accepting a value, it accepts every smaller
  one); these three functions leave their minimum out there (maximums, and forbidden values, are
  tested as before, so routing models lose none of the reduction). A user's feasibility function
  with a minimum should override it the same way. `CompositionFeasibilityFunction` asks each
  component; a hand-written composition feasibility function keeps `is_feasible`.
- **`Algorithm(n)` with a value no algorithm has raises `ValueError`** in Python. It returned an
  empty result with status `complete`. Value 6, the retired `Algorithm.Bidirectional`, is one of
  them: use `direction="bidirectional"`. `Algorithm.BoundGuidedGreedy` is 7.
- **A composed resource factory cloned through its base is destroyed whole.**
  `ResourceFactory` had no virtual destructor, while its `clone()` hands out a
  `ResourceCompositionFactory` as a `std::unique_ptr<ResourceFactory<...>>`: destroying that copy ran
  the base's destructor alone, so the per-type sub-factories, and the function objects they hold,
  were never destroyed (undefined behaviour; AddressSanitizer reports a new-delete-type-mismatch).
  `ResourceFactory`'s destructor is now virtual, and its moves are declared, so that a factory still
  moves.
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
- **`LabelBuckets` keeps each bucket's lower edge where the bucket opened.** The edge followed the
  bucket's cheapest label, so it moved when a cheaper label arrived and when that label was erased,
  and some labels lay below their bucket's edge. `is_dominated` then skipped buckets holding their
  dominators, and a search kept and extended labels that `LabelList` discards. Results were exact;
  a search with `LabelBuckets` now extends as many labels as one with `LabelList` (on Solomon's
  R211, 5,458,869 instead of 6,147,359).
