// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <iostream>
#include <memory>
#include <utility>
#include <vector>

#include "rcspp/graph/arc.hpp"
#include "rcspp/graph/node.hpp"
#include "rcspp/resource/base/resource.hpp"

namespace rcspp {

template <typename ResourceType>
class LabelFactory;

/// @brief Represents a label in the resource-constrained shortest-path label-setting algorithm.
///
/// A label encodes the state of a partial path: the accumulated resource consumption,
/// the current node at the end of the path, and pointers to the incoming and outgoing
/// arcs used to construct the path. Labels support dominance checking and forward
/// extension along an arc.
///
/// @tparam ResourceType The resource type used to track consumption along the path.
///         Must satisfy @c ResourceTypeConcept.
template <typename ResourceType>
    requires ResourceTypeConcept<ResourceType>
class Label {
        friend class LabelFactory<ResourceType>;

    public:
        /// @brief Unique identifier for this label within its factory's allocation pool.
        size_t id;

        /// @brief Constructs a label with only an id and resource; no graph position.
        ///
        /// @param label_id   Numeric identifier assigned by the owning @c LabelFactory.
        /// @param resource   Owning pointer to the resource state for this label.
        Label(size_t label_id, std::unique_ptr<Resource<ResourceType>> resource)
            : id(label_id),
              dominated(false),
              resource_(std::move(resource)),
              end_node_(nullptr),
              in_arc_(nullptr),
              out_arc_(nullptr) {}

        /// @brief Constructs a label with full graph-position information.
        ///
        /// @param label_id   Numeric identifier assigned by the owning @c LabelFactory.
        /// @param resource   Owning pointer to the resource state for this label.
        /// @param end_node   Pointer to the node at the end of the partial path.
        /// @param in_arc     Pointer to the arc via which this label was extended forward
        ///                   (may be @c nullptr for the source label).
        /// @param out_arc    Pointer to the arc via which this label was extended backward
        ///                   (may be @c nullptr for forward labels).
        Label(size_t label_id, std::unique_ptr<Resource<ResourceType>> resource,
              const Node<ResourceType>* end_node, const Arc<ResourceType>* in_arc,
              const Arc<ResourceType>* out_arc)
            : id(label_id),
              dominated(false),
              resource_(std::move(resource)),
              end_node_(end_node),
              in_arc_(in_arc),
              out_arc_(out_arc) {}

        /// @brief Tests whether this label dominates @p rhs_label.
        ///
        /// A label @c a dominates label @c b when every resource consumed by @c a is
        /// no greater than the corresponding resource consumed by @c b (i.e., @c a is
        /// at least as good as @c b in every dimension).
        ///
        /// @param rhs_label The label to compare against.
        /// @return @c true if @c *this dominates @p rhs_label.
        [[nodiscard]] bool operator<=(const Label& rhs_label) const {
            return *resource_ <= *rhs_label.resource_;
        }

        /// @brief Extends this label along @p arc and writes the result into @p extended_label.
        ///
        /// The arc's extender is invoked to propagate the resource state, and the
        /// graph-position fields of @p extended_label are updated accordingly.
        ///
        /// @param arc            The arc along which to extend.
        /// @param extended_label Output label that will hold the extended state.
        ///                       Must be a valid, pre-allocated @c Label object.
        void extend(const Arc<ResourceType>& arc, Label* extended_label) const {
            arc.extender->extend(*resource_, extended_label->resource_.get());
            extended_label->end_node_ = arc.destination;
            extended_label->in_arc_ = &arc;
            extended_label->out_arc_ = nullptr;
        }

        /// @brief Extends this backward label along @p arc into @p extended_label, at the arc's
        ///        origin: the backward search's step.
        ///
        /// It records @p arc as the label's outgoing arc, so the path can later be read off towards
        /// the sink.
        ///
        /// @param arc            The arc along which to extend backward.
        /// @param extended_label Output label that will hold the extended state.
        ///                       Must be a valid, pre-allocated @c Label object.
        void extend_back(const Arc<ResourceType>& arc, Label* extended_label) const {
            arc.extender->extend_back(*resource_, extended_label->resource_.get());
            extended_label->end_node_ = arc.origin;
            extended_label->in_arc_ = nullptr;
            extended_label->out_arc_ = &arc;
        }

        /// @brief Returns the accumulated cost of the partial path represented by this label.
        ///
        /// @return The cost value stored in the underlying resource.
        [[nodiscard]] double get_cost() const { return resource_->get_cost(); }

        /// @brief Returns whether this label's resource state satisfies all feasibility
        /// constraints.
        ///
        /// @return @c true if the label is feasible.
        [[nodiscard]] bool is_feasible() const { return resource_->is_feasible(); }

        /// @brief Whether this backward label is feasible; the backward search drops it otherwise.
        ///
        /// @return @c true if the label is feasible in the backward direction.
        [[nodiscard]] bool is_back_feasible() const { return resource_->is_back_feasible(); }

        /// @brief Whether this backward label dominates @p rhs_label, for the backward search's
        ///        label containers.
        ///
        /// @param rhs_label The label to compare against.
        /// @return @c true if @c *this backward-dominates @p rhs_label.
        [[nodiscard]] bool back_dominates(const Label& rhs_label) const {
            return resource_->back_dominates(*rhs_label.resource_);
        }

        /// @brief Returns whether this label can still reach the specified destination node.
        ///
        /// @param destination_node_id  The ID of the node to test reachability for.
        /// @return @c true if the destination node is reachable from the current state.
        [[nodiscard]] bool is_reachable(size_t destination_node_id) const {
            return resource_->is_reachable(destination_node_id);
        }

        /// @brief Returns a reference to the resource state tracked by this label.
        ///
        /// @return Reference to the underlying @c Resource object.
        [[nodiscard]] Resource<ResourceType>& get_resource() { return *resource_; }

        /// @brief Returns a read-only reference to the resource state tracked by this label.
        ///
        /// Reading a composed resource through it leaves its kept cost valid
        /// (@c Resource::get_cost); the mutable overload counts as a possible change.
        ///
        /// @return Const reference to the underlying @c Resource object.
        [[nodiscard]] const Resource<ResourceType>& get_resource() const { return *resource_; }

        /// @brief Returns a pointer to the node at the end of this label's partial path.
        ///
        /// @return Pointer to the end node, or @c nullptr if not yet assigned.
        [[nodiscard]] const Node<ResourceType>* get_end_node() const { return end_node_; }

        /// @brief Returns a pointer to the arc used for the most recent forward extension.
        ///
        /// @return Pointer to the incoming arc, or @c nullptr for the source label.
        [[nodiscard]] const Arc<ResourceType>* get_in_arc() const { return in_arc_; }

        /// @brief The arc this backward label was extended along, towards the sink.
        ///
        /// @c nullptr for a forward label and for a label the backward search started with. The
        /// join follows these arcs to read a path's backward half.
        ///
        /// @return Pointer to the outgoing arc, or @c nullptr for a forward label.
        [[nodiscard]] const Arc<ResourceType>* get_out_arc() const { return out_arc_; }

        /// @brief Sets the predecessor label and increments its reference count.
        ///
        /// Establishes the backward path linkage from this label to @p predecessor.
        /// The predecessor's @c ref_count is incremented to prevent premature release.
        ///
        /// @param predecessor Pointer to the predecessor label in the path.
        void set_prev_label(Label<ResourceType>* predecessor) {
            prev_label = predecessor;
            ++predecessor->ref_count;
        }

        /// @brief Flag indicating that this label has been dominated and can be discarded.
        bool dominated;

        /// @brief Predecessor label in the path; valid as long as @c ref_count keeps it pinned.
        Label<ResourceType>* prev_label = nullptr;

        /// @brief Number of live successor labels that reference this label as their predecessor.
        ///
        /// Using 32 bits to accommodate high-out-degree nodes (e.g., dense VRP pricing graphs)
        /// without overflow, which would cause @c release_with_ref_count() to free a
        /// still-referenced predecessor.
        uint32_t ref_count = 0;

        /// @brief True when the algorithm wanted to release this label but @c ref_count was > 0.
        bool pending_release = false;

    private:
        // Resource consumed by the label.
        std::unique_ptr<Resource<ResourceType>> resource_;

        // Pointer to the node at the end of the path associated with the current label.
        const Node<ResourceType>* end_node_;

        // Pointer to the arc from which this label was forward extended.
        const Arc<ResourceType>* in_arc_;

        // Pointer to the arc from which this label was backward extended.
        const Arc<ResourceType>* out_arc_;
};

/// @brief The arcs of the path a forward label ends, from its source, in path order.
///
/// Follows the @c prev_label chain through each label's in-arc, in O(hops), and reverses it.
/// The chain stays whole while @p label is alive: a label pins its predecessor
/// (@c Label::ref_count) until it is itself released.
///
/// @param label A label extended forward.
/// @return The arc ids, from the source to @p label's node; empty for a start label.
template <typename ResourceType>
[[nodiscard]] std::vector<size_t> prefix_arc_ids(const Label<ResourceType>& label) {
    std::vector<size_t> arc_ids;
    for (const Label<ResourceType>* current = &label;
         current != nullptr && current->get_in_arc() != nullptr;
         current = current->prev_label) {
        arc_ids.push_back(current->get_in_arc()->id);
    }
    std::ranges::reverse(arc_ids);
    return arc_ids;
}

/// @brief Appends the arcs of the path a backward label starts, from its node to its sink.
///
/// Follows the @c prev_label chain through each label's out-arc, which already runs in path
/// order.
///
/// @param label   A label extended backward.
/// @param arc_ids Receives the arc ids, after what it already holds: a forward prefix ending at
///                @p label's node makes the whole path.
template <typename ResourceType>
void append_suffix_arc_ids(const Label<ResourceType>& label, std::vector<size_t>* arc_ids) {
    for (const Label<ResourceType>* current = &label;
         current != nullptr && current->get_out_arc() != nullptr;
         current = current->prev_label) {
        arc_ids->push_back(current->get_out_arc()->id);
    }
}
}  // namespace rcspp
