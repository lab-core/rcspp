// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <concepts>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "rcspp/resource/base/resource_type.hpp"
#include "rcspp/resource/composition/resource_type_composition.hpp"
#include "rcspp/resource/functions/directional_resource_kind.hpp"
#include "rcspp/utils/utils.hpp"

namespace rcspp {

template <typename ResourceType>
    requires ResourceTypeConcept<ResourceType>
class Resource;

template <typename ResourceType>
    requires ResourceTypeConcept<ResourceType>
class Extender;

template <typename ResourceType>
    requires ResourceTypeConcept<ResourceType>
class Arc;

/// @brief An extension function type with a static @c kind member that names its directional
///        resource kind, @c Unspecified included.
///
/// It tests for the member only. Whether the type declares a kind a backward or bidirectional solve
/// can use, one other than @c Unspecified, is @ref declares_directional_resource_kind_v: a form
/// whose kind depends on its arguments, such as @c ThresholdExtensionForm over an unsigned type,
/// has the member but declares no usable kind.
template <typename ExtensionFunctionType>
concept HasStaticDirectionalResourceKind = requires {
    { ExtensionFunctionType::kind } -> std::convertible_to<DirectionalResourceKind>;
};

/// @brief The directional resource kind of extension function type @p ExtensionFunctionType: its
///        static @c kind, or @c Unspecified when it has none.
template <typename ExtensionFunctionType>
struct DirectionalResourceKindOf {
        static constexpr DirectionalResourceKind value = DirectionalResourceKind::Unspecified;
};

template <HasStaticDirectionalResourceKind ExtensionFunctionType>
struct DirectionalResourceKindOf<ExtensionFunctionType> {
        static constexpr DirectionalResourceKind value = ExtensionFunctionType::kind;
};

/// @brief Shorthand for @c DirectionalResourceKindOf<ExtensionFunctionType>::value. For checks made
///        before any object exists, such as @c declares_directional_resource_kind_v.
template <typename ExtensionFunctionType>
inline constexpr DirectionalResourceKind directional_resource_kind_of_v =
    DirectionalResourceKindOf<ExtensionFunctionType>::value;

/// @brief Whether an extension function type declares a directional resource kind: the one backward
///        requirement a type alone can answer.
///
/// It says nothing about the feasibility function paired with it: whether that suits the
/// extension depends on its settings (bounds, windows, forbidden sets), which the model checks
/// test before a backward or bidirectional solve. Every preset asserts it on its extension. Not
/// enforced by `add_resource`, since forward-only models do not need it:
///
/// @code
/// static_assert(rcspp::declares_directional_resource_kind_v<MyExtension>);
/// @endcode
///
/// @tparam ExtensionFunctionType Concrete extension function type.
template <typename ExtensionFunctionType>
inline constexpr bool declares_directional_resource_kind_v =
    directional_resource_kind_of_v<ExtensionFunctionType> != DirectionalResourceKind::Unspecified;

/// @brief Abstract base class defining the extension function for a resource type.
///
/// An extension function computes the new resource value after traversing an arc
/// during forward (or backward) label extension in the RCSPP algorithm.
///
/// @tparam ResourceType The resource type satisfying @c ResourceTypeConcept.
template <typename ResourceType>
    requires ResourceTypeConcept<ResourceType>
class ExtensionFunction {
    public:
        virtual ~ExtensionFunction() = default;

        /// @brief Extends a resource value along an arc in the forward direction.
        ///
        /// @param resource        The current accumulated resource value.
        /// @param extender_value  The arc's contribution to the resource.
        /// @param extended_resource Pointer to the result; must not be null.
        virtual void extend(const ResourceType& resource, const ResourceType& extender_value,
                            ResourceType* extended_resource) = 0;

        /// @brief How a backward or bidirectional solve reads this resource backward.
        ///
        /// The solve derives from it the direction of backward dominance and the join test.
        /// @c Unspecified by default, which keeps forward-only functions valid but makes a
        /// backward or bidirectional solve refuse the resource.
        ///
        /// @return The directional resource kind declared by this extension function.
        [[nodiscard]] virtual DirectionalResourceKind directional_resource_kind() const {
            return DirectionalResourceKind::Unspecified;
        }

        /// @brief Whether the extension clamps the value it computes: forces it into a range,
        ///        by replacing a result below a floor with the floor (or one above a ceiling with
        ///        the ceiling).
        ///
        /// In practice, an arc then does not always change the value by the same amount. For
        /// example, @c AdditionExtensionFunction with a floor of 0 computes max(0, value + arc):
        /// an arc of -5 takes a value of 10 to 5, but a value of 3 only to 0. When the component
        /// is part of the cost, a path's cost is then no longer the sum of what its arcs add,
        /// and what relies on that sum no longer holds:
        /// - the completion bound, built from what each arc adds, is not a lower bound on the
        ///   cost, so @c prune_by_incumbent compares the cost alone and @c prune_by_threshold
        ///   refuses to start;
        /// - a backward or bidirectional search refuses the model: it adds the arcs in the other
        ///   order, and would meet the floor at the other end of the path.
        ///
        /// Override it to return @c true in an extension that clamps. Without the declaration,
        /// the solve can find the clamp only by testing a sample of the model's arcs, and may
        /// miss it.
        ///
        /// @return @c false unless overridden; @c AdditionExtensionFunction answers @c true when it
        ///         has a floor.
        [[nodiscard]] virtual bool is_clamped() const { return false; }

        /// @brief Extends a value backward along an arc: from a label at the arc's destination to
        ///        one at its origin.
        ///
        /// A backward or bidirectional search calls it, from the sinks. What the backward value
        /// means follows @c directional_resource_kind():
        ///  - @c Accumulate (this default): the suffix's sum, by the same formula as @c extend;
        ///  - @c Threshold: the most the prefix may reach at the origin. It must invert @c extend,
        ///    `extend(x, arc) <= b  <=>  x <= extend_back(b, arc)`, and clamp down to the origin's
        ///    bound;
        ///  - @c ArcValue, @c ArcEndpoints: the set seen on the suffix.
        ///
        /// @p extender_value is the arc's consumption, the same as going forward. The value a
        /// label starts with at the sink is set by @c start_back.
        ///
        /// A @c Threshold must accept any value of its type: @c BackwardExtensionCheck reads its
        /// clamps by extending values beyond every bound (the infinities, or an integral type's
        /// extremes), forward and backward, and checks them against the feasibility function.
        ///
        /// @param resource        The current accumulated resource value.
        /// @param extender_value  The arc's contribution to the resource.
        /// @param extended_resource Pointer to the result; must not be null.
        virtual void extend_back(const ResourceType& resource, const ResourceType& extender_value,
                                 ResourceType* extended_resource) {
            extend(resource, extender_value, extended_resource);
        }

        /// @brief Whether @c extend and @c extend_back write the whole extended value, from the
        ///        current value and the arc's, without reading what it held before.
        ///
        /// A label taken from the pool for an extension along an arc then keeps its old value
        /// instead of having it reset (@c ResourceType::reset): the extension overwrites it. The
        /// whole value means every field @c reset clears: a value whose @c set_value leaves a field
        /// as it is must not be declared. False by default, which resets the value first (an
        /// extension that leaves the value as it is, as @c TrivialExtensionFunction does, relies on
        /// it). The built-in extensions that write the value declare it on the library's value
        /// types (@c is_library_value_v), whose @c set_value replaces the whole value; a class
        /// derived from one that may extend otherwise declares nothing, except below a final
        /// step (the threshold form's, @c NgPathExtensionFunction's), which it keeps.
        ///
        /// @return @c true if every extension writes the whole extended value.
        [[nodiscard]] virtual auto overwrites_value() const -> bool { return false; }

        /// @brief Whether this extension adds a penalty to the label's cost
        ///        (@ref extend_with_penalty), read once when the function is bound to an arc.
        ///
        /// A penalty is a cost the extension charges as it goes, kept beside the components
        /// (@c Resource::get_penalty) instead of in a value of its own: the label's cost is the
        /// cost function's plus the penalties along its path. False by default: the extension adds
        /// none, and @ref extend_with_penalty is not called.
        ///
        /// A model with a penalising component is forward only, and its cost is not additive for
        /// the completion bound (@c Resource::is_cost_additive). Its whole-label extension must
        /// pass the penalties on (@c ExtensionFunction::handles_penalties, as
        /// @c CompositionExtensionFunction does), and its dominance must compare them
        /// (@c CompositionDominanceFunction does; a dominance function of your own that compares
        /// the labels' costs, @c Resource::get_cost, does too). The component's own dominance must
        /// make sure that a dominating value is not charged more penalties later. Read for a
        /// component of a composed resource added by @c ResourceGraph::add_resource; a resource
        /// that is not composed has no penalties, and its extension's is dropped.
        ///
        /// @return @c true if @ref extend_with_penalty returns what the extension adds.
        [[nodiscard]] virtual auto adds_penalty() const -> bool { return false; }

        /// @brief Extends a resource value along an arc, as @c extend does, and returns the
        ///        penalty this step adds to the label's cost.
        ///
        /// Called instead of @c extend when @ref adds_penalty is true, forward only. The penalty
        /// must be 0 or more: a penalty is a cost to pay, and the search throws
        /// @c std::logic_error on a negative one or a NaN (an infinite one makes the label's cost
        /// infinite, and the search drops the label). @c extend, which the class must still
        /// define, extends without it: what a whole-label extension that does not handle penalties
        /// would call. The default calls @c extend and returns 0.
        ///
        /// @param resource          The current accumulated resource value.
        /// @param extender_value    The arc's contribution to the resource.
        /// @param extended_resource Pointer to the result; must not be null.
        /// @return The penalty the step adds, 0 or more.
        virtual auto extend_with_penalty(const ResourceType& resource,
                                         const ResourceType& extender_value,
                                         ResourceType* extended_resource) -> double {
            extend(resource, extender_value, extended_resource);
            return 0.0;
        }

        /// @brief Sets the value a backward label starts with at this arc's destination.
        ///
        /// A backward or bidirectional solve starts its backward labels at the sinks, with the
        /// type default, and calls this on an arc entering each sink. Each backward step applies
        /// what the node it arrives at requires, but no step arrives at the sink, so a form whose
        /// labels must start elsewhere sets that start here. The default leaves the type default.
        ///
        /// Set @p resource without reading it, or leave it unchanged: the model checks call it on
        /// values beyond every bound to see which start it sets.
        ///
        /// @param resource The backward label's value at the arc's destination.
        virtual void start_back(ResourceType* /*resource*/) {}

        /// @brief Creates a polymorphic copy of this extension function.
        ///
        /// @return A new heap-allocated copy wrapped in a unique_ptr.
        [[nodiscard]] virtual auto clone() const -> std::unique_ptr<ExtensionFunction> = 0;

        /// @brief Clones this function and preprocesses it for a specific arc.
        ///
        /// @tparam GraphResourceType The resource type used by the graph arc.
        /// @param arc The arc whose origin and destination nodes are used for preprocessing.
        /// @return A new extension function instance ready for use on @p arc.
        template <typename GraphResourceType>
        auto create(const Arc<GraphResourceType>& arc) -> std::unique_ptr<ExtensionFunction> {
            auto new_extension_function = clone();
            new_extension_function->preprocess(arc.origin->id, arc.destination->id);
            return new_extension_function;
        }

    protected:
        /// @brief Optional per-arc preprocessing: precomputes what this function needs on the
        ///        arc, such as the bounds at its endpoints, so that they are not looked up on
        ///        every extension.
        ///
        /// Called on each clone by @c create(), whenever the function is bound to an arc.
        /// Unrelated to the graph preprocessing that the @c preprocess argument of
        /// @c ResourceGraph::solve controls.
        ///
        /// @param origin_id      Index of the arc's origin node.
        /// @param destination_id Index of the arc's destination node.
        virtual void preprocess(size_t origin_id, size_t destination_id) {}
};

/// @brief Thrown by a composed function whose backward members (@c extend_back and @c start_back
///        here) are not overridden.
///
/// @c BackwardExtensionCheck calls each once before any search, and turns this exception into a
/// refusal that names the missing override.
class NoBackwardExtension : public std::logic_error {
    public:
        using std::logic_error::logic_error;
};

/// @brief Specialization of @c ExtensionFunction for composed resource types.
///
/// When @c ResourceType is a @c ResourceTypeComposition, the extension function
/// receives full @c Resource and @c Extender objects so it can access all
/// component values simultaneously.
///
/// @tparam ResourceTypes The individual resource types that form the composition.
// Specialization for ResourceTypeComposition: extension functions receive the full Resource object.
template <typename... ResourceTypes>
    requires(ResourceTypeConcept<ResourceTypes> && ...)
class ExtensionFunction<ResourceTypeComposition<ResourceTypes...>> {
    public:
        virtual ~ExtensionFunction() = default;

        /// @brief Extends a composed resource along an arc in the forward direction.
        ///
        /// @param resource         The current accumulated composed resource.
        /// @param extender         The arc's extender carrying all component contributions.
        /// @param extended_resource Pointer to the result; must not be null.
        virtual void extend(
            const Resource<ResourceTypeComposition<ResourceTypes...>>& resource,
            const Extender<ResourceTypeComposition<ResourceTypes...>>& extender,
            Resource<ResourceTypeComposition<ResourceTypes...>>* extended_resource) = 0;

        /// @brief Whether @c extend and @c extend_back extend every component through its own
        ///        extender, as @c CompositionExtensionFunction does.
        ///
        /// A label taken from the pool for an extension then keeps the values of the components
        /// whose extension writes the whole value (@c ExtensionFunction::overwrites_value) instead
        /// of resetting them. False by default: every component is reset first.
        ///
        /// @return @c true if each component is extended by its own extender.
        [[nodiscard]] virtual auto extends_each_component() const -> bool { return false; }

        /// @brief Whether @c extend passes on the penalties of the components whose extension
        ///        adds one (@c ExtensionFunction::adds_penalty): it extends them through
        ///        @c Extender::extend_with_penalty and adds what they return to the extended label
        ///        (@c Resource::add_penalty), as @c CompositionExtensionFunction does.
        ///
        /// @c ResourceGraph::add_resource refuses a penalising component unless the graph's
        /// whole-label extension declares it, so that no penalty is dropped silently. The penalty
        /// the label had before the arc is already in the extended label when @c extend is called.
        /// False by default.
        ///
        /// @return @c true if every penalty the components return is added to the label.
        [[nodiscard]] virtual auto handles_penalties() const -> bool { return false; }

        /// @brief Not read: a composition has no kind of its own. The model checks read
        ///        each component's @c directional_resource_kind() instead.
        ///
        /// @return @c DirectionalResourceKind::Unspecified unless overridden.
        [[nodiscard]] virtual DirectionalResourceKind directional_resource_kind() const {
            return DirectionalResourceKind::Unspecified;
        }

        /// @brief Extends a composed resource backward.
        ///
        /// The default throws @c NoBackwardExtension, so a forward-only composition still compiles
        /// and the model checks refuse it by name. @c CompositionExtensionFunction extends
        /// each component.
        ///
        /// @param resource         The current accumulated composed resource.
        /// @param extender         The arc's extender carrying all component contributions.
        /// @param extended_resource Pointer to the result; must not be null.
        /// @throws NoBackwardExtension unless overridden.
        virtual void extend_back(
            const Resource<ResourceTypeComposition<ResourceTypes...>>& /*resource*/,
            const Extender<ResourceTypeComposition<ResourceTypes...>>& /*extender*/,
            Resource<ResourceTypeComposition<ResourceTypes...>>* /*extended_resource*/) {
            throw NoBackwardExtension("the composition extension function " +
                                      short_type_name(*this) +
                                      " cannot be read backward: override extend_back, as "
                                      "CompositionExtensionFunction does");
        }

        /// @brief Sets the values a backward label starts with at the arc's destination.
        ///
        /// Not pure, for the same reason as @c extend_back; the default throws.
        /// @c CompositionExtensionFunction starts each component through its own extender.
        ///
        /// @param extender The arc's extender carrying all component contributions.
        /// @param resource The backward label at the arc's destination.
        /// @throws NoBackwardExtension unless overridden.
        virtual void start_back(
            const Extender<ResourceTypeComposition<ResourceTypes...>>& /*extender*/,
            Resource<ResourceTypeComposition<ResourceTypes...>>* /*resource*/) {
            throw NoBackwardExtension("the composition extension function " +
                                      short_type_name(*this) +
                                      " has no backward start: override start_back, as "
                                      "CompositionExtensionFunction does");
        }

        /// @brief Creates a polymorphic copy of this extension function.
        ///
        /// @return A new heap-allocated copy wrapped in a unique_ptr.
        [[nodiscard]] virtual auto clone() const
            -> std::unique_ptr<ExtensionFunction<ResourceTypeComposition<ResourceTypes...>>> = 0;

        /// @brief Clones this function and preprocesses it for a specific arc.
        ///
        /// @tparam GraphResourceType The resource type used by the graph arc.
        /// @param arc The arc whose origin and destination nodes are used for preprocessing.
        /// @return A new extension function instance ready for use on @p arc.
        template <typename GraphResourceType>
        auto create(const Arc<GraphResourceType>& arc)
            -> std::unique_ptr<ExtensionFunction<ResourceTypeComposition<ResourceTypes...>>> {
            auto new_extension_function = clone();
            new_extension_function->preprocess(arc.origin->id, arc.destination->id);
            return new_extension_function;
        }

    protected:
        /// @brief Optional per-arc preprocessing: precomputes what this function needs on the
        ///        arc, such as the bounds at its endpoints, so that they are not looked up on
        ///        every extension.
        ///
        /// Called on each clone by @c create(), whenever the function is bound to an arc.
        /// Unrelated to the graph preprocessing that the @c preprocess argument of
        /// @c ResourceGraph::solve controls.
        ///
        /// @param origin_id      Index of the arc's origin node.
        /// @param destination_id Index of the arc's destination node.
        virtual void preprocess(size_t origin_id, size_t destination_id) {}
};

}  // namespace rcspp
