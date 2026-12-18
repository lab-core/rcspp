// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include "rcspp/graph/graph.hpp"
#include "rcspp/resource/base/resource.hpp"
#include "rcspp/resource/functions/directional_resource_kind.hpp"
#include "rcspp/resource/functions/dominance/dominance_function.hpp"
#include "rcspp/resource/functions/extension/extension_function.hpp"
#include "rcspp/resource/functions/feasibility/feasibility_function.hpp"
#include "rcspp/resource/resource_traits.hpp"
#include "rcspp/validation/arc_pair_probe.hpp"
#include "rcspp/validation/model_check.hpp"
#include "rcspp/validation/threshold_probe.hpp"

namespace rcspp {

/// @brief Checks that a backward search can run on the model: every component, and the
///        composition, can be read backward, and the bounds a backward label carries match the
///        ones the forward search enforces.
///
/// A backward or bidirectional search needs it. Its problems, in order:
///  - no node carrying a resource, after which nothing else is checked;
///  - a component whose extension function declares no @c directional_resource_kind(), or whose
///    feasibility function forbids a node already in the label's memory (an ng-path) while its
///    extension does not declare @c DirectionalResourceKind::ArcEndpoints;
///  - a component that is not a @c Threshold whose feasibility function declares
///    @c JoinRule::Unspecified: its test bounds what the path has collected up to a node (a
///    per-node window, a floor, a required set), which the suffix a backward label holds cannot
///    answer;
///  - a @c Threshold component whose backward clamp or start disagrees with its feasibility
///    function, or whose backward test rejects a value a forward label can hold
///    (@ref check_threshold_clamps);
///  - only when backward labels end paths (a backward search): a @c Threshold component whose
///    backward reading at a source rejects the value a forward label starts with there
///    (@ref check_source_start);
///  - an arc with a negative consumption on a component whose backward test assumes values
///    never decrease (@ref scan_negative_loads);
///  - a composition dominance, extension or feasibility function that cannot be read backward;
///  - a cost that is not additive: a backward label reaching a source is a complete path, so its
///    cost must be what the forward search would compute; and, for a cost declared additive, one
///    whose total differs when the extension runs backward (@ref check_reversal).
///
/// @tparam ResourceType The resource type used in the graph.
template <typename ResourceType>
    requires ResourceTypeConcept<ResourceType>
class BackwardExtensionCheck final : public ModelCheck<ResourceType> {
    public:
        /// @brief A check for a search whose backward labels end paths at a source, or not.
        ///
        /// @param backward_labels_end_paths Whether a backward label reaching a source is a
        ///        complete path the search returns: true for a backward search. A bidirectional
        ///        search also finds every path through its forward half and the join, so a
        ///        backward label that cannot end at a source loses nothing there.
        explicit BackwardExtensionCheck(bool backward_labels_end_paths = true)
            : backward_labels_end_paths_(backward_labels_end_paths) {}

        /// @brief Pairs @c directional_resource_kind() from one arc's extender with the other
        ///        declarations of one node's resource, by component index, then probes the model's
        ///        functions.
        void check(const Graph<ResourceType>& graph, ModelReport* report) const override {
            const auto model = this->declarations(graph);
            // No arcs at all: nothing to read the declarations from.
            if (model.kinds.empty()) {
                return;
            }

            // Any node with a resource answers for all; finding none is a refusal.
            const auto* node = model.node;
            if (node == nullptr) {
                report->problems.emplace_back(
                    "no node carries a resource, so its backward declarations cannot be checked");
                return;
            }

            auto* problems = &report->problems;
            std::vector<std::string> extension_names;
            model.arc->extender->for_each_component([&](const auto& component) {
                extension_names.push_back(component.extension_function_name());
            });
            model.for_each_component(
                [&](const auto& component, DirectionalResourceKind kind, size_t index) {
                    const std::string extension_name = index < extension_names.size()
                                                           ? extension_names[index]
                                                           : "no extension function";
                    describe_problem(component, kind, index, extension_name, problems);
                });
            const auto needs_scan = check_threshold_clamps(graph, model.kinds, problems);
            if (backward_labels_end_paths_) {
                check_source_start(graph, model.kinds, problems);
            }
            scan_negative_loads(graph, needs_scan, problems);

            // The composition dominance function must also be readable backward.
            try {
                static_cast<void>(node->resource->back_dominates(*node->resource));
            } catch (const NoBackwardDominance& error) {
                problems->emplace_back(error.what());
            }

            // So must the composition extension and feasibility functions: probed once, before
            // any label exists, rather than failing in the backward search.
            try {
                Resource<ResourceType> probe(*node->resource);
                model.arc->extender->extend_back(*node->resource, &probe);
            } catch (const NoBackwardExtension& error) {
                problems->emplace_back(error.what());
            }
            try {
                Resource<ResourceType> probe(*node->resource);
                model.arc->extender->start_back(&probe);
            } catch (const NoBackwardExtension& error) {
                problems->emplace_back(error.what());
            }
            try {
                static_cast<void>(node->resource->is_back_feasible());
            } catch (const NoBackwardFeasibility& error) {
                problems->emplace_back(error.what());
            }

            // A backward label's cost must be the forward cost of its part of the path: the join
            // adds it to a forward label's cost, a backward label reaching a source is a complete
            // path at that cost, and the cost-bound prune counts it as part of the path's cost.
            // This holds for an additive cost, and for a cost whose halves each pay what they
            // complete and the join the rest (CostKind::Joined, CostFunction::join_cost).
            if (!node->resource->is_cost_joinable()) {
                problems->emplace_back(
                    "the model's cost function is not additive: the join adds the two halves' "
                    "costs, which is exact only when every component the cost reads has a "
                    "zero cost (TrivialCostFunction), a value cost (ValueCostFunction) under an "
                    "accumulating extension that does not clamp, or a cost the join completes "
                    "(CostKind::Joined); a threshold's backward value is a bound, not a cost, and "
                    "a clamped sum (a floor) is not a sum");
            } else {
                // Declared additive is not enough: check it by running the extension both ways.
                check_reversal(graph, problems);
            }
        }

    private:
        /// @brief Whether a backward label reaching a source is a path the search returns.
        bool backward_labels_end_paths_;

        /// @brief Records a model whose backward search does not cost a path as the forward search
        ///        does, once.
        ///
        /// A backward label reaching a source is returned as a path at its own cost, and the join
        /// and the prunes read a backward label's cost as its suffix's. So for each pair of arcs
        /// `a`, `b` (@c arc_pair_probe::for_each_arc_pair), the backward start extended back
        /// along `b` then `a` must cost what the forward start extended along `a` then `b` costs
        /// (@c arc_pair_probe::is_close). For a cost the join completes (@c CostKind::Joined), the
        /// backward label is first joined with the forward start, as at a source
        /// (@c detail::SourceJoin), and only feasible pairs whose `b` enters a sink and `a` does
        /// not are compared: a backward label starts at a sink, a forward cost elsewhere may still
        /// miss what a sink charges, the forward search never leaves a sink, and a path it refuses
        /// has no cost to match. An addition passes;
        /// a maximum (a bottleneck) passes too, as it reads the same in either order; a floor or a
        /// ceiling on an addition does not, though it may declare
        /// @c DirectionalResourceKind::Accumulate. A clamp the extension declares
        /// (@c ExtensionFunction::is_clamped) never reaches this check: the model is refused before
        /// it, as its cost is not additive. The check reads the composed cost, the quantity the
        /// search compares. The model's own arcs are a sample, not a proof.
        ///
        /// A composition that cannot extend backward is reported elsewhere; this check then skips.
        ///
        /// @param graph    The graph.
        /// @param problems Receives one line when the costs differ.
        static void check_reversal(const Graph<ResourceType>& graph,
                                   std::vector<std::string>* problems) {
            const auto* node = threshold_probe::node_with_resource(graph);
            if (node == nullptr) {
                return;
            }
            Resource<ResourceType> start(*node->resource);
            Resource<ResourceType> first(*node->resource);
            Resource<ResourceType> second(*node->resource);
            Resource<ResourceType> back_start(*node->resource);
            Resource<ResourceType> back_first(*node->resource);
            Resource<ResourceType> back_second(*node->resource);
            const auto removed = threshold_probe::index_removed_arcs(graph);
            const bool joined = !node->resource->is_cost_additive();
            try {
                arc_pair_probe::for_each_arc_pair(
                    graph,
                    removed,
                    [&](const Arc<ResourceType>& first_arc, const Arc<ResourceType>& second_arc) {
                        if (first_arc.origin->resource == nullptr ||
                            first_arc.destination->resource == nullptr ||
                            second_arc.origin->resource == nullptr ||
                            second_arc.destination->resource == nullptr) {
                            return true;
                        }
                        // A joined cost is read on paths into a sink, which the forward search
                        // never leaves: an arc paired with itself would pass one twice.
                        if (joined &&
                            (!second_arc.destination->sink || first_arc.destination->sink)) {
                            return true;
                        }
                        // Forward: from the start value along the first arc, then the second.
                        start.reset(*first_arc.origin->resource);
                        first.reset(*first_arc.destination->resource);
                        first_arc.extender->extend(start, &first);
                        second.reset(*second_arc.destination->resource);
                        second_arc.extender->extend(first, &second);
                        // Backward: from the backward start, back along the second, then the
                        // first, as a backward label starting at the second arc's destination.
                        back_start.reset(*second_arc.destination->resource);
                        second_arc.extender->start_back(&back_start);
                        back_first.reset(*second_arc.origin->resource);
                        second_arc.extender->extend_back(back_start, &back_first);
                        back_second.reset(*first_arc.origin->resource);
                        first_arc.extender->extend_back(back_first, &back_second);

                        // A cost the join completes is compared on feasible paths only: a path the
                        // forward search refuses has no cost to match (a dead machine owes
                        // infinity from the start).
                        if (joined && (!first.is_feasible() || !second.is_feasible())) {
                            return true;
                        }
                        const double forward_cost = second.get_cost();
                        double backward_cost = back_second.get_cost();
                        if (joined) {
                            // Joined with the forward start, as at a source.
                            backward_cost += start.get_cost() + start.join_cost(back_second);
                        }
                        if (arc_pair_probe::is_close(backward_cost, forward_cost)) {
                            return true;
                        }
                        problems->push_back(
                            "the model's cost is not the same read backward: along " +
                            std::to_string(first_arc.origin->id) + " -> " +
                            std::to_string(first_arc.destination->id) + ", then " +
                            std::to_string(second_arc.origin->id) + " -> " +
                            std::to_string(second_arc.destination->id) +
                            ", the forward search costs the path " + std::to_string(forward_cost) +
                            " and the backward search " + std::to_string(backward_cost) +
                            ". A backward search builds a path from its end, so every priced "
                            "extension must give the same total whichever end it starts from; a "
                            "floor or a ceiling on an addition does not. Search forward, or price "
                            "only extensions that add");
                        return false;
                    });
            } catch (const NoBackwardExtension& /*error*/) {
                // Reported by the probe of the composition extension function.
            }
        }

        using ClampProbe = threshold_probe::ClampProbe<ResourceType>;
        using NodeClamps = threshold_probe::NodeClamps;

        /// @brief Records what, if anything, is wrong with one component's backward declarations.
        template <typename ComponentResource>
        static void describe_problem(const ComponentResource& component,
                                     DirectionalResourceKind kind, size_t index,
                                     const std::string& extension_name,
                                     std::vector<std::string>* problems) {
            const std::string label = "component " + std::to_string(index);
            if (kind == DirectionalResourceKind::Unspecified) {
                problems->push_back(
                    label + ": its extension function declares no directional_resource_kind() (" +
                    extension_name + ")");
            }
            // A feasibility function that forbids a node already in the label's memory (an
            // ng-path) needs DirectionalResourceKind::ArcEndpoints, which reads the memory at the
            // arc's endpoints. Under any other kind, the memory arrives holding the node it sits
            // on, so every backward label is rejected.
            if (component.requires_arc_endpoints() &&
                kind != DirectionalResourceKind::ArcEndpoints) {
                problems->push_back(
                    label +
                    ": its feasibility function forbids each node at itself, which only reads "
                    "correctly backwards when the memory at a node excludes that node; its "
                    "extension function does not declare DirectionalResourceKind::ArcEndpoints, so "
                    "going "
                    "backward the memory arrives already holding the node it sits on and every "
                    "backward extension is rejected. Derive the extension function from "
                    "ArcEndpointsExtensionForm -- NgPathExtensionFunction is the one this library "
                    "ships, "
                    "and "
                    "presets::add_elementary_resource wires it up for an elementary path");
            }
            // A feasibility function that cannot say how two halves join has a test about what the
            // path has collected up to a node. A threshold's backward value is a limit, which the
            // clamp checks below cover; any other backward value is what the suffix collected, and
            // the forward bounds do not apply to it, so the backward search would test the wrong
            // value: lose feasible paths, or return infeasible ones.
            if (kind != DirectionalResourceKind::Unspecified &&
                kind != DirectionalResourceKind::Threshold &&
                component.join_rule() == JoinRule::Unspecified) {
                problems->push_back(
                    label +
                    ": its feasibility function's test cannot be read backward: it bounds what "
                    "the path has collected up to a node (a per-node window or cap, a minimum, a "
                    "required or non-ng forbidden set, a reachability test), and a backward label "
                    "holds what the rest of the path collects, so the backward search would lose "
                    "feasible paths or return infeasible ones; use one window [0, max] for every "
                    "node (or CapacityExtensionFunction for a per-node capacity), or solve "
                    "forward");
            }
        }

        /// @brief Records each @c Threshold component whose backward reading at a source rejects a
        ///        deadline that a forward label leaving the source meets, once per component.
        ///
        /// A forward label starts at a source with the source's own resource value, and no forward
        /// step raises it to the source's lower bound. Along each arc leaving the source, the
        /// earliest a forward label arrives is its forward step from that start (waiting at the
        /// arc's head included), and a path can be timed so tightly that the deadline there is
        /// exactly that arrival. Stepped back to the source, that deadline must be one the
        /// source's backward reading accepts: neither marked unmeetable by the step, which tests
        /// the source's lower bound, nor rejected by the source's backward test. Otherwise a
        /// backward search misses paths the forward search returns.
        ///
        /// Costs one forward and one backward step per arc leaving a source, removed ones included.
        ///
        /// @param graph    The graph.
        /// @param kinds    Each component's directional resource kind.
        /// @param problems Receives one line per offending component.
        static void check_source_start(const Graph<ResourceType>& graph,
                                       const std::vector<DirectionalResourceKind>& kinds,
                                       std::vector<std::string>* problems) {
            const auto removed = threshold_probe::index_removed_arcs(graph);
            std::vector<bool> reported(kinds.size(), false);
            std::unique_ptr<Resource<ResourceType>> start;
            for (const size_t source_id : graph.get_source_node_ids()) {
                const auto* source = graph.get_node(source_id);
                if (source == nullptr || source->resource == nullptr) {
                    continue;
                }
                std::vector<const Arc<ResourceType>*> leaving(source->out_arcs.begin(),
                                                              source->out_arcs.end());
                if (const auto it = removed.leaving.find(source_id); it != removed.leaving.end()) {
                    leaving.insert(leaving.end(), it->second.begin(), it->second.end());
                }
                for (const auto* arc : leaving) {
                    if (arc->extender == nullptr || arc->destination->resource == nullptr) {
                        continue;
                    }
                    if (start == nullptr) {
                        start = std::make_unique<Resource<ResourceType>>(*source->resource);
                    }
                    start->reset(*source->resource);
                    size_t index = 0;
                    start->for_each_component(
                        *arc->destination->resource,
                        *arc->extender,
                        [&](auto& origin, const auto& head, const auto& extender) {
                            const size_t component_index = index++;
                            using Value = std::decay_t<decltype(origin.get_value())>;
                            if constexpr (is_numerical_resource_v<Value>) {
                                if (component_index >= kinds.size() || reported[component_index] ||
                                    kinds[component_index] != DirectionalResourceKind::Threshold ||
                                    meets_departure(origin, head, extender)) {
                                    return;
                                }
                                reported[component_index] = true;
                                problems->push_back(
                                    "component " + std::to_string(component_index) +
                                    ": a forward label leaves source " + std::to_string(source_id) +
                                    " at " + std::to_string(origin.get_value().get_value()) +
                                    ", below the lower bound its backward reading enforces there, "
                                    "so a backward search misses paths the forward search returns "
                                    "(along " +
                                    std::to_string(arc->origin->id) + " -> " +
                                    std::to_string(arc->destination->id) +
                                    "); open the source's window at its start value or earlier, "
                                    "or solve forward or bidirectionally");
                            }
                        });
                }
            }
        }

        /// @brief Whether the tightest deadline a forward label leaving the source along an arc can
        ///        meet, stepped back to the source, is one the source's backward reading accepts.
        ///
        /// @param origin   The component at the source, holding the forward start value.
        /// @param head     The component at the arc's head, whose forward test the arrival must
        /// pass.
        /// @param extender The arc's extender for the component.
        /// @return @c true unless the backward reading rejects that deadline.
        template <typename OriginComponent, typename HeadComponent, typename ComponentExtender>
        [[nodiscard]] static bool meets_departure(const OriginComponent& origin,
                                                  const HeadComponent& head,
                                                  const ComponentExtender& extender) {
            using Value = std::decay_t<decltype(origin.get_value())>;
            if constexpr (is_numerical_resource_v<Value>) {
                using Scalar = std::decay_t<decltype(std::declval<Value>().get_value())>;
                // The earliest arrival at the head; an arc no forward label can take says nothing.
                HeadComponent arrival(head);
                extender.extend(origin, &arrival);
                if (!head.admits_value(arrival.get_value())) {
                    return true;
                }
                // That arrival as a deadline, stepped back to the source.
                OriginComponent deadline(origin);
                extender.extend_back(arrival, &deadline);
                const Scalar start = origin.get_value().get_value();
                const Scalar back = deadline.get_value().get_value();
                bool reached = back >= start;
                if constexpr (std::is_floating_point_v<Scalar>) {
                    constexpr Scalar kSteps = 4;
                    reached = back >= start - (kSteps * std::numeric_limits<Scalar>::epsilon() *
                                               std::max(Scalar{1}, std::abs(start)));
                }
                return reached && origin.admits_back_value(deadline.get_value());
            } else {
                return true;
            }
        }

        /// @brief Records each @c Threshold component whose clamps disagree with its feasibility
        ///        function, and says which components the negative-load scan must check.
        ///
        /// Per node, it observes the clamps (@c threshold_probe::observe_node_clamps) and checks
        /// each component against them (@ref check_component_clamps):
        ///  - the backward clamp, and at a sink the backward start, against the node's backward
        ///    and forward tests (@ref check_ceiling);
        ///  - the lowest value a forward label can hold there against the node's backward test
        ///    (@ref check_floor).
        ///
        /// The clamps and starts are observed, not declared, so the checks see what the search
        /// applies, however the extension is written. The checks share one probe per node and
        /// direction.
        ///
        /// A component needs the negative-load scan when its feasibility function declares
        /// @c requires_nondecreasing(), or when it is a @c Threshold whose backward test has a
        /// floor and whose extension applies no forward clamp (see @ref check_floor).
        ///
        /// Costs one pass over the nodes, with two probes each and a third at a sink.
        ///
        /// @param graph    The graph.
        /// @param kinds    Each component's directional resource kind.
        /// @param problems Receives one line per offending component.
        /// @return For each component, whether @ref scan_negative_loads must check its arcs.
        [[nodiscard]] static std::vector<bool> check_threshold_clamps(
            const Graph<ResourceType>& graph, const std::vector<DirectionalResourceKind>& kinds,
            std::vector<std::string>* problems) {
            const size_t count = kinds.size();
            const auto removed = threshold_probe::index_removed_arcs(graph);
            std::unique_ptr<ClampProbe> probe;
            NodeClamps clamps(count);
            ClampCheckState state(count);
            for (const size_t node_id : graph.get_node_ids()) {
                const auto* node = graph.get_node(node_id);
                if (node == nullptr || node->resource == nullptr) {
                    continue;
                }
                if (probe == nullptr) {
                    probe = std::make_unique<ClampProbe>(*node->resource);
                }
                threshold_probe::observe_node_clamps(*node, removed, kinds, probe.get(), &clamps);

                size_t index = 0;
                node->resource->for_each_component([&](const auto& component) {
                    const size_t component_index = index++;
                    if (component_index < count) {
                        check_component_clamps(component,
                                               component_index,
                                               node_id,
                                               kinds[component_index],
                                               clamps,
                                               &state,
                                               problems);
                    }
                });
            }
            return state.needs_scan;
        }

        /// @brief Records a negative consumption on any arc, removed ones included, of a component
        ///        whose backward reading assumes the value never decreases.
        ///
        /// A backward label carries only a ceiling, so a path whose value dips below the floor
        /// inside the suffix would be accepted. Reported once per component.
        ///
        /// Costs one pass over the arcs when some component needs it, reading values only.
        ///
        /// @param graph      The graph.
        /// @param needs_scan For each component, whether to check it; see
        ///                   @ref check_threshold_clamps.
        /// @param problems   Receives one line per offending component.
        static void scan_negative_loads(const Graph<ResourceType>& graph,
                                        std::vector<bool> needs_scan,
                                        std::vector<std::string>* problems) {
            if (std::ranges::find(needs_scan, true) == needs_scan.end()) {
                return;
            }
            threshold_probe::for_each_model_arc(graph, [&](const Arc<ResourceType>& arc) {
                if (arc.extender == nullptr) {
                    return;
                }
                size_t index = 0;
                arc.extender->for_each_component([&](const auto& component) {
                    const size_t component_index = index++;
                    if (component_index >= needs_scan.size() || !needs_scan[component_index]) {
                        return;
                    }
                    using Value = std::decay_t<decltype(component.get_value())>;
                    if constexpr (is_numerical_resource_v<Value>) {
                        const auto consumption =
                            static_cast<double>(component.get_value().get_value());
                        if (consumption < 0.0) {
                            needs_scan[component_index] = false;  // report once
                            problems->push_back(
                                "component " + std::to_string(component_index) + ": arc " +
                                std::to_string(arc.origin->id) + " -> " +
                                std::to_string(arc.destination->id) + " consumes " +
                                std::to_string(consumption) +
                                ", but its backward reading assumes no arc lowers the value: a "
                                "backward label carries only a ceiling, so a path dipping below "
                                "the floor would be accepted; loads must be non-negative");
                        }
                    }
                });
            });
        }

        /// @brief What the clamp checks have found so far, per component.
        struct ClampCheckState {
                explicit ClampCheckState(size_t count)
                    : needs_scan(count, false),
                      ceiling_reported(count, false),
                      floor_reported(count, false) {}

                /// Whether @ref scan_negative_loads must check the component's arcs.
                std::vector<bool> needs_scan;
                /// Whether @ref check_ceiling reported the component already.
                std::vector<bool> ceiling_reported;
                /// Whether @ref check_floor reported the component already.
                std::vector<bool> floor_reported;
        };

        /// @brief Checks one component of one node against the clamps observed there.
        ///
        /// Marks the component for the negative-load scan when its feasibility function requires
        /// non-decreasing values; for a @c Threshold, runs @ref check_ceiling where a backward
        /// step can arrive and where a backward label starts, and @ref check_floor where a
        /// forward step can arrive.
        ///
        /// @param component       The node's resource component.
        /// @param component_index The component's index.
        /// @param node_id         The node.
        /// @param kind            The component's directional resource kind.
        /// @param clamps          The clamps observed at the node.
        /// @param state           What the checks have found so far.
        /// @param problems        Receives one line per offending component.
        template <typename ComponentResource>
        static void check_component_clamps(const ComponentResource& component,
                                           size_t component_index, size_t node_id,
                                           DirectionalResourceKind kind, const NodeClamps& clamps,
                                           ClampCheckState* state,
                                           std::vector<std::string>* problems) {
            if (component.requires_nondecreasing()) {
                state->needs_scan[component_index] = true;
            }
            using Value = std::decay_t<decltype(component.get_value())>;
            if constexpr (is_numerical_resource_v<Value>) {
                if (kind != DirectionalResourceKind::Threshold) {
                    return;
                }
                if (clamps.has_leaving) {
                    check_ceiling(component,
                                  clamps.backward[component_index],
                                  clamps.forward[component_index],
                                  component_index,
                                  node_id,
                                  /*start=*/false,
                                  &state->ceiling_reported,
                                  problems);
                }
                if (clamps.has_start) {
                    check_ceiling(component,
                                  clamps.start[component_index],
                                  clamps.forward[component_index],
                                  component_index,
                                  node_id,
                                  /*start=*/true,
                                  &state->ceiling_reported,
                                  problems);
                }
                if (clamps.has_entering && check_floor(component,
                                                       clamps.forward[component_index],
                                                       clamps.backward[component_index],
                                                       component_index,
                                                       node_id,
                                                       &state->floor_reported,
                                                       problems)) {
                    state->needs_scan[component_index] = true;
                }
            }
        }

        /// @brief Records a @c Threshold component whose backward clamp at @p node_id, or whose
        ///        backward start at sink @p node_id, disagrees with that node's feasibility
        ///        function, once per component.
        ///
        /// A backward value is a deadline: the latest value at which the rest of the path is still
        /// feasible. At a node it is at most the node's ceiling, the largest value the node's
        /// forward test admits, and it is that ceiling when nothing later lowers it. So a backward
        /// step arriving at the node must clamp to that ceiling, and a backward label at a sink
        /// must start at it. Reported when the clamp or start:
        ///  - is missing although the forward test has a ceiling (it rejects a value beyond every
        ///    bound): a missing clamp admits deadlines the forward search rejects, a missing start
        ///    rejects deadlines a forward path meets;
        ///  - is rejected by the node's backward test: every backward label there is lost;
        ///  - is above the ceiling: the backward search admits deadlines the forward search
        ///    rejects (a backward test that checks only a floor, as a time window's does, cannot
        ///    catch this);
        ///  - is below the ceiling (the forward test admits @c threshold_probe::just_above it):
        ///    the backward search rejects deadlines a forward path meets.
        ///
        /// The forward test is called, not read, so it must be exact at its ceiling: one that
        /// admits values a little above it, beyond the library's tolerance, is refused. Where
        /// the forward test has no ceiling, only the backward test is called.
        ///
        /// A clamp below the lowest value a forward label can hold at the node
        /// (@c threshold_probe::lowest_forward_value) is not reported: that node cannot be
        /// reached in time whatever its ceiling, which is a property of the model, not an error.
        ///
        /// @param component        The node's resource component.
        /// @param ceiling          The clamp a backward step arriving at the node was observed to
        ///                         apply, or the start a backward label at the sink was observed
        ///                         to take; @c std::nullopt when there is none.
        /// @param forward_clamp    The clamp a forward step arriving at the node was observed to
        ///                         apply, if any.
        /// @param component_index  The component's index, for the message.
        /// @param node_id          The node, for the message.
        /// @param start            Whether @p ceiling is a sink's backward start, not a clamp.
        /// @param ceiling_reported Which components were reported already.
        /// @param problems         Receives the line, if any.
        template <typename ComponentResource>
        static void check_ceiling(const ComponentResource& component, std::optional<double> ceiling,
                                  const std::optional<double>& forward_clamp,
                                  size_t component_index, size_t node_id, bool start,
                                  std::vector<bool>* ceiling_reported,
                                  std::vector<std::string>* problems) {
            if ((*ceiling_reported)[component_index]) {
                return;
            }
            using Value = std::decay_t<decltype(component.get_value())>;
            using Scalar = std::decay_t<decltype(std::declval<Value>().get_value())>;
            const auto admits = [&component](Scalar scalar) {
                Value value;
                value.set_value(scalar);
                return component.admits_value(value);
            };
            const bool has_ceiling = !admits(
                threshold_probe::beyond_bounds(Scalar{0}, /*backward=*/true, /*second=*/false));
            const std::string subject = "component " + std::to_string(component_index) +
                                        ": its backward labels at " + (start ? "sink " : "node ") +
                                        std::to_string(node_id);
            if (!ceiling) {
                if (has_ceiling) {
                    (*ceiling_reported)[component_index] = true;
                    problems->push_back(
                        subject +
                        (start ? " start at the type default" : " are not clamped at all") +
                        ", but its feasibility function rejects values above some bound there, so "
                        "the backward search " +
                        (start ? "rejects deadlines a forward path meets; start each backward "
                                 "label at its sink's upper bound, as "
                                 "ThresholdExtensionForm::start_back "
                                 "does"
                               : "admits deadlines the forward search rejects; clamp each "
                                 "backward label to its node's upper bound, as "
                                 "ThresholdExtensionForm "
                                 "does") +
                        ", built from the feasibility function's NodeBounds");
                }
                return;
            }
            if (*ceiling < threshold_probe::lowest_forward_value(forward_clamp)) {
                return;
            }
            const auto scalar = static_cast<Scalar>(*ceiling);
            Value value;
            value.set_value(scalar);
            std::string fault;
            if (!component.admits_back_value(value)) {
                fault =
                    ", which its feasibility function rejects there, so every backward label at "
                    "that node is lost";
            } else if (!has_ceiling) {
                return;
            } else if (!admits(scalar)) {
                fault =
                    ", above the largest value its feasibility function admits there, so the "
                    "backward search admits deadlines the forward search rejects";
            } else if (const Scalar above = threshold_probe::just_above(scalar);
                       above != scalar && admits(above)) {
                fault =
                    ", below the largest value its feasibility function admits there, so the "
                    "backward search rejects deadlines a forward path meets";
            } else {
                return;
            }
            (*ceiling_reported)[component_index] = true;
            problems->push_back(subject + (start ? " start at " : " are clamped to ") +
                                std::to_string(*ceiling) + fault +
                                "; build the extension and the feasibility function from one "
                                "NodeBounds (make_node_bounds, or the feasibility function's "
                                "bounds())");
        }

        /// @brief Records a @c Threshold component whose backward test at @p node_id rejects a
        ///        value a forward label can hold there, once per component.
        ///
        /// The backward search would then reject deadlines a forward path meets. The test is
        /// asked directly, at @c threshold_probe::lowest_forward_value: a floor at or below that
        /// value is met. A node whose backward clamp is below it has an empty window, which is
        /// left alone, as @ref check_ceiling leaves it.
        ///
        /// @param component       The node's resource component.
        /// @param forward_clamp   The forward clamp observed at the node, or @c std::nullopt when
        ///                        the extension applies none.
        /// @param backward_clamp  The backward clamp observed at the node, if any.
        /// @param component_index The component's index, for the message.
        /// @param node_id         The node, for the message.
        /// @param floor_reported  Which components were reported already.
        /// @param problems        Receives the line, if any.
        /// @return Whether the component relies on the negative-load scan: its backward test has
        ///         a floor (it rejects a value below every bound) and its extension applies no
        ///         forward clamp.
        template <typename ComponentResource>
        static bool check_floor(const ComponentResource& component,
                                const std::optional<double>& forward_clamp,
                                const std::optional<double>& backward_clamp, size_t component_index,
                                size_t node_id, std::vector<bool>* floor_reported,
                                std::vector<std::string>* problems) {
            if ((*floor_reported)[component_index]) {
                return false;
            }
            using Value = std::decay_t<decltype(component.get_value())>;
            using Scalar = std::decay_t<decltype(std::declval<Value>().get_value())>;
            const auto admits = [&component](Scalar scalar) {
                Value value;
                value.set_value(scalar);
                return component.admits_back_value(value);
            };
            if (admits(threshold_probe::beyond_bounds(Scalar{0},
                                                      /*backward=*/false,
                                                      /*second=*/false))) {
                return false;  // no floor at all
            }
            const double lowest = threshold_probe::lowest_forward_value(forward_clamp);
            const bool empty_window = backward_clamp && *backward_clamp < lowest;
            if (!empty_window && !admits(static_cast<Scalar>(lowest))) {
                (*floor_reported)[component_index] = true;
                problems->push_back(
                    "component " + std::to_string(component_index) +
                    ": its feasibility function rejects a backward value of " +
                    std::to_string(lowest) + " at node " + std::to_string(node_id) +
                    ", the lowest value a forward label can hold there, so the backward search "
                    "rejects deadlines a forward path meets; build the extension and the "
                    "feasibility function from the same windows (TimeWindowExtensionFunction with "
                    "TimeWindowFeasibilityFunction), or pair CapacityExtensionFunction with "
                    "MinMaxFeasibilityFunction(0, capacity)");
                return false;
            }
            return !forward_clamp;
        }
};

}  // namespace rcspp
