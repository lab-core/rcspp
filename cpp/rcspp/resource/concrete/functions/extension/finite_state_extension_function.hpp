// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <stdexcept>
#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/finite_state_machine.hpp"
#include "rcspp/resource/concrete/finite_state_resource.hpp"
#include "rcspp/resource/functions/extension/extension_function.hpp"

namespace rcspp {

/// @brief Moves a label's state by the arc's letter, adding the move's penalty to the label's.
///
/// The arc's value is its letter, an id of the shared machine
/// (@c FiniteStateMachine::add_letter or @c word). A forbidden move sends the label to
/// @c FiniteStateMachine::kDead, which @c LiveStateFeasibilityFunction rejects.
///
/// A penalty depends on the state, so it is known only going forward: the directional resource kind
/// is @c Unspecified, and a backward or bidirectional solve refuses the resource.
class FiniteStateExtensionFunction
    : public Clonable<FiniteStateExtensionFunction, ExtensionFunction<FiniteStateResource>> {
    public:
        /// @brief An extension by @p machine.
        ///
        /// @param machine The machine; must not be null.
        /// @throws std::invalid_argument when @p machine is null.
        explicit FiniteStateExtensionFunction(SharedFiniteStateMachine machine)
            : machine_(std::move(machine)) {
            if (machine_ == nullptr) {
                throw std::invalid_argument(
                    "FiniteStateExtensionFunction: the machine must not be null");
            }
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

        /// @brief The machine.
        [[nodiscard]] auto machine() const -> const SharedFiniteStateMachine& { return machine_; }

    private:
        SharedFiniteStateMachine machine_;
};

}  // namespace rcspp
