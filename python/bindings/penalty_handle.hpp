// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <optional>

#include "rcspp/rcspp.hpp"

// What Python holds of a C++ penalty (Penalty_real, Penalty_int): the shared penalty, made by a
// descriptor of rcspp.penalty once the value type is known. A struct rather than the penalty
// itself, since rcspp shares its penalties as pointers to const.
template <typename V>
struct PyPenalty {
        rcspp::SharedPenalty<V> penalty;
};

// What Python holds of a finite-state machine (FiniteStateMachine): a builder's machine, shared,
// for the preset that registers it once the graph is built.
struct PyFiniteStateMachine {
        rcspp::SharedFiniteStateMachine machine;
};

// The penalty a preset's argument names: None is the hard side.
template <typename V>
[[nodiscard]] rcspp::SharedPenalty<V> penalty_or_hard(const std::optional<PyPenalty<V>>& side) {
    return side.has_value() ? side->penalty : rcspp::Penalty<V>::hard();
}
