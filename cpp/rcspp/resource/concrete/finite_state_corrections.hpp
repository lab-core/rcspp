// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "rcspp/resource/concrete/finite_state_machine.hpp"

namespace rcspp {

/// @brief What a label in one state of a @c FiniteStateMachine may still pay more than a label in
///        another, on any word that follows: the correction a dominance between different states
///        adds.
///
/// `correction(s1, s2)` is the largest `cost_w(s1) − cost_w(s2)` over the words `w` (the empty one
/// included, so it is at least 0), where `cost_w(s)` is what the moves of `w` from `s` charge; it
/// is +∞ when some word is allowed from `s2` and forbidden from `s1`. So a label in `s1` that has
/// paid `p1` is never worse than one in `s2` that has paid `p2` when `p1 + correction(s1, s2) <=
/// p2`; and when the correction is 0, `s1` never pays more than `s2`, whatever follows. It is 0
/// from a state to itself.
///
/// **Over words of at most `L` letters**, `correction(s1, s2, L)` is smaller, so tighter near the
/// end of a horizon: a path from a node that reads at most `L` letters more can only be followed
/// by those words. The tables are kept for `L = 0 .. max_length`; a longer `L` gets the
/// correction over every word.
///
/// **Computed** by the recurrence `c_0 = 0` and
/// `c_{k+1}(s1, s2) = max(0, max_a (out(a, s1) − out(a, s2) + c_k(next(a, s1), next(a, s2))))`,
/// over the letters `a` allowed from `s2` (+∞ when `a` is forbidden from `s1` only), until no
/// value grows. A pair whose value still grows after as many rounds as there are pairs lies on a
/// cycle of words that pays `s1` more each time round, and gets +∞. Each round costs
/// `states² × letters`. Increases below a relative 1e-12 count as none, so that rounding in sums
/// of penalties does not look like such a cycle.
///
/// Sound over every word; a graph may allow fewer, so a model that knows its graph can find
/// smaller corrections. A machine without penalties has corrections 0 or +∞: 0 exactly where
/// every word allowed from `s2` is allowed from `s1`.
class FiniteStateCorrections {
    public:
        /// @brief The correction of a pair one of whose states cannot follow the other.
        static constexpr double kNever = std::numeric_limits<double>::infinity();

        /// @brief The length meaning "any number of letters".
        static constexpr int kAnyLength = -1;

        /// @brief The relative increase a round may show from rounding alone, counted as none.
        static constexpr double kRounding = 1e-12;

        /// @brief The corrections of @p machine, over every word, and over words of at most
        ///        `0 .. max_length` letters.
        ///
        /// @param machine    The machine.
        /// @param max_length The longest bound on the letters left kept in a table of its own;
        ///                   at least 0.
        /// @throws std::invalid_argument when @p max_length is negative.
        explicit FiniteStateCorrections(const FiniteStateMachine& machine, int max_length = 0)
            : n_states_(machine.n_states()) {
            if (max_length < 0) {
                throw std::invalid_argument(
                    "FiniteStateCorrections: the longest bound on the letters left must be at "
                    "least 0");
            }
            compute(machine, max_length);
        }

        /// @brief The correction from @p lhs_state to @p rhs_state over every word.
        ///
        /// @throws std::out_of_range when a state is not a state of the machine.
        [[nodiscard]] auto correction(int lhs_state, int rhs_state) const -> double {
            return any_length_[index_of(lhs_state, rhs_state)];
        }

        /// @brief The correction from @p lhs_state to @p rhs_state over words of at most
        ///        @p length letters (@ref kAnyLength: every word).
        ///
        /// @throws std::out_of_range when a state is not a state of the machine.
        /// @throws std::invalid_argument when @p length is below @ref kAnyLength.
        [[nodiscard]] auto correction(int lhs_state, int rhs_state, int length) const -> double {
            const size_t index = index_of(lhs_state, rhs_state);
            if (length < kAnyLength) {
                throw std::invalid_argument(
                    "FiniteStateCorrections::correction: a length is at least 0, or kAnyLength");
            }
            if (length == kAnyLength || static_cast<size_t>(length) >= by_length_.size()) {
                return any_length_[index];
            }
            return by_length_[static_cast<size_t>(length)][index];
        }

        /// @brief The number of states.
        [[nodiscard]] auto n_states() const -> int { return n_states_; }

    private:
        int n_states_;
        /// `by_length_[k][s1 · n + s2]`: over words of at most `k` letters; it stops at the
        /// requested longest length, or where the values stop growing (then they are those of
        /// `any_length_`).
        std::vector<std::vector<double>> by_length_;
        std::vector<double> any_length_;  ///< over every word

        [[nodiscard]] auto index_of(int lhs_state, int rhs_state) const -> size_t {
            if (lhs_state < 0 || lhs_state >= n_states_ || rhs_state < 0 ||
                rhs_state >= n_states_) {
                throw std::out_of_range("FiniteStateCorrections: the states " +
                                        std::to_string(lhs_state) + " and " +
                                        std::to_string(rhs_state) + " are not both states");
            }
            return (static_cast<size_t>(lhs_state) * static_cast<size_t>(n_states_)) +
                   static_cast<size_t>(rhs_state);
        }

        /// @brief One round of the recurrence: the corrections over one letter more than
        ///        @p previous.
        [[nodiscard]] auto next_round(const FiniteStateMachine& machine,
                                      const std::vector<double>& previous) const
            -> std::vector<double> {
            std::vector<double> next(previous.size(), 0.0);
            for (int lhs = 0; lhs < n_states_; ++lhs) {
                for (int rhs = 0; rhs < n_states_; ++rhs) {
                    double best = 0.0;  // the empty word
                    for (int letter = 0; letter < machine.n_letters() && best < kNever; ++letter) {
                        const auto rhs_move = machine.step(letter, rhs);
                        if (rhs_move.next == FiniteStateMachine::kDead) {
                            continue;  // no word through it from rhs
                        }
                        const auto lhs_move = machine.step(letter, lhs);
                        if (lhs_move.next == FiniteStateMachine::kDead) {
                            best = kNever;
                            continue;
                        }
                        best = std::max(best,
                                        lhs_move.penalty - rhs_move.penalty +
                                            previous[index_of(lhs_move.next, rhs_move.next)]);
                    }
                    next[index_of(lhs, rhs)] = best;
                }
            }
            return next;
        }

        /// @brief Whether @p next grew past @p previous (by more than the rounding allowance).
        [[nodiscard]] static auto grew(double previous, double next) -> bool {
            if (std::isinf(previous)) {
                return false;
            }
            return next > previous + (kRounding * std::max(1.0, std::abs(previous)));
        }

        void compute(const FiniteStateMachine& machine, int max_length) {
            const size_t n_pairs = static_cast<size_t>(n_states_) * static_cast<size_t>(n_states_);
            std::vector<double> current(n_pairs, 0.0);
            by_length_.push_back(current);
            // Exact rounds until no value grows (and at least up to max_length, for its tables); a
            // value still growing after n_pairs + 1 rounds is on a cycle that pays lhs more each
            // time round, or leads to one.
            const size_t exact_rounds = std::max(n_pairs + 1, static_cast<size_t>(max_length));
            bool growing = true;
            for (size_t round = 1; growing && round <= exact_rounds; ++round) {
                auto next = next_round(machine, current);
                growing = false;
                for (size_t i = 0; i < n_pairs; ++i) {
                    growing = growing || grew(current[i], next[i]);
                }
                current = std::move(next);
                if (growing && std::cmp_less_equal(round, max_length)) {
                    by_length_.push_back(current);
                }
            }
            // The cycles: what still grows is +∞, and +∞ spreads to the pairs that lead to it. Each
            // round that grows makes one pair +∞ at least, so n_pairs rounds are enough.
            for (size_t round = 0; growing && round < n_pairs; ++round) {
                auto next = next_round(machine, current);
                growing = false;
                for (size_t i = 0; i < n_pairs; ++i) {
                    if (grew(current[i], next[i])) {
                        next[i] = kNever;
                        growing = true;
                    }
                }
                current = std::move(next);
            }
            any_length_ = std::move(current);
        }
};

/// @brief Corrections shared, read-only, by the dominance functions of every node.
using SharedFiniteStateCorrections = std::shared_ptr<const FiniteStateCorrections>;

/// @brief The shared corrections of @p machine (@ref FiniteStateCorrections).
///
/// @param machine    The machine.
/// @param max_length The longest bound on the letters left kept in a table of its own.
/// @return The corrections.
[[nodiscard]] inline auto make_finite_state_corrections(const FiniteStateMachine& machine,
                                                        int max_length = 0)
    -> SharedFiniteStateCorrections {
    return std::make_shared<const FiniteStateCorrections>(machine, max_length);
}

}  // namespace rcspp
