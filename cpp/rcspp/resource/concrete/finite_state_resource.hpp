// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include "rcspp/resource/concrete/numerical_resource.hpp"
#include "rcspp/resource/concrete/penalized_resource.hpp"

namespace rcspp {

/// @brief The tag that makes @ref FiniteStateResource a type of its own.
struct FiniteStateTag {};

/// @brief A state of a @c FiniteStateMachine, with the penalties its transitions charged.
///
/// On a label, the value is the machine's state (0 is the initial state, @c
/// FiniteStateMachine::kDead the dead one) and the penalty what the transitions charged along the
/// path. On an arc, the value is the arc's letter, and there is no penalty. L0's layout
/// (@ref PenalizedResource) with a tag of its own, so that a composition keeps machines apart
/// from other integer values, and a function written for one refuses the other.
using FiniteStateResource = PenalizedResource<IntResource, FiniteStateTag>;

}  // namespace rcspp
