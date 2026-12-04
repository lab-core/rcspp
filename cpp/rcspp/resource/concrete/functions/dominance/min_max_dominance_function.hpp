// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cstddef>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <typeinfo>
#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/numerical_resource.hpp"
#include "rcspp/resource/concrete/penalized_resource.hpp"
#include "rcspp/resource/functions/dominance/dominance_function.hpp"
#include "rcspp/resource/functions/node_bounds.hpp"
#include "rcspp/resource/resource_traits.hpp"

namespace rcspp {

/// @brief Whether a dominance compares the penalties a value carries, or leaves them to the total
///        cost.
enum class PenaltyComparison {
    /// The penalty paid must be no larger: for a label dominance that compares each component on
    /// its own (@c CompositionDominanceFunction).
    Compared,
    /// The penalty is not compared: only under a dominance that compares the total cost, which
    /// includes it (@c TotalCostDominanceFunction). Unsound under any other.
    ThroughTotalCost,
};

/// @brief Dominance of a value bounded below and above (@c MinMaxFeasibilityFunction's pair): a
///        smaller value dominates, unless it may still have to meet a minimum the other value has
///        met.
///
/// `lhs` dominates `rhs` when:
/// 1. `lhs <= rhs`, as @c ValueDominanceFunction;
/// 2. `lhs` is past every minimum ahead, or the values are equal: a smaller value is the one less
///    able to reach a minimum, so without this condition the only label that can still meet it may
///    be dropped (a positive minimum with @c ValueDominanceFunction loses feasible paths);
/// 3. for a value that carries a penalty (@ref CarriesPenalty), `lhs` has paid no more, unless the
///    penalty is compared through the total cost (@ref PenaltyComparison).
///
/// **The minimum ahead** is the largest lower bound of @p bounds, at any node: a label at a node
/// does not know which nodes it can still reach. With no minimum above the smallest value a path
/// can hold (a capacity's 0), condition 2 always holds and this is @c ValueDominanceFunction.
///
/// **Sound for** an extension that never decreases the value and keeps the order of values (a sum
/// of loads of at least 0, a time window's step), and, for a penalised value, convex charges that
/// never decrease with the value above its upper bound (@c PenaltyExtensionFunction's).
///
/// Going backward it is the forward test only between equal values (and penalties), which is
/// always sound and keeps a backward search exact; models with a positive minimum are refused a
/// bidirectional search by the model checks anyway.
///
/// @tparam ResourceType A numerical resource, or a @c PenalizedResource.
/// @tparam ValueType    The scalar type of the value.
template <typename ResourceType,
          typename ValueType = std::decay_t<decltype(std::declval<ResourceType>().get_value())>>
    requires is_numerical_resource_v<ResourceType>
class MinMaxDominanceFunction : public Clonable<MinMaxDominanceFunction<ResourceType, ValueType>,
                                                DominanceFunction<ResourceType>> {
    public:
        /// @brief A dominance under the minimums of @p bounds (their lower bounds).
        ///
        /// @param bounds     The bounds, as given to @c MinMaxFeasibilityFunction; for a rule,
        ///                   its @c requirement_bounds().
        /// @param comparison Whether the penalty is compared, or left to the total cost.
        /// @throws std::invalid_argument when @p bounds is null.
        explicit MinMaxDominanceFunction(const SharedNodeBounds<ValueType>& bounds,
                                         PenaltyComparison comparison = PenaltyComparison::Compared)
            : compare_penalty_(comparison == PenaltyComparison::Compared) {
            if (bounds == nullptr) {
                throw std::invalid_argument("MinMaxDominanceFunction: the bounds must not be null");
            }
            minimum_ahead_ = bounds->default_lower();
            for (const auto& [node_id, bound] : bounds->by_node()) {
                minimum_ahead_ = std::max(minimum_ahead_, bound.first);
            }
        }

        /// @brief A dominance under a default minimum and per-node minimums, as
        ///        @c MinMaxFeasibilityFunction takes them.
        ///
        /// @param default_min        The minimum at nodes without their own.
        /// @param default_max        The maximum at nodes without their own (not read).
        /// @param min_max_by_node_id Per-node `{min, max}` pairs.
        MinMaxDominanceFunction(
            ValueType default_min, ValueType default_max,
            std::map<size_t, std::pair<ValueType, ValueType>> min_max_by_node_id = {})
            : MinMaxDominanceFunction(
                  make_node_bounds(default_min, default_max, std::move(min_max_by_node_id))) {}

        /// @brief Whether @p lhs_resource dominates @p rhs_resource (see the class).
        [[nodiscard]] auto check_dominance(const ResourceType& lhs_resource,
                                           const ResourceType& rhs_resource) -> bool override {
            if (!lhs_resource.leq(rhs_resource)) {
                return false;
            }
            if (!lhs_resource.geq(minimum_ahead_) && !rhs_resource.leq(lhs_resource)) {
                return false;
            }
            return penalty_dominates(lhs_resource, rhs_resource);
        }

        /// @brief Going backward: equal values, and no more penalty paid.
        [[nodiscard]] auto check_back_dominance(const ResourceType& lhs_resource,
                                                const ResourceType& rhs_resource) -> bool override {
            return lhs_resource.leq(rhs_resource) && rhs_resource.leq(lhs_resource) &&
                   penalty_dominates(lhs_resource, rhs_resource);
        }

        /// @brief The value order shifted by @p delta, as @c ValueDominanceFunction's: a necessary
        ///        condition of @ref check_dominance, and the order @c LabelBuckets places values
        ///        in.
        auto fast_check_dominance(const ResourceType& lhs_resource,
                                  const ResourceType& rhs_resource, double delta) -> bool override {
            return lhs_resource.leq(rhs_resource.get_value() + delta);
        }

        /// @brief The tolerance of the value comparison, as @c ValueDominanceFunction's: machine
        ///        epsilon for a @c double value, 0 for an integer one; none for a derived class.
        [[nodiscard]] auto value_order_tolerance() const -> std::optional<double> override {
            if (typeid(*this) != typeid(MinMaxDominanceFunction)) {
                return std::nullopt;
            }
            if constexpr (std::is_same_v<ValueType, double>) {
                return std::numeric_limits<double>::epsilon();
            } else if constexpr (std::is_integral_v<ValueType>) {
                return 0.0;
            } else {
                return std::nullopt;
            }
        }

        /// @brief The largest minimum, which a value is past or must equal the other's.
        [[nodiscard]] auto minimum_ahead() const -> ValueType { return minimum_ahead_; }

        /// @brief Whether the penalty is compared.
        [[nodiscard]] auto compares_penalty() const -> bool { return compare_penalty_; }

    private:
        ValueType minimum_ahead_{};
        bool compare_penalty_ = true;

        [[nodiscard]] auto penalty_dominates(const ResourceType& lhs_resource,
                                             const ResourceType& rhs_resource) const -> bool {
            if constexpr (CarriesPenalty<ResourceType>) {
                if (compare_penalty_) {
                    return value_leq(lhs_resource.penalty(), rhs_resource.penalty());
                }
            }
            return true;
        }
};

}  // namespace rcspp
