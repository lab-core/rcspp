// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/finite_state_resource.hpp"
#include "rcspp/resource/concrete/finite_state_reversal.hpp"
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
///
/// **Backward**, with the machine's @c FiniteStateReversal: a backward label's state says what the
/// rest of its path still owes from each forward state (for a machine without penalties, the set of
/// forward states that may read it), and one dominates another when it owes no more from any state
/// (its set includes the other's), and has paid no more penalty (when compared).
class FiniteStateDominanceFunction
    : public Clonable<FiniteStateDominanceFunction, DominanceFunction<FiniteStateResource>> {
    public:
        /// @brief A dominance that compares the penalties, or leaves them to the total cost.
        ///
        /// @param comparison Whether the penalty is compared.
        /// @param reversal   The machine's backward states, to compare backward labels; null for
        ///                   forward only.
        explicit FiniteStateDominanceFunction(
            PenaltyComparison comparison = PenaltyComparison::Compared,
            SharedFiniteStateReversal reversal = nullptr)
            : reversal_(std::move(reversal)),
              compare_penalty_(comparison == PenaltyComparison::Compared) {}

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

        /// @brief Going backward, with a reversal: @p lhs_resource owes no more than
        ///        @p rhs_resource from any forward state (@c FiniteStateReversal::includes: it
        ///        completes every prefix the other does, at no more cost), and has paid no more
        ///        penalty (when compared). Without one, the forward test.
        [[nodiscard]] auto check_back_dominance(const FiniteStateResource& lhs_resource,
                                                const FiniteStateResource& rhs_resource)
            -> bool override {
            if (reversal_ == nullptr) {
                return DominanceFunction<FiniteStateResource>::check_back_dominance(lhs_resource,
                                                                                    rhs_resource);
            }
            return reversal_->includes(lhs_resource.get_value(), rhs_resource.get_value()) &&
                   (!compare_penalty_ || value_leq(lhs_resource.penalty(), rhs_resource.penalty()));
        }

        /// @brief Going backward, with a reversal: every pair (no order of backward states is a
        ///        necessary condition of including); without one, the forward check.
        auto fast_check_back_dominance(const FiniteStateResource& lhs_resource,
                                       const FiniteStateResource& rhs_resource, double delta)
            -> bool override {
            if (reversal_ == nullptr) {
                return DominanceFunction<FiniteStateResource>::fast_check_back_dominance(
                    lhs_resource,
                    rhs_resource,
                    delta);
            }
            return true;
        }

        /// @brief The machine's backward states; null when read forward only.
        [[nodiscard]] auto reversal() const -> const SharedFiniteStateReversal& {
            return reversal_;
        }

        /// @brief Whether the penalty is compared.
        [[nodiscard]] auto compares_penalty() const -> bool { return compare_penalty_; }

    private:
        SharedFiniteStateReversal reversal_;
        bool compare_penalty_ = true;
};

}  // namespace rcspp
