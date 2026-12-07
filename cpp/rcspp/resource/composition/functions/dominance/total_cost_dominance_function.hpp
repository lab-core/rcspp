// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/composition/resource_composition.hpp"
#include "rcspp/resource/functions/cost/cost_function.hpp"
#include "rcspp/resource/functions/dominance/dominance_function.hpp"

namespace rcspp {

/// @brief The default tolerance of @ref TotalCostDominanceFunction's cost comparison.
inline constexpr double kDefaultTotalCostTolerance = 1e-9;

/// @brief Label dominance on the total cost: every component other than the objective dominates
///        by its own rule, and the label's cost, which includes the penalties, is no larger.
///
/// `a` dominates `b` when:
/// 1. `a.get_cost() <= b.get_cost() + tolerance`, the label's cost: the objective plus every
///    component's cost, penalties included (@c CompositionCostFunction);
/// 2. each component other than the objective dominates the same component of `b` by its own
///    dominance function.
///
/// **The objective** is the first component of the first type slot (@c presets::add_cost_resource,
/// as rcspp's default graph assumes). It is not compared on its own: its value is part of the
/// total cost. It must be a pure cost (no feasibility of its own); the first comparisons at each
/// node check that its cost kind is @c CostKind::Value.
///
/// **Why:** comparing each component on its own (@c CompositionDominanceFunction) asks a label to
/// cost no more *and* to have paid no more penalty for each soft constraint, so each soft
/// constraint adds a dimension and the labels multiply. A penalised value whose future charges grow
/// with the value (@c PenaltyExtensionFunction's) needs only its value compared, the penalty being
/// in the total cost: its dominance is then registered with @c PenaltyComparison::ThroughTotalCost
/// (@c add_penalized_resource does it on a graph from @ref make_total_cost_graph). With a dominance
/// that also compares the penalty, the test is only stricter.
///
/// **The cost must be the total**, or penalties would be ignored: rcspp's default graph counts the
/// objective component only (@c ComponentCostFunction). The first comparisons at each node check
/// that the label's cost is the sum of its components' costs, and throw if not; build the graph
/// with @ref make_total_cost_graph.
///
/// **Every other component's cost is added to the objective**, so it must be 0
/// (@c TrivialCostFunction) unless the component charges a penalty: the presets and the shortcuts
/// register it so, but a cost function registered by hand (a @c ValueCostFunction on a time, say)
/// is added too, and the check that the cost is the sum cannot tell a cost that should not be
/// there.
///
/// It declares its cost order (@c cost_order_tolerance, the @p tolerance), so a cost-ordered label
/// container skips the pairs the costs rule out. Going backward, the same test with each
/// component's backward dominance: sound for a cost that is additive, and for one the join
/// completes (@c CostKind::Joined, a machine with penalties given its sources) when that
/// component's backward dominance asks that the join add no more (@c FiniteStateDominanceFunction:
/// a backward label that owes no more from any state). A penalty that is not read backward
/// (@c PenaltyCostFunction) is refused backward searches by the model checks.
///
/// @tparam ResourceTypes The graph's resource types.
template <typename... ResourceTypes>
    requires(ResourceTypeConcept<ResourceTypes> && ...)
class TotalCostDominanceFunction
    : public Clonable<TotalCostDominanceFunction<ResourceTypes...>,
                      DominanceFunction<ResourceTypeComposition<ResourceTypes...>>> {
        using Composed = Resource<ResourceTypeComposition<ResourceTypes...>>;

    public:
        /// @brief How many comparisons at each node check that the cost is the total.
        static constexpr int kCostChecks = 32;

        /// @brief The relative tolerance of that check.
        static constexpr double kCostCheckTolerance = 1e-9;

        /// @brief A dominance comparing total costs within @p tolerance.
        ///
        /// @param tolerance The cost comparison's tolerance; at least 0.
        /// @throws std::invalid_argument when @p tolerance is negative or not finite.
        explicit TotalCostDominanceFunction(double tolerance = kDefaultTotalCostTolerance)
            : tolerance_(tolerance) {
            if (!std::isfinite(tolerance) || tolerance < 0.0) {
                throw std::invalid_argument(
                    "TotalCostDominanceFunction: the tolerance must be finite and at least 0");
            }
        }

        [[nodiscard]] auto check_dominance(const Composed& lhs, const Composed& rhs)
            -> bool override {
            check_cost_is_total(lhs, rhs);
            if (!(lhs.get_cost() <= rhs.get_cost() + tolerance_)) {
                return false;
            }
            return all_but_objective(lhs,
                                     rhs,
                                     [](const auto& lhs_component, const auto& rhs_component) {
                                         return lhs_component <= rhs_component;
                                     });
        }

        [[nodiscard]] auto check_back_dominance(const Composed& lhs, const Composed& rhs)
            -> bool override {
            check_cost_is_total(lhs, rhs);
            if (!(lhs.get_cost() <= rhs.get_cost() + tolerance_)) {
                return false;
            }
            return all_but_objective(lhs,
                                     rhs,
                                     [](const auto& lhs_component, const auto& rhs_component) {
                                         return lhs_component.back_dominates(rhs_component);
                                     });
        }

        [[nodiscard]] auto cost_order_tolerance() const -> std::optional<double> override {
            return tolerance_;
        }

        [[nodiscard]] auto back_cost_order_tolerance() const -> std::optional<double> override {
            return tolerance_;
        }

        /// @brief The cost comparison's tolerance.
        [[nodiscard]] auto tolerance() const -> double { return tolerance_; }

    protected:
        void preprocess(size_t /*node_id*/) override { cost_checks_left_ = kCostChecks; }

    private:
        double tolerance_;
        int cost_checks_left_ = kCostChecks;

        template <typename Callable, size_t... SlotIndexes>
        [[nodiscard]] static auto all_but_objective(const Composed& lhs, const Composed& rhs,
                                                    Callable&& dominates,
                                                    std::index_sequence<SlotIndexes...> /*slots*/)
            -> bool {
            return (slot_dominates<SlotIndexes>(lhs, rhs, dominates) && ...);
        }

        template <typename Callable>
        [[nodiscard]] static auto all_but_objective(const Composed& lhs, const Composed& rhs,
                                                    Callable&& dominates) -> bool {
            return all_but_objective(lhs,
                                     rhs,
                                     std::forward<Callable>(dominates),
                                     std::index_sequence_for<ResourceTypes...>{});
        }

        template <size_t SlotIndex, typename Callable>
        [[nodiscard]] static auto slot_dominates(const Composed& lhs, const Composed& rhs,
                                                 Callable& dominates) -> bool {
            const auto& lhs_components = lhs.template get_components<SlotIndex>();
            const auto& rhs_components = rhs.template get_components<SlotIndex>();
            // The objective, the first component of the first slot, is in the total cost.
            for (size_t i = SlotIndex == 0 ? 1 : 0; i < lhs_components.size(); ++i) {
                if (!dominates(*lhs_components[i], *rhs_components[i])) {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] static auto sum_of_component_costs(const Composed& label) -> double {
            double sum = 0.0;
            label.for_each_component(
                [&sum](const auto& component) { sum += component.get_cost(); });
            return sum;
        }

        void check_cost_is_total(const Composed& lhs, const Composed& rhs) {
            if (cost_checks_left_ <= 0) {
                return;
            }
            --cost_checks_left_;
            for (const Composed* label : {&lhs, &rhs}) {
                const auto& first_slot = label->template get_components<0>();
                if (first_slot.empty() || first_slot.front()->cost_kind() != CostKind::Value) {
                    throw std::logic_error(
                        "TotalCostDominanceFunction: the first component of the first type is not "
                        "the objective (a cost whose kind is CostKind::Value); register it first, "
                        "with presets::add_cost_resource, since it is compared through the total "
                        "cost only");
                }
                const double cost = label->get_cost();
                const double sum = sum_of_component_costs(*label);
                if (std::abs(cost - sum) > kCostCheckTolerance * std::max(1.0, std::abs(sum))) {
                    throw std::logic_error(
                        "TotalCostDominanceFunction: a label's cost (" + std::to_string(cost) +
                        ") is not the sum of its components' costs (" + std::to_string(sum) +
                        "), so its penalties would be ignored; build the graph with "
                        "make_total_cost_graph, whose cost is a CompositionCostFunction");
                }
            }
        }
};

}  // namespace rcspp
