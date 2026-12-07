// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/penalized_resource.hpp"
#include "rcspp/resource/concrete/penalty_bounds.hpp"
#include "rcspp/resource/functions/cost/cost_function.hpp"

namespace rcspp {

/// @brief The cost of a soft range read both ways: the penalties a label has paid, and, at the
///        join, what the two halves' totals owe together.
///
/// Each half of a path pays the growth of its own excess over the upper bound
/// (@c PenaltyExtensionFunction, forward and @c extend_back): `above(a - upper)` for a forward
/// total `a`, `above(b - upper)` for a backward one `b`. The path owes `above(a + b - upper)`, and
/// the shortfall `below(min - (a + b))` at its sink, so the join adds
///
///     above(a + b - upper) - above(a - upper) - above(b - upper) + below(min - (a + b)),
///
/// at least 0 since `above` is convex and 0 up to the bound. The minimum is the rule's
/// @c PenaltyBounds::sink_minimum, the same at every sink; none, nothing. The cost kind is
/// @c CostKind::Joined, so backward and bidirectional solves accept it.
///
/// As @c PenaltyCostFunction, it returns the label's penalty, and a forward solve reads it the
/// same way.
///
/// @tparam ResourceType A resource that carries a penalty, such as a @c PenalizedResource.
template <typename ResourceType>
    requires CarriesPenalty<ResourceType>
class JoinedPenaltyCostFunction
    : public Clonable<JoinedPenaltyCostFunction<ResourceType>, CostFunction<ResourceType>> {
    public:
        /// @brief The scalar type of the value.
        using ValueType = std::decay_t<decltype(std::declval<ResourceType>().get_value())>;

        /// @brief The cost of @p rule read both ways.
        ///
        /// @param rule The rule; must not be null, and must read backward
        ///             (@c PenaltyBounds::reads_backward).
        /// @throws std::invalid_argument when @p rule is null or does not read backward.
        explicit JoinedPenaltyCostFunction(SharedPenaltyBounds<ValueType> rule)
            : rule_(std::move(rule)) {
            if (rule_ == nullptr) {
                throw std::invalid_argument("JoinedPenaltyCostFunction: the rule must not be null");
            }
            if (!rule_->reads_backward()) {
                throw std::invalid_argument(
                    "JoinedPenaltyCostFunction: the rule does not read backward (see "
                    "PenaltyBounds::reads_backward); use PenaltyCostFunction");
            }
        }

        /// @brief The penalties the label has paid.
        [[nodiscard]] auto get_cost(const ResourceType& resource) const -> double override {
            return static_cast<double>(resource.penalty());
        }

        /// @brief @c CostKind::Joined.
        [[nodiscard]] auto cost_kind() const -> CostKind override { return CostKind::Joined; }

        /// @brief What the two totals owe together beyond the halves' own excesses: the excess of
        ///        their sum, less the halves', and the sum's shortfall under the minimum.
        ///
        /// @param forward  The forward label's resource: the prefix's total.
        /// @param backward The backward label's resource: the suffix's total.
        /// @return The cost the join adds, at least 0.
        [[nodiscard]] auto join_cost(const ResourceType& forward,
                                     const ResourceType& backward) const -> double override {
            const auto prefix = static_cast<double>(forward.get_value());
            const auto suffix = static_cast<double>(backward.get_value());
            const double total = prefix + suffix;
            const Penalty<ValueType>& above = *rule_->default_sides().above;
            const auto upper = static_cast<double>(rule_->bounds()->default_upper());
            // At least 0 by convexity; the clamp only removes rounding.
            double owed = std::max(0.0,
                                   above.cost(total - upper) - above.cost(prefix - upper) -
                                       above.cost(suffix - upper));
            if (const auto minimum = rule_->sink_minimum()) {
                owed += rule_->sink_shortfall().cost(static_cast<double>(*minimum) - total);
            }
            return owed;
        }

        /// @brief The rule.
        [[nodiscard]] auto rule() const -> const SharedPenaltyBounds<ValueType>& { return rule_; }

    private:
        SharedPenaltyBounds<ValueType> rule_;
};

}  // namespace rcspp
