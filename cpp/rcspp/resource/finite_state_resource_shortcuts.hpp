// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>
#include <stdexcept>
#include <utility>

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
/// @brief One call to register a state moved by a @c FiniteStateMachine. Forward only, so it lives
///        here, not in @c presets.hpp, whose presets all have a backward reading.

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

}  // namespace rcspp
