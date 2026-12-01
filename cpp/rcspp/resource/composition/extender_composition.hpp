// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>
#include <utility>

#include "rcspp/resource/base/extender.hpp"
#include "rcspp/resource/composition/composition.hpp"
#include "rcspp/resource/composition/resource_composition.hpp"

namespace rcspp {

/// @brief Specialization of `Extender` for a composed resource type.
///
/// Combines `ExtenderPrototype` (which owns the top-level `ExtensionFunction`) with
/// `Composition<Extender, ResourceTypes...>` so that each constituent resource type
/// can have its own per-arc extender stored in the composition's component vectors.
///
/// @tparam ResourceTypes The individual resource types that form the composition.
template <typename... ResourceTypes>
    requires(ResourceTypeConcept<ResourceTypes> && ...)
class Extender<ResourceTypeComposition<ResourceTypes...>>
    : public ExtenderPrototype<Extender<ResourceTypeComposition<ResourceTypes...>>,
                               ResourceTypeComposition<ResourceTypes...>>,
      public Composition<Extender, ResourceTypes...> {
        using ResourceType = ResourceTypeComposition<ResourceTypes...>;
        using Prototype = ExtenderPrototype<Extender, ResourceType>;

    public:
        /// @brief Default constructor.
        Extender() = default;

        /// @brief Constructs an extender with a given extension function and arc identifier.
        ///
        /// @param extension_function Owning pointer to the extension function.
        /// @param arc_id             Identifier of the arc this extender is associated with.
        Extender(std::unique_ptr<ExtensionFunction<ResourceType>> extension_function,
                 const size_t arc_id)
            : Prototype(std::move(extension_function), arc_id) {}

        /// @brief Creates a deep copy of this extender adapted to a new arc.
        ///
        /// Clones the top-level extension function via `create(arc)` and recursively
        /// clones every constituent resource extender in the composition.
        ///
        /// @param arc The arc for which to create the cloned extender.
        /// @return A `std::unique_ptr` to the newly created `Extender`.
        [[nodiscard]] auto clone(const Arc<ResourceType>& arc) const -> auto {
            auto new_extender =
                std::make_unique<Extender>(this->extension_function_->create(arc), arc.id);
            this->apply(*new_extender, [&arc](const auto& extenders, auto& new_extenders) {
                for (const auto& extender : extenders) {
                    new_extenders.emplace_back(extender->clone(arc));
                }
            });
            new_extender->count_overwriting_components();

            return new_extender;
        }

        /// @brief Which components a label reused for an extension along this arc resets to
        ///        its node's values (@c Resource::reset_for_extension), as counted by
        ///        @ref count_overwriting_components; @c All until then.
        ///
        /// @return The components to reset.
        [[nodiscard]] auto reused_label_reset() const -> ComponentReset { return reused_reset_; }

        /// @brief Counts the components whose extension writes the whole value
        ///        (@c ExtensionFunction::overwrites_value), once they are in place: called by
        ///        whoever builds this extender's components (the resource factory, @ref clone).
        ///
        /// None of them, or a composition extension that does not extend each component
        /// through its own extender (@c ExtensionFunction::extends_each_component), resets
        /// every component; all of them, none.
        ///
        /// Also counts the components whose extension adds a penalty
        /// (@c ExtensionFunction::adds_penalty): with none of them under
        /// @c CompositionExtensionFunction, no extension along this arc adds one, so @ref extend
        /// leaves the extended label's penalties at the 0 every label starts with.
        void count_overwriting_components() {
            size_t components = 0;
            size_t overwriting = 0;
            size_t penalising = 0;
            this->for_each_component([&](const auto& extender) {
                ++components;
                if (extender.overwrites_value()) {
                    ++overwriting;
                }
                if (extender.adds_penalty()) {
                    ++penalising;
                }
            });
            carries_penalty_ = penalising > 0 || !this->overwrites_value();
            if (!this->overwrites_value() || overwriting == 0) {
                reused_reset_ = ComponentReset::All;
            } else if (overwriting == components) {
                reused_reset_ = ComponentReset::None;
            } else {
                reused_reset_ = ComponentReset::Some;
            }
        }

        /// @brief Extends a resource in the forward direction along the arc.
        ///
        /// Delegates to the stored extension function, once @p extended_resource holds
        /// @p resource's penalties (@c Resource::carry_penalty): the extension adds the arc's.
        /// Where nothing adds a penalty (@ref count_overwriting_components), every penalty is 0,
        /// and the extended label's is left as it is.
        ///
        /// @param resource          The current resource state to extend from.
        /// @param extended_resource Output pointer to the resource state after extension.
        void extend(const Resource<ResourceType>& resource,
                    Resource<ResourceType>* extended_resource) const {
            if (carries_penalty_) {
                extended_resource->carry_penalty(resource);
            }
            this->extension_function_->extend(resource, *this, extended_resource);
            // Whatever the extension function wrote, and however: the next get_cost evaluates.
            extended_resource->invalidate_cost();
        }

        /// @brief Extends a resource in the backward direction along the arc.
        ///
        /// Delegates to the stored extension function.
        ///
        /// @param resource          The current resource state to extend from.
        /// @param extended_resource Output pointer to the resource state after backward extension.
        void extend_back(const Resource<ResourceType>& resource,
                         Resource<ResourceType>* extended_resource) const {
            this->extension_function_->extend_back(resource, *this, extended_resource);
            extended_resource->invalidate_cost();
        }

        /// @brief Sets the values a backward label starts with at the arc's destination.
        ///
        /// Delegates to the stored extension function.
        ///
        /// @param resource The backward label resource at the arc's destination.
        void start_back(Resource<ResourceType>* resource) const {
            this->extension_function_->start_back(*this, resource);
            resource->invalidate_cost();
        }

    private:
        ComponentReset reused_reset_ = ComponentReset::All;  ///< see @ref reused_label_reset
        bool carries_penalty_ = true;  ///< see @ref count_overwriting_components
};
}  // namespace rcspp
