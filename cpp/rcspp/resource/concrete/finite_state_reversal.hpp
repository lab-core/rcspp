// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "rcspp/resource/concrete/finite_state_machine.hpp"

namespace rcspp {

/// @brief A hard machine read backward: the states a word read from the end leaves allowed.
///
/// A backward label holds the rest of a path, from its node to a sink. Which forward states may
/// meet it there is a set: the states from which the machine reads that rest without dying. This
/// class numbers those sets (the **backward states**) and tabulates how a letter read before the
/// rest changes them, once, from the machine (a subset construction):
/// - the backward state at a sink is every state (@ref start_state): at a sink a path may end in
///   any live state;
/// - reading a letter @c a before a rest that leaves the set `B` allowed leaves
///   `{s : step(a, s) is in B}` (@ref step_back); the empty set is @c FiniteStateMachine::kDead;
/// - a forward label in state @c f and a backward one in @c b meeting at a node form a path the
///   machine accepts if and only if @c f is in @c b (@ref contains);
/// - a backward label whose set includes another's admits every prefix the other does
///   (@ref includes): backward dominance.
///
/// For a machine **without penalties** only: with penalties, what the rest costs depends on the
/// forward state, which one set does not say.
///
/// The number of sets is at most `2^states`; the construction refuses a machine past a cap. The
/// machines of @c finite_state_builders.hpp have about as many backward states as states.
class FiniteStateReversal {
    public:
        /// The most backward states the constructor builds by default.
        static constexpr int kDefaultMaxBackStates = 1 << 16;

        /// @brief The backward states of @p machine.
        ///
        /// @param machine         The machine; without penalties.
        /// @param max_back_states The most backward states to build.
        /// @throws std::invalid_argument when @p machine charges a penalty, or @p max_back_states
        ///         is below 1.
        /// @throws std::length_error when @p machine has more backward states than
        ///         @p max_back_states.
        explicit FiniteStateReversal(const FiniteStateMachine& machine,
                                     int max_back_states = kDefaultMaxBackStates)
            : n_states_(machine.n_states()),
              n_letters_(machine.n_letters()),
              n_words_(std::max<size_t>(
                  1, (static_cast<size_t>(machine.n_states()) + kBits - 1) / kBits)) {
            if (machine.has_penalties()) {
                throw std::invalid_argument(
                    "FiniteStateReversal: a machine with penalties is read forward only");
            }
            if (max_back_states < 1) {
                throw std::invalid_argument(
                    "FiniteStateReversal: the most backward states must be at least 1");
            }
            build(machine, max_back_states);
        }

        /// @brief The backward state at a sink: every state.
        [[nodiscard]] static constexpr auto start_state() -> int { return 0; }

        /// @brief The backward state after reading @p letter before a rest in @p back_state.
        ///
        /// @param letter     A letter of the machine.
        /// @param back_state A backward state, or @c FiniteStateMachine::kDead (which stays dead).
        /// @return The backward state, or @c FiniteStateMachine::kDead when no state reads both.
        /// @throws std::out_of_range when @p letter or @p back_state is out of range.
        [[nodiscard]] auto step_back(int letter, int back_state) const -> int {
            if (letter < 0 || letter >= n_letters_) {
                throw std::out_of_range("FiniteStateReversal: no letter " + std::to_string(letter));
            }
            if (back_state == FiniteStateMachine::kDead) {
                return FiniteStateMachine::kDead;
            }
            check_back_state(back_state);
            return next_[(static_cast<size_t>(back_state) * static_cast<size_t>(n_letters_)) +
                         static_cast<size_t>(letter)];
        }

        /// @brief Whether a forward label in @p state may meet a backward one in @p back_state.
        ///
        /// @return `false` when either is @c FiniteStateMachine::kDead.
        [[nodiscard]] auto contains(int back_state, int state) const -> bool {
            if (back_state == FiniteStateMachine::kDead || state < 0 || state >= n_states_) {
                return false;
            }
            check_back_state(back_state);
            const auto bit = static_cast<size_t>(state);
            return ((word_of(back_state, bit / kBits) >> (bit % kBits)) & 1U) != 0;
        }

        /// @brief Whether @p lhs admits every forward state @p rhs does: @p lhs dominates @p rhs
        ///        going backward.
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
            for (size_t word = 0; word < n_words_; ++word) {
                if ((word_of(rhs, word) & ~word_of(lhs, word)) != 0) {
                    return false;
                }
            }
            return true;
        }

        /// @brief The number of backward states (the empty set, @c kDead, not counted).
        [[nodiscard]] auto n_back_states() const -> int {
            return static_cast<int>(sets_.size() / n_words_);
        }

        /// @brief The machine's number of states.
        [[nodiscard]] auto n_states() const -> int { return n_states_; }

        /// @brief The machine's number of letters.
        [[nodiscard]] auto n_letters() const -> int { return n_letters_; }

    private:
        static constexpr size_t kBits = 64;
        using Set = std::vector<std::uint64_t>;

        int n_states_ = 0;
        int n_letters_ = 0;
        size_t n_words_ = 1;
        std::vector<std::uint64_t> sets_;  ///< each backward state's set, n_words_ words each
        std::vector<int> next_;            ///< by backward state, then letter

        [[nodiscard]] auto word_of(int back_state, size_t word) const -> std::uint64_t {
            return sets_[(static_cast<size_t>(back_state) * n_words_) + word];
        }

        void check_back_state(int back_state) const {
            if (back_state < 0 || back_state >= n_back_states()) {
                throw std::out_of_range("FiniteStateReversal: no backward state " +
                                        std::to_string(back_state));
            }
        }

        void build(const FiniteStateMachine& machine, int max_back_states) {
            std::map<Set, int> id_of;
            std::deque<Set> queue;
            auto id = [&](Set set) -> int {
                bool empty = true;
                for (const std::uint64_t word : set) {
                    empty = empty && word == 0;
                }
                if (empty) {
                    return FiniteStateMachine::kDead;
                }
                if (const auto found = id_of.find(set); found != id_of.end()) {
                    return found->second;
                }
                const auto next_id = static_cast<int>(id_of.size());
                if (next_id >= max_back_states) {
                    throw std::length_error("FiniteStateReversal: the machine has more than " +
                                            std::to_string(max_back_states) + " backward states");
                }
                id_of.emplace(set, next_id);
                sets_.insert(sets_.end(), set.begin(), set.end());
                queue.push_back(std::move(set));
                return next_id;
            };
            Set every(n_words_, 0);
            for (int state = 0; state < n_states_; ++state) {
                const auto bit = static_cast<size_t>(state);
                every[bit / kBits] |= std::uint64_t{1} << (bit % kBits);
            }
            id(std::move(every));
            while (!queue.empty()) {
                const Set rest = std::move(queue.front());
                queue.pop_front();
                for (int letter = 0; letter < n_letters_; ++letter) {
                    Set before(n_words_, 0);
                    for (int state = 0; state < n_states_; ++state) {
                        const int next = machine.step(letter, state).next;
                        if (next == FiniteStateMachine::kDead) {
                            continue;
                        }
                        const auto next_bit = static_cast<size_t>(next);
                        if (((rest[next_bit / kBits] >> (next_bit % kBits)) & 1U) != 0) {
                            const auto bit = static_cast<size_t>(state);
                            before[bit / kBits] |= std::uint64_t{1} << (bit % kBits);
                        }
                    }
                    next_.push_back(id(std::move(before)));
                }
            }
        }
};

/// @brief A @c FiniteStateReversal shared, read-only, by the functions that read a machine
///        backward.
using SharedFiniteStateReversal = std::shared_ptr<const FiniteStateReversal>;

/// @brief The backward states of @p machine, shared (@ref FiniteStateReversal).
///
/// @param machine         The machine; without penalties.
/// @param max_back_states The most backward states to build.
/// @throws std::invalid_argument when @p machine charges a penalty.
/// @throws std::length_error when @p machine has more backward states than @p max_back_states.
[[nodiscard]] inline auto make_finite_state_reversal(
    const FiniteStateMachine& machine,
    int max_back_states = FiniteStateReversal::kDefaultMaxBackStates) -> SharedFiniteStateReversal {
    return std::make_shared<const FiniteStateReversal>(machine, max_back_states);
}

}  // namespace rcspp
