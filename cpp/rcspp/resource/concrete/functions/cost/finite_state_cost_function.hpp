// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <stdexcept>
#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/finite_state_resource.hpp"
#include "rcspp/resource/concrete/finite_state_reversal.hpp"
#include "rcspp/resource/functions/cost/cost_function.hpp"

namespace rcspp {

/// @brief The cost of a machine with penalties read both ways: the penalties a label has paid,
///        and, at the join, what the path still owes from the forward label's state.
///
/// A forward label pays each move's penalty; a backward label pays, for the rest of its path, the
/// least it costs from any state (@c FiniteStateExtensionFunction with the machine's
/// @c FiniteStateReversal). When they meet, the path owes what the rest costs from the forward
/// label's state beyond that least: @c FiniteStateReversal::owed, the join cost. The cost kind is
/// @c CostKind::Joined, so backward and bidirectional solves accept it; the completion bound does
/// not (a move's penalty depends on the state it leaves).
///
/// As @c PenaltyCostFunction, it returns the label's penalty. Forward only, use that one: it needs
/// no reversal.
class FiniteStateCostFunction
    : public Clonable<FiniteStateCostFunction, CostFunction<FiniteStateResource>> {
    public:
        /// @brief The cost of a machine read backward by @p reversal.
        ///
        /// @param reversal The machine's backward states; must not be null.
        /// @throws std::invalid_argument when @p reversal is null.
        explicit FiniteStateCostFunction(SharedFiniteStateReversal reversal)
            : reversal_(std::move(reversal)) {
            if (reversal_ == nullptr) {
                throw std::invalid_argument(
                    "FiniteStateCostFunction: the reversal must not be null");
            }
        }

        /// @brief The penalties the label has paid.
        [[nodiscard]] auto get_cost(const FiniteStateResource& resource) const -> double override {
            return resource.penalty();
        }

        /// @brief @c CostKind::Joined.
        [[nodiscard]] auto cost_kind() const -> CostKind override { return CostKind::Joined; }

        /// @brief What the path still owes from the forward label's state, beyond what the
        ///        backward label paid (@c FiniteStateReversal::owed): at least 0, infinite when
        ///        the machine dies on the path (the feasibility function refuses that pair).
        ///
        /// @param forward  The forward label's state.
        /// @param backward The backward label's backward state.
        /// @return The cost the join adds.
        [[nodiscard]] auto join_cost(const FiniteStateResource& forward,
                                     const FiniteStateResource& backward) const -> double override {
            return reversal_->owed(backward.get_value(), forward.get_value());
        }

        /// @brief The machine's backward states.
        [[nodiscard]] auto reversal() const -> const SharedFiniteStateReversal& {
            return reversal_;
        }

    private:
        SharedFiniteStateReversal reversal_;
};

}  // namespace rcspp
