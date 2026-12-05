// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/finite_state_machine.hpp"
#include "rcspp/resource/concrete/finite_state_resource.hpp"
#include "rcspp/resource/functions/feasibility/feasibility_function.hpp"

namespace rcspp {

/// @brief A label is feasible while its machine's state is not dead (a forbidden move sends it to
///        @c FiniteStateMachine::kDead).
///
/// **The graph preprocessing** gets no test from it (@ref is_feasible_for_reduction accepts every
/// state): the preprocessing tests each arc from the states one arc from the nodes before it, and
/// a path may reach the arc in any other state, which the letter may not kill.
///
/// No join rule (@c JoinRule::Unspecified): a bidirectional solve refuses the resource.
class LiveStateFeasibilityFunction
    : public Clonable<LiveStateFeasibilityFunction, FeasibilityFunction<FiniteStateResource>> {
    public:
        /// @brief Whether the state is not dead.
        ///
        /// @param resource The label's state.
        /// @return `true` unless the state is @c FiniteStateMachine::kDead.
        [[nodiscard]] auto is_feasible(const FiniteStateResource& resource) -> bool override {
            return resource.get_value() != FiniteStateMachine::kDead;
        }

        /// @brief The graph preprocessing's test: `true`. Whether a letter kills a state depends
        ///        on the state, and the states the preprocessing tests are not those of every
        ///        path, so testing them there would remove arcs that feasible paths take.
        ///
        /// @return `true`.
        [[nodiscard]] auto is_feasible_for_reduction(const FiniteStateResource& /*resource*/)
            -> bool override {
            return true;
        }
};

}  // namespace rcspp
