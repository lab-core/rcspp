// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <limits>
#include <memory>
#include <mutex>  // NOLINT
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "rcspp/algorithm/make_algorithm.hpp"
#include "rcspp/algorithm/solution.hpp"
#include "rcspp/algorithm/strategies.hpp"
#include "rcspp/graph/graph.hpp"
#include "rcspp/preprocessor/connectivity_matrix.hpp"
#include "rcspp/preprocessor/feasibility_preprocessor.hpp"
#include "rcspp/preprocessor/shortest_path_connectivity_sort.hpp"
#include "rcspp/preprocessor/shortest_path_preprocessor.hpp"
#include "rcspp/resource/composition/functions/cost/component_cost_function.hpp"
#include "rcspp/resource/composition/resource_composition_factory.hpp"
#include "rcspp/resource/composition/resource_type_composition.hpp"
#include "rcspp/resource/concrete/numerical_resource.hpp"
#include "rcspp/resource/resource_traits.hpp"
#include "rcspp/utils/utils.hpp"
#include "rcspp/validation/pre_solve_plan.hpp"

namespace rcspp {

template <typename... ResourceTypes>
    requires(ResourceTypeConcept<ResourceTypes> && ...)
class ResourceGraph : public Graph<ResourceTypeComposition<ResourceTypes...>> {
        using ResourceCompositionType = ResourceTypeComposition<ResourceTypes...>;

    public:
        ResourceGraph(
            std::unique_ptr<ExtensionFunction<ResourceCompositionType>> extension_function,
            std::unique_ptr<FeasibilityFunction<ResourceCompositionType>> feasibility_function,
            std::unique_ptr<CostFunction<ResourceCompositionType>> cost_function,
            std::unique_ptr<DominanceFunction<ResourceCompositionType>> dominance_function)
            : resource_factory_(ResourceCompositionFactory<ResourceTypes...>(
                  std::move(extension_function), std::move(feasibility_function),
                  std::move(cost_function), std::move(dominance_function))),
              connectivity_matrix_(this) {}

        ResourceGraph()
            : resource_factory_(ResourceCompositionFactory<ResourceTypes...>(
                  std::make_unique<CompositionExtensionFunction<ResourceTypes...>>(),
                  std::make_unique<CompositionFeasibilityFunction<ResourceTypes...>>(),
                  std::make_unique<ComponentCostFunction<0, ResourceTypes...>>(0),
                  std::make_unique<CompositionDominanceFunction<ResourceTypes...>>())),
              connectivity_matrix_(this) {}

        ResourceGraph(const ResourceGraph&) = delete;
        ResourceGraph& operator=(const ResourceGraph&) = delete;
        ResourceGraph(ResourceGraph&&) = delete;
        ResourceGraph& operator=(ResourceGraph&&) = delete;

        virtual ~ResourceGraph() = default;

        /// @brief Adds a resource: its extension, feasibility, cost and dominance functions.
        ///
        /// Backward coherence is not checked here, since forward-only models need not satisfy
        /// it; the model checks validate it before a backward or bidirectional solve, and callers
        /// may assert @c declares_directional_resource_kind_v themselves.
        ///
        /// An extension that adds a penalty (@c ExtensionFunction::adds_penalty) needs a
        /// whole-label extension that passes it on (@c ExtensionFunction::handles_penalties, as
        /// @c CompositionExtensionFunction does).
        ///
        /// @tparam ResourceType The component's resource type.
        /// @param extension_function   How an arc modifies the resource.
        /// @param feasibility_function Whether a value is within bounds.
        /// @param cost_function        The resource's contribution to the objective.
        /// @param dominance_function   Whether one value makes another redundant.
        /// @throws std::invalid_argument when the extension adds a penalty that the graph's
        ///         whole-label extension does not handle.
        template <typename ResourceType>
        void add_resource(std::unique_ptr<ExtensionFunction<ResourceType>> extension_function,
                          std::unique_ptr<FeasibilityFunction<ResourceType>> feasibility_function,
                          std::unique_ptr<CostFunction<ResourceType>> cost_function,
                          std::unique_ptr<DominanceFunction<ResourceType>> dominance_function) {
            constexpr size_t kResourceTypeIndex =
                component_type_index_v<ResourceType, ResourceTypes...>;
            using ResourceFactoryType = ResourceFactory<ResourceType>;

            require_penalties_handled(*extension_function);
            pass_directional_resource_kind(*extension_function,
                                           feasibility_function.get(),
                                           dominance_function.get());

            resource_factory_.template add_resource_factory<kResourceTypeIndex, ResourceType>(
                std::make_unique<ResourceFactoryType>(std::move(extension_function),
                                                      std::move(feasibility_function),
                                                      std::move(cost_function),
                                                      std::move(dominance_function)));
        }

        Node<ResourceCompositionType>& add_node(size_t node_id, bool source = false,
                                                bool sink = false) override {
            auto& node = Graph<ResourceCompositionType>::add_node(node_id, source, sink);
            node.resource = resource_factory_.create_resource(node.id);

            return node;
        }

        template <typename ResourceType>
        void add_resource(
            std::unique_ptr<ExtensionFunction<ResourceType>> extension_function,
            std::unique_ptr<FeasibilityFunction<ResourceType>> feasibility_function,
            std::unique_ptr<CostFunction<ResourceType>> cost_function,
            std::unique_ptr<DominanceFunction<ResourceType>> dominance_function,
            component_initializer_type_tuple_t<ResourceType> default_resource_initializer) {
            constexpr size_t kResourceTypeIndex =
                component_type_index_v<ResourceType, ResourceTypes...>;
            using ResourceFactoryType = ResourceFactory<ResourceType>;
            auto create_prototype = []<typename... Args>(Args&&... args) {
                return ResourceType(std::forward<Args>(args)...);
            };  // NOLINT
            ResourceType resource_base_prototype =
                std::apply(create_prototype, default_resource_initializer);

            require_penalties_handled(*extension_function);
            pass_directional_resource_kind(*extension_function,
                                           feasibility_function.get(),
                                           dominance_function.get());

            resource_factory_.template add_resource_factory<kResourceTypeIndex, ResourceType>(
                std::make_unique<ResourceFactoryType>(std::move(extension_function),
                                                      std::move(feasibility_function),
                                                      std::move(cost_function),
                                                      std::move(dominance_function),
                                                      resource_base_prototype));
        }

        /// @brief Adds a node whose per-node resource is built from explicit initial values.
        ///
        /// The values seed the node resource's value slots (read by @c BellmanFordAlgorithm
        /// during preprocessing); they are not a label's starting state.
        ///
        /// @param node_id              Identifier of the node to add.
        /// @param resource_initializer Per-type vectors of component initialiser tuples.
        /// @param source               Whether the node is a source.
        /// @param sink                 Whether the node is a sink.
        /// @return Reference to the newly added node.
        Node<ResourceCompositionType>& add_node(
            size_t node_id,
            const std::tuple<std::vector<component_initializer_type_tuple_t<ResourceTypes>>...>&
                resource_initializer,
            bool source = false, bool sink = false) {
            auto& node = Graph<ResourceCompositionType>::add_node(node_id, source, sink);
            node.resource = resource_factory_.create_resource(node.id, resource_initializer);
            return node;
        }

        template <typename... ResourceInitTypes>
        Node<ResourceCompositionType>& add_node(
            size_t node_id,
            const std::tuple<component_initializer_type_tuple_t<ResourceInitTypes>...>&
                resource_init_values,
            bool source = false, bool sink = false) {
            std::tuple<std::vector<component_initializer_type_tuple_t<ResourceTypes>>...>
                resource_initializer;
            auto apply_indices = [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                (([&] {
                     using InitType = std::tuple_element_t<Is, std::tuple<ResourceInitTypes...>>;
                     constexpr size_t kResourceTypeIndex =
                         component_type_index_v<InitType, ResourceTypes...>;
                     auto& res_vec = std::get<kResourceTypeIndex>(resource_initializer);
                     const auto& res_cons = std::get<Is>(resource_init_values);
                     res_vec.push_back(res_cons);
                 }()),
                 ...);
            };  // NOLINT
            apply_indices(std::make_index_sequence<sizeof...(ResourceInitTypes)>{});
            return add_node(node_id, resource_initializer, source, sink);
        }

        Arc<ResourceCompositionType>& add_arc(
            const std::tuple<std::vector<component_initializer_type_tuple_t<ResourceTypes>>...>&
                resource_consumption,
            size_t origin_node_id, size_t destination_node_id, double cost = 0.0,
            std::vector<Row> rows = {}) {
            auto& arc = Graph<ResourceCompositionType>::add_arc(origin_node_id,
                                                                destination_node_id,
                                                                cost,
                                                                rows);

            auto extender = resource_factory_.create_extender(resource_consumption, arc);
            arc.extender = std::move(extender);
            return arc;
        }

        template <typename... ExtenderResourceTypes>
        Arc<ResourceCompositionType>& add_arc(
            const std::tuple<component_initializer_type_tuple_t<ExtenderResourceTypes>...>&
                extender_resource_consumption,
            size_t origin_node_id, size_t destination_node_id, double cost = 0.0,
            std::vector<Row> rows = {}) {
            // build the full resource consumption tuple from the extender resource consumption
            std::tuple<std::vector<component_initializer_type_tuple_t<ResourceTypes>>...>
                resource_consumption;
            auto apply_indices = [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                (([&] {
                     using ExtenderType =
                         std::tuple_element_t<Is, std::tuple<ExtenderResourceTypes...>>;
                     constexpr size_t kResourceTypeIndex =
                         component_type_index_v<ExtenderType, ResourceTypes...>;
                     auto& res_vec = std::get<kResourceTypeIndex>(resource_consumption);
                     const auto& res_cons = std::get<Is>(extender_resource_consumption);
                     res_vec.push_back(res_cons);  // push a single resource consumption
                 }()),
                 ...);
            };  // NOLINT
            apply_indices(std::make_index_sequence<sizeof...(ExtenderResourceTypes)>{});

            return add_arc(resource_consumption, origin_node_id, destination_node_id, cost, rows);
        }

        ResourceCompositionFactory<ResourceTypes...>& get_resource_factory() {
            return resource_factory_;
        }

        /// @brief Return a deep copy of this ResourceGraph with stable arc IDs.
        ///
        /// Clones the resource factory (so the new graph has independent resource
        /// prototypes and extension functions), then delegates topology copying to
        /// Graph::clone_topology_into(), which:
        ///  - creates nodes via ResourceGraph::add_node() (initialises resources from
        ///    the cloned factory) and overrides with clones of the original resources;
        ///  - copies arcs at their exact IDs using add_arc_at, then clones extenders.
        ///
        /// @param include_rows       Copy arc rows (set false for topology-only clones).
        /// @param clone_removed_arcs Also clone removed arcs (re-removed in the clone).
        [[nodiscard]] std::unique_ptr<ResourceGraph<ResourceTypes...>> clone(
            bool include_rows = true, bool clone_removed_arcs = false) const {
            auto factory_clone = resource_factory_.clone_factory();
            // Use raw new: clone() is a ResourceGraph member and can access the private
            // constructor; std::make_unique cannot (it's an external template).
            auto new_rg = std::unique_ptr<ResourceGraph<ResourceTypes...>>(
                new ResourceGraph<ResourceTypes...>(std::move(*factory_clone)));
            Graph<ResourceCompositionType>::clone_topology_into(*new_rg,
                                                                include_rows,
                                                                clone_removed_arcs);
            return new_rg;
        }

        void update_arc(
            Arc<ResourceCompositionType>* arc,
            const std::tuple<std::vector<component_initializer_type_tuple_t<ResourceTypes>>...>&
                resource_consumption,
            std::optional<double> cost = std::nullopt) {
            resource_factory_.update_extender(arc->extender.get(), resource_consumption);

            if (cost.has_value()) {
                arc->cost = cost.value();
            }
        }

        template <typename ResourceType>
        void update_arc(
            Arc<ResourceCompositionType>* arc, std::size_t resource_index,
            const component_initializer_type_tuple_t<ResourceType>& single_resource_consumption,
            std::optional<double> cost = std::nullopt) {
            constexpr size_t kResourceTypeIndex =
                component_type_index_v<ResourceType, ResourceTypes...>;

            resource_factory_
                .template update_extender<component_initializer_type_tuple_t<ResourceType>,
                                          kResourceTypeIndex>(arc->extender.get(),
                                                              resource_index,
                                                              single_resource_consumption);

            if (cost.has_value()) {
                arc->cost = cost.value();
            }
        }

        // sort nodes by connectivity, break cycles on cost
        template <template <typename, typename...> class SortType = ShortestPathConnectivitySort,
                  typename CostResourceType = RealResource>
            requires is_numerical_resource_v<CostResourceType>
        void sort_nodes_by_connectivity(std::optional<size_t> cost_index = std::nullopt) {
            SortType<CostResourceType, ResourceTypes...> sort(this,
                                                              &connectivity_matrix_,
                                                              cost_index);
        }

        /// @brief Builds the algorithm that searches for @p Strategy in `params.direction`, on this
        ///        graph's resources.
        ///
        /// @tparam Strategy             The strategy, e.g. @c strategy::Simple (see
        ///                              @c rcspp::strategy), or a strategy you write yourself.
        /// @tparam LabelContainerType   The per-node label container.
        /// @tparam CostResourceType     The cost resource type; here it only sets the default of
        ///                              @p CriticalResourceType.
        /// @tparam CriticalResourceType The resource type whose value decides where a bidirectional
        ///                              search's two halves stop (its half-way point); defaults to
        ///                              @p CostResourceType.
        /// @param params The algorithm's params, including the search direction.
        /// @return The algorithm, behind its base class.
        /// @throws std::invalid_argument when @p Strategy cannot search in the direction the params
        ///         ask for, or a backward or bidirectional search is asked for with a container
        ///         that cannot compare backward (no with_direction of its own).
        template <typename Strategy = strategy::Simple,
                  typename LabelContainerType = LabelList<ResourceCompositionType>,
                  typename CostResourceType = RealResource,
                  typename CriticalResourceType = CostResourceType>
        std::unique_ptr<Algorithm<ResourceCompositionType, LabelContainerType>> create_algorithm(
            AlgorithmParams<LabelContainerType> params = AlgorithmParams<LabelContainerType>()) {
            return detail::make_algorithm<Strategy,
                                          ResourceCompositionType,
                                          LabelContainerType,
                                          CriticalResourceType>(&resource_factory_,
                                                                std::move(params));
        }

        /// @brief Builds a @p Strategy algorithm and solves the graph with it.
        ///
        /// The search runs in `params.direction`. A backward or bidirectional search first runs
        /// the model checks (see @ref check_model).
        ///
        /// @tparam Strategy             The strategy, e.g. @c strategy::Simple.
        /// @tparam LabelContainerType   The per-node label container.
        /// @tparam CostResourceType     The numerical resource type holding the cost slot.
        /// @tparam CriticalResourceType The resource type whose value decides where a bidirectional
        ///                              search's two halves stop (its half-way point); defaults to
        ///                              @p CostResourceType.
        /// @param upper_bound Cost upper bound; solutions above it are discarded.
        /// @param params      The algorithm's parameters, including the search direction.
        /// @param preprocess  Whether to reduce the graph before solving.
        /// @param cost_index  Index of the cost component to use.
        /// @return The solutions found and the search's status; empty if the graph has no source
        ///         or no sink, or another solve is running.
        /// @throws std::invalid_argument when @p Strategy cannot search in `params.direction`, or
        ///         that direction is backward or bidirectional and @p LabelContainerType has no
        ///         form that compares backward (no with_direction of its own).
        /// @throws ModelRefused when the model checks find a problem; the graph is left unchanged.
        template <typename Strategy = strategy::Simple,
                  typename LabelContainerType = LabelList<ResourceCompositionType>,
                  typename CostResourceType = RealResource,
                  typename CriticalResourceType = CostResourceType>
            requires is_numerical_resource_v<CostResourceType>
        SolveResult solve(
            double upper_bound = std::numeric_limits<double>::infinity(),
            AlgorithmParams<LabelContainerType> params = AlgorithmParams<LabelContainerType>(),
            bool preprocess = true, size_t cost_index = 0) {
            auto algorithm = create_algorithm<Strategy,
                                              LabelContainerType,
                                              CostResourceType,
                                              CriticalResourceType>(std::move(params));
            return solve<Algorithm<ResourceCompositionType, LabelContainerType>, CostResourceType>(
                algorithm.get(),
                upper_bound,
                preprocess,
                cost_index);
        }

        /// @brief The solve above, with no cost upper bound.
        template <typename Strategy = strategy::Simple,
                  typename LabelContainerType = LabelList<ResourceCompositionType>,
                  typename CostResourceType = RealResource,
                  typename CriticalResourceType = CostResourceType>
            requires is_numerical_resource_v<CostResourceType>
        SolveResult solve(AlgorithmParams<LabelContainerType> params, bool preprocess = true,
                          size_t cost_index = 0) {
            return solve<Strategy, LabelContainerType, CostResourceType, CriticalResourceType>(
                std::numeric_limits<double>::infinity(),
                std::move(params),
                preprocess,
                cost_index);
        }

        /// @brief Solve using base algorithm parameters (without explicit container type).
        ///
        /// Convenience overload that wraps @p base_params in a default-constructed
        /// AlgorithmParams so callers only need to set the base fields (e.g. memory
        /// limits, stop conditions) without knowing the internal ResourceCompositionType.
        ///
        /// @param base_params    Base algorithm parameters (memory limits, stop conditions...).
        /// @param upper_bound    Cost upper bound; solutions above this are discarded.
        /// @param preprocess     Whether to run preprocessing before solving.
        /// @param cost_index     Index of the cost component to use.
        template <typename Strategy = strategy::Simple,
                  typename LabelContainerType = LabelList<ResourceCompositionType>,
                  typename CostResourceType = RealResource,
                  typename CriticalResourceType = CostResourceType>
            requires is_numerical_resource_v<CostResourceType>
        SolveResult solve(AlgorithmBaseParams base_params,
                          double upper_bound = std::numeric_limits<double>::infinity(),
                          bool preprocess = true, size_t cost_index = 0) {
            return solve<Strategy, LabelContainerType, CostResourceType, CriticalResourceType>(
                upper_bound,
                AlgorithmParams<LabelContainerType>(std::move(base_params)),
                preprocess,
                cost_index);
        }

        /// @brief Solves the graph with @p algorithm, which may have solved before.
        ///
        /// An algorithm kept across solves (@c create_algorithm, with @c release_after_solve
        /// false) reuses its labels: the way to solve one pricing problem again and again.
        ///
        /// @param algorithm   The algorithm, built for this graph's resources.
        /// @param upper_bound Cost upper bound; solutions above it are discarded.
        /// @param preprocess  Whether to reduce the graph before solving.
        /// @param cost_index  Index of the cost component to use.
        /// @param limits      This solve's limits, in place of the algorithm's params
        ///                    (@c timeout_s, @c max_solutions).
        /// @return The solutions found and the search's status; empty if the graph has no source
        ///         or no sink, or another solve is running.
        /// @throws ModelRefused when the model checks find a problem; the graph is left unchanged.
        template <typename AlgorithmType, typename CostResourceType = RealResource>
            requires is_numerical_resource_v<CostResourceType>
        SolveResult solve(  // NOLINT(readability-function-cognitive-complexity)
            AlgorithmType* algorithm, double upper_bound = std::numeric_limits<double>::infinity(),
            bool preprocess = true, size_t cost_index = 0, const SolveLimitParams& limits = {}) {
            if (this->get_source_node_ids().empty() || this->get_sink_node_ids().empty()) {
                LOG_WARN("ResourceGraph::solve: No source or sink nodes defined in the graph.");
                return {};
            }

            // try to acquire the mutex without blocking
            std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
            if (!lock.owns_lock()) {
                LOG_WARN(
                    "ResourceGraph::solve: Cannot lock the mutex. Concurrent solves are not "
                    "allowed.");
                return {};
            }

            // Checks first, then (with preprocess) the reductions. PreSolvePlan inspects every
            // stage before running any, and undoes the ones that ran however the solve ends. After
            // an exception the graph stays marked modified, so the next solve preprocesses it
            // afresh.
            PreSolvePlan<ResourceCompositionType> stages(algorithm->direction());
            if (preprocess) {
                add_reductions<CostResourceType>(&stages, upper_bound, cost_index);
            }
            SolveContext context{.upper_bound = upper_bound};
            stages.enforce(*this, context);
            stages.run(*this, context);

            // if not sorted, use default sort (by id)
            if (!this->are_nodes_sorted()) {
                this->sort_nodes();
            }

            // ensure CSR is up-to-date (preprocessing may have removed arcs after sort)
            // Also ensure that the arcs are sorted, use default sort (by id)
            this->build_csr();

            // solve the rcspp
            SolveResult result = algorithm->solve(this, upper_bound, limits);

            // restore the removed arcs for the next resolution
            stages.undo();
            if (preprocess) {
                this->mark_unmodified();  // mark as unmodified after restoring arcs
            }

            return result;
        }

        void remove_infeasible_arcs() {
            FeasibilityPreprocessor<ResourceCompositionType> feasibility_preprocessor(
                &resource_factory_,
                this);
            feasibility_preprocessor.preprocess();
        }

        /// @brief Runs the model checks a search in @p direction needs, without solving.
        ///
        /// A forward search needs none. A backward search needs the model's backward semantics
        /// (@c BackwardExtensionCheck); a bidirectional one also needs its join
        /// (@c JoinCheck). The checks read the whole model, arcs that preprocessing removed
        /// included.
        ///
        /// @param direction The search's direction.
        /// @return One line per problem; empty when the model is ready for that search.
        [[nodiscard]] ModelReport check_model(SearchDirection direction) const {
            SolveContext context;
            PreSolvePlan<ResourceCompositionType>(direction).inspect(*this, context);
            return std::move(context.report);
        }

        /// @brief Whether @p destination_node_id is reachable from @p origin_node_id.
        ///
        /// Recomputes the connectivity matrix when the graph has changed since it was last
        /// computed. It leaves the modified flag alone: a solve reads it to decide whether to run
        /// the feasibility reduction.
        bool is_connected(size_t origin_node_id, size_t destination_node_id) {
            if (connectivity_modification_count_ != this->get_modification_count()) {
                connectivity_matrix_.compute_bitmatrix();
                connectivity_modification_count_ = this->get_modification_count();
            }

            return connectivity_matrix_.is_connected(origin_node_id, destination_node_id);
        }

        // Constrained to RealResource on purpose. The body computes the reduced cost as a
        // double (LP duals are inherently fractional) and feeds it to
        // update_arc<CostResourceType>(...), which forwards into a tuple whose element
        // type is CostResourceType::ValueType. For an integral cost (e.g. IntResource) the
        // double -> int conversion would silently truncate, dropping fractional reduced
        // costs and -- critically for column generation -- collapsing reduced costs in
        // (-1, 0) to 0, hiding improving columns from pricing. For UIntResource the
        // negative-to-unsigned conversion is implementation-defined and usually wraps to
        // huge positive numbers, which is even worse. If integer-cost reduced-cost
        // updates ever become a real use case, add a separate function with an explicit
        // scaling/rounding policy rather than relaxing this constraint.
        template <typename CostResourceType = RealResource>
            requires std::is_same_v<CostResourceType, RealResource>
        void update_reduced_costs(const std::vector<double>& duals, size_t cost_index = 0) {
            // Bounds-check cost_index once, up front. Without this, an out-of-range
            // cost_index would throw std::out_of_range from inside the factory's
            // get_component<I>(index).at() call on the first arc processed, leaving
            // the graph in an inconsistent state (some arcs updated, others not).
            const auto cost_len =
                resource_factory_.template get_num_resource_type<CostResourceType>();
            if (cost_index >= cost_len) {
                LOG_WARN("ResourceGraph::update_reduced_costs: cost_index ",
                         cost_index,
                         " is out of bounds for the cost resource (",
                         cost_len,
                         " component(s)). No arcs updated.");
                return;
            }

            this->for_each_arc([&](auto& arc) {
                double reduced_cost = arc.cost;
                for (const auto& row : arc.rows) {
                    if (row.index >= duals.size()) {
                        throw std::out_of_range(
                            "ResourceGraph::update_reduced_costs: dual index " +
                            std::to_string(row.index) +
                            " is out of range (duals.size()=" + std::to_string(duals.size()) + ")");
                    }
                    reduced_cost -= row.coefficient * duals[row.index];
                }
                update_arc<CostResourceType>(&arc, cost_index, reduced_cost);
            });
        }

    private:
        /// @brief Construct directly from a pre-built factory (used by clone()).
        explicit ResourceGraph(ResourceCompositionFactory<ResourceTypes...>&& factory)
            : resource_factory_(std::move(factory)), connectivity_matrix_(this) {}

        /// @brief Tells a resource's dominance and feasibility functions how its extension function
        ///        extends backwards, and the feasibility function whether it clamps or adds a
        ///        penalty.
        ///
        /// The extension's directional resource kind decides how the other functions read the
        /// resource backward: the dominance function reverses where @ref reverses_back_dominance
        /// says (a threshold: a larger limit is better), and the feasibility function records the
        /// kind to pick its join test. Set on the prototypes, so every per-node clone inherits
        /// both.
        ///
        /// @param extension_function   The resource's extension function.
        /// @param feasibility_function Receives the kind, whether the extension clamps, and
        ///                             whether it adds a penalty.
        /// @param dominance_function   Receives whether the backward order reverses.
        template <typename ResourceType>
        static void pass_directional_resource_kind(
            const ExtensionFunction<ResourceType>& extension_function,
            FeasibilityFunction<ResourceType>* feasibility_function,
            DominanceFunction<ResourceType>* dominance_function) {
            const DirectionalResourceKind kind = extension_function.directional_resource_kind();
            dominance_function->set_back_dominance_reversed(reverses_back_dominance(kind));
            feasibility_function->set_directional_resource_kind(kind);
            feasibility_function->set_extension_clamped(extension_function.is_clamped());
            feasibility_function->set_extension_adds_penalty(extension_function.adds_penalty());
        }

        /// @brief Refuses an extension that adds a penalty (@c ExtensionFunction::adds_penalty)
        ///        when the graph's whole-label extension does not pass the penalties on
        ///        (@c ExtensionFunction::handles_penalties): they would be dropped silently.
        ///
        /// @param extension_function The component's extension function.
        /// @throws std::invalid_argument in that case.
        template <typename ResourceType>
        void require_penalties_handled(
            const ExtensionFunction<ResourceType>& extension_function) const {
            if (extension_function.adds_penalty() &&
                !resource_factory_.extension_handles_penalties()) {
                throw std::invalid_argument(
                    "ResourceGraph::add_resource: the extension function " +
                    short_type_name(extension_function) +
                    " adds a penalty to the cost (ExtensionFunction::adds_penalty), but the "
                    "graph's whole-label extension function " +
                    resource_factory_.extension_function_name() +
                    " does not declare that it passes penalties on "
                    "(ExtensionFunction::handles_penalties), so they would be dropped; use "
                    "CompositionExtensionFunction, or add them in yours (Extender::"
                    "extend_with_penalty, Resource::add_penalty) and declare it");
            }
        }

        /// @brief The feasibility preprocessor as a solve runs it: its removals are kept for good,
        ///        and the connectivity matrix is brought up to date after them.
        ///
        /// Nothing to undo: an arc that no feasible extension uses never becomes usable.
        class FeasibilityReduction final : public FeasibilityPreprocessor<ResourceCompositionType> {
            public:
                explicit FeasibilityReduction(ResourceGraph* graph)
                    : FeasibilityPreprocessor<ResourceCompositionType>(&graph->resource_factory_,
                                                                       graph),
                      graph_(graph) {}

                void run(Graph<ResourceCompositionType>& graph, SolveContext& context) override {
                    FeasibilityPreprocessor<ResourceCompositionType>::run(graph, context);
                    graph_->connectivity_matrix_.compute_bitmatrix();
                    graph_->connectivity_modification_count_ = graph_->get_modification_count();
                }

                void undo() noexcept override {}

            private:
                ResourceGraph* graph_;
        };

        /// @brief The shortest-path preprocessor of the graph's resources.
        template <typename CostResourceType>
        using ShortestPathBase = ShortestPathPreprocessor<CostResourceType, ResourceTypes...>;

        /// @brief The shortest-path preprocessor as a solve runs it: the nodes are sorted by
        ///        connectivity first if they are not sorted yet; its removals are undone after the
        ///        search.
        ///
        /// @tparam CostResourceType The numerical resource type holding the cost slot.
        template <typename CostResourceType>
        class ShortestPathReduction final : public ShortestPathBase<CostResourceType> {
            public:
                ShortestPathReduction(ResourceGraph* graph, double upper_bound, size_t cost_index)
                    : ShortestPathBase<CostResourceType>(graph, upper_bound, cost_index),
                      graph_(graph),
                      cost_index_(cost_index) {}

                void run(Graph<ResourceCompositionType>& graph, SolveContext& context) override {
                    // Sort on cost slot cost_index, which the preprocessor and the search read,
                    // not on arc.cost: the two differ once update_reduced_costs has rewritten
                    // that slot.
                    if (!graph_->are_nodes_sorted()) {
                        graph_->template sort_nodes_by_connectivity<ShortestPathConnectivitySort,
                                                                    CostResourceType>(cost_index_);
                    }
                    ShortestPathBase<CostResourceType>::run(graph, context);
                }

            private:
                ResourceGraph* graph_;
                size_t cost_index_;
        };

        /// @brief Adds to @p stages the reductions a solve that may reduce the graph runs: the
        ///        feasibility reduction when the graph was modified, and the shortest-path
        ///        reduction when the cost slot exists.
        ///
        /// @tparam CostResourceType The numerical resource type holding the cost slot.
        /// @param stages      The solve's stages.
        /// @param upper_bound The solve's cost upper bound.
        /// @param cost_index  The cost slot, within @p CostResourceType's components.
        template <typename CostResourceType>
        void add_reductions(PreSolvePlan<ResourceCompositionType>* stages, double upper_bound,
                            size_t cost_index) {
            if (this->is_modified()) {
                stages->add(std::make_unique<FeasibilityReduction>(this));
            }
            // shortest-path preprocessing requires a numerical cost resource in the pack.
            // Use ComponentTypeIndex<...>::value rather than the _v alias: the _v alias is
            // a constrained variable template that is undeclared when the type isn't in the
            // pack, which would make this condition ill-formed (even inside if constexpr).
            if constexpr (is_numerical_resource_v<CostResourceType> &&
                          ComponentTypeIndex<CostResourceType, ResourceTypes...>::value != -1) {
                const size_t slots =
                    resource_factory_.template get_num_resource_type<CostResourceType>();
                if (cost_index < slots) {
                    stages->add(
                        std::make_unique<ShortestPathReduction<CostResourceType>>(this,
                                                                                  upper_bound,
                                                                                  cost_index));
                } else if (cost_index > 0) {
                    LOG_WARN(
                        "ResourceGraph::solve: cost_index is out of bounds for the number of "
                        "extender components of the cost resource. ",
                        cost_index,
                        " for a length of ",
                        slots);
                }
            }
        }

        ResourceCompositionFactory<ResourceTypes...> resource_factory_;
        ConnectivityMatrix<ResourceCompositionType> connectivity_matrix_;
        /// @brief The graph's modification count when the connectivity matrix was computed;
        ///        none yet, at first.
        size_t connectivity_modification_count_ = std::numeric_limits<size_t>::max();
        std::mutex mutex_;
};
}  // namespace rcspp
