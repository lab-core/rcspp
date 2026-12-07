// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <list>
#include <utility>
#include <vector>

#include "rcspp/algorithm/algorithm.hpp"
#include "rcspp/algorithm/algorithm_params.hpp"
#include "rcspp/algorithm/container_direction.hpp"
#include "rcspp/algorithm/direction.hpp"
#include "rcspp/algorithm/labelling/completion_bound.hpp"
#include "rcspp/algorithm/labelling/context.hpp"
#include "rcspp/algorithm/labelling/parts/extension_outcome.hpp"
#include "rcspp/algorithm/labelling/parts/schedule/schedule.hpp"
#include "rcspp/algorithm/labelling/search.hpp"
#include "rcspp/algorithm/labelling/step.hpp"
#include "rcspp/graph/graph.hpp"
#include "rcspp/label/label.hpp"

namespace rcspp::detail {

/// @brief A single-direction labelling search assembled from @p PartsType: one @ref Search, run
///        by the one @ref step, in @p Direction.
///
/// Each solve starts with an empty schedule and one start label per start node. The loop
/// (@ref main_loop) runs one @c step per iteration until the schedule is empty or a stop applies:
/// that is one phase. A label the per-node quota (`max_extended_labels_per_node`) or memory
/// pressure cuts is not lost. The schedule stores it aside, and @ref prepare_next_phase queues it
/// again for the next phase, up to `max_phases` (@c Algorithm::solve). Solutions are recorded
/// when a step takes an end-node label, if the retention records at take or
/// `return_dominated_solutions` is set, and after each phase from the labels stored at the end
/// nodes. A forward label holds the path from a source to its node; a backward label, the path
/// from its node to a sink.
///
/// @tparam ResourceType       The resource type carried by labels.
/// @tparam LabelContainerType The per-node container its params hold; a backward search keeps it
///                            turned backward (@ref make_directed_container).
/// @tparam Direction          @ref ForwardDirection or @ref BackwardDirection.
/// @tparam PartsType         The parts (@ref SearchParts).
template <typename ResourceType, typename LabelContainerType, typename Direction,
          typename PartsType>
    requires ResourceTypeConcept<ResourceType>
class LabellingAlgorithm : public Algorithm<ResourceType, LabelContainerType> {
        using Base = Algorithm<ResourceType, LabelContainerType>;

    public:
        /// @brief The per-node container this search keeps: @p LabelContainerType turned to
        ///        @p Direction.
        using container_type = directed_container_t<LabelContainerType, Direction>;
        using search_type = Search<ResourceType, Direction, container_type, PartsType>;

        LabellingAlgorithm(ResourceFactory<ResourceType>* resource_factory,
                           AlgorithmParams<LabelContainerType> params)
            : Base(resource_factory, std::move(params)) {}

        [[nodiscard]] std::vector<SearchDirection> supported_directions() const override {
            return {Direction::backward ? SearchDirection::Backward : SearchDirection::Forward};
        }

    protected:
        /// @brief Starts a solve: builds an empty search and its context, and computes the
        ///        completion bound if something reads it.
        ///
        /// The bound is read by the schedule's order (A*), by the threshold prune, and by the
        /// incumbent prune when the bound is valid (@ref compute_completion_bound). If the
        /// admission rule is not exact, the result is marked as not a proof
        /// (@c ProofLoss::RelaxedAdmission).
        void initialize(const Graph<ResourceType>* graph, double cost_upper_bound) override {
            Base::initialize(graph, cost_upper_bound);
            memory_steps_ = 0;
            search_.reset(graph->get_number_of_nodes(),
                          make_directed_container<Direction>(this->params_.labels));
            context_ = this->make_context(search_, Role::Single);
            // The incumbent prune adds the completion bound whenever it is valid, so the bound is
            // computed then, as well as for an order that reads it (A*) and for the threshold
            // prune.
            refresh_completion_bound(
                *graph,
                parts::reads_completion_bound_v<typename search_type::schedule_type> ||
                    context_.prune_adds_completion_bound || this->params_.prune_by_threshold);
            if (!decltype(search_.admission)::is_exact(context_.admission)) {
                this->proof_.record(ProofLoss::RelaxedAdmission);
            }
            search_.schedule.initialize(context_);
        }

        /// @brief Gives the search its completion bound when @p needed, and none otherwise.
        ///
        /// The bound depends on the graph only, not on the arc mask. So if the caller promised
        /// that the graph has not changed since the last solve
        /// (@ref Algorithm::set_graph_unchanged), and that solve computed the bound on this same
        /// graph, the bound is kept rather than computed again.
        void refresh_completion_bound(const Graph<ResourceType>& graph, bool needed) {
            if (!needed) {
                search_.completion_bound = {};
                completion_bound_graph_ = nullptr;
            } else if (!this->is_graph_unchanged() || completion_bound_graph_ != &graph) {
                search_.completion_bound = compute_completion_bound<Direction>(graph);
                completion_bound_graph_ = &graph;
            }
        }

        /// @brief Empties the search for another run of the same solve (@ref Search::restart).
        ///
        /// Every node's container and the schedule are emptied, so that the start labels can be
        /// stored and queued again. The completion bound and the work count are kept. No label
        /// is released here: @ref initialize_labels does that (@c Driven::reseed calls both).
        void restart_search() {
            search_.restart(this->graph_->get_number_of_nodes(),
                            make_directed_container<Direction>(this->params_.labels));
        }

        void initialize_labels() override {
            // Give every label back to the pool. At the start of a solve this changes nothing:
            // Algorithm::initialize has already made every pooled label reusable, or destroyed
            // them all. It matters when a driver starts another run (Driven::reseed): every label
            // of the previous run goes back to the pool, including those the pool holds until the
            // labels extended from them are released (pending_release).
            this->label_pool_.release_all_labels();
            search_.create_start_labels(*this->graph_, &this->label_pool_);
        }

        [[nodiscard]] size_t number_of_waiting_labels() const override {
            return search_.schedule.size();
        }

        /// @brief One phase: at most `max_iterations` steps. Each phase has its own count, for
        ///        the steps and for the memory check (@ref memory_steps_).
        void main_loop() override {
            memory_steps_ = 0;
            run_loop(this->params_.max_iterations);
        }

        /// @brief Runs @ref step until no label is waiting, a limit is reached, or @p max_steps
        ///        steps are done.
        ///
        /// A step takes one label, or, with a pulling schedule, visits one node. Before each
        /// step the memory check runs (@c Algorithm::check_memory). It reads the process's
        /// memory only once every `memory_check_interval` steps, counted by @ref memory_steps_.
        /// A search that is not driven starts that count again at each phase (@ref main_loop).
        /// A driven search keeps counting across its runs: its runs can be shorter than the
        /// interval, and would otherwise never reach a check.
        ///
        /// @param max_steps The most steps this call makes: `max_iterations` for a phase,
        ///                  @c kNoLimit for a driven run.
        /// @return @c true if a step ended the run (@ref SearchContext::should_end_run).
        bool run_loop(size_t max_steps) {
            size_t iteration = 0;
            while (number_of_waiting_labels() > 0 && iteration < max_steps &&
                   !this->should_stop()) {
                if (this->check_memory(memory_steps_)) {
                    break;
                }
                ++iteration;
                ++memory_steps_;
                if (step(
                        search_,
                        context_,
                        [this](const Label<ResourceType>& label) { this->record_solution(label); },
                        [this](parts::ExtensionOutcome outcome) {
                            this->count_extension(outcome);
                        })) {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] std::list<Label<ResourceType>*> labels_at_end_nodes() const override {
            return search_.labels_at_end_nodes(*this->graph_);
        }

        /// @brief Records the paths the labels at the end nodes hold, reading them where they are
        ///        stored: copying them into a list, as @ref labels_at_end_nodes does, would cost an
        ///        allocation per label at every solve.
        void record_remaining_solutions() override {
            search_.for_each_label_at_end_nodes(
                *this->graph_,
                [this](const Label<ResourceType>* label) { this->record_solution(*label); });
        }

        void print_labels() const override { search_.print(*this->graph_); }

        /// @brief Queues again what the schedule's cuts stored aside, and resets its per-node
        ///        counts.
        ///
        /// Called between phases (@c Algorithm::solve), and once more at the end of the solve, so
        /// that labels still stored aside count as waiting and the status reads Truncated.
        /// A driven run also calls it between its phases (@c Driven::main_loop).
        void prepare_next_phase() override { search_.schedule.prepare_next_phase(context_); }

        /// @brief Relieves memory pressure (@c Algorithm::relieve_memory_pressure): the quota
        ///        drops to `memory_pressure_max_labels_per_node`, and the schedule keeps about
        ///        that many labels per node and stores the rest aside for the next phase. From
        ///        the second call on, what the earlier calls stored aside is released first, and
        ///        is lost. Any call makes the result not a proof
        ///        (@c ProofLoss::MemoryPressure).
        void on_memory_pressure() override { this->relieve_memory_pressure(search_, context_); }

        /// @brief Releases the pool, then forgets the containers and the schedule, so that no
        ///        pointer to a released label remains.
        void release_label_memory() override {
            Base::release_label_memory();
            search_.clear();
        }

        /// @brief The arc ids of the path @p label holds, in path order.
        std::vector<size_t> get_path_arc_ids(const Label<ResourceType>& label) override {
            if constexpr (Direction::backward) {
                std::vector<size_t> arc_ids;
                append_suffix_arc_ids(label, &arc_ids);
                return arc_ids;
            } else {
                return prefix_arc_ids(label);
            }
        }

        /// @brief The cost of the path @p label holds: its own going forward; going backward,
        ///        joined with the source's start label (@c detail::SourceJoin).
        double get_path_cost(const Label<ResourceType>& label) const override {
            if constexpr (Direction::backward) {
                return this->source_join_.path_cost(label);
            } else {
                return label.get_cost();
            }
        }

        /// @brief Records the path @p label holds: from a source to its node going forward, from
        ///        its node to a sink going backward.
        void record_solution(const Label<ResourceType>& label) override {
            if constexpr (Direction::backward) {
                this->record_backward_solution(label);
            } else {
                Base::record_solution(label);
            }
        }

        search_type search_;
        SearchContext<ResourceType> context_;
        /// @brief The graph @c search_.completion_bound was computed on; null when it holds none.
        const Graph<ResourceType>* completion_bound_graph_ = nullptr;
        /// @brief The steps counted for the memory check (@ref run_loop). A search that is not
        ///        driven counts from the start of the phase; a driven search counts from the
        ///        start of the solve, across its runs and phases.
        size_t memory_steps_ = 0;
};

}  // namespace rcspp::detail
