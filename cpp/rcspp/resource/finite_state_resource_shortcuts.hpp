// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

#include "rcspp/resource/concrete/finite_state_builders.hpp"
#include "rcspp/resource/concrete/finite_state_machine.hpp"
#include "rcspp/resource/concrete/finite_state_resource.hpp"
#include "rcspp/resource/concrete/functions/cost/penalty_cost_function.hpp"
#include "rcspp/resource/concrete/functions/dominance/finite_state_dominance_function.hpp"
#include "rcspp/resource/concrete/functions/dominance/min_max_dominance_function.hpp"
#include "rcspp/resource/concrete/functions/extension/finite_state_extension_function.hpp"
#include "rcspp/resource/concrete/functions/feasibility/live_state_feasibility_function.hpp"
#include "rcspp/resource/functions/cost/cost_function.hpp"
#include "rcspp/resource/functions/cost/trivial_cost_function.hpp"
#include "rcspp/resource/total_cost_resource_graph.hpp"

/// @file finite_state_resource_shortcuts.hpp
/// @brief One call to register a state moved by a @c FiniteStateMachine, or by one of the common
///        machines of @c finite_state_builders.hpp. Forward only, so they live here, not in
///        @c presets.hpp, whose presets all have a backward reading.

namespace rcspp {

/// @brief Registers a @c FiniteStateResource moved by @p machine: each arc's value is its letter.
///
/// Registers @c FiniteStateExtensionFunction, @c LiveStateFeasibilityFunction,
/// @c FiniteStateDominanceFunction, and as the cost @c PenaltyCostFunction when some move charges
/// a penalty, @c TrivialCostFunction when none does (a hard machine, which only forbids: its cost
/// is then known to be 0, and the model keeps its completion bound and inferred cost order).
///
/// **Forward only**: a penalty depends on the state, which a backward label does not know, so a
/// backward or bidirectional solve refuses the resource.
///
/// **A soft machine needs a graph from @c make_total_cost_graph**, whose cost includes the
/// penalties: on any other, this throws (rcspp's default graph counts the first component only, and
/// would ignore them without a word). The dominance then leaves the penalties to the total cost
/// (@c PenaltyComparison::ThroughTotalCost). To compare them one by one on a graph of one's own,
/// register the functions by hand (@c PenaltyComparison::Compared).
///
/// @tparam GraphType The graph type, deduced.
/// @param graph   The graph to register the resource on.
/// @param machine The machine; must not be null.
/// @throws std::invalid_argument when @p machine is null, or has penalties on a graph not made by
///         @c make_total_cost_graph.
template <typename GraphType>
void add_finite_state_resource(GraphType& graph, const SharedFiniteStateMachine& machine) {
    if (machine == nullptr) {
        throw std::invalid_argument("add_finite_state_resource: the machine must not be null");
    }
    if constexpr (!is_total_cost_graph_v<GraphType>) {
        if (machine->has_penalties()) {
            throw std::invalid_argument(
                "add_finite_state_resource: the machine charges penalties, which this graph's cost "
                "would ignore; make the graph with make_total_cost_graph");
        }
    }
    constexpr PenaltyComparison kComparison = is_total_cost_graph_v<GraphType>
                                                  ? PenaltyComparison::ThroughTotalCost
                                                  : PenaltyComparison::Compared;
    std::unique_ptr<CostFunction<FiniteStateResource>> cost;
    if (machine->has_penalties()) {
        cost = std::make_unique<PenaltyCostFunction<FiniteStateResource>>();
    } else {
        cost = std::make_unique<TrivialCostFunction<FiniteStateResource>>();
    }
    graph.template add_resource<FiniteStateResource>(
        std::make_unique<FiniteStateExtensionFunction>(machine),
        std::make_unique<LiveStateFeasibilityFunction>(),
        std::move(cost),
        std::make_unique<FiniteStateDominanceFunction>(kComparison));
}

/// @brief Registers bounds on each run of a counted letter (@c make_bounded_runs), for arcs of one
///        letter each.
///
/// An arc that stands for several letters takes the letter of their word: build the machine with
/// @c make_bounded_runs, add the words, then call @ref add_finite_state_resource. A soft rule needs
/// a graph from @c make_total_cost_graph, as @ref add_finite_state_resource does, and throws on any
/// other.
///
/// @tparam GraphType The graph type, deduced.
/// @param graph   The graph to register the resource on.
/// @param bounds  The bounds on a run's length.
/// @param options The first run's exemption and length.
/// @return The letters, to give each arc its value.
template <typename GraphType>
auto add_bounded_runs_resource(GraphType& graph, const CountBounds& bounds, RunOptions options = {})
    -> RunLetters {
    auto built = make_bounded_runs(bounds, options);
    add_finite_state_resource(graph, share_finite_state_machine(std::move(built.machine)));
    return built.letters;
}

/// @brief Registers bounds on the number of periods with a worked day (@c make_period_count), for
///        arcs of one letter each (as @ref add_bounded_runs_resource).
///
/// @tparam GraphType The graph type, deduced.
/// @param graph  The graph to register the resource on.
/// @param bounds The bounds on the number of periods worked.
/// @return The letters, to give each arc its value.
template <typename GraphType>
auto add_period_count_resource(GraphType& graph, const CountBounds& bounds) -> PeriodLetters {
    auto built = make_period_count(bounds);
    add_finite_state_resource(graph, share_finite_state_machine(std::move(built.machine)));
    return built.letters;
}

/// @brief Registers bounds on each run of consecutive periods with a worked day
///        (@c make_period_runs), for arcs of one letter each (as @ref add_bounded_runs_resource).
///
/// @tparam GraphType The graph type, deduced.
/// @param graph   The graph to register the resource on.
/// @param bounds  The bounds on a run's length, in periods.
/// @param options The first run's exemption and length, in periods.
/// @return The letters, to give each arc its value.
template <typename GraphType>
auto add_period_runs_resource(GraphType& graph, const CountBounds& bounds, RunOptions options = {})
    -> PeriodLetters {
    auto built = make_period_runs(bounds, options);
    add_finite_state_resource(graph, share_finite_state_machine(std::move(built.machine)));
    return built.letters;
}

/// @brief Registers a sequence of letters to avoid (@c make_forbidden_sequence), for arcs of one
///        letter each (as @ref add_bounded_runs_resource).
///
/// @tparam GraphType The graph type, deduced.
/// @param graph         The graph to register the resource on.
/// @param elements      The sequence: each element a set of symbols.
/// @param alphabet_size The number of symbols.
/// @param penalty       The cost of the number of occurrences.
/// @return The letters, to give each arc its value.
template <typename GraphType>
auto add_forbidden_sequence_resource(GraphType& graph, const std::vector<std::set<int>>& elements,
                                     int alphabet_size, const SharedPenalty<int>& penalty)
    -> SequenceLetters {
    auto built = make_forbidden_sequence(elements, alphabet_size, penalty);
    add_finite_state_resource(graph, share_finite_state_machine(std::move(built.machine)));
    return built.letters;
}

}  // namespace rcspp
