// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>
#include <type_traits>

#include "rcspp/resource/composition/functions/cost/composition_cost_function.hpp"
#include "rcspp/resource/composition/functions/dominance/total_cost_dominance_function.hpp"
#include "rcspp/resource/composition/functions/extension/composition_extension_function.hpp"
#include "rcspp/resource/composition/functions/feasibility/composition_feasibility_function.hpp"
#include "rcspp/resource/resource_graph.hpp"

namespace rcspp {

/// @brief A graph whose label cost is the sum of every component's cost, penalties included
///        (@c CompositionCostFunction), and whose label dominance compares that total cost
///        (@c TotalCostDominanceFunction).
///
/// The graph for soft constraints: rcspp's default graph counts the objective component only, so
/// it would ignore their penalties. Otherwise a @c ResourceGraph in every way; the penalty
/// shortcuts (@c add_penalized_resource) recognise it and register dominances that leave the
/// penalties to the total cost. They know it by its type, when compiling: held as a
/// @c ResourceGraph (a reference or pointer to the base), it is a graph like any other to them, and
/// they refuse a rule that charges. Built by @ref make_total_cost_graph.
///
/// @tparam ResourceTypes The resource types; the objective is the first component of the first.
template <typename... ResourceTypes>
class TotalCostResourceGraph : public ResourceGraph<ResourceTypes...> {
    public:
        /// @brief A graph with the composition functions above.
        ///
        /// @param tolerance The total-cost comparison's tolerance.
        explicit TotalCostResourceGraph(double tolerance = kDefaultTotalCostTolerance)
            : ResourceGraph<ResourceTypes...>(
                  std::make_unique<CompositionExtensionFunction<ResourceTypes...>>(),
                  std::make_unique<CompositionFeasibilityFunction<ResourceTypes...>>(),
                  std::make_unique<CompositionCostFunction<ResourceTypes...>>(),
                  std::make_unique<TotalCostDominanceFunction<ResourceTypes...>>(tolerance)) {}
};

/// @brief Makes a @ref TotalCostResourceGraph: the graph for models with soft constraints.
///
/// @tparam ResourceTypes The resource types; the objective is the first component of the first.
/// @param tolerance The total-cost comparison's tolerance.
/// @return The graph.
template <typename... ResourceTypes>
[[nodiscard]] auto make_total_cost_graph(double tolerance = kDefaultTotalCostTolerance)
    -> std::unique_ptr<TotalCostResourceGraph<ResourceTypes...>> {
    return std::make_unique<TotalCostResourceGraph<ResourceTypes...>>(tolerance);
}

/// @brief Whether @p GraphType is a @ref TotalCostResourceGraph.
template <typename GraphType>
struct is_total_cost_graph : std::false_type {};
template <typename... ResourceTypes>
struct is_total_cost_graph<TotalCostResourceGraph<ResourceTypes...>> : std::true_type {};
/// @brief @ref is_total_cost_graph's value.
template <typename GraphType>
inline constexpr bool is_total_cost_graph_v =
    is_total_cost_graph<std::remove_cv_t<GraphType>>::value;

}  // namespace rcspp
