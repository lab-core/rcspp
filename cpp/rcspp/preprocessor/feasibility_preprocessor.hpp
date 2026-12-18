// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "rcspp/preprocessor/preprocessor.hpp"

namespace rcspp {

/// @brief Preprocessor that removes arcs along which no feasible resource extension exists.
///
/// For every node, `FeasibilityPreprocessor` computes a set of initial resource states: the
/// source's own value, or the values one arc from the nodes before it, each extended from that
/// node's own value. An arc is then removed if none of those initial states can be extended
/// through the arc to a value that passes the feasibility function's
/// @c is_feasible_for_reduction at the destination node.
///
/// The initial states are the smallest values a path brings (with extensions that never lower a
/// value), so the removal is sound for a test that is downward closed: a maximum, not a minimum.
/// @c is_feasible_for_reduction leaves the minimums out (see @c FeasibilityFunction).
///
/// @tparam ResourceType The resource type used in the graph.
template <typename ResourceType>
class FeasibilityPreprocessor : public Preprocessor<ResourceType> {
    public:
        /// @brief Constructs the preprocessor; the work happens in @ref preprocess.
        ///
        /// @param resource_factory Factory used to create and copy resource objects.
        /// @param graph            Non-owning pointer to the graph to preprocess.
        FeasibilityPreprocessor(ResourceFactory<ResourceType>* resource_factory,
                                Graph<ResourceType>* graph)
            : Preprocessor<ResourceType>(graph),
              resource_factory_(resource_factory),
              graph_(graph) {}

        /// @brief Computes the per-node initial resources, then removes the arcs along which none
        ///        of them extends feasibly.
        ///
        /// Source nodes receive the default resource provided by the factory.  For all
        /// other nodes, feasible initial resources are obtained by extending the default
        /// resource of each predecessor through its incoming arc.
        ///
        /// @return `true` if at least one arc was removed, `false` otherwise.
        bool preprocess() override {
            initial_resources_by_node_id_.clear();
            for (size_t node_id : graph_->get_node_ids()) {
                // Create an initial resource by extending a resource to this node
                const auto* node = graph_->get_node(node_id);
                // if source, add default resource
                if (node->source) {
                    initial_resources_by_node_id_[node_id].emplace_back(
                        resource_factory_->copy_resource(*node));
                    continue;
                }
                // loop through the in arcs to find all feasible initial resource
                auto& initial_resources = initial_resources_by_node_id_[node_id];
                for (auto* arc : node->in_arcs) {
                    auto previous_resource = resource_factory_->copy_resource(*arc->origin);
                    auto new_resource = resource_factory_->copy_resource(*node);
                    arc->extender->extend(*previous_resource, new_resource.get());

                    // keep the values that a feasible path may still extend
                    if (new_resource->is_feasible_for_reduction()) {
                        initial_resources.emplace_back(std::move(new_resource));
                    }
                }
            }
            return Preprocessor<ResourceType>::preprocess();
        }

    private:
        ResourceFactory<ResourceType>* resource_factory_;
        Graph<ResourceType>* graph_;
        std::map<size_t, std::vector<std::unique_ptr<Resource<ResourceType>>>>
            initial_resources_by_node_id_;
        bool should_remove_arc(const Arc<ResourceType>& arc) override {
            // extend the initial resources
            auto extended_resource = resource_factory_->copy_resource(*arc.destination);
            for (auto& resource : initial_resources_by_node_id_[arc.origin->id]) {
                arc.extender->extend(*resource, extended_resource.get());
                if (extended_resource->is_feasible_for_reduction()) {
                    // found a feasible extension, do not remove the arc
                    return false;
                }
            }

            // no feasible extension found, remove the arc
            return true;
        }
};
}  // namespace rcspp
