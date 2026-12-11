// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "rcspp/algorithm/algorithm_params.hpp"
#include "rcspp/algorithm/arc_mask.hpp"
#include "rcspp/algorithm/dominance_mask.hpp"
#include "rcspp/algorithm/labelling/completion_bound.hpp"
#include "rcspp/algorithm/labelling/parts/admission/admission.hpp"
#include "rcspp/algorithm/labelling/parts/extension_outcome.hpp"
#include "rcspp/algorithm/limits.hpp"
#include "rcspp/algorithm/proof_record.hpp"
#include "rcspp/algorithm/search_direction.hpp"
#include "rcspp/algorithm/solution.hpp"
#include "rcspp/algorithm/solve_result.hpp"
#include "rcspp/graph/graph.hpp"
#include "rcspp/label/label_list.hpp"
#include "rcspp/label/label_pool.hpp"
#include "rcspp/resource/composition/composition.hpp"
#include "rcspp/resource/concrete/numerical_resource.hpp"
#include "rcspp/utils/memory.hpp"
#include "rcspp/utils/timer.hpp"
#include "rcspp/utils/utils.hpp"
#include "rcspp/validation/pre_solve_plan.hpp"

namespace rcspp {

template <typename ResourceType>
using LabelIterator = std::list<Label<ResourceType>*>::iterator;

namespace detail {

/// @brief The number of components of each resource type of @p graph's resources, read off any
///        node's resource; empty for a resource that is not a composition, or a graph without
///        one. Two graphs with the same shape can share pooled labels (@c LabelPool::recycle).
template <typename ResourceType>
[[nodiscard]] std::vector<size_t> resource_shape(const Graph<ResourceType>& graph) {
    std::vector<size_t> shape;
    const auto read = [&graph, &shape](size_t node_id) {
        const auto* node = graph.get_node(node_id);
        if (node == nullptr || node->resource == nullptr) {
            return false;
        }
        if constexpr (IsComposition<Resource<ResourceType>>) {
            std::apply(
                [&shape](const auto&... components) { (shape.push_back(components.size()), ...); },
                std::as_const(*node->resource).get_components());
        }
        return true;
    };
    // A source first: every solve reads the shape, and listing the node ids sorts them all.
    for (const size_t node_id : graph.get_source_node_ids()) {
        if (read(node_id)) {
            return shape;
        }
    }
    for (const size_t node_id : graph.get_node_ids()) {
        if (read(node_id)) {
            break;
        }
    }
    return shape;
}

template <typename ResourceType>
struct SearchContext;
template <typename ResourceType>
class HalfWay;
enum class Role : std::uint8_t;

}  // namespace detail

template <typename ResourceType, typename LabelContainerType = LabelList<ResourceType>>
    requires ResourceTypeConcept<ResourceType>
class Algorithm {
    public:
        Algorithm(ResourceFactory<ResourceType>* resource_factory,
                  AlgorithmParams<LabelContainerType> params)
            : label_pool_(std::make_unique<LabelFactory<ResourceType>>(resource_factory)),
              graph_(nullptr),
              params_(std::move(params)) {
            params_.check();
        }

        virtual ~Algorithm() = default;

        /// @brief True if the last @ref solve proved its result optimal. It is the same value as
        ///        @c SolveResult::proven.
        ///
        /// A solve is proven when it ended with status @c AlgorithmStatus::Complete and used
        /// nothing that can hide a path (an arc mask, an admission rule that is not exact, memory
        /// pressure, a tabu arc, ...; see @c ProofLoss). It is false before the first solve.
        ///
        /// The answer is saved when the solve ends. It cannot be worked out later: with
        /// @c release_after_solve (the default), the label queues are emptied, and
        /// @ref number_of_waiting_labels then answers 0 even after a timeout.
        ///
        /// A heuristic is proven only when it ran out of paths to try. For @c strategy::Greedy,
        /// this means it tried every path. For the tabu searches, it means they ran out of paths
        /// before any arc was made tabu, since a tabu arc loses the proof
        /// (@c ProofLoss::HeuristicDriver). @c DiversificationSearch always answers false.
        ///
        /// @return true if the last solve's result is a proof, false otherwise.
        [[nodiscard]] virtual bool is_optimal() const { return last_solve_proven_; }

        /// @brief Searches @p graph and returns the paths found that cost less than
        ///        @p cost_upper_bound, cheapest first, with the reason the search ended.
        ///
        /// A solve goes through these steps:
        /// 1. It checks that the algorithm supports the direction, and runs the model checks the
        ///    direction needs.
        /// 2. It resets the algorithm (@ref initialize) and creates the start labels
        ///    (@ref initialize_labels).
        /// 3. It makes runs (@ref main_loop) while labels are waiting and no limit is reached
        ///    (@ref should_stop). After each run, it records the paths of the labels left at
        ///    the end nodes (@ref record_remaining_solutions), then asks @ref prepare_next_run
        ///    whether to run again. For most searches a run is one phase; a search with a driver
        ///    asks its driver. With @c max_iterations 0, it makes no run, unless a driver counts
        ///    the runs (@ref max_iterations_counts_runs).
        /// 4. It puts back the labels still stored aside (@ref prepare_next_phase), so that they
        ///    count as waiting. It then sets the status (@ref AlgorithmStatus) and whether the
        ///    result is a proof (@c SolveResult::proven).
        /// 5. It releases the label memory, unless @c release_after_solve is false and the pool
        ///    holds no more than @c max_retained_labels.
        ///
        /// Each solve starts afresh. The labels an earlier solve kept are handed out again, reset
        /// first, so that a solve finds what a new algorithm would.
        ///
        /// @param graph            The graph; it must not change during the solve.
        /// @param cost_upper_bound Only paths cheaper than this are returned; +infinity for no
        ///                         bound.
        /// @param limits           This solve's limits, in place of the params' (@c timeout_s,
        ///                         @c max_solutions); a limit left empty is the params'.
        /// @return The paths, each once, at most @c max_solutions (this solve's), cheapest
        ///         first; and the status.
        /// @throws std::invalid_argument when the algorithm does not support the direction.
        /// @throws ModelRefused when the model checks of a backward or bidirectional search
        ///         fail.
        virtual SolveResult solve(const Graph<ResourceType>* graph, double cost_upper_bound,
                                  const SolveLimitParams& limits = {}) {
            require_supported_direction();
            // The checks this direction needs, whoever calls: ResourceGraph::solve ran them
            // already, before preprocessing, but a direct call or an algorithm running another
            // inside it did not.
            SolveContext context{.upper_bound = cost_upper_bound};
            PreSolvePlan<ResourceType>(direction()).enforce(*graph, context);

            // initialization
            Timer timer(true);
            timed_out_ = false;
            max_solutions_ = limits.max_solutions.value_or(params_.max_solutions);
            timeout_s_ = limits.timeout_s.value_or(params_.timeout_s);
            last_solve_proven_ = false;
            solve_timer_ = &timer;
            memory_limit_.resolve(params_.max_memory_gb,
                                  params_.limit_to_available_ram,
                                  params_.limit_to_total_ram,
                                  params_.memory_limit_fraction,
                                  params_.memory_pressure_fraction,
                                  params_.memory_check_interval);
            initialize(graph, cost_upper_bound);

            // initialize labels
            this->initialize_labels();

            // A run takes at most max_iterations steps, so with 0 a run would take none: no run
            // is made. Unless max_iterations counts the runs (a driver's), which then decides.
            const bool no_run = params_.max_iterations == 0 && !max_iterations_counts_runs();
            size_t number_of_runs = 0;
            while (!no_run && !should_stop() && number_of_waiting_labels() > 0) {
                // main labeling loop
                main_loop();

                // record the paths the run left at the end nodes
                record_remaining_solutions();

                // the next phase, or a driver's next run (if any)
                if (!prepare_next_run(++number_of_runs)) {
                    break;
                }
            }

            solve_timer_ = nullptr;

            if (LOG_DEBUG_ACTIVE()) {
                LOG_DEBUG("Total number of extended labels: ", number_of_extended_labels_, "\n");
                print_labels();
            }

            // recover solutions
            std::vector<Solution> solutions;
            solutions.reserve(solutions_.size());
            for (auto&& solution : solutions_) {
                solutions.push_back(std::move(solution));
            }

            // Put back the labels stored aside (the per-node quota, memory pressure) before the
            // status is read: they were never extended, so a run that used up its phases with
            // labels stored aside is Truncated, not Complete, whether or not the labels are
            // released below.
            prepare_next_phase();

            // sort solutions
            std::ranges::sort(solutions,
                              [](const Solution& a, const Solution& b) { return a.cost < b.cost; });

            LOG_DEBUG("Number of solutions before resize: ", solutions.size(), '\n');
            LOG_DEBUG("Min cost=",
                      solutions.empty() ? cost_upper_bound : solutions.front().cost,
                      "\n");
            LOG_DEBUG("Total time=", timer.elapsed_seconds(), " sec.\n");

            // resize solutions if needed
            if (solutions.size() > max_solutions_) {
                solutions.resize(max_solutions_);
            }

            // Determine the exit status. "All labels processed" (number_of_waiting_labels() == 0)
            // means the search finished, so it takes precedence over the early-stop reasons
            // below: a timeout / interrupt / memory flag must NOT downgrade a finished run. This
            // matters because is_interrupted() and memory_limit_.is_exceeded() are re-evaluated
            // here — the external stop callback may have flipped, or RSS may exceed the limit
            // because of the retained solutions — even though the loop actually exited by
            // exhausting all labels. The remaining branches describe why the search stopped
            // *early* (labels still remain). A search that abandoned labels it will never extend
            // (has_abandoned_labels()) did not process every label, even with an empty queue.
            AlgorithmStatus status;
            if (number_of_waiting_labels() == 0 && !has_abandoned_labels()) {
                status = AlgorithmStatus::Complete;
            } else if (timed_out_) {
                status = AlgorithmStatus::Timeout;
            } else if (is_interrupted()) {
                status = AlgorithmStatus::Interrupted;
            } else if (memory_limit_.is_exceeded()) {
                status = AlgorithmStatus::MemoryLimit;
            } else if (solutions.size() >= max_solutions_) {
                status = AlgorithmStatus::MaxSolutions;
            } else {
                status = AlgorithmStatus::Truncated;
            }
            // Recorded now: releasing the label memory below empties the queues, after which
            // number_of_waiting_labels() would read 0 whatever the run did.
            if (memory_pressure_triggered_) {
                proof_.record(ProofLoss::MemoryPressure);
            }
            const bool complete = status == AlgorithmStatus::Complete;
            last_solve_proven_ = complete && proof_.is_intact();

            // Optionally release label memory so RAM is reclaimed when the caller returns; a pool
            // past max_retained_labels is released too.
            if (params_.release_after_solve ||
                label_pool_.get_nb_total_labels() > params_.max_retained_labels) {
                release_label_memory();
            }

            SolveResult result{
                .solutions = std::move(solutions),
                .status = status,
                .proven = last_solve_proven_,
                .proof_lost_by = complete ? to_string(proof_.first_loss()) : to_string(status)};
            annotate(&result);
            return result;
        }

        /// @brief The direction this algorithm searches in, as its params set it.
        [[nodiscard]] SearchDirection direction() const { return params_.direction; }

        /// @brief The directions this algorithm can search in. Forward only by default.
        [[nodiscard]] virtual std::vector<SearchDirection> supported_directions() const {
            return {SearchDirection::Forward};
        }

        [[nodiscard]] bool is_interrupted() const {
            return params_.should_stop && params_.should_stop();
        }

        /// @brief Gives later solves an arc mask: a list of arcs the search must not use (hard
        ///        arcs) or should avoid (soft arcs). @c nullptr, the default, means no mask.
        ///
        /// A labelling search never extends a label along a hard arc, as if the arc were not in
        /// the graph. A soft arc matters only to a schedule whose child filter reads it: the
        /// tabu searches drop a child reached along a soft arc, unless every child is
        /// (@c parts::TabuChildFilter). Every other search uses a soft arc as an open one.
        ///
        /// The graph itself is not changed, so arc ids stay the same, the bounds computed on the
        /// whole graph stay valid, and the paths returned name the graph's own arcs. The mask is
        /// not copied: it must outlive every solve that reads it. A solve uses the mask that was
        /// set when it started.
        ///
        /// A mask with any hard or soft arc means the solve is not a proof
        /// (@c ProofLoss::ArcsMasked), even when the search ignores soft arcs.
        ///
        /// @param mask The mask, sized for the graph's arc ids (@c Graph::get_arc_id_bound).
        void set_arc_mask(const ArcMask* mask) { arc_mask_ = mask; }

        /// @brief The mask later solves read; @c nullptr when none was set.
        [[nodiscard]] const ArcMask* get_arc_mask() const { return arc_mask_; }

        /// @brief Read-only access to the label pool, for diagnostics and tests.
        [[nodiscard]] const LabelPool<ResourceType>& get_label_pool() const { return label_pool_; }

        /// @brief How many extensions the last solve made: a machine-independent measure of its
        ///        work.
        ///
        /// Each attempt to extend a label along an arc counts, whether the new label was kept,
        /// found infeasible or rejected by the admission rule. Only an arc that is hard in the
        /// arc mask, or that the look-ahead rules out, does not count: no label is created for
        /// it.
        ///
        /// @return The number of label extensions performed.
        [[nodiscard]] size_t get_number_of_extended_labels() const {
            return number_of_extended_labels_;
        }

        /// @brief Whether memory pressure fired at least once during the last solve.
        ///
        /// If so, the result may not be optimal; `could_be_non_optimal()` reads params only and
        /// does not reflect this.
        ///
        /// @return `true` when `on_memory_pressure()` was called during the last solve.
        [[nodiscard]] bool memory_pressure_was_triggered() const {
            return memory_pressure_triggered_;
        }

    protected:
        template <typename, typename, typename>
        friend class DiversificationSearch;

        /// @brief Promises that the graph, costs included, has not changed since the last solve,
        ///        until this is set back to @c false.
        ///
        /// The next solves can then reuse what the last one computed from the graph: the
        /// completion bound (@c LabellingAlgorithm::refresh_completion_bound), and whether a
        /// prune may add it (@ref refresh_completion_bound_validity). A wrong promise leaves a
        /// stale bound, and so wrong pruning and ordering. The arc mask may change between the
        /// solves: the bound does not read it.
        ///
        /// It is protected because only @ref DiversificationSearch makes this promise, between
        /// its inner solves.
        ///
        /// @param unchanged True to promise that the graph stays unchanged.
        void set_graph_unchanged(bool unchanged) { graph_unchanged_ = unchanged; }

        /// @brief Whether the graph is promised unchanged since the last solve
        ///        (@ref set_graph_unchanged).
        [[nodiscard]] bool is_graph_unchanged() const { return graph_unchanged_; }

        /// @brief Resets the algorithm for a new solve of @p graph under @p cost_upper_bound.
        ///
        /// It stores the graph and the upper bound, and sets the incumbent to the upper bound. It
        /// makes every pooled label reusable, or destroys them all when the graph's resources have
        /// another shape. It empties the solutions, and resets the counters, the per-node quota,
        /// the memory-pressure flag and the proof record. It then records the proof losses known
        /// before the search starts: an arc mask that is not empty, and an incumbent prune with
        /// no valid completion bound (@ref refresh_completion_bound_validity). Last, it builds the
        /// mask of the @c Relaxed admission rule (@ref admission_mask), and checks that
        /// @c prune_by_threshold has a valid completion bound
        /// (@ref require_valid_completion_bound).
        ///
        /// An override calls this first, then sets up its own search or searches.
        ///
        /// @throws std::runtime_error when the graph's sorted nodes are out of order.
        /// @throws std::invalid_argument when the params cannot be honoured on this graph (see
        ///         @ref admission_mask and @ref require_valid_completion_bound).
        virtual void initialize(const Graph<ResourceType>* graph, double cost_upper_bound) {
            if (!graph->get_sorted_nodes().empty() && !graph->are_nodes_sorted()) {
                LOG_FATAL(
                    "Graph has a sorted nodes structure that is not correctly sorted. Do not "
                    "manipulate the pos index of the nodes.\n");
                throw std::runtime_error(
                    "Graph has a sorted nodes structure that is not correctly sorted. Do not "
                    "manipulate the pos index of the nodes.");
            }

            graph_ = graph;
            upper_bound_ = cost_upper_bound;
            incumbent_ = cost_upper_bound;
            // The labels a previous solve kept (release_after_solve false) are reused, unless
            // this graph's resources have another shape.
            label_pool_.recycle(detail::resource_shape(*graph));
            solutions_.clear();
            number_of_extended_labels_ = 0;
            quota_ = params_.max_extended_labels_per_node;
            memory_pressure_triggered_ = false;
            proof_.reset();
            if (arc_mask_ != nullptr && !arc_mask_->empty()) {
                proof_.record(ProofLoss::ArcsMasked);
            }
            refresh_completion_bound_validity(*graph);
            if (params_.prune_by_incumbent && !completion_bound_valid_) {
                proof_.record(ProofLoss::IncumbentPrune);
                warn_about_share_shortfall();
            }
            dominance_mask_ = admission_mask(*graph);
            if (params_.prune_by_threshold) {
                require_valid_completion_bound();
            }
        }

        /// @brief Decides whether a prune may add the completion bound on @p graph, when a prune
        ///        is on: the cost is declared additive (@ref is_cost_additive) and no arc of the
        ///        model was seen adding less than its share (@c detail::find_share_shortfall).
        ///
        /// Run at the start of each solve with a prune on; the verdict is kept when the graph is
        /// promised unchanged (@ref set_graph_unchanged), as the bound is.
        void refresh_completion_bound_validity(const Graph<ResourceType>& graph) {
            if (!params_.prune_by_incumbent && !params_.prune_by_threshold) {
                completion_bound_valid_ = false;
                completion_bound_validity_graph_ = nullptr;
                return;
            }
            if (is_graph_unchanged() && completion_bound_validity_graph_ == &graph) {
                return;
            }
            cost_declared_additive_ = is_cost_additive(graph);
            model_adds_penalties_ = adds_penalties(graph);
            share_shortfall_ =
                cost_declared_additive_ ? detail::find_share_shortfall(graph) : std::nullopt;
            completion_bound_valid_ = cost_declared_additive_ && !share_shortfall_.has_value();
            completion_bound_validity_graph_ = &graph;
        }

        /// @brief Warns, once per algorithm, that the incumbent prune compares the cost alone
        ///        because an arc adds less than its share (@ref share_shortfall_). A cost declared
        ///        not additive is documented to do the same, and gets no warning.
        void warn_about_share_shortfall() {
            if (!share_shortfall_.has_value() || share_shortfall_warned_) {
                return;
            }
            share_shortfall_warned_ = true;
            LOG_WARN(
                "prune_by_incumbent compares a label's cost alone, without the completion "
                "bound, which could drop the cheapest path: ",
                detail::to_string(*share_shortfall_),
                ".\n");
        }

        /// @brief Throws unless a prune may add the completion bound on this solve's graph
        ///        (@ref refresh_completion_bound_validity), as the threshold prune needs.
        ///
        /// @throws std::invalid_argument when the cost is not declared additive, or an arc was
        ///         seen adding less than its share.
        void require_valid_completion_bound() const {
            if (!cost_declared_additive_ && model_adds_penalties_) {
                throw std::invalid_argument(
                    "prune_by_threshold needs an additive cost, so that the cost still to pay "
                    "from a node is bounded by the sum of the arcs' shares: a component's "
                    "extension adds a penalty to the cost (ExtensionFunction::adds_penalty), "
                    "which depends on the value the arc extends, so an arc's share, measured "
                    "from a start value, does not bound what it charges later; turn the prune "
                    "off");
            }
            if (!cost_declared_additive_) {
                throw std::invalid_argument(
                    "prune_by_threshold needs an additive cost, so that the cost still to pay "
                    "from a node is bounded by the sum of the arcs' shares: every component "
                    "the cost reads must have a zero cost (TrivialCostFunction) or a value "
                    "cost (ValueCostFunction) under an accumulating extension that does not "
                    "clamp (a floor, as AdditionExtensionFunction's min_value, clamps)");
            }
            if (share_shortfall_.has_value()) {
                throw std::invalid_argument(
                    "prune_by_threshold needs every arc to add at least its share of the cost, "
                    "whatever the label it extends: " +
                    detail::to_string(*share_shortfall_) +
                    ", so the bound the prune reads could drop the cheapest path. A floor or a "
                    "ceiling the extension does not declare (ExtensionFunction::is_clamped), or "
                    "a maximum, in a priced extension does this; turn the prune off, or price "
                    "only components whose extension adds a fixed amount per arc");
            }
        }

        /// @brief Builds the mask of the components that the @c Relaxed admission rule leaves out
        ///        of dominance (@c dominance_ignored_components), sized for @p graph's resource.
        ///        Under any other rule, the mask is empty.
        ///
        /// It also checks that the @c KBest rule keeps at least one label.
        ///
        /// @throws std::invalid_argument when `dominance_ignored_components` names a component
        ///         the model does not have, or when `KBest` would keep no label
        ///         (`max_admitted_labels_per_node` 0).
        [[nodiscard]] DominanceMask admission_mask(const Graph<ResourceType>& graph) const {
            if (params_.admission_rule == parts::AdmissionRule::KBest &&
                params_.max_admitted_labels_per_node == 0) {
                throw std::invalid_argument(
                    "max_admitted_labels_per_node is 0, so the KBest rule would keep no label; "
                    "give it at least 1");
            }
            const auto& ignored = params_.dominance_ignored_components;
            if (params_.admission_rule != parts::AdmissionRule::Relaxed || ignored.empty()) {
                return {};
            }
            const size_t count = number_of_components(graph);
            if (*ignored.rbegin() >= count) {
                throw std::invalid_argument(
                    "dominance_ignored_components names component " +
                    std::to_string(*ignored.rbegin()) + ", but the model has " +
                    std::to_string(count) +
                    " component(s), numbered from 0 in the order of the ResourceGraph's type "
                    "parameters, then registration order within a type");
            }
            DominanceMask mask(count);
            for (const size_t component : ignored) {
                mask.ignore(component);
            }
            return mask;
        }

        /// @brief How many components a resource of @p graph has, read off any node's resource.
        ///
        /// @return The count: 1 for a resource that is not a composition, 0 when no node carries
        ///         a resource.
        [[nodiscard]] static size_t number_of_components(const Graph<ResourceType>& graph) {
            for (const size_t node_id : graph.get_node_ids()) {
                const auto* node = graph.get_node(node_id);
                if (node == nullptr || node->resource == nullptr) {
                    continue;
                }
                if constexpr (requires { node->resource->get_components(); }) {
                    size_t count = 0;
                    node->resource->for_each_component(
                        [&count](const auto& /*component*/) { ++count; });
                    return count;
                } else {
                    return 1;
                }
            }
            return 0;
        }

        /// @brief Throws unless this algorithm supports the direction its params ask for.
        ///
        /// @throws std::invalid_argument when @ref direction() is not one of
        ///         @ref supported_directions().
        void require_supported_direction() const {
            const auto supported = supported_directions();
            if (std::ranges::find(supported, direction()) != supported.end()) {
                return;
            }
            std::string list;
            for (const auto supported_direction : supported) {
                if (!list.empty()) {
                    list += ", ";
                }
                list += to_string(supported_direction);
            }
            throw std::invalid_argument(template_name(*this) + " does not support the " +
                                        std::string(to_string(direction())) +
                                        " direction (it supports: " + list + ")");
        }

        /// @brief Adds diagnostics to the result, just before it is returned.
        ///
        /// The base reports memory pressure; overrides must call `Base::annotate(result)`.
        ///
        /// @param result The result about to be returned; never null.
        virtual void annotate(SolveResult* result) const {
            result->memory_pressure_triggered = memory_pressure_triggered_;
        }

        /// @brief Called by @ref check_memory each time a periodic memory check finds the
        ///        pressure threshold reached: possibly several times in one solve.
        ///
        /// The default does nothing. The labelling algorithms override it to call
        /// @ref relieve_memory_pressure on each of their searches.
        virtual void on_memory_pressure() {}

        /// @brief A main loop's periodic memory check: logs, trims the queues under pressure
        ///        (@ref on_memory_pressure), and says whether the loop must stop.
        ///
        /// The memory is read every @c memory_check_interval iterations only, never at 0.
        ///
        /// @param iteration The main loop's iteration count.
        /// @return @c true when the memory limit is exceeded.
        bool check_memory(size_t iteration) {
            switch (memory_limit_.check(iteration)) {
                case MemoryState::Exceeded:
                    LOG_WARN("Memory limit (",
                             memory_limit_.effective_limit / kMB,
                             " MB) exceeded (current: ",
                             MemoryInfo::process_bytes() / kMB,
                             " MB). Stopping early.\n");
                    return true;
                case MemoryState::UnderPressure:
                    LOG_INFO("Memory pressure: ",
                             MemoryInfo::process_bytes() / kMB,
                             " MB / ",
                             memory_limit_.effective_limit / kMB,
                             " MB. Trimming label queues.\n");
                    on_memory_pressure();
                    return false;
                case MemoryState::Ok:
                    return false;
            }
            return false;
        }

        /// @brief Counts one extension of a label along an arc
        ///        (@ref get_number_of_extended_labels), and logs the progress every
        ///        @ref kProgressReportInterval extensions.
        ///
        /// Every extension that drew a label counts towards @ref get_number_of_extended_labels:
        /// all but the masked and the unreachable ones.
        ///
        /// @param outcome How the extension ended.
        void count_extension(parts::ExtensionOutcome outcome) {
            if (outcome == parts::ExtensionOutcome::Masked ||
                outcome == parts::ExtensionOutcome::Unreachable) {
                return;
            }
            if (++number_of_extended_labels_ % kProgressReportInterval == 0) {
                print_labels();
                LOG_DEBUG("Made ", number_of_extended_labels_, " extensions so far...\n");
            }
        }

        /// @brief Records the path a backward label at a source holds.
        ///
        /// A backward label is extended from a sink toward the sources: its path runs from the
        /// label's own node (here a source) to the sink its search started from, which is the
        /// destination of the path's last arc. A path costing at least the upper bound is dropped
        /// (@ref record_path).
        ///
        /// @param label A backward label at a source.
        void record_backward_solution(const Label<ResourceType>& label) {
            std::vector<size_t> arc_ids;
            append_suffix_arc_ids(label, &arc_ids);
            if (arc_ids.empty()) {
                return;
            }
            const size_t end_node_id = graph_->get_arc(arc_ids.back())->destination->id;
            record_path(label.get_cost(), std::move(arc_ids), end_node_id);
        }

        /// @brief Builds the context one search of this solve reads (@c detail::SearchContext).
        ///
        /// Every pointer in it points to the graph being solved, into this algorithm (its pool,
        /// params, incumbent, quota and solutions), into @p search (its completion bound), or to
        /// the arc mask set with @ref set_arc_mask: the context is valid while this algorithm, the
        /// search and the mask live. It also says whether the incumbent prune adds the completion
        /// bound (@c prune_adds_completion_bound: the prune is on and the bound is valid,
        /// @ref refresh_completion_bound_validity).
        ///
        /// @param search    The search (a @c detail::Search).
        /// @param role      Whether it runs alone or as a side of a bidirectional search.
        /// @param number_of_abandoned_labels For a bidirectional side only (null otherwise): the
        ///                  counter of the labels its cuts abandon.
        /// @param half_way  For a bidirectional side only (null otherwise): the half-way point
        ///                  past which the side does not extend a label.
        template <typename SearchType>
        detail::SearchContext<ResourceType> make_context(
            // NOLINTNEXTLINE(readability-non-const-parameter): stored in the context
            SearchType& search, detail::Role role, size_t* number_of_abandoned_labels = nullptr,
            const detail::HalfWay<ResourceType>* half_way = nullptr) {
            return {
                .graph = graph_,
                .pool = &label_pool_,
                .params = &params_,
                .max_solutions = max_solutions_,
                .upper_bound = upper_bound_,
                .incumbent = &incumbent_,
                .quota = &quota_,
                .solutions = &solutions_,
                .admission = {.rule = params_.admission_rule,
                              .dominance_mask = &dominance_mask_,
                              .max_labels_per_node = params_.max_admitted_labels_per_node},
                .completion_bound = &search.completion_bound,
                .arc_mask = arc_mask_,
                .role = role,
                .prune_adds_completion_bound =
                    params_.prune_by_incumbent && completion_bound_valid_,
                .number_of_abandoned_labels = number_of_abandoned_labels,
                .half_way = half_way,
            };
        }

        /// @brief Whether the cost of @p graph's model is declared additive
        ///        (@c Resource::is_cost_additive, read off any node's resource): needed for the
        ///        completion bound to be a lower bound on the cost still to pay, but not enough
        ///        (@ref refresh_completion_bound_validity).
        static bool is_cost_additive(const Graph<ResourceType>& graph) {
            for (const size_t node_id : graph.get_node_ids()) {
                const auto* node = graph.get_node(node_id);
                if (node != nullptr && node->resource != nullptr) {
                    return node->resource->is_cost_additive();
                }
            }
            return true;
        }

        /// @brief Whether a component of @p graph's model adds a penalty to the cost
        ///        (@c Resource::adds_penalties, read off any node's resource), which makes the
        ///        cost not additive (@ref is_cost_additive). For the messages.
        static bool adds_penalties(const Graph<ResourceType>& graph) {
            if constexpr (requires(const Resource<ResourceType>& resource) {
                              resource.adds_penalties();
                          }) {
                for (const size_t node_id : graph.get_node_ids()) {
                    const auto* node = graph.get_node(node_id);
                    if (node != nullptr && node->resource != nullptr) {
                        return node->resource->adds_penalties();
                    }
                }
            }
            return false;
        }

        /// @brief Relieves memory pressure on one search.
        ///
        /// In order: lowers the per-node quota to @c memory_pressure_max_labels_per_node (never
        /// raising it); on every call but the first of the solve, releases every label the
        /// search has stored aside in this phase, whether the quota or an earlier trim stored
        /// it (those labels are lost); sets the pressure flag; and has the schedule trim its
        /// waiting labels. What the trim takes off is stored aside, or abandoned and counted on
        /// a bidirectional side (which stores nothing aside, so the release finds nothing
        /// there). The result is then not a proof (@c ProofLoss::MemoryPressure).
        ///
        /// @param search The search (a @c detail::Search).
        /// @param context    Its context.
        template <typename SearchType>
        void relieve_memory_pressure(SearchType& search,
                                     detail::SearchContext<ResourceType>& context) {
            const size_t limit = params_.memory_pressure_max_labels_per_node;
            quota_ = std::min(quota_, limit);
            if (memory_pressure_triggered_) {
                search.schedule.release_stored_aside(context, [&search](const auto& stored) {
                    search.erase(stored);
                });
            }
            memory_pressure_triggered_ = true;
            search.schedule.trim(context, limit);
        }

        /// @brief Release all label memory held by the pool and label containers.
        ///
        /// Called at the end of solve() so that RSS is reclaimed as soon as the
        /// caller returns.  The default implementation frees the pool (including
        /// shrink_to_fit).  Subclasses override this to also clear their own
        /// label pointer containers (non-dominated sets, unprocessed queues).
        virtual void release_label_memory() { label_pool_.release(); }

        // ── The hooks solve() calls ─────────────────────────────────────────
        //
        // Implemented by detail::LabellingAlgorithm (one search, forward or backward),
        // detail::Driven (a LabellingAlgorithm that a driver runs several times: it overrides
        // initialize, main_loop, prepare_next_run and record_solution),
        // detail::BidirectionalLabellingAlgorithm and DiversificationSearch. See solve() for the
        // order of the calls, and the overview at the top of labelling/search.hpp for a
        // labelling search.

        /// @brief Releases every label of the previous solve, then creates and queues one start
        ///        label per start node (the sources forward, the sinks backward, both
        ///        bidirectionally). DiversificationSearch creates none.
        virtual void initialize_labels() = 0;

        /// @brief How many labels are waiting to be extended, in the schedule or schedules.
        ///
        /// Labels stored aside do not count until @ref prepare_next_phase puts them back. solve()
        /// runs while this is positive, and ends @c Complete only if it is 0.
        /// DiversificationSearch always answers 1, so that it never ends @c Complete.
        [[nodiscard]] virtual size_t number_of_waiting_labels() const = 0;

        /// @brief Whether the last solve abandoned labels it will never extend.
        ///
        /// Such labels are not in the queues, so @ref number_of_waiting_labels does not count them,
        /// and an empty queue does not mean that every label was processed. A search that stores
        /// the labels a quota or memory pressure cuts (for a later phase) needs nothing here:
        /// @ref prepare_next_phase puts them back before the status is read. The default answers
        /// @c false.
        ///
        /// @return @c true when a label was cut and left unextended.
        [[nodiscard]] virtual bool has_abandoned_labels() const { return false; }

        /// @brief Puts the labels stored aside (by the per-node quota or a memory-pressure trim)
        ///        back into the schedule, and starts the per-node counts again.
        ///
        /// Called by @ref prepare_next_run between two phases, and once more after the last run,
        /// so that labels still stored aside count in @ref number_of_waiting_labels when the
        /// status is set. Does nothing by default: a bidirectional search abandons labels
        /// instead of storing them aside.
        virtual void prepare_next_phase() {}

        /// @brief How many phases a solve may run: @c max_phases by default.
        ///
        /// A later phase extends the labels a quota or memory pressure stored aside. A search
        /// that abandons them instead runs one phase: a second would only restart the
        /// @c max_iterations count and record the paths at the end nodes again.
        [[nodiscard]] virtual size_t max_phases() const { return params_.max_phases; }

        /// @brief Whether @c max_iterations counts the runs of the solve's loop, rather than the
        ///        steps inside each run.
        ///
        /// False by default: each run takes at most @c max_iterations steps (labels taken, nodes
        /// visited, inner solves), so with @c max_iterations 0 the solve makes no run. A driven
        /// search answers true (@c detail::Driven): its driver counts the runs against
        /// @c max_iterations, and a run takes as many steps as it needs. With 0, it is then the
        /// driver that decides whether a first run is made.
        [[nodiscard]] virtual bool max_iterations_counts_runs() const { return false; }

        /// @brief Prepares the next run of the solve's loop, and says whether there is one.
        ///
        /// The default starts the next phase while @ref max_phases allows it: the labels stored
        /// aside are extended in it. A driven search asks its driver instead (@c detail::Driven).
        ///
        /// @param number_of_runs How many runs the loop has made.
        /// @return Whether to run again.
        virtual bool prepare_next_run(size_t number_of_runs) {
            if (number_of_runs < max_phases()) {
                prepare_next_phase();
                return true;
            }
            return false;
        }

        /// @brief Makes one run: takes waiting labels and extends them (Pulling visits nodes
        ///        instead), until no label is waiting or the run must stop.
        ///
        /// A run stops at the time limit, on an interrupt, at @c max_solutions
        /// (@ref should_stop), at the memory limit, or after @c max_iterations steps. A
        /// search with a driver does not count its steps against @c max_iterations: its driver
        /// counts runs instead. solve() calls this once per phase or, for a search with a
        /// driver, once per run the driver asks for.
        virtual void main_loop() = 0;

        /// @brief Records the solutions still sitting at the end nodes when the loop ends.
        ///
        /// Virtual so a bidirectional search can add backward and joined paths.
        virtual void record_remaining_solutions() {
            auto at_end_nodes = this->labels_at_end_nodes();
            for (const auto* label : at_end_nodes) {
                this->record_solution(*label);
            }
        }

        /// @brief The labels stored at the end nodes (the sinks forward, the sources backward);
        ///        @ref record_remaining_solutions records their paths.
        [[nodiscard]] virtual std::list<Label<ResourceType>*> labels_at_end_nodes() const = 0;

        /// @brief Logs every stored label, node by node, at the trace log level.
        virtual void print_labels() const {}

        /// @brief The arc ids of the path @p label holds, in path order (from the source).
        virtual std::vector<size_t> get_path_arc_ids(const Label<ResourceType>& label) = 0;

        /// @brief Records the path a forward label at an end node holds, from a source to the
        ///        label's node, unless it costs at least the upper bound (@ref record_path).
        ///
        /// A backward LabellingAlgorithm overrides it to call @ref record_backward_solution;
        /// Driven also notes the path as the end of its run.
        virtual void record_solution(const Label<ResourceType>& end_label) {
            if (end_label.get_cost() >= upper_bound_) {
                return;
            }

            double penalty = 0.0;
            if constexpr (requires { end_label.get_resource().get_penalty(); }) {
                penalty = end_label.get_resource().get_penalty();
            }
            record_path(end_label.get_cost(),
                        this->get_path_arc_ids(end_label),
                        end_label.get_end_node()->id,
                        penalty);
        }

        /// @brief Build and record a Solution from an explicit path.
        ///
        /// Used when no single label holds the path (e.g. joined pairs). Dropped here, for every
        /// caller: a path costing at least `upper_bound_`, an empty one, and one already recorded
        /// (`solutions_` hashes a solution by its arc ids).
        ///
        /// @param cost         Total cost of the path.
        /// @param path_arc_ids Arc ids of the path, in traversal order.
        /// @param end_node_id  Id of the node the path ends at.
        /// @param penalty      The penalties the path's extensions charged
        ///                     (@c ExtensionFunction::adds_penalty), added to the column's cost.
        virtual void record_path(double cost, std::vector<size_t> path_arc_ids, size_t end_node_id,
                                 double penalty = 0.0) {
            if (cost >= upper_bound_) {
                return;
            }
            if (path_arc_ids.empty()) {
                return;
            }

            // Its hash reads the arc ids only, so a duplicate is caught before the column is built.
            auto sol = Solution(cost, {}, std::move(path_arc_ids));
            if (solutions_.contains(sol)) {
                return;
            }

            // Build column: sum original arc costs and aggregate constraint coefficients
            Column column;
            std::unordered_map<size_t, long double> row_map;
            std::vector<size_t> path_node_ids;
            path_node_ids.reserve(sol.path_arc_ids.size() + 1);
            for (size_t arc_id : sol.path_arc_ids) {
                const auto* arc = this->graph_->get_arc(arc_id);
                path_node_ids.push_back(arc->origin->id);
                column.cost += arc->cost;
                for (const auto& row : arc->rows) {
                    row_map[row.index] += row.coefficient;
                }
            }
            column.cost += penalty;
            path_node_ids.push_back(end_node_id);
            column.rows.reserve(row_map.size());
            for (auto& [idx, coef] : row_map) {
                column.rows.push_back({.index = idx, .coefficient = coef});
            }
            std::sort(column.rows.begin(), column.rows.end(), [](const Row& a, const Row& b) {
                return a.index < b.index;
            });

            sol.path_node_ids = std::move(path_node_ids);
            sol.column = std::move(column);
            solutions_.insert(std::move(sol));
        }

        /// @brief Returns true when the wall-clock timeout has been exceeded.
        ///
        /// Sets timed_out_ on the first call that exceeds the limit so subsequent
        /// calls are O(1) (no timer read).  Safe to call only during solve().
        bool is_time_out() {
            if (!timed_out_ && solve_timer_ != nullptr &&
                solve_timer_->elapsed_seconds() >= timeout_s_) {
                timed_out_ = true;
            }
            return timed_out_;
        }

        /// @brief The time this solve has left before its limit (@ref timeout_s_), in seconds:
        ///        +infinity without a limit, and 0 outside a solve.
        [[nodiscard]] double remaining_time_s() const {
            if (solve_timer_ == nullptr) {
                return 0.0;
            }
            return std::max(0.0, timeout_s_ - solve_timer_->elapsed_seconds());
        }

        /// @brief Whether a loop that counts its iterations must stop: @p iteration has reached
        ///        @c max_iterations, or @ref should_stop answers true.
        ///
        /// @param iteration How many iterations the loop has made. Left out, it is 0: the loop
        ///                  then stops at once when @c max_iterations is 0. A loop that counts no
        ///                  iterations asks @ref should_stop instead.
        bool should_end_loop(size_t iteration = 0) {
            return iteration >= params_.max_iterations || should_stop();
        }

        /// @brief Whether the solve must stop, whatever loop asks: this solve's
        ///        @ref max_solutions_ solutions are held, its time limit has passed, or the
        ///        caller's @c should_stop callback asks to stop (@ref is_interrupted).
        ///
        /// @ref solve's loop over runs asks it, and so does a labelling search's loop over steps,
        /// which counts its steps against @c max_iterations itself.
        bool should_stop() {
            return solutions_.size() >= max_solutions_ || is_time_out() || is_interrupted();
        }

        LabelPool<ResourceType> label_pool_;
        const Graph<ResourceType>* graph_;
        const AlgorithmParams<LabelContainerType> params_;
        MemoryLimitHelper memory_limit_;  ///< Resolved at the start of each solve().

        /// @brief This solve's number of solutions: the params' @c max_solutions, or the solve's
        ///        own (@c SolveLimitParams). Set at the start of each solve.
        size_t max_solutions_ = kNoLimit;
        /// @brief This solve's wall-clock limit in seconds: the params' @c timeout_s, or the
        ///        solve's own (@c SolveLimitParams). Set at the start of each solve.
        double timeout_s_ = std::numeric_limits<double>::infinity();

        /// @brief Effective per-node extension cap.
        ///
        /// Starts at @ref AlgorithmBaseParams::max_extended_labels_per_node at the
        /// beginning of each solve and is lowered to
        /// @ref AlgorithmBaseParams::memory_pressure_max_labels_per_node by
        /// @ref relieve_memory_pressure. The schedules read it through
        /// @c SearchContext::quota, in place of @c max_extended_labels_per_node.
        size_t quota_ = kNoLimit;

        /// @brief True after on_memory_pressure() has been called at least once this solve.
        ///
        /// Read by @ref relieve_memory_pressure, which releases what is stored aside on every call
        /// but the first, and by solve(), which then records @c ProofLoss::MemoryPressure.
        bool memory_pressure_triggered_ = false;

        /// @brief The cost upper bound the caller gave this solve: a path is recorded only when
        ///        it costs less. Fixed for the solve.
        double upper_bound_ = std::numeric_limits<double>::infinity();
        /// @brief The incumbent: the cost of the cheapest path to an end node found so far in
        ///        this solve, or @ref upper_bound_ before any. It only falls; the incumbent prune
        ///        (@c prune_by_incumbent) and the join compare with it.
        double incumbent_ = std::numeric_limits<double>::infinity();
        std::unordered_set<Solution> solutions_;
        const ArcMask* arc_mask_ = nullptr;  ///< see @ref set_arc_mask; null for no mask
        bool graph_unchanged_ = false;       ///< see @ref set_graph_unchanged
        /// @brief The components the @c Relaxed rule leaves out of dominance
        ///        (@ref admission_mask); built again at the start of each solve.
        DominanceMask dominance_mask_;

        /// @brief Whether a prune may add the completion bound
        ///        (@ref refresh_completion_bound_validity).
        bool completion_bound_valid_ = false;
        bool model_adds_penalties_ = false;    ///< see @ref adds_penalties
        bool cost_declared_additive_ = false;  ///< see @ref is_cost_additive
        /// @brief Where an arc was seen adding less than its share, if anywhere.
        std::optional<detail::ShareShortfall> share_shortfall_;
        /// @brief The graph @ref completion_bound_valid_ was computed for, so that it can be kept
        ///        while that graph is promised unchanged; null when nothing is kept.
        const Graph<ResourceType>* completion_bound_validity_graph_ = nullptr;
        bool share_shortfall_warned_ = false;  ///< see @ref warn_about_share_shortfall

        /// @brief The first reason this solve is not a proof that its status does not show
        ///        (@c ProofLoss). @ref initialize resets it.
        ProofRecord proof_;

        size_t number_of_extended_labels_ = 0;

        bool timed_out_ = false;
        bool last_solve_proven_ = false;      ///< Whether the last solve() was a proof.
        const Timer* solve_timer_ = nullptr;  ///< Points to solve()'s timer; null outside solve().
};

}  // namespace rcspp
