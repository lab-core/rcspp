// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <typeinfo>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/composition/extender_composition.hpp"
#include "rcspp/resource/composition/resource_composition.hpp"
#include "rcspp/resource/functions/extension/extension_function.hpp"

namespace rcspp {

/// @brief Extension function that propagates a composed resource by extending each component.
///
/// Both forward (`extend`) and backward (`extend_back`) extension, and the backward start
/// (`start_back`), iterate over all constituent sub-resource components and delegate to the
/// corresponding per-component extender.
///
/// @tparam ResourceTypes The individual resource types forming the composition.
template <typename... ResourceTypes>
    requires(ResourceTypeConcept<ResourceTypes> && ...)
class CompositionExtensionFunction
    : public Clonable<CompositionExtensionFunction<ResourceTypes...>,
                      ExtensionFunction<ResourceTypeComposition<ResourceTypes...>>> {
        using ResourceType = ResourceTypeComposition<ResourceTypes...>;

    public:
        /// @brief Extends @p resource in the forward direction using @p extender.
        ///
        /// For each component triple `(ext_res, res, exp)` from @p extended_resource,
        /// @p resource, and @p extender respectively, calls `exp.extend(res, &ext_res)`, or
        /// `exp.extend_with_penalty(res, &ext_res)` when the component's extension adds a penalty
        /// (@c ExtensionFunction::adds_penalty); the penalties are added to @p extended_resource
        /// (@c Resource::add_penalty).
        ///
        /// @param resource          The current composed resource state.
        /// @param extender          The composed extender describing arc consumption.
        /// @param extended_resource Output pointer to the resulting composed resource.
        void extend(const Resource<ResourceType>& resource, const Extender<ResourceType>& extender,
                    Resource<ResourceType>* extended_resource) override {
            double penalty = 0.0;
            extended_resource->for_each_component(
                resource,
                extender,
                [&penalty](auto& ext_res, const auto& res, const auto& exp) {
                    if (exp.adds_penalty()) {
                        penalty += exp.extend_with_penalty(res, &ext_res);
                    } else {
                        exp.extend(res, &ext_res);
                    }
                });
            if (penalty != 0.0) {
                extended_resource->add_penalty(penalty);
            }
        }

        /// @brief Extends @p resource in the backward direction using @p extender.
        ///
        /// For each component triple `(ext_res, res, exp)` calls `exp.extend_back(res, &ext_res)`.
        ///
        /// @param resource          The current composed resource state.
        /// @param extender          The composed extender describing arc consumption.
        /// @param extended_resource Output pointer to the resulting composed resource.
        void extend_back(const Resource<ResourceType>& resource,
                         const Extender<ResourceType>& extender,
                         Resource<ResourceType>* extended_resource) override {
            extended_resource->for_each_component(
                resource,
                extender,
                [](auto& ext_res, const auto& res, const auto& exp) {
                    exp.extend_back(res, &ext_res);
                });
        }

        /// @brief Starts each component of @p resource through its own extender.
        ///
        /// For each component pair `(res, exp)` calls `exp->start_back(&res)`.
        ///
        /// @param extender The composed extender of an arc entering the sink.
        /// @param resource The backward label at the sink.
        void start_back(const Extender<ResourceType>& extender,
                        Resource<ResourceType>* resource) override {
            resource->for_each_component(extender,
                                         [](auto& res, const auto& exp) { exp->start_back(&res); });
        }

        /// @brief True: each component is extended by its own extender.
        ///
        /// For this class only, not for one derived from it, which may extend otherwise.
        ///
        /// @return @c true unless @c *this is of a derived class.
        [[nodiscard]] auto extends_each_component() const -> bool override {
            return typeid(*this) == typeid(CompositionExtensionFunction);
        }

        /// @brief True: @ref extend adds the penalties of the components whose extension adds
        ///        one.
        ///
        /// For this class only, not for one derived from it, which may extend otherwise.
        ///
        /// @return @c true unless @c *this is of a derived class.
        [[nodiscard]] auto handles_penalties() const -> bool override {
            return typeid(*this) == typeid(CompositionExtensionFunction);
        }
};
}  // namespace rcspp
