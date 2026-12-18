// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <type_traits>
#include <vector>

#include "rcspp/graph/graph.hpp"
#include "rcspp/resource/base/resource.hpp"
#include "rcspp/resource/functions/cost/cost_function.hpp"
#include "rcspp/resource/functions/directional_resource_kind.hpp"
#include "rcspp/resource/functions/extension/extension_function.hpp"
#include "rcspp/resource/functions/feasibility/feasibility_function.hpp"
#include "rcspp/resource/resource_traits.hpp"
#include "rcspp/validation/arc_pair_probe.hpp"
#include "rcspp/validation/model_check.hpp"
#include "rcspp/validation/threshold_probe.hpp"

namespace rcspp {

/// @brief Checks that the join of a bidirectional search can splice a forward and a backward
///        half into one path: every component declares how to join them, and the halves it adds
///        are sums.
///
/// A bidirectional search needs it, after @c BackwardExtensionCheck. Its problems, in order:
///  - a component whose feasibility function declares no @c join_rule(), or a join rule that does
///    not fit the component (@c JoinRule::ValueOrder on a non-scalar, or under an accumulation);
///  - an accumulating component whose two halves the join adds although its extension is not a
///    sum, or whose backward labels do not start at the type default (@ref check_accumulations);
///  - a composition feasibility function with no join test, probed only when this check found
///    nothing else, since an undeclared join rule would make the probe throw for that;
///  - for a cost the join completes (@c CostKind::Joined), a path into a sink whose two halves,
///    joined, do not cost what the forward search pays for it (@ref check_joined_costs), probed
///    only when nothing else was found.
///
/// It reports nothing for a model with no node resource: @c BackwardExtensionCheck refuses that.
///
/// @tparam ResourceType The resource type used in the graph.
template <typename ResourceType>
    requires ResourceTypeConcept<ResourceType>
class JoinCheck final : public ModelCheck<ResourceType> {
    public:
        /// @brief Pairs @c directional_resource_kind() from one arc's extender with @c join_rule()
        ///        and the other declarations of one node's resource, by component index, then
        ///        checks the accumulations and probes the composition's join test.
        void check(const Graph<ResourceType>& graph, ModelReport* report) const override {
            const auto model = this->declarations(graph);
            const auto* node = model.node;
            if (model.kinds.empty() || node == nullptr) {
                return;
            }

            auto* problems = &report->problems;
            const size_t reported_before = problems->size();
            model.for_each_component(
                [&](const auto& component, DirectionalResourceKind kind, size_t index) {
                    describe_problem(component, kind, index, problems);
                });
            check_accumulations(graph, *node->resource, model.kinds, problems);

            // The composition feasibility function needs a join test too. Probed only when this
            // check found nothing else: a component without a join rule would make it throw.
            if (problems->size() == reported_before) {
                try {
                    static_cast<void>(node->resource->can_be_joined(*node->resource));
                } catch (const NoBackwardFeasibility& error) {
                    problems->emplace_back(error.what());
                }
            }
            if (problems->size() == reported_before && !node->resource->is_cost_additive()) {
                check_joined_costs(graph, *node->resource, problems);
            }
        }

    private:
        using RemovedArcs = threshold_probe::RemovedArcs<ResourceType>;

        /// @brief Records what, if anything, is wrong with one component's join declarations.
        template <typename ComponentResource>
        static void describe_problem(const ComponentResource& component,
                                     DirectionalResourceKind kind, size_t index,
                                     std::vector<std::string>* problems) {
            using ComponentValue = std::decay_t<decltype(component.get_value())>;
            const auto rule = component.join_rule();
            const std::string label = "component " + std::to_string(index);

            if (rule == JoinRule::Unspecified) {
                problems->push_back(label + ": its feasibility function declares no join_rule() (" +
                                    component.feasibility_function_name() + ")");
            }
            if constexpr (!is_numerical_resource_v<ComponentValue>) {
                if (rule == JoinRule::ValueOrder) {
                    problems->push_back(label +
                                        ": its feasibility function declares "
                                        "JoinRule::ValueOrder, which compares two scalar "
                                        "values, on a resource that has none; declare "
                                        "JoinRule::Custom with a body of its own");
                }
            }
            // ValueOrder reads the backward value as a bound; under an accumulation it is a
            // consumption, so the join would accept infeasible splices.
            if (kind == DirectionalResourceKind::Accumulate && rule == JoinRule::ValueOrder) {
                problems->push_back(
                    label +
                    ": its extension accumulates but its feasibility function declares "
                    "JoinRule::ValueOrder, which compares a prefix value against a suffix "
                    "value rather than against a bound; use a Threshold extension (e.g. "
                    "CapacityExtensionFunction) or declare JoinRule::Custom with a body that adds "
                    "the two halves");
            }
        }

        /// @brief Records each accumulating component whose two halves the join adds although its
        ///        extension is not a sum, once per component.
        ///
        /// A component's halves are added where its cost is its value (see @c is_cost_additive), or
        /// where its feasibility function reads the backward value as a running total
        /// (@c requires_nondecreasing, as @c MinMaxFeasibilityFunction does under an accumulation:
        /// its join tests `forward + backward`). That is exact only if a path's value is the sum
        /// of one amount per arc, which @c DirectionalResourceKind::Accumulate does not promise: a
        /// bottleneck, the largest load seen, extends backward the same way, but does not add.
        ///
        /// Checked by running the extension, as the clamps are (@ref check_sums), and by checking
        /// that such a component's backward labels start where the forward ones do
        /// (@ref check_accumulation_starts).
        ///
        /// @param graph    The graph.
        /// @param any      Any node's resource, to read the declarations from and copy probes of.
        /// @param kinds    Each component's directional resource kind.
        /// @param problems Receives one line per offending component.
        static void check_accumulations(const Graph<ResourceType>& graph,
                                        const Resource<ResourceType>& any,
                                        const std::vector<DirectionalResourceKind>& kinds,
                                        std::vector<std::string>* problems) {
            std::vector<bool> halves_added(kinds.size(), false);
            size_t index = 0;
            any.for_each_component([&](const auto& component) {
                const size_t component_index = index++;
                using Value = std::decay_t<decltype(component.get_value())>;
                if constexpr (is_numerical_resource_v<Value>) {
                    if (component_index < kinds.size() &&
                        kinds[component_index] == DirectionalResourceKind::Accumulate) {
                        halves_added[component_index] = component.cost_kind() == CostKind::Value ||
                                                        component.requires_nondecreasing();
                    }
                }
            });
            if (std::ranges::find(halves_added, true) == halves_added.end()) {
                return;
            }
            const auto removed = threshold_probe::index_removed_arcs(graph);
            check_sums(graph, any, removed, &halves_added, problems);
            check_accumulation_starts(graph, any, removed, halves_added, problems);
        }

        /// @brief The sum check of @ref check_accumulations: from the type default, two steps
        ///        must give the sum of the two single steps.
        ///
        /// For each pair of arcs `a`, `b` of the model (@c arc_pair_probe::for_each_arc_pair: every
        /// arc first and second), `extend(extend(0, a), b)` must be `extend(0, a) + extend(0, b)`,
        /// exactly for an integral value and to a relative 1e-9 for floating point
        /// (@c arc_pair_probe::is_close). Each step starts from a cleared output, as a label's
        /// does, since an extension may write nothing. The model's own arcs are a sample, not a
        /// proof: a step that adds on these arcs' values but not on others still passes.
        ///
        /// Costs two passes over the arcs, with three steps per pair.
        ///
        /// @param graph    The graph.
        /// @param any      Any node's resource.
        /// @param removed  The removed arcs, for a node whose live arcs are all gone.
        /// @param checked  Which components to check; one is cleared once reported.
        /// @param problems Receives one line per offending component.
        static void check_sums(const Graph<ResourceType>& graph, const Resource<ResourceType>& any,
                               const RemovedArcs& removed, std::vector<bool>* checked,
                               std::vector<std::string>* problems) {
            Resource<ResourceType> start(any);
            start.reset(any);
            Resource<ResourceType> first(any);
            Resource<ResourceType> second(any);
            Resource<ResourceType> direct(any);
            const auto step = [&](Resource<ResourceType>* output,
                                  const Resource<ResourceType>& input,
                                  const Arc<ResourceType>& arc) {
                output->reset(any);
                size_t index = 0;
                output->for_each_component(input,
                                           *arc.extender,
                                           [&](auto& out, const auto& in, const auto& extender) {
                                               if ((*checked)[index++]) {
                                                   extender.extend(in, &out);
                                               }
                                           });
            };
            arc_pair_probe::for_each_arc_pair(
                graph,
                removed,
                [&](const Arc<ResourceType>& arc, const Arc<ResourceType>& then) {
                    step(&first, start, arc);
                    step(&second, first, then);
                    step(&direct, start, then);
                    size_t index = 0;
                    second.for_each_component(
                        first,
                        direct,
                        [&](const auto& both, const auto& one, const auto& other) {
                            const size_t component_index = index++;
                            using Value = std::decay_t<decltype(both.get_value())>;
                            if constexpr (is_numerical_resource_v<Value>) {
                                if (!(*checked)[component_index]) {
                                    return;
                                }
                                const auto two_steps = both.get_value().get_value();
                                const auto first_step = one.get_value().get_value();
                                const auto second_step = other.get_value().get_value();
                                if (arc_pair_probe::is_close(two_steps, first_step + second_step)) {
                                    return;
                                }
                                (*checked)[component_index] = false;  // report once
                                problems->push_back(
                                    "component " + std::to_string(component_index) +
                                    ": its extension declares DirectionalResourceKind::Accumulate, "
                                    "but "
                                    "along " +
                                    std::to_string(arc.origin->id) + " -> " +
                                    std::to_string(arc.destination->id) + " -> " +
                                    std::to_string(then.destination->id) +
                                    " it is not a sum: the two steps give " +
                                    std::to_string(two_steps) + ", the single steps " +
                                    std::to_string(first_step) + " and " +
                                    std::to_string(second_step) +
                                    "; its cost, or its feasibility function's join test, adds the "
                                    "two "
                                    "halves, which is exact only for a sum: write the step as an "
                                    "addition, or give the component a zero cost "
                                    "(TrivialCostFunction) "
                                    "and a join test that does not add");
                            }
                        });
                    // Go on while a component is still to check.
                    return std::ranges::find(*checked, true) != checked->end();
                });
        }

        /// @brief The join's cost check: for a cost the join completes (@c CostKind::Joined), the
        ///        two halves of a path into a sink, joined, must cost what the forward search pays
        ///        for the path.
        ///
        /// For each pair of consecutive arcs `u -> v`, `v -> t` of the model whose second enters a
        /// sink `t` (@c arc_pair_probe::for_each_arc_pair), a forward label from `u`'s start value
        /// extended along the first meets at `v` a backward label started at `t` and extended back
        /// along the second. When the forward search accepts the path and the join the pair, the
        /// forward half's cost, plus the backward half's, plus their join cost, must be the forward
        /// label's cost at `t` (@c arc_pair_probe::is_close). A cost that charges at the join what
        /// a sink charges, as a soft range's minimum, then tells a sink where it does not apply.
        /// Paths into other nodes are not compared: a forward cost there may still miss what a
        /// sink charges. The model's own arcs are a sample, not a proof.
        ///
        /// Costs two passes over the arcs, with three steps and one join per pair into a sink.
        ///
        /// @param graph    The graph.
        /// @param any      Any node's resource.
        /// @param problems Receives the first mismatch found.
        static void check_joined_costs(const Graph<ResourceType>& graph,
                                       const Resource<ResourceType>& any,
                                       std::vector<std::string>* problems) {
            Resource<ResourceType> start(any);
            Resource<ResourceType> first(any);
            Resource<ResourceType> second(any);
            Resource<ResourceType> back_start(any);
            Resource<ResourceType> back_first(any);
            const auto removed = threshold_probe::index_removed_arcs(graph);
            try {
                arc_pair_probe::for_each_arc_pair(
                    graph,
                    removed,
                    [&](const Arc<ResourceType>& first_arc, const Arc<ResourceType>& second_arc) {
                        if (first_arc.destination != second_arc.origin ||
                            !second_arc.destination->sink ||
                            first_arc.origin->resource == nullptr ||
                            first_arc.destination->resource == nullptr ||
                            second_arc.destination->resource == nullptr) {
                            return true;
                        }
                        // Forward: from the start value along the first arc, then the second.
                        start.reset(*first_arc.origin->resource);
                        first.reset(*first_arc.destination->resource);
                        first_arc.extender->extend(start, &first);
                        second.reset(*second_arc.destination->resource);
                        second_arc.extender->extend(first, &second);
                        const double forward_cost = second.get_cost();
                        // A path the forward search refuses has no cost to match.
                        if (!first.is_feasible() || !second.is_feasible() ||
                            !std::isfinite(forward_cost)) {
                            return true;
                        }
                        // Backward: from the sink's start, back along the second arc.
                        back_start.reset(*second_arc.destination->resource);
                        second_arc.extender->start_back(&back_start);
                        back_first.reset(*second_arc.origin->resource);
                        second_arc.extender->extend_back(back_start, &back_first);
                        if (!back_first.is_feasible() || !first.can_be_joined(back_first)) {
                            return true;
                        }
                        const double forward_half = first.get_cost();
                        const double backward_half = back_first.get_cost();
                        const double join_cost = first.join_cost(back_first);
                        const double joined_cost = forward_half + backward_half + join_cost;
                        if (arc_pair_probe::is_close(joined_cost, forward_cost)) {
                            return true;
                        }
                        problems->push_back(
                            "the join does not cost what the forward search does: along " +
                            std::to_string(first_arc.origin->id) + " -> " +
                            std::to_string(first_arc.destination->id) + " -> " +
                            std::to_string(second_arc.destination->id) +
                            " (a sink), the forward search costs the path " +
                            std::to_string(forward_cost) + "; joined at " +
                            std::to_string(first_arc.destination->id) +
                            ", the forward half costs " + std::to_string(forward_half) +
                            ", the backward half " + std::to_string(backward_half) +
                            " and the join " + std::to_string(join_cost) + ", " +
                            std::to_string(joined_cost) +
                            " in all. A cost the join completes (CostKind::Joined) must charge at "
                            "the join what a path owes beyond its two halves; a soft range's "
                            "minimum, for one, is charged there as at a sink, so it must apply at "
                            "every sink and nowhere else (add_penalized_range_resource's min_at)");
                        return false;
                    });
            } catch (const NoBackwardExtension& /*error*/) {
                // Reported by BackwardExtensionCheck.
            } catch (const NoBackwardFeasibility& /*error*/) {
                // Reported by the probe of the composition's join test.
            }
        }

        /// @brief The start check of @ref check_accumulations: at each sink, a checked component
        ///        must leave the backward start at the type default, where the forward search
        ///        starts, or the join counts the start on top of the path's own sum.
        ///
        /// Read through an arc entering the sink, as a backward search starts at a sink
        /// (@c threshold_probe::observe_start).
        ///
        /// @param graph    The graph.
        /// @param any      Any node's resource.
        /// @param removed  The removed arcs, for a node whose live arcs are all gone.
        /// @param checked  Which components to check.
        /// @param problems Receives one line per offending component.
        static void check_accumulation_starts(const Graph<ResourceType>& graph,
                                              const Resource<ResourceType>& any,
                                              const RemovedArcs& removed,
                                              const std::vector<bool>& checked,
                                              std::vector<std::string>* problems) {
            std::vector<bool> reported(checked.size(), false);
            Resource<ResourceType> scratch(any);
            for (const size_t sink_id : graph.get_sink_node_ids()) {
                const auto* sink = graph.get_node(sink_id);
                if (sink == nullptr) {
                    continue;
                }
                const auto* entering =
                    threshold_probe::arc_to_probe(sink->in_arcs, removed.entering, sink_id);
                if (entering == nullptr) {
                    continue;
                }
                size_t index = 0;
                scratch.for_each_component(
                    *entering->extender,
                    [&](auto& component, const auto& extender) {
                        const size_t component_index = index++;
                        if (component_index >= checked.size() || !checked[component_index] ||
                            reported[component_index]) {
                            return;
                        }
                        if (const auto start =
                                threshold_probe::observe_start(*extender, &component)) {
                            reported[component_index] = true;
                            problems->push_back(
                                "component " + std::to_string(component_index) +
                                ": its extension declares DirectionalResourceKind::Accumulate, but "
                                "starts "
                                "its backward labels at sink " +
                                std::to_string(sink_id) + " at " + std::to_string(*start) +
                                ", not at the type default the forward search starts from, so "
                                "the join counts the start on top of the path's own sum; leave "
                                "start_back to its default");
                        }
                    });
            }
        }
};

}  // namespace rcspp
