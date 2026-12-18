// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <unordered_set>

#include "rcspp/algorithm/algorithm.hpp"
#include "rcspp/algorithm/algorithm_params.hpp"
#include "rcspp/algorithm/arc_mask.hpp"
#include "rcspp/algorithm/labelling/completion_bound.hpp"
#include "rcspp/algorithm/labelling/half_way.hpp"
#include "rcspp/algorithm/labelling/parts/admission/admission.hpp"
#include "rcspp/algorithm/solution.hpp"
#include "rcspp/algorithm/source_join.hpp"
#include "rcspp/graph/graph.hpp"
#include "rcspp/label/label_pool.hpp"

namespace rcspp::detail {

/// @brief Whether a search runs alone or as one side of a bidirectional search. A cut reads it
///        (@c parts::StoredAsideLabels::store_aside, through @ref SearchContext::should_abandon).
enum class Role : std::uint8_t {
    /// A single-direction search: a cut stores the label aside for the next phase.
    Single,
    /// One side of a bidirectional search, which runs one phase: a cut abandons the label (it
    /// stays in its container, never extended) and counts it.
    BidirectionalSide,
};

/// @brief What every part of a search reads of its solve. Built at the start of each solve by
///        @c Algorithm::make_context, one per search (two for a bidirectional search).
///
/// Every pointer is valid for the whole solve. Each points to the graph or to a member of the
/// algorithm, with two exceptions:
/// - @ref completion_bound points to the search's own bound (@c Search::completion_bound);
/// - @ref arc_mask points to the caller's mask (@c Algorithm::set_arc_mask), or to a driver's
///   own (@c Driven::use_arc_mask).
///
/// During the solve, the take rule lowers @c *incumbent, memory pressure lowers @c *quota, and
/// a driver may set @ref arc_mask and @ref run_ends_at_end_node.
///
/// @tparam ResourceType The resource type carried by labels.
template <typename ResourceType>
struct SearchContext {
        const Graph<ResourceType>* graph = nullptr;
        LabelPool<ResourceType>* pool = nullptr;
        const AlgorithmBaseParams* params = nullptr;
        /// This solve's number of solutions (@c Algorithm::make_context sets it: the params'
        /// @c max_solutions, or the solve's own, @c SolveLimitParams). Empty: the params'.
        std::optional<size_t> max_solutions;
        /// The cost upper bound the solve was given (`cost_upper_bound`): a path costing at or
        /// above it is not returned. It does not change during the solve; +infinity: no bound.
        double upper_bound = std::numeric_limits<double>::infinity();
        /// The incumbent: the cost of the cheapest path found so far, or @ref upper_bound until a
        /// cheaper one is found. The take rule lowers it at each end-node label. The incumbent
        /// prune (@c prune_by_incumbent) reads it.
        double* incumbent = nullptr;
        /// The per-node quota: the most labels a schedule hands out at one node in one phase. It
        /// starts at @c max_extended_labels_per_node (@c kNoLimit: no quota).
        size_t* quota = nullptr;
        const std::unordered_set<Solution>* solutions = nullptr;  ///< those recorded so far
        parts::AdmissionContext admission;                        ///< the rule and what it reads
        const CompletionBound<ResourceType>* completion_bound = nullptr;  ///< the completion bound
        /// The arc mask. The search skips its hard arcs; a child filter may read its soft ones
        /// (@c parts::TabuChildFilter). Null when no mask is set: every arc is open.
        const ArcMask* arc_mask = nullptr;
        Role role = Role::Single;
        /// Whether the incumbent prune adds the completion bound to a label's cost: the bound is
        /// valid (@c Algorithm::refresh_completion_bound_validity). Otherwise the prune compares
        /// the cost alone.
        bool prune_adds_completion_bound = false;
        /// A bidirectional side: counts the labels its cuts abandon. Null for a single-direction
        /// search, whose cuts store labels aside.
        size_t* number_of_abandoned_labels = nullptr;
        /// A bidirectional side: the half-way point, past which a label is kept unextended
        /// (@ref HalfWay). Null for a single-direction search.
        const HalfWay<ResourceType>* half_way = nullptr;
        /// The cost of the path a backward label at a source holds (@ref SourceJoin): read by
        /// the take rule of a backward search, when such a label lowers the incumbent.
        const SourceJoin<ResourceType>* source_join = nullptr;
        /// True if each run stops at the first path it finds. Set by a driver
        /// (@c Driven::end_runs_at_end_node). The take rule then records an end-node label as
        /// soon as it is taken, whatever the retention, and @ref should_end_run ends the run.
        bool run_ends_at_end_node = false;

        /// @brief Whether a cut abandons a label instead of storing it aside: on a bidirectional
        ///        side, which runs one phase, so there is no next phase to store it for.
        [[nodiscard]] bool should_abandon() const { return role == Role::BidirectionalSide; }

        /// @brief Called after a step records a path: true if the run must stop now. It always
        ///        must when @ref run_ends_at_end_node is set; otherwise, once the solve holds
        ///        @ref max_solutions solutions.
        [[nodiscard]] bool should_end_run() const {
            return run_ends_at_end_node ||
                   solutions->size() >= max_solutions.value_or(params->max_solutions);
        }
};

}  // namespace rcspp::detail

namespace rcspp::parts {

/// @brief What a part of a search reads of its solve (@c detail::SearchContext), under the name
///        the parts use.
///
/// The parts a strategy of one's own may write take it: a schedule's @c initialize and @c next,
/// a key, a child filter's @c select. A part reads its fields; it changes none of them, except
/// through the members it is handed for that (it releases labels through @c pool, with
/// @c LabelPool::release_with_ref_count). It reads @c completion_bound only if its schedule says
/// so (`static constexpr bool reads_completion_bound`, which a depth-first or best-first schedule
/// takes from its key), since the search computes the bound only when something reads it.
///
/// @tparam ResourceType The resource type carried by labels.
template <typename ResourceType>
using SearchContext = detail::SearchContext<ResourceType>;

}  // namespace rcspp::parts
