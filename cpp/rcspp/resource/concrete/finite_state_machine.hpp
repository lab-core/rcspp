// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <cmath>
#include <cstddef>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace rcspp {

/// @brief A table that moves a state by letters, charging a penalty or forbidding the move.
///
/// The states are `0 .. n_states() - 1`; **0 is the initial state**, the state a path starts in.
/// A letter gives, for each state, a @ref Transition: the next state and the penalty the move
/// charges (at least 0), or @ref kDead when the move is forbidden. The dead state stays dead.
///
/// A @c FiniteStateResource holds a label's state; each arc holds a letter. One machine is built
/// once and shared, read-only, by the functions of every node and arc
/// (@ref SharedFiniteStateMachine), as @c SharedNodeBounds is.
///
/// **Letters.** @ref add_letter returns the letter's id. Two letters that move every state alike
/// are the same letter: adding one again returns the first one's id, so arcs that behave alike
/// share a letter. An arc that stands for several letters in a row (a stay of several days) takes
/// the letter of their @ref word.
///
/// **Size.** The table holds `n_letters() × n_states()` transitions. @ref minimized merges the
/// states no word can tell apart and drops those a path cannot reach.
class FiniteStateMachine {
    public:
        /// @brief The dead state: the state after a forbidden move.
        static constexpr int kDead = -1;

        /// @brief Where a letter moves a state, and what the move charges.
        struct Transition {
                int next = kDead;      ///< the next state; @ref kDead when the move is forbidden
                double penalty = 0.0;  ///< what the move charges: at least 0, 0 into the dead state

                /// @brief Equal next states and penalties.
                [[nodiscard]] bool operator==(const Transition& other) const = default;
        };

        /// @brief A machine of @p n_states states, the first of them initial, and no letter.
        ///
        /// @param n_states The number of states, at least 1.
        /// @throws std::invalid_argument when @p n_states is below 1.
        explicit FiniteStateMachine(int n_states) : n_states_(n_states) {
            if (n_states < 1) {
                throw std::invalid_argument("FiniteStateMachine: there must be at least one state");
            }
        }

        /// @brief Adds a letter: @p transitions gives, for each state in order, where it moves and
        ///        what the move charges.
        ///
        /// A transition to @ref kDead, or with an infinite penalty, forbids the move (its penalty
        /// is then 0).
        ///
        /// @param transitions One transition per state.
        /// @return The letter's id; the id of an earlier letter when it moves every state alike.
        /// @throws std::invalid_argument when there is not one transition per state, a next state
        ///         is out of range, or a penalty is negative or NaN.
        int add_letter(std::vector<Transition> transitions) {
            if (transitions.size() != static_cast<size_t>(n_states_)) {
                throw std::invalid_argument(
                    "FiniteStateMachine::add_letter: " + std::to_string(transitions.size()) +
                    " transitions for " + std::to_string(n_states_) +
                    " states; give one per state");
            }
            for (auto& transition : transitions) {
                if (transition.next < kDead || transition.next >= n_states_) {
                    throw std::invalid_argument("FiniteStateMachine::add_letter: the next state " +
                                                std::to_string(transition.next) +
                                                " is not a state");
                }
                if (!(transition.penalty >= 0.0)) {  // NaN fails too
                    throw std::invalid_argument(
                        "FiniteStateMachine::add_letter: a penalty is negative or NaN");
                }
                if (transition.next == kDead || std::isinf(transition.penalty)) {
                    transition = Transition{};
                }
            }
            return add_unique(std::move(transitions));
        }

        /// @brief The letter that moves each state as @p letters do one after the other, charging
        ///        the sum of their penalties; added if new.
        ///
        /// @param letters Letter ids, at least one.
        /// @return The composed letter's id (memoised: the same word gives the same id).
        /// @throws std::invalid_argument when @p letters is empty.
        /// @throws std::out_of_range when a letter id is unknown.
        int word(const std::vector<int>& letters) {
            if (letters.empty()) {
                throw std::invalid_argument(
                    "FiniteStateMachine::word: a word has a letter at least");
            }
            for (const int letter : letters) {
                check_letter(letter);
            }
            if (const auto it = words_.find(letters); it != words_.end()) {
                return it->second;
            }
            std::vector<Transition> composed(static_cast<size_t>(n_states_));
            for (int state = 0; state < n_states_; ++state) {
                Transition total{.next = state, .penalty = 0.0};
                for (const int letter : letters) {
                    const Transition move = step(letter, total.next);
                    total = Transition{.next = move.next, .penalty = total.penalty + move.penalty};
                    if (total.next == kDead) {
                        total = Transition{};
                        break;
                    }
                }
                composed[static_cast<size_t>(state)] = total;
            }
            const int id = add_unique(std::move(composed));
            words_.emplace(letters, id);
            return id;
        }

        /// @brief Where @p letter moves @p state, and what the move charges.
        ///
        /// @param letter A letter id.
        /// @param state  A state, or @ref kDead (which stays dead, at no charge).
        /// @return The transition.
        /// @throws std::out_of_range when the letter or the state is unknown.
        [[nodiscard]] auto step(int letter, int state) const -> Transition {
            check_letter(letter);
            if (state == kDead) {
                return Transition{};
            }
            if (state < 0 || state >= n_states_) {
                throw std::out_of_range("FiniteStateMachine::step: state " + std::to_string(state) +
                                        " is not a state");
            }
            return letters_[static_cast<size_t>(letter)][static_cast<size_t>(state)];
        }

        /// @brief The number of states, the dead one aside.
        [[nodiscard]] auto n_states() const -> int { return n_states_; }

        /// @brief The number of distinct letters.
        [[nodiscard]] auto n_letters() const -> int { return static_cast<int>(letters_.size()); }

        /// @brief Whether some move charges a penalty: a machine without is hard (it only forbids).
        [[nodiscard]] auto has_penalties() const -> bool {
            for (const auto& transitions : letters_) {
                for (const auto& transition : transitions) {
                    if (transition.penalty > 0.0) {
                        return true;
                    }
                }
            }
            return false;
        }

        /// @brief The same machine with fewer states: those a path cannot reach from state 0 are
        ///        dropped, and those no word can tell apart (the same penalties and the same
        ///        forbidden moves on every word) are merged.
        ///
        /// Every letter keeps its id, and the words their ids, so arcs keep their letters; two
        /// letters may then move every state alike. State 0 stays the initial state; the other
        /// states are numbered anew. Moore's partition refinement: each pass splits the states by
        /// their class and, for each letter, the penalty and the class it moves them to.
        ///
        /// @return The minimal machine.
        [[nodiscard]] auto minimized() const -> FiniteStateMachine {
            const std::vector<int> order = reachable_states();
            const auto [class_of, n_classes] = classes_of(order);
            // One representative per class: its first state in `order`.
            std::vector<int> representative(static_cast<size_t>(n_classes), -1);
            for (const int state : order) {
                int& first =
                    representative[static_cast<size_t>(class_of[static_cast<size_t>(state)])];
                if (first == -1) {
                    first = state;
                }
            }
            FiniteStateMachine minimal(n_classes);
            for (const auto& transitions : letters_) {
                std::vector<Transition> moved;
                moved.reserve(static_cast<size_t>(n_classes));
                for (const int state : representative) {
                    const Transition& move = transitions[static_cast<size_t>(state)];
                    moved.push_back(Transition{
                        .next =
                            move.next == kDead ? kDead : class_of[static_cast<size_t>(move.next)],
                        .penalty = move.penalty});
                }
                minimal.ids_.emplace(key_of(moved), static_cast<int>(minimal.letters_.size()));
                minimal.letters_.push_back(std::move(moved));
            }
            minimal.words_ = words_;
            return minimal;
        }

    private:
        int n_states_;
        std::vector<std::vector<Transition>> letters_;            ///< `letters_[letter][state]`
        std::map<std::vector<std::pair<int, double>>, int> ids_;  ///< a letter's id by its moves
        std::map<std::vector<int>, int> words_;                   ///< a word's id by its letters

        /// @brief The states a path reaches from state 0, in the order a breadth-first search
        ///        meets them.
        [[nodiscard]] auto reachable_states() const -> std::vector<int> {
            std::vector<int> order{0};
            std::vector<bool> seen(static_cast<size_t>(n_states_), false);
            seen[0] = true;
            for (size_t index = 0; index < order.size(); ++index) {
                for (const auto& transitions : letters_) {
                    const int next = transitions[static_cast<size_t>(order[index])].next;
                    if (next != kDead && !seen[static_cast<size_t>(next)]) {
                        seen[static_cast<size_t>(next)] = true;
                        order.push_back(next);
                    }
                }
            }
            return order;
        }

        /// @brief Moore's partition refinement of the states of @p order: split until no pass
        ///        splits a class. A class's id is the rank of its first state in @p order, so
        ///        state 0 is in class 0.
        ///
        /// @return Each state's class (indexed by state; meaningless off @p order), and the number
        ///         of classes.
        [[nodiscard]] auto classes_of(const std::vector<int>& order) const
            -> std::pair<std::vector<int>, int> {
            std::vector<int> class_of(static_cast<size_t>(n_states_), 0);
            int n_classes = 1;
            while (true) {
                std::map<std::vector<std::pair<int, double>>, int> classes;
                std::vector<int> next_class_of(static_cast<size_t>(n_states_), 0);
                for (const int state : order) {
                    std::vector<std::pair<int, double>> signature{
                        {class_of[static_cast<size_t>(state)], 0.0}};
                    for (const auto& transitions : letters_) {
                        const Transition& move = transitions[static_cast<size_t>(state)];
                        signature.emplace_back(
                            move.next == kDead ? kDead : class_of[static_cast<size_t>(move.next)],
                            move.penalty);
                    }
                    const auto [it, unused] =
                        classes.emplace(std::move(signature), static_cast<int>(classes.size()));
                    next_class_of[static_cast<size_t>(state)] = it->second;
                }
                class_of = std::move(next_class_of);
                const int found = static_cast<int>(classes.size());
                if (found == n_classes) {
                    return {std::move(class_of), n_classes};
                }
                n_classes = found;
            }
        }

        [[nodiscard]] static auto key_of(const std::vector<Transition>& transitions)
            -> std::vector<std::pair<int, double>> {
            std::vector<std::pair<int, double>> key;
            key.reserve(transitions.size());
            for (const auto& transition : transitions) {
                key.emplace_back(transition.next, transition.penalty);
            }
            return key;
        }

        int add_unique(std::vector<Transition> transitions) {
            const auto [it, added] =
                ids_.emplace(key_of(transitions), static_cast<int>(letters_.size()));
            if (added) {
                letters_.push_back(std::move(transitions));
            }
            return it->second;
        }

        void check_letter(int letter) const {
            if (letter < 0 || letter >= n_letters()) {
                throw std::out_of_range("FiniteStateMachine: letter " + std::to_string(letter) +
                                        " is not a letter of the machine");
            }
        }
};

/// @brief A machine shared, read-only, by the functions that read it.
using SharedFiniteStateMachine = std::shared_ptr<const FiniteStateMachine>;

/// @brief Shares @p machine with the functions that will read it.
///
/// @param machine The machine, complete: it can no longer change once shared.
/// @return The shared machine.
[[nodiscard]] inline auto share_finite_state_machine(FiniteStateMachine machine)
    -> SharedFiniteStateMachine {
    return std::make_shared<const FiniteStateMachine>(std::move(machine));
}

}  // namespace rcspp
