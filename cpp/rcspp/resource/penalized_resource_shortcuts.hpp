// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "rcspp/resource/concrete/functions/cost/joined_penalty_cost_function.hpp"
#include "rcspp/resource/concrete/functions/cost/penalty_cost_function.hpp"
#include "rcspp/resource/concrete/functions/dominance/min_max_dominance_function.hpp"
#include "rcspp/resource/concrete/functions/dominance/value_dominance_function.hpp"
#include "rcspp/resource/concrete/functions/extension/addition_extension_function.hpp"
#include "rcspp/resource/concrete/functions/extension/capacity_extension_function.hpp"
#include "rcspp/resource/concrete/functions/extension/penalty_extension_function.hpp"
#include "rcspp/resource/concrete/functions/extension/time_window_extension_function.hpp"
#include "rcspp/resource/concrete/functions/feasibility/min_max_feasibility_function.hpp"
#include "rcspp/resource/concrete/functions/feasibility/time_window_feasibility_function.hpp"
#include "rcspp/resource/concrete/penalized_resource.hpp"
#include "rcspp/resource/concrete/penalty.hpp"
#include "rcspp/resource/concrete/penalty_bounds.hpp"
#include "rcspp/resource/functions/cost/trivial_cost_function.hpp"
#include "rcspp/resource/functions/dominance/dominance_function.hpp"
#include "rcspp/resource/functions/node_bounds.hpp"
#include "rcspp/resource/total_cost_resource_graph.hpp"

/// @file penalized_resource_shortcuts.hpp
/// @brief One call per bounded value that may be hard or soft: switching between them changes a
///        @c Penalty, not the call. A soft rule needs a graph from @c make_total_cost_graph.
///
/// When no side of the rule charges, these register today's hard functions, so a hard model is
/// solved exactly as with @c presets::add_window_resource or @c presets::add_capacity_resource,
/// backward and bidirectional searches included. When a side charges, they register
/// @c PenaltyExtensionFunction, which makes the model forward only, but for a soft range
/// (@c PenaltyBounds::reads_backward); for that reason they live here, not in @c presets.hpp,
/// whose presets all have a backward reading.

namespace rcspp {

namespace detail {

/// @brief Per-node `{lower, upper}` pairs, as a map of time windows gives them.
///
/// @tparam V The value type.
template <typename V>
using NodeIntervals = std::map<size_t, std::pair<V, V>>;

}  // namespace detail

/// @brief Registers a value bounded by @p rule: hard or soft, as the rule says.
///
/// - **No side charges** (every side is hard or waits), and the lower sides all wait or none does:
///   today's functions on the rule's bounds, at no cost. All waiting:
///   `TimeWindowExtensionFunction`, `TimeWindowFeasibilityFunction` (a time window). None waiting:
///   `CapacityExtensionFunction` (`AdditionExtensionFunction` for an unsigned value),
///   `MinMaxFeasibilityFunction` (a capacity or a range). Both with `TrivialCostFunction` and
///   `ValueDominanceFunction`, except under a hard minimum above 0 (a range whose total must
///   reach 3 at the sink, arrivals before an opening refused): `MinMaxDominanceFunction`, since a
///   smaller value is the one less able to reach a minimum. A hard minimum makes the model
///   forward only: a backward label cannot check a floor, and the model checks refuse it.
/// - **Otherwise:** `PenaltyExtensionFunction(rule)`,
/// `MinMaxFeasibilityFunction(rule.hard_bounds())`,
///   `PenaltyCostFunction` (`TrivialCostFunction` when no side charges) and
///   `MinMaxDominanceFunction(rule.requirement_bounds())`. Forward only. On a graph from
///   @c make_total_cost_graph, the dominance leaves the penalties to the total cost
///   (@c PenaltyComparison::ThroughTotalCost).
/// - **A soft range** (@c PenaltyBounds::reads_backward, as @ref add_penalized_range_resource
///   makes with a soft side and the minimum at the sinks): the same, read both ways. The
///   feasibility function's window is `rule.join_bounds()` (no floor; the same verdicts on a total
///   of at least 0), so that the join tests the sum of the halves, and the cost
///   `JoinedPenaltyCostFunction(rule)`: the join pays what the halves' totals owe together, the
///   minimum's shortfall among it. Its minimum must apply at every sink and nowhere else.
///
/// **A rule that charges needs a graph from @c make_total_cost_graph**, whose cost includes the
/// penalties: on any other, this throws. rcspp's default graph (`ResourceGraph<...>()`) counts the
/// first component only, and would ignore them without a word. The check reads the graph's type,
/// when compiling: pass the graph as a @c TotalCostResourceGraph; one held as a @c ResourceGraph
/// (a reference or pointer to the base, or a @c clone) is refused. To compare the penalties one by
/// one on a graph of one's own, register the functions by hand (@c PenaltyComparison::Compared).
///
/// @tparam ResourceType A resource that carries a penalty, such as @c PenalizedRealResource.
/// @tparam GraphType    The graph type, deduced.
/// @tparam ValueType    The resource's value type.
/// @param graph The graph to register the resource on.
/// @param rule  The rule.
/// @throws std::invalid_argument when @p rule is null, or can charge on a graph not made by
///         @c make_total_cost_graph.
template <typename ResourceType, typename GraphType,
          typename ValueType = std::decay_t<decltype(std::declval<ResourceType>().get_value())>>
    requires CarriesPenalty<ResourceType>
void add_penalized_resource(GraphType& graph, const SharedPenaltyBounds<ValueType>& rule) {
    if (rule == nullptr) {
        throw std::invalid_argument("add_penalized_resource: the rule must not be null");
    }
    if (!rule->can_charge() && rule->all_wait()) {
        graph.template add_resource<ResourceType>(
            std::make_unique<TimeWindowExtensionFunction<ResourceType, ValueType>>(rule->bounds()),
            std::make_unique<TimeWindowFeasibilityFunction<ResourceType, ValueType>>(
                rule->bounds()),
            std::make_unique<TrivialCostFunction<ResourceType>>(),
            std::make_unique<ValueDominanceFunction<ResourceType>>());
        return;
    }
    if (!rule->can_charge() && rule->none_waits()) {
        // Under a minimum, a smaller value may be the one that cannot reach it.
        std::unique_ptr<DominanceFunction<ResourceType>> dominance;
        if (rule->has_hard_minimum()) {
            dominance =
                std::make_unique<MinMaxDominanceFunction<ResourceType, ValueType>>(rule->bounds());
        } else {
            dominance = std::make_unique<ValueDominanceFunction<ResourceType>>();
        }
        if constexpr (std::is_signed_v<ValueType>) {
            graph.template add_resource<ResourceType>(
                std::make_unique<CapacityExtensionFunction<ResourceType, ValueType>>(
                    rule->bounds()),
                std::make_unique<MinMaxFeasibilityFunction<ResourceType, ValueType>>(
                    rule->bounds()),
                std::make_unique<TrivialCostFunction<ResourceType>>(),
                std::move(dominance));
        } else {
            graph.template add_resource<ResourceType>(
                std::make_unique<AdditionExtensionFunction<ResourceType>>(),
                std::make_unique<MinMaxFeasibilityFunction<ResourceType, ValueType>>(
                    rule->bounds()),
                std::make_unique<TrivialCostFunction<ResourceType>>(),
                std::move(dominance));
        }
        return;
    }
    if constexpr (!is_total_cost_graph_v<GraphType>) {
        if (rule->can_charge()) {
            throw std::invalid_argument(
                "add_penalized_resource: the rule charges penalties, which this graph's cost "
                "would ignore; make the graph with make_total_cost_graph, and pass it as a "
                "TotalCostResourceGraph (the check reads the type: held as a ResourceGraph, it is "
                "refused)");
        }
    }
    constexpr PenaltyComparison kComparison = is_total_cost_graph_v<GraphType>
                                                  ? PenaltyComparison::ThroughTotalCost
                                                  : PenaltyComparison::Compared;
    auto extension = std::make_unique<PenaltyExtensionFunction<ResourceType>>(rule);
    const bool reads_backward = extension->reads_backward();
    std::unique_ptr<CostFunction<ResourceType>> cost;
    if (!rule->can_charge()) {
        cost = std::make_unique<TrivialCostFunction<ResourceType>>();
    } else if (reads_backward) {
        cost = std::make_unique<JoinedPenaltyCostFunction<ResourceType>>(rule);
    } else {
        cost = std::make_unique<PenaltyCostFunction<ResourceType>>();
    }
    graph.template add_resource<ResourceType>(
        std::move(extension),
        std::make_unique<MinMaxFeasibilityFunction<ResourceType, ValueType>>(
            reads_backward ? rule->join_bounds() : rule->hard_bounds()),
        std::move(cost),
        std::make_unique<MinMaxDominanceFunction<ResourceType, ValueType>>(
            rule->requirement_bounds(),
            kComparison));
}

/// @brief Registers a time window per node, late arrivals costing @p late: hard with
///        `Penalty<V>::hard()` (then exactly @c presets::add_window_resource), soft otherwise (on
///        a graph from @c make_total_cost_graph).
///
/// The rule: per-node `[earliest, latest]` (`[0, default_max]` at the other nodes); arriving early
/// waits; arriving late costs `late(arrival - latest)` at each customer (@c Charge::EachVisit).
/// For earliness without waiting, or per-node penalties, build the rule
/// (@c make_penalty_bounds) and call @ref add_penalized_resource.
///
/// @tparam ResourceType A resource that carries a penalty, such as @c PenalizedRealResource.
/// @tparam GraphType    The graph type, deduced.
/// @tparam ValueType    The resource's value type; never deduced from the arguments.
/// @param graph       The graph to register the resource on.
/// @param time_windows Per-node `{earliest, latest}` pairs.
/// @param late        What a late arrival costs, by how late it is.
/// @param default_max The latest arrival at the nodes absent from @p time_windows.
template <typename ResourceType, typename GraphType,
          typename ValueType = std::decay_t<decltype(std::declval<ResourceType>().get_value())>>
    requires CarriesPenalty<ResourceType>
void add_penalized_window_resource(
    GraphType& graph, detail::NodeIntervals<std::type_identity_t<ValueType>> time_windows,
    SharedPenalty<std::type_identity_t<ValueType>> late,
    std::type_identity_t<ValueType> default_max = std::numeric_limits<ValueType>::max() / 2) {
    add_penalized_resource<ResourceType>(
        graph,
        make_penalty_bounds<ValueType>(
            make_node_bounds<ValueType>(ValueType{0}, default_max, std::move(time_windows)),
            {.below = Below::wait(), .above = std::move(late), .charge = Charge::EachVisit}));
}

/// @brief A range for a total: a minimum and what a shortfall costs, a maximum and what an excess
///        costs, as @ref add_penalized_range_resource takes them.
///
/// @tparam V The value type.
template <typename V>
struct PenaltyRange {
        V min = V{};                                  ///< the minimum, at the nodes given with it
        SharedPenalty<V> below = Penalty<V>::hard();  ///< what a shortfall costs
        V max = std::numeric_limits<V>::max();        ///< the maximum, at every node
        SharedPenalty<V> above = Penalty<V>::hard();  ///< what an excess costs
};

/// @brief Registers a total in a range: a hard capacity with the default sides (then exactly
///        @c presets::add_capacity_resource), soft sides with a @c Penalty (on a graph from
///        @c make_total_cost_graph).
///
/// The rule: the maximum applies at every node, and its excess is charged once, for the largest
/// (@c Charge::Worst: a total that only grows exceeds one maximum). The minimum applies at the
/// nodes of @p min_at only, usually the sinks, where a shortfall is charged, or refused with the
/// default hard side (the hard range: forward only, see @ref add_penalized_resource). Loads must
/// be at least 0.
///
/// A soft range reads backward (@c PenaltyBounds::reads_backward): backward and bidirectional
/// searches accept it, with the minimum's shortfall charged at the join, so **@p min_at must then
/// be the graph's sinks**, every one of them (or empty without a minimum). The model checks
/// compare, on the model's arcs, the forward cost of paths into a sink with their backward and
/// joined costs, which tells a sink left out, but only on the arcs probed.
///
/// @tparam ResourceType A resource that carries a penalty, such as @c PenalizedIntResource.
/// @tparam GraphType    The graph type, deduced.
/// @tparam ValueType    The resource's value type; never deduced from the arguments.
/// @param graph  The graph to register the resource on.
/// @param range  The range and its sides.
/// @param min_at The nodes where the minimum applies.
/// @throws std::invalid_argument when the minimum is above 0 and @p min_at is empty, or the
///         minimum is above the maximum.
template <typename ResourceType, typename GraphType,
          typename ValueType = std::decay_t<decltype(std::declval<ResourceType>().get_value())>>
    requires CarriesPenalty<ResourceType>
void add_penalized_range_resource(GraphType& graph,
                                  PenaltyRange<std::type_identity_t<ValueType>> range,
                                  const std::set<size_t>& min_at = {}) {
    if (range.min > ValueType{} && min_at.empty()) {
        throw std::invalid_argument(
            "add_penalized_range_resource: a minimum needs the nodes where it applies (min_at), "
            "usually the sinks");
    }
    std::map<size_t, std::pair<ValueType, ValueType>> by_node;
    for (const size_t node_id : min_at) {
        by_node.emplace(node_id, std::pair<ValueType, ValueType>{range.min, range.max});
    }
    add_penalized_resource<ResourceType>(
        graph,
        make_penalty_bounds<ValueType>(
            make_node_bounds<ValueType>(ValueType{}, range.max, std::move(by_node)),
            {.below = std::move(range.below),
             .above = std::move(range.above),
             .charge = Charge::Worst}));
}

}  // namespace rcspp
