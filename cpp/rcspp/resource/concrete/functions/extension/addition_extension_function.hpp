// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <optional>
#include <typeinfo>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/base/extender.hpp"
#include "rcspp/resource/functions/extension/directional_extension_form.hpp"
#include "rcspp/resource/functions/extension/extension_function.hpp"
#include "rcspp/resource/resource_traits.hpp"

namespace rcspp {

/// @brief Extension function that extends a numerical resource by addition.
///
/// The extended value is computed as `resource + extender_value`.  An optional
/// lower bound @p min_value can be provided; if set, the result is clamped to
/// `max(min_value, sum)`.  Typical use: accumulating arc costs, travel times,
/// or distances along a path in the RCSPP labelling algorithm.
///
/// Directional resource kind: @c Accumulate; the inherited @c extend_back adds like @c extend. For
/// a bounded accumulation (capacity, duration) use @c CapacityExtensionFunction instead.
///
/// With a @p min_value, the step is not a sum: an arc takes off less from a value near the floor
/// than from a higher one, and a backward label meets the floor at the other end of the path. So
/// the function declares that it clamps (@ref is_clamped), and a priced component with a floor
/// has no additive cost, whatever arcs the model has. As a result, @c prune_by_incumbent
/// compares the cost alone, without the completion bound; @c prune_by_threshold throws when the
/// solve starts; and a backward or bidirectional search refuses the model.
///
/// @tparam ResourceType A NumericalResource-compatible type whose `get_value()`
///                      returns an arithmetic value and which supports `set_value()`.
template <typename ResourceType>
class AdditionExtensionFunction
    : public Clonable<AdditionExtensionFunction<ResourceType>,
                      DirectionalExtensionForm<ExtensionFunction<ResourceType>,
                                               DirectionalResourceKind::Accumulate>,
                      ExtensionFunction<ResourceType>> {
        using ValueType = std::decay_t<decltype(std::declval<ResourceType>().get_value())>;

    public:
        /// @brief Constructs an AdditionExtensionFunction with an optional minimum value clamp.
        ///
        /// @param min_value If provided, the extended value will never be less than this floor.
        explicit AdditionExtensionFunction(std::optional<ValueType> min_value = std::nullopt)
            : min_value_(min_value) {}

        /// @brief Extends @p resource by adding @p extender_value, storing the result in
        /// @p extended_resource.
        ///
        /// @param resource           The current resource state of the label being extended.
        /// @param extender_value     The arc's resource consumption to add.
        /// @param extended_resource  Output: receives the new resource value.
        void extend(const ResourceType& resource, const ResourceType& extender_value,
                    ResourceType* extended_resource) override {
            auto sum_value = resource.get_value() + extender_value.get_value();
            if (min_value_.has_value()) {
                sum_value = std::max(min_value_.value(), sum_value);
            }
            extended_resource->set_value(sum_value);
        }

        /// @brief True: the extension writes the whole value, on a library value type
        ///        (@c is_library_value_v). For this class only, not for one derived from it, which
        ///        may extend otherwise.
        ///
        /// @return @c true unless the value type is not the library's or @c *this is of a derived
        ///         class.
        [[nodiscard]] auto overwrites_value() const -> bool override {
            return is_library_value_v<ResourceType> &&
                   typeid(*this) == typeid(AdditionExtensionFunction);
        }

        /// @brief Whether a floor clamps the sum: from a value near it, an arc adds less than its
        ///        share.
        ///
        /// @return Whether a @p min_value was given.
        [[nodiscard]] bool is_clamped() const override { return min_value_.has_value(); }

    private:
        std::optional<ValueType> min_value_;
};
}  // namespace rcspp
