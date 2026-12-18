// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <concepts>
#include <string>
#include <type_traits>
#include <utility>

#include "rcspp/resource/concrete/numerical_resource.hpp"
#include "rcspp/resource/resource_traits.hpp"

namespace rcspp {

/// @brief A numerical resource that also carries the penalties paid for it.
///
/// A soft constraint charges a penalty that depends on the value: arriving late, going over a
/// capacity, a total that ends below its minimum. A @c PenalizedResource is the numerical resource
/// @p NumericalResourceType (@c IntResource, @c RealResource, @c UIntResource), from which it
/// derives, plus the sum of the penalties paid along the path so far. Its extension function adds
/// to that sum as it extends, and its cost function returns it (@ref PenaltyCostFunction): the
/// label's cost, the sum of its components' costs (@c CompositionCostFunction), then includes the
/// penalties. The cost stays a function of the components, as the kept cost requires
/// (@c RCSPP_VERIFY_COST_CACHE).
///
/// **It is a numerical resource** (@c is_numerical_resource_v is @c true): @c get_value() is the
/// scalar value, and @c leq, @c geq and @c add compare and move the value alone. Every function
/// written for a numerical resource therefore works on it unchanged and ignores the penalty, which
/// then stays 0. A hard constraint is thus today's functions (@c TimeWindowExtensionFunction,
/// @c MinMaxFeasibilityFunction, @c ValueDominanceFunction...) on this type, backward and
/// bidirectional searches included, and turning it soft changes the functions, not the type.
///
/// **A penalty depends on everything before it**, so it is not additive: a backward label cannot
/// know the penalty its suffix will pay once joined. The cost function says so
/// (@c CostKind::Unspecified), and a backward or bidirectional solve refuses a model whose cost
/// reads it. A model with a penalty is for forward searches.
///
/// **A penalty is a cost to pay:** an extension may only add a penalty of at least 0, so that a
/// path's penalty never decreases. The graph preprocessing (@c ShortestPathReduction) and the
/// pruning bounds read the other cost components only, and are valid only then: a negative
/// penalty (a reward) can make a solve with a finite upper bound miss the best path.
///
/// **Columns.** A solution's cost (@c Solution::cost, its end label's) includes the penalties;
/// its column's (@c Column::cost, the sum of the path's arc costs) does not. In column generation,
/// where the cost component holds each arc's cost minus the duals of its rows, the column's true
/// cost is the solution's cost plus the duals of its rows: `Solution::cost + Σ duals[r.index] *
/// r.coefficient` over `column.rows`. @c SolutionPool prices and stores columns by
/// @c Column::cost, so for a penalised model its costs and reduced costs leave the penalties out.
///
/// **Arcs and nodes** give the value only, as for the numerical resource (an arc's consumption has
/// no penalty), and @c set_value(value) sets the penalty to 0. A forward path starts at the
/// source's value with no penalty.
///
/// **The tag** gives types that store the same layout with different meanings a type each: the
/// compiler then refuses a function written for one on the other, a composition keeps them in
/// separate component vectors (@c get_components<I>()), and a function can be specialised per
/// type. It costs nothing at run time.
///
/// @tparam NumericalResourceType The numerical resource it extends: @c NumericalResource<T> for an
///                               arithmetic @c T.
/// @tparam Tag                   Any type, used only to tell resource types apart; @c void by
///                               default.
template <typename NumericalResourceType, typename Tag = void>
    requires is_numerical_resource_v<NumericalResourceType>
class PenalizedResource : public NumericalResourceType {
    public:
        /// @brief The scalar type of the value.
        using ValueType = std::decay_t<decltype(std::declval<NumericalResourceType>().get_value())>;

        /// @brief The numerical resource this one extends.
        using Base = NumericalResourceType;

        /// @brief A value of 0 and no penalty.
        PenalizedResource() : Base(ValueType{}) {}

        /// @brief The value @p value and the penalty @p penalty (none by default): how an arc's
        ///        consumption and a node's value are built.
        ///
        /// @param value   The value.
        /// @param penalty The penalty paid so far.
        explicit PenalizedResource(ValueType value, double penalty = 0.0)
            : Base(value), penalty_(penalty) {}

        /// @brief Returns the penalties paid so far.
        ///
        /// @return The penalty; 0 on an arc, a node, and under functions that ignore it.
        [[nodiscard]] auto penalty() const -> double { return penalty_; }

        /// @brief Sets the value to @p value and the penalty to 0, as @c add_node, the arcs and
        ///        the functions written for a numerical resource give it.
        ///
        /// @param value The new value.
        void set_value(ValueType value) {
            Base::set_value(value);
            penalty_ = 0.0;
        }

        /// @brief Sets the value and the penalty.
        ///
        /// @param value   The new value.
        /// @param penalty The new penalty.
        void set_value(ValueType value, double penalty) {
            Base::set_value(value);
            penalty_ = penalty;
        }

        /// @brief Copies the value and the penalty of @p resource.
        ///
        /// @param resource The resource to copy from.
        void set_value(const PenalizedResource& resource) {
            Base::set_value(resource.get_value());
            penalty_ = resource.penalty_;
        }

        /// @brief Resets the value to 0 and the penalty to 0.
        void reset() {
            Base::reset();
            penalty_ = 0.0;
        }

        /// @brief Returns the value, followed by the penalty in brackets when there is one.
        ///
        /// @return For example `"3"` or `"3 [penalty 20.000000]"`.
        [[nodiscard]] auto to_string() const -> std::string {
            std::string text = Base::to_string();
            if (penalty_ != 0.0) {
                text += " [penalty " + std::to_string(penalty_) + "]";
            }
            return text;
        }

    private:
        double penalty_ = 0.0;
};

/// @brief An integer value with its penalty: a count, a total of assignments, a run length.
using PenalizedIntResource = PenalizedResource<IntResource>;
/// @brief A real value with its penalty: a time, a total duration, a total load.
using PenalizedRealResource = PenalizedResource<RealResource>;
/// @brief An unsigned value with its penalty, for forward models only (the threshold functions
///        need a signed value to be read backward).
using PenalizedUIntResource = PenalizedResource<UIntResource>;

/// @brief A @ref PenalizedResource is a numerical resource: functions that read the scalar value
///        accept it, and ignore its penalty.
///
/// @tparam NumericalResourceType The numerical resource it extends.
/// @tparam Tag                   The resource's tag.
template <typename NumericalResourceType, typename Tag>
struct is_numerical_resource<PenalizedResource<NumericalResourceType, Tag>> : std::true_type {};

/// @brief Whether @p ResourceType carries a penalty that a function can read and write: a
///        @ref PenalizedResource, or any type with the same members.
///
/// @tparam ResourceType The resource type.
template <typename ResourceType>
concept CarriesPenalty =
    requires(ResourceType resource, const ResourceType& const_resource, double penalty) {
        { const_resource.penalty() } -> std::convertible_to<double>;
        resource.set_value(const_resource.get_value(), penalty);
    };

}  // namespace rcspp
