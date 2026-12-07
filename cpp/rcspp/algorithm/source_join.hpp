// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>

#include "rcspp/graph/graph.hpp"
#include "rcspp/label/label.hpp"
#include "rcspp/resource/base/resource.hpp"

namespace rcspp::detail {

/// @brief The cost of the path a backward label at a source holds.
///
/// A backward label's cost is what its half of the path has paid. For an additive cost
/// (@c Resource::is_cost_additive) that is the path's cost. For a cost the join completes
/// (@c CostKind::Joined), the path also owes what joining the label with the source's forward
/// start label adds: its cost is the start label's cost, plus the backward label's, plus
/// @c Resource::join_cost of the two. The searches read it wherever a backward label at a source
/// is a finished path: when it is recorded, when it lowers the incumbent, and when a driven run
/// notes it.
///
/// Bound to a graph at the start of each solve (@ref bind). It keeps a scratch start resource only
/// for a cost the join completes; otherwise it costs nothing and returns the label's cost.
///
/// @tparam ResourceType The resource type carried by labels.
template <typename ResourceType>
class SourceJoin {
    public:
        /// @brief Binds to @p graph: on when its model's cost is completed by the join but not
        ///        additive, off otherwise.
        ///
        /// @param graph The graph of the solve.
        void bind(const Graph<ResourceType>& graph) {
            start_.reset();
            for (const size_t node_id : graph.get_node_ids()) {
                const auto* node = graph.get_node(node_id);
                if (node != nullptr && node->resource != nullptr) {
                    if (!node->resource->is_cost_additive() && node->resource->is_cost_joinable()) {
                        start_ = std::make_unique<Resource<ResourceType>>(*node->resource);
                    }
                    return;
                }
            }
        }

        /// @brief Whether the join adds to the cost of a backward label at a source.
        [[nodiscard]] bool is_on() const { return start_ != nullptr; }

        /// @brief The cost of the path @p label holds, @p label being a backward label at a source.
        ///
        /// @param label A backward label at a source.
        /// @return The label's cost, joined with the source's start label when @ref is_on.
        [[nodiscard]] double path_cost(const Label<ResourceType>& label) const {
            if (start_ == nullptr) {
                return label.get_cost();
            }
            // A forward start label: the type default, under the source's functions.
            start_->reset(*label.get_end_node()->resource);
            return start_->get_cost() + label.get_cost() + start_->join_cost(label.get_resource());
        }

    private:
        /// @brief Scratch for the source's forward start label; rebound on each call.
        std::unique_ptr<Resource<ResourceType>> start_;
};

}  // namespace rcspp::detail
