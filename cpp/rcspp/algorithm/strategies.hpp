// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include "rcspp/algorithm/diversification_search.hpp"
#include "rcspp/algorithm/labelling/parts/admission/admit_all.hpp"
#include "rcspp/algorithm/labelling/parts/driver/improving_tabu_episodes.hpp"
#include "rcspp/algorithm/labelling/parts/driver/tabu_episodes.hpp"
#include "rcspp/algorithm/labelling/parts/retention/keep_while_waiting.hpp"
#include "rcspp/algorithm/labelling/parts/retention/retention.hpp"
#include "rcspp/algorithm/labelling/parts/schedule/best_first_schedule.hpp"
#include "rcspp/algorithm/labelling/parts/schedule/cost_key.hpp"
#include "rcspp/algorithm/labelling/parts/schedule/cost_plus_bound_key.hpp"
#include "rcspp/algorithm/labelling/parts/schedule/depth_first_schedule.hpp"
#include "rcspp/algorithm/labelling/parts/schedule/fifo_schedule.hpp"
#include "rcspp/algorithm/labelling/parts/schedule/pull_schedule.hpp"
#include "rcspp/algorithm/labelling/parts/schedule/sweep_schedule.hpp"
#include "rcspp/algorithm/labelling/parts/schedule/tabu_child_filter.hpp"

/// @brief The strategies a solve names: @c graph.solve<strategy::AStar>(...).
///
/// @par How a labelling search works
/// A @b label stands for a partial path: the path from a start node to the label's node, with
/// its cost and its resource values. The search starts with one label at each start node (the
/// sources when searching forward, the sinks when searching backward). It then repeats one
/// @b step: it @b takes a waiting label and @b extends it along each arc leaving its node, which
/// creates one new label per arc. A new label that breaks a resource constraint is dropped. When
/// a label reaches an end node (a sink forward, a source backward), its path is a solution.
///
/// @par Glossary
/// - @b Waiting label: a label created but not extended yet.
/// - @b Schedule: decides which waiting label is taken next (first in first out, cheapest first,
///   depth first, ...). It is the only part a strategy must name.
/// - @b Take rule: the checks a label goes through when it is taken, before it is extended. A
///   label dominated since it was queued is dropped, and so is one that cannot lead to a path
///   cheap enough to report (when a prune is on). A label at an end node is not extended: its
///   path is a solution.
/// - @b Dominance: label A dominates label B at the same node when A costs no more and its
///   resources are no worse, so every way to finish B's path also finishes A's at no greater
///   cost. B can then be dropped without losing the best path.
/// - @b Admission: decides whether a new label is kept. The exact searches keep a label only if
///   no label at its node dominates it; the heuristics keep every feasible label.
/// - @b Retention: decides where kept labels are stored and for how long. The exact searches keep
///   them at their node until the end of the solve; the heuristics keep a label only until it
///   has been extended.
/// - @b Label pool: where labels are allocated. To @b release a label is to give it back to the
///   pool for reuse. A label stays alive while a label extended from it does, since that
///   label's path goes through it.
/// - @b Per-node quota (@c max_extended_labels_per_node): the most labels a node may extend in
///   one phase. Labels over the quota are @b stored @b aside, not dropped.
/// - @b Memory pressure: when the process uses nearly all the memory allowed, the per-node quota
///   is lowered (@c memory_pressure_max_labels_per_node) and the waiting labels over it are
///   stored aside. From the second time on, the labels stored aside earlier are dropped.
/// - @b Phase: the search runs until no label is waiting. If labels were stored aside, they are
///   then put back and a new phase starts, up to @c max_phases phases. One phase is enough when
///   nothing was stored aside.
/// - @b Upper bound: a path is reported only if it costs less than this. The @b incumbent is the
///   cheapest path found so far in the solve.
/// - @b Completion bound: for each node, a lower bound on the cost still needed to reach an end
///   node. A* uses it to order labels; the prunes use it to drop labels that cannot lead to a
///   path cheaper than the upper bound.
/// - @b Clamp: an extension clamps when it forces the value it computes into a range, for
///   example a floor: max(0, value + arc). An arc then does not always add the same amount, so
///   a path's cost is not the sum of what its arcs add, which the completion bound and the
///   backward searches need. See @c ExtensionFunction::is_clamped.
/// - @b Arc mask: a list of arcs the search must not use (@b hard arcs) or may use only when the
///   schedule allows it (@b soft arcs). The graph itself is not changed.
/// - @b Driver: runs the same search several times in one solve, and may change it between
///   @b runs. The tabu searches use one, and call each run an @b episode.
/// - @b Tabu arc: an arc the tabu searches avoid for a while, because it was on a path they
///   found. A dive does not take a tabu arc, unless every arc it could take from that node is
///   tabu. The arc stays tabu for a number of episodes, its @b tenure (@c tabu_tenure). The
///   tenure grows while episodes find nothing new or better, and shrinks when one does.
/// - @b Dive: a depth-first search that follows one path to an end node before trying others,
///   to find a good path fast. Greedy and the tabu searches are dives.
/// - @b Proven: the result is a proof that no better path exists. A solve is proven only if it
///   ran to the end (status @c Complete) and nothing that can hide a path was used (an arc mask,
///   a relaxed admission rule, a driver that forbids arcs, ...). See @c ProofLoss.
/// - @b Bidirectional search, @b half-way point, @b join: a bidirectional search runs a forward
///   search from the sources and a backward search from the sinks. Each stops extending a label
///   once one resource (the clock, for example time) passes the half-way point. At the end, the
///   @b join pairs each forward label with the backward labels at the same node, and keeps the
///   pairs that form a feasible path.
///
/// @par Strategies are descriptors
/// A labelling strategy is a descriptor: a struct whose members name the parts its search is
/// built from. @c create_algorithm reads these members, and no others:
///
/// - `template <typename ResourceType, typename Direction> using schedule = ...;` the order in
///   which labels are taken (required);
/// - `template <typename ResourceType, typename Direction> using admission = ...;` whether a new
///   label is kept at its node (default: @c parts::DominanceAdmission);
/// - `template <typename ResourceType, typename Direction> using retention = ...;` where kept
///   labels live, as a type whose member template `type<ContainerType>` is the retention
///   (default: @c parts::KeepAtNodes);
/// - `template <typename ResourceType, typename Direction> using observer = ...;` told of every
///   extension (default: @c parts::NoObserver);
/// - `using interleave = ...;` which side of a bidirectional search works next (default:
///   @c parts::LeastWorkFirst);
/// - `using driver = ...;` runs the search several times in one solve, each run up to
///   @c max_phases phases (@c parts::Driver; default: none, one run). A strategy with a driver
///   never searches bidirectionally;
/// - `static constexpr bool backward = false;` or `bidirectional = false;` the strategy refuses
///   that direction: @c create_algorithm then throws @c std::invalid_argument when asked for it.
///
/// The first four are templates on the resource type and the search's direction, so a strategy
/// can use a different part forward and backward; a plain type there is refused at compile time.
/// @c interleave and @c driver are plain types. The direction itself is chosen at run time, with
/// @c params.direction. The library's strategies below are written exactly as one's own would
/// be; docs/advanced/algorithms.md, "A strategy of one's own", gives examples and the rules the
/// concepts cannot check.
///
/// Greedy, BoundGuidedGreedy, Tabu and ImprovingTabu are heuristics: dives, built from the
/// depth-first parts; the tabu searches add a driver. They search forward or backward, never
/// bidirectionally. DominanceDive, DominanceTabu and DominanceImprovingTabu are Greedy, Tabu and
/// ImprovingTabu with the exact searches' admission and retention, so they read the admission
/// rule; DominanceDive has no driver, and searches in every direction.
///
/// Diversification is not a labelling search: its descriptor names a class of its own,
/// `template <typename ResourceType, typename LabelContainerType> using algorithm = ...;`, and
/// searches forward only.
namespace rcspp::strategy {

/// @brief Labels taken first in, first out.
struct Simple {
        template <typename ResourceType, typename Direction>
        using schedule = parts::FifoSchedule<ResourceType>;
};

/// @brief Labels taken by cost plus completion bound, lowest first (A*).
///
/// A label's completion bound is a lower bound on the cost still to pay from its node to an end
/// node: the shortest distance with the resource constraints dropped, computed at the start of
/// each solve by one Bellman–Ford run from the end nodes, each arc weighted by the cost a label
/// gains along it (@c detail::compute_completion_bound, in labelling/completion_bound.hpp).
struct AStar {
        template <typename ResourceType, typename Direction>
        using schedule = parts::BestFirstSchedule<ResourceType>;
};

/// @brief Labels taken node by node, in the graph's node order (@c Node::pos(), as
///        @c sort_nodes_by_connectivity sets it, or by id): ascending forward, descending
///        backward, sweep after sweep until no label waits.
struct Pushing {
        template <typename ResourceType, typename Direction>
        using schedule = parts::SweepSchedule<ResourceType, Direction>;
};

/// @brief One node visited at a time, in Pushing's node order, pulling into it the labels
///        waiting at its neighbours: its predecessors forward, its successors backward.
struct Pulling {
        template <typename ResourceType, typename Direction>
        using schedule = parts::PullSchedule<ResourceType, Direction>;
};

/// @brief A greedy dive: a depth-first search that takes the cheapest child first. It searches
///        forward from the sources or backward from the sinks, not bidirectionally.
///
/// Every feasible label is kept, with no dominance test (@c parts::AdmitAll), but only while it
/// waits to be taken: no label stays at the nodes behind the dive (@c parts::KeepWhileWaiting).
/// At a dead end, the dive goes back to the last label still waiting. A path is recorded when
/// its label at an end node is taken.
///
/// @c max_iterations counts the labels taken. With no limit (the default), Greedy tries every
/// path, so it finds the optimum, but its work grows with the number of paths.
struct Greedy {
        template <typename ResourceType, typename Direction>
        using schedule = parts::DepthFirstSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = parts::Retain<parts::KeepWhileWaiting>;
        static constexpr bool bidirectional = false;
};

/// @brief Greedy's dive, but each label's children are taken by cost plus completion bound
///        (g + h, A*'s key; @c parts::CostPlusBoundKey), lowest first, so that the dive heads
///        toward the cheapest completion. Forward or backward, not bidirectionally.
///
/// Like Greedy, it is a heuristic: it has no dominance test, and its result is a proof only if
/// the dive runs out of paths. It is meant to be used with @c prune_by_threshold, which uses the
/// same bound to drop the labels that cannot beat the upper bound.
///
/// @c max_iterations counts the labels taken, as in Greedy. The completion bound is A*'s (see
/// AStar), computed at the start of each solve.
struct BoundGuidedGreedy {
        template <typename ResourceType, typename Direction>
        using schedule = parts::DepthFirstSchedule<ResourceType, parts::CostPlusBoundKey>;
        template <typename ResourceType, typename Direction>
        using admission = parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = parts::Retain<parts::KeepWhileWaiting>;
        static constexpr bool bidirectional = false;
};

/// @brief A tabu search: Greedy's dive, run in episodes. Each episode stops at the first path it
///        finds, and the arcs of that path are then tabu for the next episodes, so that the
///        next dives look elsewhere. Forward or backward, never bidirectionally.
///
/// An arc stays tabu for @c tabu_tenure − 1 episodes, plus an adaptive extra that grows after
/// an episode that found nothing new and shrinks after one that found a new path
/// (@c parts::TabuEpisodes). The dive drops a child reached along a tabu arc, unless every child
/// is (@c parts::TabuChildFilter).
///
/// @c max_iterations counts episodes, and must be finite. With no limit, the solve logs an error
/// and runs no episode. With 0, it runs no episode either, and returns nothing.
struct Tabu {
        template <typename ResourceType, typename Direction>
        using schedule =
            parts::DepthFirstSchedule<ResourceType, parts::CostKey, parts::TabuChildFilter>;
        template <typename ResourceType, typename Direction>
        using admission = parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = parts::Retain<parts::KeepWhileWaiting>;
        using driver = parts::TabuEpisodes;
};

/// @brief Tabu's episodes after a first dive with no arc tabu (the construction), with a tenure
///        that adapts to whether the episodes improve on the best path
///        (@c parts::ImprovingTabuEpisodes). Forward or backward.
///
/// An episode improves when it finds a path strictly cheaper than the best so far; the tabu
/// tenure then shortens. After @c non_improving_episodes_before_growth episodes in a row that
/// do not improve, the tenure grows. Each episode still stops at its first path, whatever it
/// costs.
///
/// @c max_iterations counts the episodes after the construction, and must be finite: with no
/// limit, the solve logs an error and runs nothing. With 0, only the construction runs, and its
/// path is returned.
struct ImprovingTabu {
        template <typename ResourceType, typename Direction>
        using schedule =
            parts::DepthFirstSchedule<ResourceType, parts::CostKey, parts::TabuChildFilter>;
        template <typename ResourceType, typename Direction>
        using admission = parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = parts::Retain<parts::KeepWhileWaiting>;
        using driver = parts::ImprovingTabuEpisodes;
};

/// @brief A dive with dominance: Greedy's order (depth first, cheapest child first), but the
///        labels are kept at their nodes and compared there, as in the exact searches.
///
/// A new label is kept only if no label at its node dominates it (@c parts::DominanceAdmission),
/// and the labels kept stay at their nodes until the end of the solve (@c parts::KeepAtNodes).
/// So, unlike Greedy, it reads @c admission_rule: with @c KBest or @c Relaxed it is a dive that
/// keeps fewer labels per node. With no budget and the exact rule it is exact, as Simple is: it
/// finds the optimum, in every direction, bidirectionally included.
///
/// Its first paths come early, which makes it useful under a budget. Stopped by
/// @c max_iterations (labels taken) or the time limit, it returns the paths of the labels then at
/// the end nodes. As in Simple, a path is read from the end nodes when the search ends, so
/// @c max_solutions does not stop it early.
struct DominanceDive {
        template <typename ResourceType, typename Direction>
        using schedule = parts::DepthFirstSchedule<ResourceType>;
};

/// @brief Tabu's episodes with dominance: Tabu's dive and driver with the exact searches'
///        admission and retention, so that it reads @c admission_rule. Forward or backward,
///        never bidirectionally.
///
/// Within an episode, a new label is kept only if no label at its node dominates it, and the
/// labels stay at their nodes (@c parts::DominanceAdmission, @c parts::KeepAtNodes). Dominance
/// holds within one episode only: each episode starts again from the start labels, with empty
/// nodes (@c Driven::reseed). An episode still stops at its first path, but the paths of the
/// other labels then at the end nodes are returned too, so one episode may return several.
///
/// A child reached along a tabu arc is admitted before the tabu filter drops it, so it may evict
/// a sibling it dominates at the same node: the dive then loses both.
///
/// Everything else is as in Tabu: the arcs of the path an episode stopped at are tabu for the
/// next episodes, and @c max_iterations counts episodes and must be finite.
struct DominanceTabu {
        template <typename ResourceType, typename Direction>
        using schedule =
            parts::DepthFirstSchedule<ResourceType, parts::CostKey, parts::TabuChildFilter>;
        using driver = parts::TabuEpisodes;
};

/// @brief ImprovingTabu with dominance: ImprovingTabu's construction, episodes and adaptive
///        tenure, with the exact searches' admission and retention, as in DominanceTabu.
///        Forward or backward, never bidirectionally.
///
/// Dominance holds within one episode only, and an episode returns the paths of every label at
/// the end nodes when it stops (see DominanceTabu). @c max_iterations counts the episodes after
/// the construction, and must be finite; with 0, only the construction runs.
struct DominanceImprovingTabu {
        template <typename ResourceType, typename Direction>
        using schedule =
            parts::DepthFirstSchedule<ResourceType, parts::CostKey, parts::TabuChildFilter>;
        using driver = parts::ImprovingTabuEpisodes;
};

/// @brief Solves @p Inner again and again, forward only (@ref DiversificationSearch). The arcs
///        of each path found are left out of the next @c tabu_tenure − 1 solves, plus an
///        adaptive extra, so that each solve finds a different path.
///
/// The arcs left out are hard arcs of the inner algorithm's arc mask; arcs with an end in
/// @c tabu_exempt_node_ids are never left out. @c max_iterations counts the inner solves, and
/// must be finite. Each inner solve keeps one path, whatever the params say, and has its own
/// budget (@ref DiversificationSearch::inner_iteration_budget): 20 labels taken per node of the
/// graph and never fewer than 1000 for a labelling search such as Greedy; 1000 episodes for a
/// driven search such as Tabu.
///
/// @tparam Inner The strategy solved each time; Greedy by default.
template <typename Inner = Greedy>
struct Diversification {
        template <typename ResourceType, typename LabelContainerType>
        using algorithm = DiversificationSearch<ResourceType, LabelContainerType, Inner>;
};

}  // namespace rcspp::strategy
