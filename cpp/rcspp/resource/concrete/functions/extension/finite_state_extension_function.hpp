// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <stdexcept>
#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/finite_state_machine.hpp"
#include "rcspp/resource/concrete/finite_state_resource.hpp"
#include "rcspp/resource/concrete/finite_state_reversal.hpp"
#include "rcspp/resource/functions/directional_resource_kind.hpp"
#include "rcspp/resource/functions/extension/extension_function.hpp"

namespace rcspp {

/// @brief Moves a label's state by the arc's letter, adding the move's penalty to the label's.
///
/// The arc's value is its letter, an id of the shared machine
/// (@c FiniteStateMachine::add_letter or @c word). A forbidden move sends the label to
/// @c FiniteStateMachine::kDead, which @c LiveStateFeasibilityFunction rejects.
///
/// **Backward**, with the machine's @c FiniteStateReversal: the directional resource kind is
/// @c Automaton, a backward label holds the backward state of the rest of its path (what it still
/// owes from each forward state; for a machine without penalties, the set of forward states that
/// may read it), starts at a sink where every state owes 0, and steps back by the arc's letter,
/// paying the least the rest costs from any state. What a forward state owes beyond that is paid at
/// the join (@c FiniteStateCostFunction). Without a reversal, the kind is @c Unspecified, and a
/// backward or bidirectional solve refuses the resource.
class FiniteStateExtensionFunction
    : public Clonable<FiniteStateExtensionFunction, ExtensionFunction<FiniteStateResource>> {
    public:
        /// @brief An extension by @p machine, read backward by @p reversal when given.
        ///
        /// @param machine  The machine; must not be null.
        /// @param reversal The machine's backward states, to read it backward; null for forward
        ///                 only.
        /// @throws std::invalid_argument when @p machine is null, or @p reversal has not the
        ///         machine's states and letters.
        explicit FiniteStateExtensionFunction(SharedFiniteStateMachine machine,
                                              SharedFiniteStateReversal reversal = nullptr)
            : machine_(std::move(machine)), reversal_(std::move(reversal)) {
            if (machine_ == nullptr) {
                throw std::invalid_argument(
                    "FiniteStateExtensionFunction: the machine must not be null");
            }
            if (reversal_ != nullptr && (reversal_->n_states() != machine_->n_states() ||
                                         reversal_->n_letters() != machine_->n_letters())) {
                throw std::invalid_argument(
                    "FiniteStateExtensionFunction: the reversal is not the machine's");
            }
        }

        /// @brief @c Automaton with a reversal, @c Unspecified without.
        [[nodiscard]] auto directional_resource_kind() const -> DirectionalResourceKind override {
            return reversal_ != nullptr ? DirectionalResourceKind::Automaton
                                        : DirectionalResourceKind::Unspecified;
        }

        /// @brief The state after the arc's letter, and the penalty so far plus the move's.
        ///
        /// @param resource  The label's state.
        /// @param arc_value The arc's letter.
        /// @param extended  The label's state after the arc.
        /// @throws std::out_of_range when the arc's letter is not a letter of the machine.
        void extend(const FiniteStateResource& resource, const FiniteStateResource& arc_value,
                    FiniteStateResource* extended) override {
            const auto move = machine_->step(arc_value.get_value(), resource.get_value());
            extended->set_value(move.next, resource.penalty() + move.penalty);
        }

        /// @brief The backward state after the arc's letter is read before the rest, and the
        ///        penalty so far plus what the move pays (@c FiniteStateReversal::move_back: the
        ///        least the letter and the rest cost from any state; 0 for a machine without
        ///        penalties). Without a reversal, as @ref extend (never reached: a backward solve
        ///        refuses the resource).
        ///
        /// @param resource  The backward label's state.
        /// @param arc_value The arc's letter.
        /// @param extended  The backward label's state at the arc's origin.
        void extend_back(const FiniteStateResource& resource, const FiniteStateResource& arc_value,
                         FiniteStateResource* extended) override {
            if (reversal_ == nullptr) {
                extend(resource, arc_value, extended);
                return;
            }
            const auto move = reversal_->move_back(arc_value.get_value(), resource.get_value());
            extended->set_value(move.next, resource.penalty() + move.penalty);
        }

        /// @brief A backward label starts at a sink where every state owes 0
        ///        (@c FiniteStateReversal::start_state), and no penalty.
        void start_back(FiniteStateResource* resource) override {
            if (reversal_ != nullptr) {
                resource->set_value(FiniteStateReversal::start_state(), 0.0);
            }
        }

        /// @brief The machine.
        [[nodiscard]] auto machine() const -> const SharedFiniteStateMachine& { return machine_; }

        /// @brief The machine's backward states; null when read forward only.
        [[nodiscard]] auto reversal() const -> const SharedFiniteStateReversal& {
            return reversal_;
        }

    private:
        SharedFiniteStateMachine machine_;
        SharedFiniteStateReversal reversal_;
};

}  // namespace rcspp
