// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>
#include <stdexcept>
#include <utility>

#include "rcspp/resource/base/resource_type.hpp"
#include "rcspp/resource/composition/resource_type_composition.hpp"
#include "rcspp/resource/functions/directional_resource_kind.hpp"
#include "rcspp/utils/utils.hpp"

namespace rcspp {

template <typename ResourceType>
    requires ResourceTypeConcept<ResourceType>
class Resource;

/// @brief How the bidirectional join tests whether a forward and a backward label of this resource
///        fit together.
///
/// The join pairs a forward and a backward label that meet at a node; every component must accept
/// the pair. Declared by the feasibility function; a bidirectional solve refuses @c Unspecified.
enum class JoinRule {
    Unspecified,  ///< no join test: a bidirectional solve refuses the resource
    AlwaysTrue,   ///< never blocks a join (a cost, an unconstrained set)
    ValueOrder,   ///< the forward value is at most the backward one, `f <= b`, compared by value,
                  ///< not by the dominance function
    Custom,       ///< the feasibility function's own can_be_joined decides
};

/// @brief Abstract base class defining the feasibility function for a resource type.
///
/// A feasibility function determines whether a label's accumulated resource
/// value satisfies the constraints of the problem (e.g., time-window or
/// capacity constraints) at a given node.
///
/// @tparam ResourceType The resource type satisfying @c ResourceTypeConcept.
template <typename ResourceType>
    requires ResourceTypeConcept<ResourceType>
class FeasibilityFunction {
    public:
        virtual ~FeasibilityFunction() = default;

        /// @brief Returns whether the given resource value is feasible in the forward direction.
        ///
        /// Must handle any value of its type, the infinities included: the model checks ask it
        /// about a value above every bound, and about each value the extension clamps a
        /// backward label to or starts one at, and the value just above it.
        ///
        /// @param resource The accumulated resource value to test.
        /// @return @c true if the resource satisfies the forward feasibility constraint.
        [[nodiscard]] virtual auto is_feasible(const ResourceType& resource) -> bool = 0;

        /// @brief Whether a backward label's value is feasible at this node: the backward search's
        ///        feasibility test.
        ///
        /// Defaults to @c is_feasible, which suits a backward value that reads like a forward one
        /// (a sum). A threshold's backward value is a limit, so override it: a time window tests
        /// only the opening time, since the clamp already enforces the closing time.
        ///
        /// Must handle any value of its type, the infinities included: @c BackwardExtensionCheck
        /// asks it about a value below every bound, to learn whether it tests a floor, and about
        /// the lowest value a forward label can hold at the node, to check that floor.
        ///
        /// @param resource The accumulated resource value to test.
        /// @return @c true if the resource satisfies the backward feasibility constraint.
        [[nodiscard]] virtual auto is_back_feasible(const ResourceType& resource) -> bool {
            return is_feasible(resource);
        }

        /// @brief The graph preprocessing's test (the feasibility reduction that
        ///        @c ResourceGraph::solve runs with @c preprocess, @c FeasibilityPreprocessor):
        ///        whether a path through @p resource may still be feasible.
        ///
        /// The reduction gives each node the values one arc from the nodes before it, each
        /// extended from that node's own value, extends them across each arc leaving the node,
        /// and removes, for good, an arc after which this test rejects them all. With extensions
        /// that never lower a value, those are the smallest values a path brings, so the removal
        /// is sound only if the test is **downward closed**: whenever it accepts a value, it
        /// accepts every smaller one. A maximum is; a minimum is not, since a path meets it by
        /// collecting more than one arc does, so a test with a minimum must leave it out here.
        /// Accepting more than @c is_feasible is always sound: the reduction only removes fewer
        /// arcs.
        ///
        /// Defaults to @c is_feasible. @c MinMaxFeasibilityFunction and
        /// @c SizeFeasibilityFunction test only their maximum here, and
        /// @c IntersectionFeasibilityFunction accepts every value when its values are required.
        ///
        /// @param resource A value the reduction extended across an arc.
        /// @return @c false only if no path through that arc can be feasible.
        [[nodiscard]] virtual auto is_feasible_for_reduction(const ResourceType& resource) -> bool {
            return is_feasible(resource);
        }

        /// @brief Whether a forward and a backward label meeting at this node fit together for this
        ///        resource. Called by the join only when @c join_rule() is @c Custom.
        ///
        /// Must be exact: the join trusts both answers, so a wrong "no" loses paths and a wrong
        /// "yes" returns infeasible ones. A function that cannot decide from the two values alone
        /// must declare @c JoinRule::Unspecified instead.
        ///
        /// @param resource      The forward label's resource value.
        /// @param back_resource The backward label's resource value.
        /// @return @c true if the two labels can be joined into a feasible path.
        /// @throws std::runtime_error If not overridden in a derived class.
        [[nodiscard]] virtual auto can_be_joined(const ResourceType& resource,
                                                 const ResourceType& back_resource) -> bool {
            throw std::runtime_error("FeasibilityFunction::can_be_joined not implemented");
        };

        /// @brief Which join test the bidirectional join applies to this resource.
        ///
        /// May depend on @c directional_resource_kind(): @c MinMaxFeasibilityFunction compares the
        /// two values (@c ValueOrder) under @c Threshold, and tests their sum (@c Custom) under
        /// @c Accumulate. @c Unspecified by default, so a bidirectional solve refuses a function
        /// that declares none.
        ///
        /// @return The join rule declared by this feasibility function.
        [[nodiscard]] virtual JoinRule join_rule() const { return JoinRule::Unspecified; }

        /// @brief Records the paired extension function's directional resource kind. Called by
        ///        @c ResourceGraph::add_resource, not by hand.
        ///
        /// The feasibility function reads it to choose its join test and to know what a backward
        /// value means: a limit (@c Threshold) or a sum (@c Accumulate).
        ///
        /// @param kind The paired extension function's declared directional resource kind.
        void set_directional_resource_kind(DirectionalResourceKind kind) {
            directional_resource_kind_ = kind;
        }

        /// @brief The paired extension function's directional resource kind; @c Unspecified until
        ///        the resource is added to a graph.
        ///
        /// @return The declared directional resource kind of the paired extension function.
        [[nodiscard]] DirectionalResourceKind directional_resource_kind() const {
            return directional_resource_kind_;
        }

        /// @brief Records whether the paired extension function clamps what it computes
        ///        (@c ExtensionFunction::is_clamped). Called by @c ResourceGraph::add_resource, not
        ///        by hand.
        ///
        /// @param clamped Whether the paired extension function clamps.
        void set_extension_clamped(bool clamped) { extension_clamped_ = clamped; }

        /// @brief Whether the paired extension function clamps what it computes; @c false until
        ///        the resource is added to a graph.
        ///
        /// @return What @c ExtensionFunction::is_clamped answered for the paired function.
        [[nodiscard]] bool is_extension_clamped() const { return extension_clamped_; }

        /// @brief Whether this function needs the label's set to exclude the node the label sits
        ///        on, which backward only an @c ArcEndpoints extension guarantees.
        ///
        /// Declare @c true when @c is_feasible rejects a label whose set already holds the current
        /// node (the ng-route test). Under @c ArcValue, an arc value that names the arc's origin
        /// adds, going backward, the node the label arrives at, so its set holds its own node and
        /// every backward label is rejected. The model checks refuse that pairing.
        ///
        /// @return @c true when the paired extension must be @c ArcEndpoints.
        [[nodiscard]] virtual bool requires_arc_endpoints() const { return false; }

        /// @brief Whether this function's join test is exact only if the value is a running sum
        ///        that no arc lowers.
        ///
        /// True for a test that adds the two halves: their sum bounds the path's largest value only
        /// if the value never decreases, and is the path's value only if the extension is a sum.
        /// The model checks then refuse a negative consumption on any arc of this resource, and an
        /// accumulating extension that does not add.
        ///
        /// @return @c true if the backward reading needs non-negative consumptions.
        [[nodiscard]] virtual auto requires_nondecreasing() const -> bool { return false; }

        /// @brief Returns whether the label can potentially reach a destination node.
        ///
        /// Used as a pruning test during label propagation. Defaults to @c true.
        ///
        /// @param resource            The current label holding the resource value.
        /// @param destination_node_id Index of the destination node to reach.
        /// @return @c true if reaching @p destination_node_id is still possible.
        virtual auto is_reachable(const Resource<ResourceType>& resource,
                                  size_t destination_node_id) -> bool {
            return true;
        }

        /// @brief Creates a polymorphic copy of this feasibility function.
        ///
        /// @return A new heap-allocated copy wrapped in a unique_ptr.
        [[nodiscard]] virtual auto clone() const -> std::unique_ptr<FeasibilityFunction> = 0;

        /// @brief Clones this function and preprocesses it for a specific node.
        ///
        /// @param node_id Index of the node for which this function is instantiated.
        /// @return A new feasibility function instance ready for use at @p node_id.
        virtual auto create(const size_t node_id) -> std::unique_ptr<FeasibilityFunction> {
            auto new_feasibility_function = clone();
            new_feasibility_function->preprocess(node_id);
            return new_feasibility_function;
        }

        /// @brief Resets this function's state for a new node.
        ///
        /// @param node_id Index of the node to reset for.
        virtual void reset(const size_t node_id) { preprocess(node_id); }

    protected:
        /// @brief Optional per-node preprocessing: precomputes what this function needs at
        ///        @p node_id, such as the node's time window, so that it is not looked up on
        ///        every call.
        ///
        /// Called on each clone by @c create() and @c reset(), whenever the function is bound to
        /// a node. Unrelated to the graph preprocessing that the @c preprocess argument of
        /// @c ResourceGraph::solve controls.
        ///
        /// @param node_id Index of the node being preprocessed.
        virtual void preprocess(size_t node_id) {}

        /// @brief The paired extension function's directional resource kind, set by add_resource
        ///        and copied into every per-node clone.
        DirectionalResourceKind directional_resource_kind_ = DirectionalResourceKind::Unspecified;
        bool extension_clamped_ = false;  ///< see @ref is_extension_clamped
};

/// @brief Thrown by a composed function whose backward members (@c is_back_feasible and
///        @c can_be_joined here) are not overridden.
///
/// The model checks call each once before any search, and turn this exception into a refusal
/// that names the missing override.
class NoBackwardFeasibility : public std::logic_error {
    public:
        using std::logic_error::logic_error;
};

/// @brief Specialization of @c FeasibilityFunction for composed resource types.
///
/// When @c ResourceType is a @c ResourceTypeComposition, the feasibility function
/// receives the full @c Resource object so it can inspect all component values.
///
/// @tparam ResourceTypes The individual resource types that form the composition.
// Specialization for ResourceTypeComposition: functions receive the full Resource object.
template <typename... ResourceTypes>
    requires(ResourceTypeConcept<ResourceTypes> && ...)
class FeasibilityFunction<ResourceTypeComposition<ResourceTypes...>> {
    public:
        virtual ~FeasibilityFunction() = default;

        /// @brief Returns whether the composed resource is feasible in the forward direction.
        ///
        /// @param resource The current label holding all component resource values.
        /// @return @c true if all relevant constraints are satisfied.
        [[nodiscard]] virtual auto is_feasible(
            const Resource<ResourceTypeComposition<ResourceTypes...>>& resource) -> bool = 0;

        /// @brief The graph preprocessing's test of a composed resource; see the scalar form's
        ///        @c is_feasible_for_reduction for what it must satisfy.
        ///
        /// Defaults to @c is_feasible; @c CompositionFeasibilityFunction asks each component's
        /// @c is_feasible_for_reduction.
        ///
        /// @param resource A composed value the reduction extended across an arc.
        /// @return @c false only if no path through that arc can be feasible.
        [[nodiscard]] virtual auto is_feasible_for_reduction(
            const Resource<ResourceTypeComposition<ResourceTypes...>>& resource) -> bool {
            return is_feasible(resource);
        }

        /// @brief Whether a composed backward label is feasible.
        ///
        /// The default throws @c NoBackwardFeasibility, so a forward-only composition still
        /// compiles and the model checks refuse it; @c CompositionFeasibilityFunction tests
        /// each component.
        ///
        /// @param resource The current label holding all component resource values.
        /// @return @c true if the backward feasibility constraint is satisfied.
        /// @throws NoBackwardFeasibility unless overridden.
        [[nodiscard]] virtual auto is_back_feasible(
            const Resource<ResourceTypeComposition<ResourceTypes...>>& /*resource*/) -> bool {
            throw NoBackwardFeasibility("the composition feasibility function " +
                                        short_type_name(*this) +
                                        " cannot be read backward: override is_back_feasible, as "
                                        "CompositionFeasibilityFunction does");
        }

        /// @brief Whether a forward and a backward composed label fit together.
        ///
        /// The default throws @c NoBackwardFeasibility; @c CompositionFeasibilityFunction asks each
        /// component. Must be exact, like the scalar form.
        ///
        /// @param resource      The forward label.
        /// @param back_resource The backward label.
        /// @return @c true if joining the two labels yields a feasible path.
        /// @throws NoBackwardFeasibility unless overridden.
        [[nodiscard]] virtual auto can_be_joined(
            const Resource<ResourceTypeComposition<ResourceTypes...>>& /*resource*/,
            const Resource<ResourceTypeComposition<ResourceTypes...>>& /*back_resource*/) -> bool {
            throw NoBackwardFeasibility("the composition feasibility function " +
                                        short_type_name(*this) +
                                        " has no join test: override can_be_joined, as "
                                        "CompositionFeasibilityFunction does");
        };

        /// @brief Not read: a composition has no rule of its own. @c JoinCheck reads
        ///        each component's @c join_rule() instead.
        ///
        /// @return @c JoinRule::Unspecified unless overridden.
        [[nodiscard]] virtual JoinRule join_rule() const { return JoinRule::Unspecified; }

        /// @brief Returns whether the label can potentially reach a destination node.
        ///
        /// Defaults to @c true. Override to add reachability pruning.
        ///
        /// @param resource            The current label.
        /// @param destination_node_id Index of the destination node.
        /// @return @c true if reaching @p destination_node_id is still possible.
        virtual auto is_reachable(
            const Resource<ResourceTypeComposition<ResourceTypes...>>& /*resource*/,
            size_t /*destination_node_id*/) -> bool {
            return true;
        }

        /// @brief Creates a polymorphic copy of this feasibility function.
        ///
        /// @return A new heap-allocated copy wrapped in a unique_ptr.
        [[nodiscard]] virtual auto clone() const
            -> std::unique_ptr<FeasibilityFunction<ResourceTypeComposition<ResourceTypes...>>> = 0;

        /// @brief Clones this function and preprocesses it for a specific node.
        ///
        /// @param node_id Index of the node for which this function is instantiated.
        /// @return A new feasibility function instance ready for use at @p node_id.
        virtual auto create(const size_t node_id)
            -> std::unique_ptr<FeasibilityFunction<ResourceTypeComposition<ResourceTypes...>>> {
            auto new_feasibility_function = clone();
            new_feasibility_function->preprocess(node_id);
            return new_feasibility_function;
        }

        /// @brief Resets this function's state for a new node.
        ///
        /// @param node_id Index of the node to reset for.
        virtual void reset(const size_t node_id) { preprocess(node_id); }

    protected:
        /// @brief Optional per-node preprocessing: precomputes what this function needs at
        ///        @p node_id, such as the node's time window, so that it is not looked up on
        ///        every call.
        ///
        /// Called on each clone by @c create() and @c reset(), whenever the function is bound to
        /// a node. Unrelated to the graph preprocessing that the @c preprocess argument of
        /// @c ResourceGraph::solve controls.
        ///
        /// @param node_id Index of the node being preprocessed.
        virtual void preprocess(size_t node_id) {}
};

}  // namespace rcspp
