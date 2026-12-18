// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/finite_state_resource.hpp"
#include "rcspp/resource/concrete/functions/dominance/min_max_dominance_function.hpp"
#include "rcspp/resource/functions/dominance/dominance_function.hpp"

namespace rcspp {

/// @brief Dominance of a machine's state: the same state, and no more penalty paid.
///
/// Two labels in the same state pay the same on every completion, so the one that has paid less
/// is never worse. Labels in different states are not compared: a state that pays less on every
/// completion than another would need the machine's corrections (L4).
///
/// Under a dominance that compares the total cost (@c make_total_cost_graph), the penalty is
/// already in the total: @c PenaltyComparison::ThroughTotalCost leaves it out here.
class FiniteStateDominanceFunction
    : public Clonable<FiniteStateDominanceFunction, DominanceFunction<FiniteStateResource>> {
    public:
        /// @brief A dominance that compares the penalties, or leaves them to the total cost.
        ///
        /// @param comparison Whether the penalty is compared.
        explicit FiniteStateDominanceFunction(
            PenaltyComparison comparison = PenaltyComparison::Compared)
            : compare_penalty_(comparison == PenaltyComparison::Compared) {}

        /// @brief Whether @p lhs_resource dominates @p rhs_resource: the same state, and no more
        ///        penalty (when compared).
        [[nodiscard]] auto check_dominance(const FiniteStateResource& lhs_resource,
                                           const FiniteStateResource& rhs_resource)
            -> bool override {
            return lhs_resource.get_value() == rhs_resource.get_value() &&
                   (!compare_penalty_ || value_leq(lhs_resource.penalty(), rhs_resource.penalty()));
        }

        /// @brief The state order shifted by @p delta: a necessary condition of
        ///        @ref check_dominance (equal states are in order), and an order @c LabelBuckets
        ///        can place states in.
        auto fast_check_dominance(const FiniteStateResource& lhs_resource,
                                  const FiniteStateResource& rhs_resource, double delta)
            -> bool override {
            return lhs_resource.leq(rhs_resource.get_value() + delta);
        }

        /// @brief Whether the penalty is compared.
        [[nodiscard]] auto compares_penalty() const -> bool { return compare_penalty_; }

    private:
        bool compare_penalty_ = true;
};

}  // namespace rcspp
