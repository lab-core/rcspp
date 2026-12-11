// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>

#include "rcspp/resource/functions/extension/directional_extension_form.hpp"
#include "rcspp/resource/resource_traits.hpp"

namespace rcspp {

/// @brief Base for a bounded scalar resource read backward as a threshold: a time window, a
///        capacity.
///
/// Forward a label holds the value reached so far. Backward it holds the most a forward label may
/// have reached at the node and still finish the suffix: for time, a deadline. The join then only
/// compares the two (`forward <= backward`), and backward dominance prefers larger values.
///
/// A derived class gives the forward step and its inverse (@c forward_value, @c backward_value) and
/// the per-node bounds (@c lower_bound_at, @c upper_bound_at). This class applies the bounds:
///  - forward values are raised to the lower bound (waiting);
///  - backward values are lowered to the upper bound, and become @c unmeetable below the lower one;
///  - a backward label starts at its sink's upper bound (@c start_back), since no backward step
///    arrives at a sink.
///
/// The bounds must be the paired feasibility function's, or the two searches solve different
/// models; the concrete forms take a @c SharedNodeBounds that the feasibility function can share.
/// The model checks refuse a clamp or a start that is not the largest value the feasibility
/// function admits there.
///
/// The formulas must satisfy `extend(x, arc) <= b  <==>  x <= extend_back(b, arc)` wherever neither
/// clamp binds. @c BackwardExtensionCheck observes the clamps and the start by running the
/// extension on values beyond every bound, so the formulas must accept any value of @p ValueType
/// (the infinities included).
///
/// Directional resource kind: @c Threshold if the value type is signed, @c Unspecified if it is
/// unsigned. Going backward, a deadline can become impossible to meet: a deadline of 3 before an
/// arc that takes 5 means leaving at -2. The form marks such a label with the type's lowest value.
/// For a signed type that is a large negative number that no real value reaches. For an unsigned
/// type it is 0, which is also a real value, so an impossible label could not be told apart from a
/// valid one; such a resource is left @c Unspecified, and a backward or bidirectional solve
/// refuses it.
///
/// @note Use as the middle argument of a three-argument @c Clonable:
///       `Clonable<Derived, ThresholdExtensionForm<ResourceType, ExtensionFunction<ResourceType>>,
///       ExtensionFunction<ResourceType>>`.
///
/// @tparam ResourceType The scalar resource type.
/// @tparam Base         The base to insert above, normally @c ExtensionFunction<ResourceType>.
/// @tparam ValueType    The resource's arithmetic value type, and no other.
template <typename ResourceType, typename Base,
          typename ValueType = std::decay_t<decltype(std::declval<ResourceType>().get_value())>>
class ThresholdExtensionForm
    : public DirectionalExtensionForm<Base, (std::is_signed_v<ValueType>
                                                 ? DirectionalResourceKind::Threshold
                                                 : DirectionalResourceKind::Unspecified)> {
        // Both formulas convert to ValueType and back, so any other type truncates or widens every
        // value: a real resource read through int bounds loses its fractions in every algorithm.
        static_assert(
            std::is_same_v<ValueType,
                           std::decay_t<decltype(std::declval<ResourceType>().get_value())>>,
            "ThresholdExtensionForm: ValueType must be the resource's own value type");

    public:
        /// @brief Forward step: @c forward_value, raised to the arrival node's lower bound
        ///        (waiting, for a time window).
        ///
        /// @param resource           Current resource of the forward label.
        /// @param extender_value     Arc's consumption.
        /// @param extended_resource  Output: receives `max(lower, forward_value(...))`.
        void extend(const ResourceType& resource, const ResourceType& extender_value,
                    ResourceType* extended_resource) final {
            ValueType value = forward_value(resource.get_value(), extender_value.get_value());
            if (lower_) {
                value = std::max(*lower_, value);
            }
            extended_resource->set_value(value);
        }

        /// @brief Backward step: @c backward_value, lowered to the origin's upper bound.
        ///
        /// Never raised: a value below that node's lower bound is a deadline no forward label can
        /// meet, and becomes @c unmeetable. The extension marks it itself: a forward label waits
        /// at the node, so no arrival meets a deadline below the opening time, and the
        /// feasibility function may not check that.
        ///
        /// @param resource           Current resource of the backward label.
        /// @param extender_value     Arc's consumption.
        /// @param extended_resource  Output: receives `min(upper, backward_value(...))`, or
        ///                           `lowest()` when that is below the origin's lower bound.
        void extend_back(const ResourceType& resource, const ResourceType& extender_value,
                         ResourceType* extended_resource) final {
            if constexpr (std::is_signed_v<ValueType>) {
                // Already unmeetable: keep it so. The feasibility function may not reject it
                // (MinMaxFeasibilityFunction(0, close) does not), and lowest() - arc would
                // overflow.
                if (resource.get_value() == unmeetable) {
                    extended_resource->set_value(unmeetable);
                    return;
                }
            }
            ValueType value = backward_value(resource.get_value(), extender_value.get_value());
            if (upper_) {
                value = std::min(*upper_, value);
            }
            if constexpr (std::is_signed_v<ValueType>) {
                if (back_lower_ && value < *back_lower_) {
                    value = unmeetable;
                }
            }
            extended_resource->set_value(value);
        }

        /// @brief True on a library value type (@c is_library_value_v): both steps write the
        ///        whole value (they are final, so a derived class keeps them).
        ///
        /// @return Whether the value type is the library's.
        [[nodiscard]] auto overwrites_value() const -> bool final {
            return is_library_value_v<ResourceType>;
        }

        /// @brief Backward start: the destination's upper bound, which no backward step applies,
        ///        since none arrives at a sink. Without one, the type default.
        ///
        /// @param resource Output: receives the destination's upper bound, if it has one.
        void start_back(ResourceType* resource) final {
            if (back_start_) {
                resource->set_value(*back_start_);
            }
        }

    protected:
        /// @brief The forward step before any clamp, e.g. `value + arc`.
        ///
        /// @param value The label's current value.
        /// @param arc   The arc's consumption.
        /// @return The unclamped forward value.
        [[nodiscard]] virtual ValueType forward_value(ValueType value, ValueType arc) const = 0;

        /// @brief The backward step before any clamp: the largest `x` with
        ///        `forward_value(x, arc) <= value`.
        ///
        /// @param value The label's current bound.
        /// @param arc   The arc's consumption.
        /// @return The unclamped backward value.
        [[nodiscard]] virtual ValueType backward_value(ValueType value, ValueType arc) const = 0;

        /// @brief This node's lower bound: forward values are raised to it, backward values below
        ///        it are unmeetable.
        ///
        /// @c nullopt when there is none (a capacity does not wait).
        ///
        /// @param node_id Index of the node the extension arrives at.
        /// @return The bound to clamp up to, or @c nullopt.
        [[nodiscard]] virtual std::optional<ValueType> lower_bound_at(size_t node_id) const = 0;

        /// @brief This node's upper bound: backward values are lowered to it, and a backward label
        ///        starting here starts at it.
        ///
        /// Must be the paired feasibility function's bound at the node.
        ///
        /// @param node_id Index of the node the extension arrives at.
        /// @return The bound to clamp down to, or @c nullopt.
        [[nodiscard]] virtual std::optional<ValueType> upper_bound_at(size_t node_id) const = 0;

    private:
        /// @brief The backward value of a deadline no forward label can meet. It propagates
        ///        unchanged and fails every backward test.
        static constexpr ValueType unmeetable = std::numeric_limits<ValueType>::lowest();

        // Bounds of this arc, cached by preprocess.
        std::optional<ValueType> lower_;  ///< destination's lower bound: forward values are
                                          ///< raised to it
        std::optional<ValueType>
            upper_;  ///< origin's upper bound: backward values are lowered to it
        std::optional<ValueType> back_lower_;  ///< origin's lower bound: backward values below it
                                               ///< are unmeetable
        std::optional<ValueType>
            back_start_;  ///< destination's upper bound: where a backward label starts

        /// @brief Caches this arc's bounds: forward arrives at the destination, backward at the
        ///        origin, where its lower bound marks the deadlines no arrival can meet. A backward
        ///        label starting at the destination starts at its upper bound.
        ///
        /// @param origin_id      Index of the arc's origin node.
        /// @param destination_id Index of the arc's destination node.
        void preprocess(size_t origin_id, size_t destination_id) final {
            lower_ = lower_bound_at(destination_id);
            upper_ = upper_bound_at(origin_id);
            back_lower_ = lower_bound_at(origin_id);
            back_start_ = upper_bound_at(destination_id);
        }
};

/// @brief A @ref ThresholdExtensionForm for additive resources: forward adds the arc's consumption,
///        backward subtracts it.
///
/// Time windows and capacities are built on it.
///
/// @tparam ResourceType The scalar resource type.
/// @tparam Base         The base to insert above, normally @c ExtensionFunction<ResourceType>.
/// @tparam ValueType    The resource's arithmetic value type.
template <typename ResourceType, typename Base,
          typename ValueType = std::decay_t<decltype(std::declval<ResourceType>().get_value())>>
class TranslationThresholdExtensionForm
    : public ThresholdExtensionForm<ResourceType, Base, ValueType> {
    protected:
        /// @brief Adds the arc's consumption.
        ///
        /// @param value The label's current value.
        /// @param arc   The arc's consumption.
        /// @return `value + arc`.
        [[nodiscard]] ValueType forward_value(ValueType value, ValueType arc) const final {
            return value + arc;
        }

        /// @brief Subtracts the arc's consumption, saturating at zero for an unsigned type.
        ///
        /// @param value The label's current bound.
        /// @param arc   The arc's consumption.
        /// @return `value - arc`, or `0` where an unsigned subtraction would underflow.
        [[nodiscard]] ValueType backward_value(ValueType value, ValueType arc) const final {
            if constexpr (std::is_signed_v<ValueType>) {
                return value - arc;
            } else {
                return value < arc ? ValueType{0} : value - arc;
            }
        }
};

}  // namespace rcspp
