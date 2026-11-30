// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// #include "resource/resource.hpp"
#include <typeinfo>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/functions/feasibility/feasibility_function.hpp"

namespace rcspp {

/// @brief Feasibility function that unconditionally accepts every resource value.
///
/// Useful as a placeholder when no constraint is imposed on a particular
/// resource component, or during algorithm prototyping.
///
/// @tparam ResourceType The resource type satisfying @c ResourceTypeConcept.
template <typename ResourceType>
class TrivialFeasibilityFunction
    : public Clonable<TrivialFeasibilityFunction<ResourceType>, FeasibilityFunction<ResourceType>> {
    public:
        /// @brief Always returns @c true regardless of the resource value.
        ///
        /// @param resource The accumulated resource value (unused).
        /// @return @c true unconditionally.
        [[nodiscard]] auto is_feasible(const ResourceType& resource) -> bool override {
            return true;
        }

        /// @brief @c AlwaysTrue: an unconstrained resource never blocks a join.
        ///
        /// @return @c JoinRule::AlwaysTrue.
        [[nodiscard]] JoinRule join_rule() const override { return JoinRule::AlwaysTrue; }

        /// @brief True: every value is feasible, so a resource bound to this function skips its
        ///        tests.
        ///
        /// For this class only, not for one derived from it, which may test otherwise.
        ///
        /// @return @c true unless @c *this is of a derived class.
        [[nodiscard]] auto always_feasible() const -> bool override {
            return typeid(*this) == typeid(TrivialFeasibilityFunction);
        }
};

}  // namespace rcspp
