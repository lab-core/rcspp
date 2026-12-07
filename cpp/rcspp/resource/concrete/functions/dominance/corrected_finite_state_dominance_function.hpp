// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/finite_state_corrections.hpp"
#include "rcspp/resource/concrete/finite_state_resource.hpp"
#include "rcspp/resource/concrete/finite_state_reversal.hpp"
#include "rcspp/resource/concrete/functions/dominance/min_max_dominance_function.hpp"
#include "rcspp/resource/functions/dominance/dominance_function.hpp"

namespace rcspp {

/// @brief The most letters a path from each node may still read, for corrections over shorter
///        words (@ref CorrectedFiniteStateDominanceFunction); nodes not listed may read any
///        number.
using LettersLeft = std::shared_ptr<const std::map<size_t, int>>;

/// @brief Dominance of a machine's state between different states: a label in state `s1` that
///        has paid `p1` dominates one in `s2` that has paid `p2` when
///        `p1 + correction(s1, s2) <= p2` (@ref FiniteStateCorrections).
///
/// The correction is the most `s1` may still pay more than `s2` on any word that follows, and +∞
/// when some word allowed from `s2` is forbidden from `s1`; it is 0 from a state to itself, so
/// this dominates whenever @c FiniteStateDominanceFunction does, and more.
///
/// **Under a dominance that compares the total cost** (@c make_total_cost_graph,
/// @c PenaltyComparison::ThroughTotalCost), the penalties are in the total and a component cannot
/// add its correction to it: `s1` dominates `s2` only when the correction is 0, so that `s1` never
/// pays more whatever follows.
///
/// **Per node**, with @p letters_left, the correction is over words of at most the letters a
/// path from the node may still read (the arcs' letters, a word counting as its length), which is
/// tighter near the end of a horizon. The corrections must keep tables that long
/// (@c make_finite_state_corrections's `max_length`); a longer bound gets the correction over
/// every word.
///
/// The fast check accepts every pair: labels in different states compare, so no order of states
/// is a necessary condition. Not for the bucket axis of @c LabelBuckets.
///
/// **Backward**, with the machine's @c FiniteStateReversal: a backward label's state says what the
/// rest of its path still owes from each forward state, and one dominates another when it owes no
/// more from any state, and has paid no more penalty (when compared); the corrections are forward
/// ones.
class CorrectedFiniteStateDominanceFunction
    : public Clonable<CorrectedFiniteStateDominanceFunction,
                      DominanceFunction<FiniteStateResource>> {
    public:
        /// @brief A dominance by @p corrections.
        ///
        /// @param corrections  The machine's corrections; must not be null.
        /// @param comparison   Whether the penalty is compared, or left to the total cost.
        /// @param letters_left The most letters a path from each node may still read; null or
        ///                     empty for any number.
        /// @param reversal     The machine's backward states, to compare backward labels; null
        ///                     for forward only.
        /// @throws std::invalid_argument when @p corrections is null or a bound is negative.
        explicit CorrectedFiniteStateDominanceFunction(
            SharedFiniteStateCorrections corrections,
            PenaltyComparison comparison = PenaltyComparison::Compared,
            LettersLeft letters_left = nullptr, SharedFiniteStateReversal reversal = nullptr)
            : corrections_(std::move(corrections)),
              letters_left_(std::move(letters_left)),
              reversal_(std::move(reversal)),
              compare_penalty_(comparison == PenaltyComparison::Compared) {
            if (corrections_ == nullptr) {
                throw std::invalid_argument(
                    "CorrectedFiniteStateDominanceFunction: the corrections must not be null");
            }
            if (letters_left_ != nullptr) {
                for (const auto& [node_id, letters] : *letters_left_) {
                    if (letters < 0) {
                        throw std::invalid_argument("CorrectedFiniteStateDominanceFunction: node " +
                                                    std::to_string(node_id) +
                                                    " has a negative number of letters left");
                    }
                }
            }
        }

        /// @brief Whether @p lhs_resource dominates @p rhs_resource: its penalty plus the
        ///        correction from its state to the other's is no larger than the other's penalty;
        ///        or, when the penalty is left to the total cost, that correction is 0.
        [[nodiscard]] auto check_dominance(const FiniteStateResource& lhs_resource,
                                           const FiniteStateResource& rhs_resource)
            -> bool override {
            const double correction = corrections_->correction(lhs_resource.get_value(),
                                                               rhs_resource.get_value(),
                                                               letters_left_here_);
            if (!compare_penalty_) {
                return correction <= 0.0;
            }
            return value_leq(lhs_resource.penalty() + correction, rhs_resource.penalty());
        }

        /// @brief Accepts every pair: labels in different states compare.
        auto fast_check_dominance(const FiniteStateResource& /*lhs_resource*/,
                                  const FiniteStateResource& /*rhs_resource*/, double /*delta*/)
            -> bool override {
            return true;
        }

        /// @brief Going backward, with a reversal: @p lhs_resource owes no more than
        ///        @p rhs_resource from any forward state (@c FiniteStateReversal::includes), and
        ///        has paid no more penalty (when compared). Without one, the forward test.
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

        /// @brief The corrections.
        [[nodiscard]] auto corrections() const -> const SharedFiniteStateCorrections& {
            return corrections_;
        }

    protected:
        /// @brief The letters a path from @p node_id may still read, if given.
        void preprocess(size_t node_id) override {
            letters_left_here_ = FiniteStateCorrections::kAnyLength;
            if (letters_left_ != nullptr) {
                if (const auto it = letters_left_->find(node_id); it != letters_left_->end()) {
                    letters_left_here_ = it->second;
                }
            }
        }

    private:
        SharedFiniteStateCorrections corrections_;
        LettersLeft letters_left_;
        SharedFiniteStateReversal reversal_;
        bool compare_penalty_ = true;
        int letters_left_here_ = FiniteStateCorrections::kAnyLength;
};

}  // namespace rcspp
