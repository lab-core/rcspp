// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cstddef>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "rcspp/resource/concrete/finite_state_machine.hpp"

namespace rcspp {

/// @brief A machine read backward: what a word read from the end still owes, from each state.
///
/// A backward label holds the rest of a path, from its node to a sink. What that rest costs once a
/// forward label meets it depends on the forward label's state: from some states the machine reads
/// it without dying, at some penalty; from the others it dies. This class numbers the vectors of
/// those penalties (the **backward states**) and tabulates how a letter read before the rest
/// changes them, once, from the machine (a weighted subset construction):
/// - at a sink every state owes 0 (@ref start_state): a path may end in any live state;
/// - reading a letter @c a before a rest that owes `w[s']` from each state `s'` owes, from each
///   state `s`, the move's penalty plus `w[step(a, s)]`, or infinity when the move is forbidden.
///   The smallest of these is paid by the backward label at once (@ref move_back), and the vector
///   minus it is the next backward state: so the backward label pays what the rest costs from its
///   cheapest state, and every state owes at least 0 on top of that. A vector of infinities is
///   @c FiniteStateMachine::kDead;
/// - a forward label in state @c f and a backward one in @c b meeting at a node form a path the
///   machine accepts if and only if @c f owes a finite amount in @c b (@ref contains), and the
///   path then owes @ref owed `(b, f)` on top of the two labels' penalties: the join cost;
/// - a backward label whose vector owes no more than another's, state by state, completes every
///   prefix at no more cost (@ref includes): backward dominance.
///
/// For a machine **without penalties** the vectors hold only 0 and infinity: they are the sets of
/// forward states from which the machine reads the rest, and nothing is owed or paid.
///
/// The number of backward states is finite for a hard machine (at most `2^states`), and for the
/// machines of @c finite_state_builders.hpp, whose states owe amounts that differ by a bounded
/// sum. It is not for a machine on which two states can both read arbitrarily long words with
/// costs that drift apart. The construction refuses a machine past a cap. The penalties are added
/// exactly as they are given: penalties that are not whole numbers may make vectors that differ
/// only by rounding, so more backward states.
class FiniteStateReversal {
    public:
        /// The most backward states the constructor builds by default.
        static constexpr int kDefaultMaxBackStates = 1 << 16;

        /// @brief The backward states of @p machine.
        ///
        /// @param machine         The machine.
        /// @param max_back_states The most backward states to build.
        /// @throws std::invalid_argument when @p max_back_states is below 1.
        /// @throws std::length_error when @p machine has more backward states than
        ///         @p max_back_states.
        explicit FiniteStateReversal(const FiniteStateMachine& machine,
                                     int max_back_states = kDefaultMaxBackStates)
            : n_states_(machine.n_states()), n_letters_(machine.n_letters()) {
            if (max_back_states < 1) {
                throw std::invalid_argument(
                    "FiniteStateReversal: the most backward states must be at least 1");
            }
            build(machine, max_back_states);
        }

        /// @brief The backward state at a sink: every state owes 0.
        [[nodiscard]] static constexpr auto start_state() -> int { return 0; }

        /// @brief The backward state after reading @p letter before a rest in @p back_state, and
        ///        what the backward label pays for it (the least any state owes for the letter
        ///        and the rest, beyond what the rest already paid).
        ///
        /// @param letter     A letter of the machine.
        /// @param back_state A backward state, or @c FiniteStateMachine::kDead (which stays dead,
        ///                   at no charge).
        /// @return The backward state, @c FiniteStateMachine::kDead when no state reads both, and
        ///         the penalty paid, at least 0 (0 into the dead state).
        /// @throws std::out_of_range when @p letter or @p back_state is out of range.
        [[nodiscard]] auto move_back(int letter, int back_state) const
            -> FiniteStateMachine::Transition {
            if (letter < 0 || letter >= n_letters_) {
                throw std::out_of_range("FiniteStateReversal: no letter " + std::to_string(letter));
            }
            if (back_state == FiniteStateMachine::kDead) {
                return {.next = FiniteStateMachine::kDead, .penalty = 0.0};
            }
            check_back_state(back_state);
            const size_t move =
                (static_cast<size_t>(back_state) * static_cast<size_t>(n_letters_)) +
                static_cast<size_t>(letter);
            return {.next = next_[move], .penalty = paid_[move]};
        }

        /// @brief The backward state after reading @p letter before a rest in @p back_state
        ///        (@ref move_back without its penalty).
        [[nodiscard]] auto step_back(int letter, int back_state) const -> int {
            return move_back(letter, back_state).next;
        }

        /// @brief What a path still owes when a forward label in @p state meets a backward one in
        ///        @p back_state, on top of what both have paid.
        ///
        /// @return The amount, at least 0; infinity when the machine dies on that path, or either
        ///         is @c FiniteStateMachine::kDead.
        [[nodiscard]] auto owed(int back_state, int state) const -> double {
            if (back_state == FiniteStateMachine::kDead || state < 0 || state >= n_states_) {
                return kInfinity;
            }
            check_back_state(back_state);
            return owed_of(back_state)[static_cast<size_t>(state)];
        }

        /// @brief Whether a forward label in @p state may meet a backward one in @p back_state:
        ///        the machine reads the path they form without dying.
        ///
        /// @return `false` when either is @c FiniteStateMachine::kDead.
        [[nodiscard]] auto contains(int back_state, int state) const -> bool {
            return owed(back_state, state) < kInfinity;
        }

        /// @brief Whether @p lhs owes no more than @p rhs from every forward state: @p lhs
        ///        dominates @p rhs going backward (for a hard machine, its set includes the
        ///        other's).
        ///
        /// @return `true` when @p rhs is @c FiniteStateMachine::kDead; `false` when only @p lhs
        ///         is.
        [[nodiscard]] auto includes(int lhs, int rhs) const -> bool {
            if (rhs == FiniteStateMachine::kDead) {
                return true;
            }
            if (lhs == FiniteStateMachine::kDead) {
                return false;
            }
            check_back_state(lhs);
            check_back_state(rhs);
            const double* lhs_owed = owed_of(lhs);
            const double* rhs_owed = owed_of(rhs);
            const auto n_states = static_cast<size_t>(n_states_);
            for (size_t state = 0; state < n_states; ++state) {
                if (lhs_owed[state] > rhs_owed[state]) {
                    return false;
                }
            }
            return true;
        }

        /// @brief The number of backward states (@c kDead not counted).
        [[nodiscard]] auto n_back_states() const -> int {
            return static_cast<int>(owed_.size() / static_cast<size_t>(n_states_));
        }

        /// @brief The machine's number of states.
        [[nodiscard]] auto n_states() const -> int { return n_states_; }

        /// @brief The machine's number of letters.
        [[nodiscard]] auto n_letters() const -> int { return n_letters_; }

    private:
        static constexpr double kInfinity = std::numeric_limits<double>::infinity();
        using Owed = std::vector<double>;

        int n_states_ = 0;
        int n_letters_ = 0;
        std::vector<double> owed_;  ///< each backward state's vector, n_states_ amounts each
        std::vector<int> next_;     ///< by backward state, then letter
        std::vector<double> paid_;  ///< what each move pays, as next_

        [[nodiscard]] auto owed_of(int back_state) const -> const double* {
            return owed_.data() +
                   (static_cast<size_t>(back_state) * static_cast<size_t>(n_states_));
        }

        void check_back_state(int back_state) const {
            if (back_state < 0 || back_state >= n_back_states()) {
                throw std::out_of_range("FiniteStateReversal: no backward state " +
                                        std::to_string(back_state));
            }
        }

        void build(const FiniteStateMachine& machine, int max_back_states) {
            std::map<Owed, int> id_of;
            std::deque<Owed> queue;
            // The id of a vector whose smallest amount is 0, numbered on first sight.
            auto id = [&](Owed owed) -> int {
                if (const auto found = id_of.find(owed); found != id_of.end()) {
                    return found->second;
                }
                const auto next_id = static_cast<int>(id_of.size());
                if (next_id >= max_back_states) {
                    throw std::length_error("FiniteStateReversal: the machine has more than " +
                                            std::to_string(max_back_states) + " backward states");
                }
                id_of.emplace(owed, next_id);
                owed_.insert(owed_.end(), owed.begin(), owed.end());
                queue.push_back(std::move(owed));
                return next_id;
            };
            id(Owed(static_cast<size_t>(n_states_), 0.0));
            while (!queue.empty()) {
                const Owed rest = std::move(queue.front());
                queue.pop_front();
                for (int letter = 0; letter < n_letters_; ++letter) {
                    Owed before(static_cast<size_t>(n_states_), kInfinity);
                    double least = kInfinity;
                    for (int state = 0; state < n_states_; ++state) {
                        const auto move = machine.step(letter, state);
                        if (move.next == FiniteStateMachine::kDead) {
                            continue;
                        }
                        const double amount = move.penalty + rest[static_cast<size_t>(move.next)];
                        before[static_cast<size_t>(state)] = amount;
                        least = std::min(least, amount);
                    }
                    if (least == kInfinity) {
                        next_.push_back(FiniteStateMachine::kDead);
                        paid_.push_back(0.0);
                        continue;
                    }
                    for (double& amount : before) {
                        amount -= least;  // infinity stays infinity
                    }
                    next_.push_back(id(std::move(before)));
                    paid_.push_back(least);
                }
            }
        }
};

/// @brief A @c FiniteStateReversal shared, read-only, by the functions that read a machine
///        backward.
using SharedFiniteStateReversal = std::shared_ptr<const FiniteStateReversal>;

/// @brief The backward states of @p machine, shared (@ref FiniteStateReversal).
///
/// @param machine         The machine.
/// @param max_back_states The most backward states to build.
/// @throws std::length_error when @p machine has more backward states than @p max_back_states.
[[nodiscard]] inline auto make_finite_state_reversal(
    const FiniteStateMachine& machine,
    int max_back_states = FiniteStateReversal::kDefaultMaxBackStates) -> SharedFiniteStateReversal {
    return std::make_shared<const FiniteStateReversal>(machine, max_back_states);
}

}  // namespace rcspp
