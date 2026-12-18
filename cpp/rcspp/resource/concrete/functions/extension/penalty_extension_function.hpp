// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/penalized_resource.hpp"
#include "rcspp/resource/concrete/penalty_bounds.hpp"
#include "rcspp/resource/functions/directional_resource_kind.hpp"
#include "rcspp/resource/functions/extension/extension_function.hpp"

namespace rcspp {

/// @brief The default step of a @c PenaltyExtensionFunction: the value plus the arc's load, a load
///        of at least 0.
///
/// A step of one's own replaces it (the second template argument of @c PenaltyExtensionFunction):
/// a struct with a static `apply(value, load)` that returns the next value. The dominance of a
/// penalised value (@c MinMaxDominanceFunction) is sound only for a step that never decreases the
/// value and keeps the order of values (`a <= b` implies `apply(a, l) <= apply(b, l)`).
struct AddLoad {
        /// @brief The value plus @p load, or the largest value when that would overflow.
        ///
        /// @tparam V The value type.
        /// @param value The value.
        /// @param load  The arc's load.
        /// @return The next value.
        /// @throws std::invalid_argument when @p load is negative or NaN.
        template <typename V>
        [[nodiscard]] static auto apply(V value, V load) -> V {
            if (!(load >= V{})) {  // NaN fails too
                throw std::invalid_argument(
                    "PenaltyExtensionFunction: a load is negative or NaN; a penalised value adds "
                    "loads of at least 0");
            }
            if (value > std::numeric_limits<V>::max() - load) {
                return std::numeric_limits<V>::max();
            }
            return static_cast<V>(value + load);
        }
};

/// @brief The extension of a value bounded by a rule (@ref PenaltyBounds) that charges its
///        violations: moves the value by one step, then adds the rule's charges to its penalty.
///
/// Along an arc into node `j`:
/// 1. **the step:** `v' = v + load` (@ref AddLoad), then `max(lower_j, v')` when `j`'s lower side
///    waits: a sum without a waiting side, a time window's step with one;
/// 2. **the lower side**, unless it waits: `below_j(lower_j - v')` is added to the penalty;
/// 3. **the upper side:** `above_j(v' - upper_j)` with @c Charge::EachVisit; with @c Charge::Worst,
///    the growth of the largest excess, `above(v' - upper) - above(v - upper)` for the default
///    upper bound and penalty.
///
/// A charge beyond a side's limit is left to the feasibility function, given the rule's
/// @c hard_bounds(), which refuses the value. This is the only function specific to soft
/// constraints: the feasibility functions are today's, on the hard bounds, and
/// @c MinMaxDominanceFunction and @c PenaltyCostFunction are generic.
///
/// Forward only in general: the charges depend on everything before them, so the extension
/// declares no directional kind, and backward and bidirectional solves refuse it. A soft range
/// (@c PenaltyBounds::reads_backward) with the default step reads backward: it declares
/// @c DirectionalResourceKind::Accumulate, and @ref extend_back adds the load and pays the growth
/// of the suffix's own excess, `above(b' - upper) - above(b - upper)`, no shortfall; the join pays
/// the rest (@c JoinedPenaltyCostFunction).
///
/// @tparam ResourceType A resource that carries a penalty (@ref CarriesPenalty), such as a
///                      @c PenalizedResource.
/// @tparam Step         The step (see @ref AddLoad).
template <typename ResourceType, typename Step = AddLoad>
    requires CarriesPenalty<ResourceType>
class PenaltyExtensionFunction : public Clonable<PenaltyExtensionFunction<ResourceType, Step>,
                                                 ExtensionFunction<ResourceType>> {
    public:
        /// @brief The scalar type of the value.
        using ValueType = std::decay_t<decltype(std::declval<ResourceType>().get_value())>;

        /// @brief An extension that charges what @p rule says.
        ///
        /// @param rule The rule.
        /// @throws std::invalid_argument when @p rule is null.
        explicit PenaltyExtensionFunction(SharedPenaltyBounds<ValueType> rule)
            : rule_(std::move(rule)) {
            if (rule_ == nullptr) {
                throw std::invalid_argument("PenaltyExtensionFunction: the rule must not be null");
            }
            sides_ = &rule_->default_sides();
            lower_ = rule_->bounds()->default_lower();
            upper_ = rule_->bounds()->default_upper();
        }

        /// @brief @c DirectionalResourceKind::Accumulate for a soft range read with the default
        ///        step (@ref reads_backward); @c Unspecified, forward only, otherwise.
        [[nodiscard]] auto directional_resource_kind() const -> DirectionalResourceKind override {
            return reads_backward() ? DirectionalResourceKind::Accumulate
                                    : DirectionalResourceKind::Unspecified;
        }

        /// @brief Whether a backward search can read this extension: the rule reads backward
        ///        (@c PenaltyBounds::reads_backward) and the step adds the load (@ref AddLoad).
        [[nodiscard]] auto reads_backward() const -> bool {
            return std::is_same_v<Step, AddLoad> && rule_->reads_backward();
        }

        void extend(const ResourceType& resource, const ResourceType& arc_value,
                    ResourceType* extended) override {
            const ValueType value = resource.get_value();
            ValueType next = Step::apply(value, arc_value.get_value());
            double penalty = resource.penalty();
            if (sides_->below.waits()) {
                next = std::max(lower_, next);
            } else {
                penalty += sides_->below.penalty().cost(static_cast<double>(lower_) -
                                                        static_cast<double>(next));
            }
            if (rule_->charge_mode() == Charge::EachVisit) {
                penalty +=
                    sides_->above->cost(static_cast<double>(next) - static_cast<double>(upper_));
            } else {
                // The largest excess over the default upper bound grows with the value: pay the
                // growth. Per-node upper bounds are hard here (PenaltyBounds checks it).
                penalty += growth_of_excess(value, next);
            }
            extended->set_value(next, penalty);
        }

        /// @brief Going backward, for a soft range (@ref reads_backward): the suffix's total plus
        ///        the load, and its penalty plus the growth of its own excess over the upper bound.
        ///        No shortfall: the join charges it, with what the two halves' excesses owe
        ///        together. Otherwise, the forward step.
        void extend_back(const ResourceType& resource, const ResourceType& arc_value,
                         ResourceType* extended) override {
            if (!reads_backward()) {
                extend(resource, arc_value, extended);
                return;
            }
            const ValueType value = resource.get_value();
            const ValueType next = Step::apply(value, arc_value.get_value());
            extended->set_value(next, resource.penalty() + growth_of_excess(value, next));
        }

        /// @brief The rule.
        [[nodiscard]] auto rule() const -> const SharedPenaltyBounds<ValueType>& { return rule_; }

    protected:
        void preprocess(size_t /*origin_id*/, size_t destination_id) override {
            sides_ = &rule_->sides(destination_id);
            lower_ = rule_->lower(destination_id);
            upper_ = rule_->upper(destination_id);
        }

    private:
        /// @brief What the excess over the default upper bound costs more at @p next than at
        ///        @p value.
        [[nodiscard]] auto growth_of_excess(ValueType value, ValueType next) const -> double {
            const Penalty<ValueType>& above = *rule_->default_sides().above;
            const auto default_upper = static_cast<double>(rule_->bounds()->default_upper());
            return above.cost(static_cast<double>(next) - default_upper) -
                   above.cost(static_cast<double>(value) - default_upper);
        }

        SharedPenaltyBounds<ValueType> rule_;
        const PenaltySides<ValueType>* sides_ = nullptr;  ///< the destination's sides
        ValueType lower_{};                               ///< the destination's lower bound
        ValueType upper_{};                               ///< the destination's upper bound
};

}  // namespace rcspp
