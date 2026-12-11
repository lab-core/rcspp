// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "rcspp/resource/base/resource_prototype.hpp"
#include "rcspp/resource/base/resource_type.hpp"
#include "rcspp/resource/resource_traits.hpp"
#include "rcspp/utils/utils.hpp"

namespace rcspp {

/// @brief Concrete resource type used during label extension in the RCSPP algorithm.
///
/// `Resource` is the primary building block of a label: it holds a typed resource value
/// together with the dominance, feasibility, and cost functions required to evaluate that
/// label at a given graph node.
///
/// This class is the leaf of the `ResourcePrototype` CRTP hierarchy and adds the
/// domain-level query operations (`operator<=`, `is_lower`, `get_cost`, `is_feasible`,
/// etc.) that are called by the solver's inner loop.
///
/// @tparam ResourceType The value type stored inside this resource; must satisfy
///                      `ResourceTypeConcept`.
template <typename ResourceType>
    requires ResourceTypeConcept<ResourceType>
class Resource : public ResourcePrototype<Resource<ResourceType>, ResourceType> {
        using Prototype = ResourcePrototype<Resource, ResourceType>;

    public:
        /// @brief Default constructor.
        Resource() = default;

        /// @brief Constructs a resource with a copied value and exclusively-owned function objects.
        ///
        /// @param resource_value       Initial resource value (copied).
        /// @param dominance_function   Owned dominance function.
        /// @param feasibility_function Owned feasibility function.
        /// @param cost_function        Owned cost function.
        /// @param node_id              Associated graph node (default 0).
        Resource(const ResourceType& resource_value,
                 std::unique_ptr<DominanceFunction<ResourceType>> dominance_function,
                 std::unique_ptr<FeasibilityFunction<ResourceType>> feasibility_function,
                 std::unique_ptr<CostFunction<ResourceType>> cost_function, std::size_t node_id = 0)
            : Prototype(resource_value, std::move(dominance_function),
                        std::move(feasibility_function), std::move(cost_function), node_id) {}

        /// @brief Constructs a default-value resource with exclusively-owned function objects.
        ///
        /// @param dominance_function   Owned dominance function.
        /// @param feasibility_function Owned feasibility function.
        /// @param cost_function        Owned cost function.
        /// @param node_id              Associated graph node (default 0).
        Resource(std::unique_ptr<DominanceFunction<ResourceType>> dominance_function,
                 std::unique_ptr<FeasibilityFunction<ResourceType>> feasibility_function,
                 std::unique_ptr<CostFunction<ResourceType>> cost_function, std::size_t node_id = 0)
            : Prototype(std::move(dominance_function), std::move(feasibility_function),
                        std::move(cost_function), node_id) {}

        /// @brief Constructs a resource with a copied value and borrowed (non-owning) function
        ///        objects.
        ///
        /// @param resource_value       Initial resource value (copied).
        /// @param dominance_function   Non-owning pointer to the dominance function.
        /// @param feasibility_function Non-owning pointer to the feasibility function.
        /// @param cost_function        Non-owning pointer to the cost function.
        /// @param node_id              Associated graph node (default 0).
        Resource(const ResourceType& resource_value,
                 DominanceFunction<ResourceType>* dominance_function,
                 FeasibilityFunction<ResourceType>* feasibility_function,
                 CostFunction<ResourceType>* cost_function, std::size_t node_id = 0)
            : Prototype(resource_value, std::move(dominance_function),
                        std::move(feasibility_function), std::move(cost_function), node_id) {}

        /// @brief Constructs a default-value resource with borrowed (non-owning) function objects.
        ///
        /// @param dominance_function   Non-owning pointer to the dominance function.
        /// @param feasibility_function Non-owning pointer to the feasibility function.
        /// @param cost_function        Non-owning pointer to the cost function.
        /// @param node_id              Associated graph node (default 0).
        Resource(DominanceFunction<ResourceType>* dominance_function,
                 FeasibilityFunction<ResourceType>* feasibility_function,
                 CostFunction<ResourceType>* cost_function, std::size_t node_id = 0)
            : Prototype(std::move(dominance_function), std::move(feasibility_function),
                        std::move(cost_function), node_id) {}

        /// @brief A resource with a default value sharing @p source's function objects and the
        ///        flags it cached for them (@c ResourcePrototype::copy).
        ///
        /// @param tag    Selects this constructor.
        /// @param source The resource whose function objects are shared.
        Resource(SharedFunctionsOf tag, const Resource& source) : Prototype(tag, source) {}

        /// @brief Copy constructor.
        ///
        /// @param rhs_resource Resource to copy.
        Resource(Resource const& rhs_resource) : Prototype(rhs_resource) {}

        /// @brief Move constructor.
        ///
        /// @param rhs_resource Resource to move from.
        Resource(Resource&& rhs_resource) noexcept : Prototype(std::move(rhs_resource)) {}

        /// @brief Swaps two `Resource` objects without throwing.
        ///
        /// @param first  First resource.
        /// @param second Second resource.
        static void swap(Resource& first, Resource& second) noexcept {
            ResourcePrototype<Resource, ResourceType>::swap(first, second);
        }

        // Check dominance — passes value_ for simple types, full Resource for composition types
        /// @brief Dominance check: returns `true` if this resource dominates `rhs_resource`.
        ///
        /// A resource `a` dominates `b` (`a <= b`) when `a` is at least as good as `b` on all
        /// dimensions according to the configured `DominanceFunction`.
        ///
        /// @param rhs_resource The resource to compare against.
        /// @return `true` if this resource dominates `rhs_resource`.
        auto operator<=(const Resource& rhs_resource) const -> bool {
            return this->dominance_function_->check_dominance(this->value_, rhs_resource.value_);
        }

        /// @brief Whether this backward label's resource dominates @p rhs_resource: the backward
        ///        search's dominance test.
        ///
        /// @param rhs_resource The resource to compare against.
        /// @return `true` if this resource backward-dominates `rhs_resource`.
        [[nodiscard]] auto back_dominates(const Resource& rhs_resource) const -> bool {
            return this->dominance_function_->check_back_dominance(this->value_,
                                                                   rhs_resource.value_);
        }

        // Check distance from the resource to another
        /// @brief Whether this resource comes first, against @p rhs_resource, in the dominance
        ///        order, shifted by @p delta: the dominance function's `fast_check_dominance`.
        ///
        /// "Lower" means first in that order: the value that would dominate, which under
        /// `ValueDominanceFunction` is the smaller one. `LabelBuckets` uses it to place a value
        /// on its bucket axis. For a container the check is a size comparison, a necessary
        /// condition for dominance rather than dominance itself.
        ///
        /// @param rhs_resource The resource to compare against.
        /// @param delta        An offset (default 0): a positive one makes the check easier to
        ///                     pass, a negative one harder.
        /// @return `true` if this resource passes `fast_check_dominance` against `rhs_resource`.
        [[nodiscard]] auto is_lower(const Resource& rhs_resource, double delta = 0) const -> bool {
            return this->dominance_function_->fast_check_dominance(this->value_,
                                                                   rhs_resource.value_,
                                                                   delta);
        }

        /// @brief @c is_lower going backward: whether this resource comes first in the backward
        ///        dominance order, shifted by @p delta. For bucketed backward label containers.
        ///
        /// A threshold's backward order is reversed, so there "lower" is the larger value: a
        /// later deadline. Scalar resources only.
        ///
        /// @param rhs_resource The resource to compare against.
        /// @param delta        An offset (default 0): a positive one makes the check easier to
        ///                     pass, a negative one harder.
        /// @return `true` if this resource passes `fast_check_back_dominance` against
        ///         `rhs_resource`.
        [[nodiscard]] auto is_back_lower(const Resource& rhs_resource, double delta = 0) const
            -> bool {
            return this->dominance_function_->fast_check_back_dominance(this->value_,
                                                                        rhs_resource.value_,
                                                                        delta);
        }

        /// @brief Resets this resource to @p node_resource's state for an extension along the arc
        ///        of @p extender: as @c reset(node_resource), but keeping the value when the
        ///        extension writes it whole (@c ExtensionFunction::overwrites_value).
        ///
        /// @param node_resource The resource of the node the extension arrives at.
        /// @param extender      The extender of the arc it is extended along.
        template <typename ExtenderType>
        void reset_for_extension(const Resource& node_resource, const ExtenderType& extender) {
            if (extender.overwrites_value()) {
                this->reset_bindings(node_resource);
            } else {
                this->reset(node_resource);
            }
        }

        // Return resource cost
        /// @brief Returns the scalar cost associated with this resource's current value.
        ///
        /// @return Cost as computed by the configured `CostFunction`.
        [[nodiscard]] auto get_cost() const -> double {
            // A zero cost (CostKind::Zero, cached when bound) needs no call.
            return this->zero_cost_ ? 0.0 : this->cost_function_->get_cost(this->value_);
        }

        /// @brief Whether this component's cost is additive: the cost of a path is the sum of
        ///        the costs of its two halves, wherever it is split.
        ///
        /// A backward label's cost must be its suffix's cost, and the bidirectional join prices a
        /// joined path as the forward half's cost plus the backward half's. True for a zero cost,
        /// and for a cost equal to the value under an @c Accumulate extension, whose backward
        /// value is the suffix's share of the sum. False under @c Threshold, whose backward value
        /// is a deadline, not a cost, and under an extension that clamps the sum
        /// (@c ExtensionFunction::is_clamped, a floor say), from which an arc can add less than its
        /// share. Whether an unclamped extension really adds is not declared: @c JoinCheck tests it
        /// by running the extension.
        ///
        /// @return `true` when the join may add this component's two costs.
        [[nodiscard]] auto is_cost_additive() const -> bool {
            switch (this->cost_function_->cost_kind()) {
                case CostKind::Zero:
                    return true;
                case CostKind::Value:
                    return this->feasibility_function_->directional_resource_kind() ==
                               DirectionalResourceKind::Accumulate &&
                           !this->feasibility_function_->is_extension_clamped();
                default:
                    return false;
            }
        }

        /// @brief Whether this component's extension adds a penalty to the label's cost
        ///        (@c ExtensionFunction::adds_penalty), as recorded when the resource was added to
        ///        a graph.
        ///
        /// @return @c true for a penalising component.
        [[nodiscard]] auto adds_penalty() const -> bool {
            return this->feasibility_function_->extension_adds_penalty();
        }

        /// @brief What this resource's cost function computes.
        ///
        /// Read by @c JoinCheck: an accumulating component whose cost is its value must have an
        /// extension that adds.
        ///
        /// @return See @c CostFunction::cost_kind.
        [[nodiscard]] auto cost_kind() const -> CostKind {
            return this->cost_function_->cost_kind();
        }

        /// @brief What this component's dominance says of its cost: an @c eps such that
        ///        `*this <= other` implies `get_cost() <= other.get_cost() + eps`; empty when
        ///        nothing is known.
        ///
        /// 0 for a zero cost (@c CostKind::Zero), whatever the dominance; for a cost that is the
        /// value (@c CostKind::Value), the dominance function's
        /// @c DominanceFunction::value_order_tolerance; nothing otherwise. A composition's cost
        /// function reads it to infer the composition's cost order
        /// (@c CostFunction::component_wise_cost_order_tolerance). Named apart from the
        /// composition's @c cost_order_tolerance, which a label container reads: a label of one
        /// resource type has no promise.
        ///
        /// @return The tolerance, or @c std::nullopt.
        [[nodiscard]] auto component_cost_order_tolerance() const -> std::optional<double> {
            return cost_order_tolerance_from(this->dominance_function_->value_order_tolerance());
        }

        /// @brief The same for @ref back_dominates: an @c eps such that
        ///        `back_dominates(other)` implies `get_cost() <= other.get_cost() + eps`.
        ///
        /// @return The tolerance, or @c std::nullopt.
        [[nodiscard]] auto back_component_cost_order_tolerance() const -> std::optional<double> {
            return cost_order_tolerance_from(
                this->dominance_function_->back_value_order_tolerance());
        }

        // Return true if the resource is feasible
        /// @brief Returns `true` if this resource satisfies all forward-direction feasibility
        ///        constraints.
        ///
        /// @return `true` when the resource is feasible in the forward direction.
        [[nodiscard]] auto is_feasible() const -> bool {
            // A function that declares every value feasible (cached when bound) needs no call.
            return this->always_feasible_ || this->feasibility_function_->is_feasible(this->value_);
        }

        /// @brief Returns `true` if this resource satisfies all backward-direction feasibility
        ///        constraints.
        ///
        /// @return `true` when the resource is feasible in the backward direction.
        [[nodiscard]] auto is_back_feasible() const -> bool {
            return this->always_feasible_ ||
                   this->feasibility_function_->is_back_feasible(this->value_);
        }

        /// @brief Whether this forward resource and @p back_resource, meeting at the same node, fit
        ///        together, by the feasibility function's join rule.
        ///
        /// The join asks it once per pair it considers.
        ///
        /// @param back_resource The backward resource to attempt joining with.
        /// @return `true` when the two labels are compatible for joining.
        /// @throws std::runtime_error If the feasibility function declares no rule.
        /// @throws std::logic_error   If the rule is @c ValueOrder and the resource has no scalar
        ///                            value.
        [[nodiscard]] auto can_be_joined(const Resource& back_resource) const -> bool {
            switch (this->join_rule_) {
                case JoinRule::AlwaysTrue:
                    return true;
                case JoinRule::ValueOrder:
                    // Compare values (`forward <= backward`), not via the dominance function.
                    if constexpr (is_numerical_resource_v<ResourceType>) {
                        return this->value_.leq(back_resource.value_);
                    } else {
                        // JoinCheck refuses this model before a solve, so none gets here.
                        throw std::logic_error(
                            "JoinRule::ValueOrder compares two scalar values, and this "
                            "resource has none; its feasibility function must declare "
                            "JoinRule::Custom");
                    }
                case JoinRule::Custom:
                    return this->feasibility_function_->can_be_joined(this->value_,
                                                                      back_resource.value_);
                default:
                    throw std::runtime_error("FeasibilityFunction::join_rule() not declared");
            }
        }

        /// @brief Whether this resource's feasibility test works backward only under an
        ///        @c ArcEndpoints extension.
        ///
        /// See @c FeasibilityFunction::requires_arc_endpoints. Queried once per solve by the model
        /// checks, so it is not cached.
        ///
        /// @return @c true when only an @c ArcEndpoints extension can supply this component's
        /// memory.
        [[nodiscard]] auto requires_arc_endpoints() const -> bool {
            return this->feasibility_function_->requires_arc_endpoints();
        }

        /// @brief The join rule this resource uses, cached from its feasibility function.
        ///
        /// @c JoinCheck reads it to refuse @c Unspecified, naming the component.
        ///
        /// @return The declared @ref JoinRule.
        [[nodiscard]] auto join_rule() const -> JoinRule { return this->join_rule_; }

        /// @brief The class name of this resource's feasibility function, for the model checks'
        ///        messages.
        ///
        /// @return Its demangled dynamic type, without the `rcspp::` qualifiers, or
        ///         `"no feasibility function"` when none is bound.
        [[nodiscard]] auto feasibility_function_name() const -> std::string {
            return this->feasibility_function_ != nullptr
                       ? short_type_name(*this->feasibility_function_)
                       : "no feasibility function";
        }

        /// @brief Whether this resource's join test needs a running sum that no arc lowers.
        ///
        /// The model checks then scan every arc for a negative consumption, and check that the
        /// extension adds.
        ///
        /// @return See @c FeasibilityFunction::requires_nondecreasing.
        [[nodiscard]] auto requires_nondecreasing() const -> bool {
            return this->feasibility_function_->requires_nondecreasing();
        }

        /// @brief Whether this node's forward test accepts @p value.
        ///
        /// Lets the model checks ask the test about chosen values (one above every bound,
        /// each clamp and start, the value just above it) without building a label.
        ///
        /// @param value A forward value.
        /// @return See @c FeasibilityFunction::is_feasible.
        [[nodiscard]] auto admits_value(const ResourceType& value) const -> bool {
            return this->feasibility_function_->is_feasible(value);
        }

        /// @brief Whether this node's backward test accepts @p value.
        ///
        /// Lets the model checks ask the test about chosen values (a clamp, a value below
        /// every bound) without building a label.
        ///
        /// @param value A backward value.
        /// @return See @c FeasibilityFunction::is_back_feasible.
        [[nodiscard]] auto admits_back_value(const ResourceType& value) const -> bool {
            return this->feasibility_function_->is_back_feasible(value);
        }

        /// @brief Returns `true` if the destination node is reachable from this resource's state.
        ///
        /// Delegates to the feasibility function's reachability check, which may use ng-route
        /// or other neighbourhood information.
        ///
        /// @param destination_node_id Identifier of the node whose reachability is queried.
        /// @return `true` when the destination node can still be reached.
        [[nodiscard]] auto is_reachable(size_t destination_node_id) const -> bool {
            return this->feasibility_function_->is_reachable(*this, destination_node_id);
        }

    private:
        /// @brief The cost order a component gets from its dominance's @p value_tolerance: 0 for
        ///        a zero cost, @p value_tolerance for a cost that is the value, nothing otherwise.
        [[nodiscard]] auto cost_order_tolerance_from(std::optional<double> value_tolerance) const
            -> std::optional<double> {
            switch (this->cost_function_->cost_kind()) {
                case CostKind::Zero:
                    return 0.0;
                case CostKind::Value:
                    return value_tolerance;
                default:
                    return std::nullopt;
            }
        }
};
}  // namespace rcspp
