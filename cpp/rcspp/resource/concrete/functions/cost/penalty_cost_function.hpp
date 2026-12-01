// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <concepts>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/functions/cost/cost_function.hpp"

namespace rcspp {

/// @brief Cost function that returns the penalties a resource has paid: the cost of a soft
///        constraint on a @c PenalizedResource, as @c ValueCostFunction returns a value.
///
/// Under a @c CompositionCostFunction, the label's cost is then the sum of the other components'
/// costs and these penalties.
///
/// The cost kind stays @c CostKind::Unspecified: an arc's share of the penalties depends on the
/// value it extends, so the cost is not additive. A backward or bidirectional solve refuses a
/// model whose cost reads it, the completion bound leaves it out (@c prune_by_incumbent compares
/// the cost alone, @c prune_by_threshold refuses to start), and no cost order is inferred from it
/// (@c CompositionDominanceFunction declares none). A hard constraint, whose penalty is always 0,
/// takes @c TrivialCostFunction instead and keeps all of these.
///
/// @tparam ResourceType A resource with a @c penalty() member convertible to `double`, such as a
///                      @c PenalizedResource.
template <typename ResourceType>
    requires requires(const ResourceType& resource) {
        { resource.penalty() } -> std::convertible_to<double>;
    }
class PenaltyCostFunction
    : public Clonable<PenaltyCostFunction<ResourceType>, CostFunction<ResourceType>> {
    public:
        /// @brief Returns the penalties paid in @p resource.
        ///
        /// @param resource The resource of a label.
        /// @return Its penalty.
        [[nodiscard]] auto get_cost(const ResourceType& resource) const -> double override {
            return static_cast<double>(resource.penalty());
        }
};

}  // namespace rcspp
