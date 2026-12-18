// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/functions/feasibility/disjoint_join_feasibility_form.hpp"
#include "rcspp/resource/functions/feasibility/feasibility_function.hpp"

namespace rcspp {

/// @brief Whether an element of the memory can be compared against a node id.
///
/// Used by @c IntersectionFeasibilityFunction to detect the self-forbidden condition
/// (`forbidden(v) = {v}`); element types failing this are treated as not holding node ids.
template <typename ValueType>
concept ComparableToNodeId = requires(const ValueType& element, size_t node_id) {
    { element == static_cast<ValueType>(node_id) } -> std::convertible_to<bool>;
};

/// @brief Feasibility function that checks whether the resource's container value intersects
///        a per-node set of values, treating the set as either forbidden or required.
///
/// At each graph node, a set of `ValueType` elements is optionally associated.
/// When @p forbidden is `true` (default), the label is infeasible if the resource
/// container value intersects that set (i.e., the set contains values that must be
/// avoided).  When @p forbidden is `false`, the label is feasible only if the
/// intersection is non-empty (i.e., the set contains values that must be present).
///
/// Bidirectional use requires the **self-forbidden condition**: every node with a non-empty entry
/// forbids exactly itself, `forbidden(v) = {v}`. The checks refuse other entries. A node with no
/// entry may be revisited, and the join test lets two halves share it. Forward-only use is
/// unrestricted.
///
/// @tparam ContainerResourceType The resource type whose value is a container
///         supporting `intersects()` and `set_value()`.
/// @tparam ValueType The element type stored in the per-node sets; defaults to
///         `ContainerResourceType::ValueType`.
// ValueType is the element type stored in the per-node forbidden/required sets and is
// fed to ContainerResourceType::set_value. The default matches the element type the
// resource advertises; override it to point IFF at an alternative set_value overload.
template <typename ContainerResourceType,
          typename ValueType = typename ContainerResourceType::ValueType>
class IntersectionFeasibilityFunction
    : public Clonable<IntersectionFeasibilityFunction<ContainerResourceType, ValueType>,
                      DisjointJoinFeasibilityForm<ContainerResourceType,
                                                  FeasibilityFunction<ContainerResourceType>>,
                      FeasibilityFunction<ContainerResourceType>> {
    public:
        /// @brief Constructs the function with a per-node map of value sets.
        ///
        /// @param values_by_node_id Map from node id to the set of values to check at that node.
        /// @param forbidden If `true`, the label is infeasible when the resource intersects the
        ///        set (forbidden values); if `false`, the label is infeasible when there is no
        ///        intersection (required values).
        explicit IntersectionFeasibilityFunction(
            std::map<size_t, std::set<ValueType>> values_by_node_id, bool forbidden = true)
            : values_by_node_id_(std::make_shared<const std::map<size_t, std::set<ValueType>>>(
                  std::move(values_by_node_id))),
              forbidden_(forbidden) {
            // Whole-function, not per node: the disjointness test checks overlap on any node.
            constrains_something_ = std::ranges::any_of(*values_by_node_id_, [](const auto& entry) {
                return !entry.second.empty();
            });

            // Whether every constraining entry is the node's own singleton (the self-forbidden
            // condition). Conservatively false for element types not comparable to node ids.
            if constexpr (ComparableToNodeId<ValueType>) {
                self_forbidden_only_ =
                    std::ranges::all_of(*values_by_node_id_, [](const auto& entry) {
                        return entry.second.empty() ||
                               (entry.second.size() == 1 &&
                                *entry.second.begin() == static_cast<ValueType>(entry.first));
                    });
                std::set<ValueType> self_forbidden;
                for (const auto& [node_id, values] : *values_by_node_id_) {
                    if (!values.empty()) {
                        self_forbidden.insert(static_cast<ValueType>(node_id));
                    }
                }
                self_forbidden_nodes_.set_value(self_forbidden);
            } else {
                self_forbidden_only_ = false;
            }
        }

        /// @brief Two halves conflict only on a node both remember **and** that is forbidden at
        ///        itself.
        ///
        /// Plain disjointness would also refuse a node both halves remember but that has no
        /// forbidden entry, which the model lets a path revisit. Exact under the self-forbidden
        /// condition, the only configuration whose join rule is @c Custom.
        ///
        /// @param resource      The forward label's value.
        /// @param back_resource The backward label's value.
        /// @return @c true unless the two share a self-forbidden node.
        [[nodiscard]] auto can_be_joined(const ContainerResourceType& resource,
                                         const ContainerResourceType& back_resource)
            -> bool override {
            if (!resource.intersects(back_resource.get_value())) {
                return true;
            }
            ContainerResourceType shared(resource);
            shared.intersect_with(back_resource.get_value());
            return !shared.intersects(self_forbidden_nodes_.get_value());
        }

        /// @brief Checks whether the resource satisfies the intersection constraint at the
        ///        current node.
        ///
        /// Returns `true` immediately when no values are associated with the current node.
        /// Otherwise returns `true` iff the intersection condition matches the configured
        /// `forbidden` semantics.
        ///
        /// @param resource The container resource to evaluate.
        /// @return `true` if the label is feasible; `false` otherwise.
        auto is_feasible(const ContainerResourceType& resource) -> bool override {
            if (empty_) {
                return true;  // no values to check, always feasible
            }
            // if forbidden, return true if no intersection
            // if required (forbidden_ = false), return true if intersection
            return resource.intersects(values_.get_value()) ^ forbidden_;
        }

        /// @brief The graph preprocessing's test: forbidden values as in @ref is_feasible; with
        ///        required values, `true`. A path collects a required value on its way, which the
        ///        values the preprocessing tests may not hold, so testing it there would remove
        ///        arcs that feasible paths take.
        ///
        /// @param resource A value the preprocessing extended across an arc.
        /// @return @ref is_feasible's answer for forbidden values, `true` for required ones.
        auto is_feasible_for_reduction(const ContainerResourceType& resource) -> bool override {
            return !forbidden_ || is_feasible(resource);
        }

        /// @brief How the join tests this function: @c Custom under the self-forbidden condition
        ///        (each node forbids only itself), @c AlwaysTrue when it constrains nothing,
        ///        @c Unspecified otherwise, since a backward label cannot check a condition on the
        ///        path before it.
        ///
        /// The @c Custom test is @ref can_be_joined, which refines the plain disjointness test of
        /// @c DisjointJoinFeasibilityForm.
        ///
        /// @return The join rule for this configuration.
        [[nodiscard]] JoinRule join_rule() const override {
            if (!constrains_something_) {
                return JoinRule::AlwaysTrue;
            }
            if (!forbidden_) {
                return JoinRule::Unspecified;
            }
            return self_forbidden_only_ ? JoinRule::Custom : JoinRule::Unspecified;
        }

        /// @brief Whether this function carries the self-forbidden condition, whose backward
        ///        reading needs a memory at `v` that excludes `v`
        ///        (@c DirectionalResourceKind::ArcEndpoints).
        ///
        /// @return @c true exactly when @ref join_rule answers @c Custom.
        [[nodiscard]] bool requires_arc_endpoints() const override {
            return forbidden_ && constrains_something_ && self_forbidden_only_;
        }

    private:
        std::shared_ptr<const std::map<size_t, std::set<ValueType>>> values_by_node_id_;
        ContainerResourceType values_;
        /// @brief The nodes whose entry forbids them at themselves; see @ref can_be_joined.
        ContainerResourceType self_forbidden_nodes_;
        bool forbidden_;     // values are forbidden or required
        bool empty_ = true;  // to avoid checking intersection if no values to check

        /// @brief Whether any node's set is non-empty. Whole-model, so every node's resource
        ///        reports the same join rule.
        bool constrains_something_ = false;

        /// @brief Whether every constraining entry forbids exactly its own node (the self-forbidden
        ///        condition). Whole-function, not per node; see @ref join_rule.
        bool self_forbidden_only_ = false;

        void preprocess(size_t node_id) override {
            // values_by_node_id_ is never null: the constructor always allocates it.
            auto it = values_by_node_id_->find(node_id);
            if (it != values_by_node_id_->end()) {
                values_.set_value(it->second);
                empty_ = it->second.empty();
            } else {
                empty_ = true;
            }
        }
};

}  // namespace rcspp
