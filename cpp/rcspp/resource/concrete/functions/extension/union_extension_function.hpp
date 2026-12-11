// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <typeinfo>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/base/extender.hpp"
#include "rcspp/resource/functions/extension/directional_extension_form.hpp"
#include "rcspp/resource/functions/extension/extension_function.hpp"
#include "rcspp/resource/resource_traits.hpp"

namespace rcspp {

/// @brief Extension function that extends a container resource by set union.
///
/// The extended value is the union of the current resource's container and the
/// extender's container.  Typical use: accumulating visited nodes or collected
/// items along a path where the resource grows monotonically.
///
/// Directional resource kind: @c ArcValue. The arc's value is per-arc set data, not a node
/// identity, so the inherited @c extend_back (same formula) is correct.
///
/// @tparam ContainerResourceType A ContainerResource-compatible type supporting
///                               `get_union()` and `set_value()`.
template <typename ContainerResourceType>
class UnionExtensionFunction
    : public Clonable<UnionExtensionFunction<ContainerResourceType>,
                      DirectionalExtensionForm<ExtensionFunction<ContainerResourceType>,
                                               DirectionalResourceKind::ArcValue>,
                      ExtensionFunction<ContainerResourceType>> {
    public:
        /// @brief Extends @p resource by taking its union with @p extender_value, storing the
        /// result in @p extended_resource.
        ///
        /// @param resource           Current container resource of the label.
        /// @param extender_value     Arc's container resource (elements to add).
        /// @param extended_resource  Output: receives the union result.
        void extend(const ContainerResourceType& resource,
                    const ContainerResourceType& extender_value,
                    ContainerResourceType* extended_resource) override {
            auto union_value = resource.get_union(extender_value.get_value());
            extended_resource->set_value(union_value);
        }

        /// @brief True: the extension writes the whole value, on a library value type
        ///        (@c is_library_value_v). For this class only, not for one derived from it, which
        ///        may extend otherwise.
        ///
        /// @return @c true unless the value type is not the library's or @c *this is of a derived
        ///         class.
        [[nodiscard]] auto overwrites_value() const -> bool override {
            return is_library_value_v<ContainerResourceType> &&
                   typeid(*this) == typeid(UnionExtensionFunction);
        }
};
}  // namespace rcspp
