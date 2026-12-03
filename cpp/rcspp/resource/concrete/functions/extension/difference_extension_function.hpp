// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/base/extender.hpp"
#include "rcspp/resource/functions/extension/directional_extension_form.hpp"
#include "rcspp/resource/functions/extension/extension_function.hpp"

namespace rcspp {

/// @brief Extension function that extends a container resource by set subtraction.
///
/// The extended value is the set difference: elements in the current resource that
/// are NOT in the extender's container.  Typical use: removing visited or consumed
/// elements from an eligibility set as a path is extended.
///
/// Directional resource kind: @c ArcValue. The arc's value is per-arc set data, not a node
/// identity, so the inherited @c extend_back (same formula) is correct.
///
/// @tparam ResourceType A ContainerResource-compatible type supporting `subtract()`
///                      and `set_value()`.
template <typename ResourceType>
class DifferenceExtensionFunction
    : public Clonable<DifferenceExtensionFunction<ResourceType>,
                      DirectionalExtensionForm<ExtensionFunction<ResourceType>,
                                               DirectionalResourceKind::ArcValue>,
                      ExtensionFunction<ResourceType>> {
    public:
        /// @brief Extends @p resource by subtracting @p extender_value, storing the result in
        /// @p extended_resource.
        ///
        /// @param resource           Current container resource of the label.
        /// @param extender_value     Arc's container resource (elements to remove).
        /// @param extended_resource  Output: receives the set-difference result.
        void extend(const ResourceType& resource, const ResourceType& extender_value,
                    ResourceType* extended_resource) override {
            auto difference = resource.subtract(extender_value.get_value());
            extended_resource->set_value(difference);
        }
};
}  // namespace rcspp
