// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// The labelling kernel's schedules, driven by hand: the order they hand labels out in, the
// per-node quota and the trim under each role, and the next phase. Then a search run step by
// step with a schedule, forward and backward.

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

using namespace rcspp;  // NOLINT(google-build-using-namespace)

namespace schedules_test {

using Composed = ResourceTypeComposition<RealResource>;
using Entry = parts::StoredLabel<Composed>;
using Fifo = parts::FifoSchedule<Composed>;

static_assert(parts::LabelSchedule<Fifo, Composed>);
static_assert(!parts::PullingSchedule<Fifo, Composed>);

/// @brief A line 0 -> 1 -> 2 whose one resource is the cost, a pool for its labels, and a
///        context pointing at the fixture's own state.
class Fixture {
    public:
        explicit Fixture(detail::Role role = detail::Role::Single)
            : graph_(std::make_unique<ResourceGraph<RealResource>>()) {
            graph_->add_resource<RealResource>(
                std::make_unique<AdditionExtensionFunction<RealResource>>(),
                std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                std::make_unique<ValueCostFunction<RealResource>>(),
                std::make_unique<ValueDominanceFunction<RealResource>>());
            graph_->add_node(0, /*source=*/true, /*sink=*/false);
            graph_->add_node(1);
            graph_->add_node(2, /*source=*/false, /*sink=*/true);
            graph_->add_arc<RealResource>({1.0}, 0, 1, 1.0);
            graph_->add_arc<RealResource>({1.0}, 1, 2, 1.0);
            graph_->sort_nodes();
            pool_ = std::make_unique<LabelPool<Composed>>(
                std::make_unique<LabelFactory<Composed>>(&graph_->get_resource_factory()));
            context.graph = graph_.get();
            context.pool = pool_.get();
            context.params = &params;
            context.quota = &quota;
            context.completion_bound = &completion_bound;
            context.role = role;
            context.number_of_abandoned_labels = &number_of_abandoned_labels;
        }

        /// @brief An entry for a new label at node @p node_id costing @p cost.
        Entry label(size_t node_id, double cost, bool dominated = false) {
            auto& made = pool_->get_next_label(graph_->get_node(node_id));
            made.get_resource().get_component<RealResource>(0).set_value(cost);
            made.dominated = dominated;
            return {.label = &made, .position = {}};
        }

        /// @brief The labels the pool has handed out and not had back.
        [[nodiscard]] size_t in_use() const {
            return pool_->get_nb_total_labels() - pool_->get_nb_available_labels();
        }

        /// @brief An entry for @p parent's label extended along arc @p arc_id.
        Entry child(const Entry& parent, size_t arc_id) {
            const auto* arc = graph_->get_arc(arc_id);
            auto& made = pool_->get_next_label(arc->destination);
            parent.label->extend(*arc, &made);
            return {.label = &made, .position = {}};
        }

        /// @brief Hands out every label @p schedule has, as costs.
        template <typename ScheduleType>
        std::vector<double> drain(ScheduleType* schedule) {
            std::vector<double> costs;
            for (auto entry = schedule->next(context); entry.label != nullptr;
                 entry = schedule->next(context)) {
                costs.push_back(entry.label->get_cost());
            }
            return costs;
        }

        AlgorithmBaseParams params;
        size_t quota = std::numeric_limits<size_t>::max();
        size_t number_of_abandoned_labels = 0;
        detail::CompletionBound<Composed> completion_bound;
        detail::SearchContext<Composed> context;

    private:
        std::unique_ptr<ResourceGraph<RealResource>> graph_;
        std::unique_ptr<LabelPool<Composed>> pool_;
};

/// @brief Counts the labels a schedule asks to erase from their containers.
struct CountingErase {
        size_t* erased;
        void operator()(const parts::StoredLabel<Composed>& /*stored*/) const { ++*erased; }
};

}  // namespace schedules_test

/// @brief Labels come out in the order they went in; an empty schedule hands out a null label.
TEST(FifoSchedule, HandsLabelsOutFirstInFirstOut) {
    namespace st = schedules_test;
    st::Fixture f;
    st::Fifo fifo;
    fifo.initialize(f.context);
    EXPECT_EQ(fifo.next(f.context).label, nullptr);
    fifo.push(f.label(2, 3.0));
    fifo.push(f.label(1, 1.0));
    fifo.push(f.label(1, 2.0));
    EXPECT_EQ(fifo.size(), 3U);
    EXPECT_EQ(f.drain(&fifo), (std::vector<double>{3.0, 1.0, 2.0}));
    EXPECT_EQ(fifo.size(), 0U);
    EXPECT_EQ(fifo.next(f.context).label, nullptr);
}

/// @brief A label dominated while it waited is released, and the next one handed out instead.
TEST(FifoSchedule, ReleasesADominatedLabelAndGoesOn) {
    namespace st = schedules_test;
    st::Fixture f;
    st::Fifo fifo;
    fifo.initialize(f.context);
    fifo.push(f.label(1, 1.0, /*dominated=*/true));
    fifo.push(f.label(1, 2.0));
    EXPECT_EQ(f.in_use(), 2U);
    EXPECT_EQ(f.drain(&fifo), (std::vector<double>{2.0}));
    EXPECT_EQ(f.in_use(), 1U);
}

/// @brief Over the per-node quota, a label is stored aside and queued again by the next phase,
///        which resets the counts.
TEST(FifoSchedule, StoresAsideWhatTheQuotaCutsUntilTheNextPhase) {
    namespace st = schedules_test;
    st::Fixture f;
    f.quota = 1;
    st::Fifo fifo;
    fifo.initialize(f.context);
    fifo.push(f.label(1, 1.0));
    fifo.push(f.label(1, 2.0));
    fifo.push(f.label(2, 3.0));
    EXPECT_EQ(f.drain(&fifo), (std::vector<double>{1.0, 3.0}));
    EXPECT_EQ(fifo.size(), 0U);
    EXPECT_EQ(f.number_of_abandoned_labels, 0U);

    fifo.prepare_next_phase(f.context);
    EXPECT_EQ(fifo.size(), 1U);
    EXPECT_EQ(f.drain(&fifo), (std::vector<double>{2.0}));
}

/// @brief On a bidirectional side, a label over the quota is counted and dropped: the next phase
///        has nothing to queue again.
TEST(FifoSchedule, ABidirectionalSideAbandonsAndCountsWhatTheQuotaCuts) {
    namespace st = schedules_test;
    st::Fixture f(detail::Role::BidirectionalSide);
    f.quota = 1;
    st::Fifo fifo;
    fifo.initialize(f.context);
    fifo.push(f.label(1, 1.0));
    fifo.push(f.label(1, 2.0));
    EXPECT_EQ(f.drain(&fifo), (std::vector<double>{1.0}));
    EXPECT_EQ(f.number_of_abandoned_labels, 1U);
    EXPECT_EQ(f.in_use(), 2U) << "an abandoned label stays where it is";
    fifo.prepare_next_phase(f.context);
    EXPECT_EQ(fifo.size(), 0U);
}

/// @brief A trim keeps the best labels (one per node here), releases the dominated excess and
///        stores the rest aside; releasing what was stored aside erases and releases it.
TEST(FifoSchedule, ATrimStoresAsideWhatItCuts) {
    namespace st = schedules_test;
    st::Fixture f;
    f.quota = 5;
    st::Fifo fifo;
    fifo.initialize(f.context);
    for (const double cost : {5.0, 1.0, 4.0, 2.0}) {
        fifo.push(f.label(1, cost));
    }
    fifo.push(f.label(1, 0.5, /*dominated=*/true));
    fifo.trim(f.context, 1);
    EXPECT_EQ(fifo.size(), 3U);  // 1 per node, 3 nodes: the three cheapest non-dominated
    EXPECT_EQ(f.in_use(), 4U);   // the dominated one released
    f.quota = 1;                 // as memory pressure tightens it
    EXPECT_EQ(f.drain(&fifo), (std::vector<double>{1.0}));  // the quota of 1 at node 1

    size_t erased = 0;
    fifo.release_stored_aside(f.context, st::CountingErase{&erased});
    EXPECT_EQ(erased, 3U);  // the 5 stored aside by the trim, the 2 and 4 by the quota
    EXPECT_EQ(f.in_use(), 1U);
    fifo.prepare_next_phase(f.context);
    EXPECT_EQ(fifo.size(), 0U);
}

/// @brief On a bidirectional side, a trim counts the non-dominated excess instead of storing it,
///        and there is nothing stored aside to release.
TEST(FifoSchedule, ABidirectionalSideAbandonsWhatATrimCuts) {
    namespace st = schedules_test;
    st::Fixture f(detail::Role::BidirectionalSide);
    st::Fifo fifo;
    fifo.initialize(f.context);
    for (const double cost : {5.0, 1.0, 4.0, 2.0}) {
        fifo.push(f.label(1, cost));
    }
    fifo.push(f.label(1, 0.5, /*dominated=*/true));
    fifo.trim(f.context, 1);
    EXPECT_EQ(fifo.size(), 3U);
    EXPECT_EQ(f.number_of_abandoned_labels, 1U);  // the 5
    EXPECT_EQ(f.in_use(), 4U);
    size_t erased = 0;
    fifo.release_stored_aside(f.context, st::CountingErase{&erased});
    EXPECT_EQ(erased, 0U);
}

/// @brief clear forgets every label and resets the counts.
TEST(FifoSchedule, ClearForgetsEverything) {
    namespace st = schedules_test;
    st::Fixture f;
    f.quota = 1;
    st::Fifo fifo;
    fifo.initialize(f.context);
    fifo.push(f.label(1, 1.0));
    fifo.push(f.label(1, 2.0));
    EXPECT_EQ(f.drain(&fifo), (std::vector<double>{1.0}));
    fifo.push(f.label(1, 3.0));
    fifo.clear();
    EXPECT_EQ(fifo.size(), 0U);
    fifo.prepare_next_phase(f.context);
    EXPECT_EQ(fifo.size(), 0U) << "nothing stored aside survives";
    fifo.push(f.label(1, 4.0));
    EXPECT_EQ(f.drain(&fifo), (std::vector<double>{4.0})) << "the count was reset";
}

/// @brief The per-node quota counts the labels taken at each node until the next phase restarts
///        it.
TEST(PerNodeQuota, CountsTheLabelsTakenAtEachNode) {
    parts::PerNodeQuota quota;
    quota.reset(2);
    EXPECT_TRUE(quota.try_take(0, 2));
    EXPECT_TRUE(quota.try_take(0, 2));
    EXPECT_FALSE(quota.try_take(0, 2));
    EXPECT_TRUE(quota.try_take(1, 2)) << "each node counts on its own";
    EXPECT_FALSE(quota.try_take(1, 0));
    quota.restart();
    EXPECT_TRUE(quota.try_take(0, 1));
}

/// @brief The bound a prune reads, and the one an order reads: -infinity counts as 0 for an
///        order; no bound reads -infinity for a prune and 0 for an order.
TEST(CompletionBound, ReadsTheBoundAndItsOrderTerm) {
    namespace st = schedules_test;
    st::Fixture f;
    const auto entry = f.label(1, 1.0);
    detail::CompletionBound<st::Composed> bound;
    EXPECT_EQ(bound(*entry.label), -std::numeric_limits<double>::infinity())
        << "no bound computed: a prune reads -infinity and prunes nothing";
    EXPECT_EQ(bound.order_term(*entry.label), 0.0);
    bound.by_position = {0.0, 2.5, 0.0};
    EXPECT_EQ(bound(*entry.label), 2.5);
    EXPECT_EQ(bound.order_term(*entry.label), 2.5);
    bound.by_position[1] = -std::numeric_limits<double>::infinity();
    EXPECT_EQ(bound(*entry.label), -std::numeric_limits<double>::infinity());
    EXPECT_EQ(bound.order_term(*entry.label), 0.0);
}

namespace search_step_test {

using Composed = ResourceTypeComposition<RealResource>;
using List = LabelList<Composed>;
constexpr double kInfinity = std::numeric_limits<double>::infinity();

/// @brief Source 0, sink 3. Arcs: 0 -> 3 (5), 0 -> 1 (1), 1 -> 2 (0), 2 -> 3 (1), 1 -> 3 (3), with
///        ids 0 to 4. The optimum, 0 -> 1 -> 2 -> 3, costs 2; the others cost 5 and 4.
inline std::unique_ptr<ResourceGraph<RealResource>> four_nodes() {
    auto graph = std::make_unique<ResourceGraph<RealResource>>();
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<ValueCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    graph->add_node(1);
    graph->add_node(2);
    graph->add_node(3, /*source=*/false, /*sink=*/true);
    graph->add_arc<RealResource>({5.0}, 0, 3, 5.0);
    graph->add_arc<RealResource>({1.0}, 0, 1, 1.0);
    graph->add_arc<RealResource>({0.0}, 1, 2, 0.0);
    graph->add_arc<RealResource>({1.0}, 2, 3, 1.0);
    graph->add_arc<RealResource>({3.0}, 1, 3, 3.0);
    graph->sort_nodes();
    graph->build_csr();
    return graph;
}

/// @brief One search in @p Direction with a first-in, first-out schedule, and what an algorithm
///        would give it: the context, a record callable and a count callable.
template <typename Direction>
class Driven {
    public:
        using Container = detail::directed_container_t<List, Direction>;
        using SearchType = detail::Search<Composed, Direction, Container,
                                          detail::SearchParts<parts::FifoSchedule<Composed>>>;

        explicit Driven(const AlgorithmBaseParams& params)
            : graph_(four_nodes()),
              pool_(std::make_unique<LabelFactory<Composed>>(&graph_->get_resource_factory())),
              params_(params) {}

        /// @brief Runs the search to its end, or until a step says a budget is spent.
        ///
        /// @return Whether a budget was spent.
        bool run() {
            search.reset(graph_->get_number_of_nodes(),
                         detail::make_directed_container<Direction>(List{}));
            context = {.graph = graph_.get(),
                       .pool = &pool_,
                       .params = &params_,
                       .upper_bound = kInfinity,
                       .incumbent = &incumbent_,
                       .quota = &quota_,
                       .solutions = &solutions_,
                       .completion_bound = &search.completion_bound};
            search.schedule.initialize(context);
            search.create_start_labels(*graph_, &pool_);
            const auto record = [this](const Label<Composed>& label) {
                std::vector<size_t> arc_ids;
                if constexpr (Direction::backward) {
                    append_suffix_arc_ids(label, &arc_ids);
                } else {
                    arc_ids = prefix_arc_ids(label);
                }
                solutions_.insert(Solution(label.get_cost(), {}, arc_ids));
                recorded.push_back(label.get_cost());
            };
            const auto count = [this](parts::ExtensionOutcome /*outcome*/) { ++extensions; };
            while (search.schedule.size() > 0) {
                if (detail::step(search, context, record, count)) {
                    return true;
                }
            }
            return false;
        }

        /// @brief The costs of the labels left at the end nodes of @p Direction.
        [[nodiscard]] std::vector<double> end_node_costs() const {
            std::vector<double> costs;
            for (const auto* label : search.labels_at_end_nodes(*graph_)) {
                costs.push_back(label->get_cost());
            }
            return costs;
        }

        /// @brief The costs of the labels left at node @p node_id.
        [[nodiscard]] std::vector<double> costs_at(size_t node_id) const {
            std::vector<double> costs;
            for (const auto* label : search.labels.labels_at(graph_->get_node(node_id)->pos())) {
                costs.push_back(label->get_cost());
            }
            return costs;
        }

        [[nodiscard]] const std::unordered_set<Solution>& solutions() const { return solutions_; }
        [[nodiscard]] bool ref_counts_consistent() const {
            return pool_.check_ref_count_consistency();
        }

        SearchType search;
        detail::SearchContext<Composed> context;
        std::vector<double> recorded;
        size_t extensions = 0;

    private:
        std::unique_ptr<ResourceGraph<RealResource>> graph_;
        LabelPool<Composed> pool_;
        AlgorithmBaseParams params_;
        double incumbent_ = kInfinity;
        size_t quota_ = std::numeric_limits<size_t>::max();
        std::unordered_set<Solution> solutions_;
};

}  // namespace search_step_test

/// @brief Run step by step, a forward search keeps the non-dominated labels at each node, records
///        nothing during the search, and extends every label once along each of its arcs.
TEST(Search, AForwardSearchKeepsTheNonDominatedLabels) {
    namespace sst = search_step_test;
    sst::Driven<ForwardDirection> driven{AlgorithmBaseParams{}};
    EXPECT_FALSE(driven.run());
    EXPECT_EQ(driven.end_node_costs(), (std::vector<double>{2.0}));
    EXPECT_EQ(driven.costs_at(1), (std::vector<double>{1.0}));
    EXPECT_EQ(driven.costs_at(2), (std::vector<double>{1.0}));
    EXPECT_TRUE(driven.recorded.empty());
    EXPECT_EQ(driven.extensions, 5U);   // 2 arcs out of 0, 2 out of 1, 1 out of 2
    EXPECT_EQ(driven.search.work, 5U);  // the labels at the sink are not extended
    EXPECT_TRUE(driven.ref_counts_consistent());
}

/// @brief With dominated solutions returned, each end-node label is recorded when it is taken,
///        the cheapest among them; a step says the budget is spent once max_solutions are
///        recorded.
TEST(Search, EndNodeLabelsAreRecordedWhenTakenUntilTheBudgetIsSpent) {
    namespace sst = search_step_test;
    AlgorithmBaseParams params;
    params.return_dominated_solutions = true;
    params.max_solutions = 1000;
    sst::Driven<ForwardDirection> driven{params};
    EXPECT_FALSE(driven.run());
    ASSERT_GE(driven.recorded.size(), 2U);
    EXPECT_EQ(*std::ranges::min_element(driven.recorded), 2.0);
    EXPECT_EQ(driven.solutions().size(), driven.recorded.size());
    EXPECT_TRUE(driven.solutions().contains(Solution(2.0, {}, {1, 2, 3})));

    params.max_solutions = 1;
    sst::Driven<ForwardDirection> stopped{params};
    EXPECT_TRUE(stopped.run());
    EXPECT_EQ(stopped.recorded.size(), 1U);
    EXPECT_GT(stopped.search.schedule.size(), 0U) << "the stop leaves labels to take";
    EXPECT_TRUE(stopped.ref_counts_consistent());
}

/// @brief Run step by step backward, the search ends at the source with the optimum, whose path
///        reads from the source to the sink.
TEST(Search, ABackwardSearchEndsAtTheSourceWithTheOptimum) {
    namespace sst = search_step_test;
    AlgorithmBaseParams params;
    params.return_dominated_solutions = true;
    params.max_solutions = 1000;
    sst::Driven<BackwardDirection> driven{params};
    EXPECT_FALSE(driven.run());
    EXPECT_EQ(driven.end_node_costs(), (std::vector<double>{2.0}));
    ASSERT_FALSE(driven.recorded.empty());
    EXPECT_EQ(*std::ranges::min_element(driven.recorded), 2.0);
    EXPECT_TRUE(driven.solutions().contains(Solution(2.0, {}, {1, 2, 3})));
    EXPECT_TRUE(driven.ref_counts_consistent());
}

namespace best_first_test {

using Composed = ResourceTypeComposition<RealResource>;
using BestFirst = parts::BestFirstSchedule<Composed>;
using Cheapest = parts::BestFirstSchedule<Composed, parts::CostKey>;

static_assert(parts::LabelSchedule<BestFirst, Composed>);
static_assert(parts::LabelSchedule<Cheapest, Composed>);
static_assert(parts::reads_completion_bound_v<BestFirst> &&
              !parts::reads_completion_bound_v<Cheapest> &&
              !parts::reads_completion_bound_v<parts::FifoSchedule<Composed>>);

/// @brief Hands out every label @p schedule has, as (node id, cost) pairs.
template <typename ScheduleType>
std::vector<std::pair<size_t, double>> drain(ScheduleType* schedule,
                                             detail::SearchContext<Composed>& context) {
    std::vector<std::pair<size_t, double>> out;
    for (auto entry = schedule->next(context); entry.label != nullptr;
         entry = schedule->next(context)) {
        out.emplace_back(entry.label->get_end_node()->id, entry.label->get_cost());
    }
    return out;
}

}  // namespace best_first_test

/// @brief Labels come out lowest key first, the key being the cost plus the bound at the
///        label's node; among equal keys the older label first. CostKey orders by cost alone.
TEST(BestFirstSchedule, HandsLabelsOutLowestKeyFirstOlderFirstOnTies) {
    namespace st = schedules_test;
    namespace bft = best_first_test;
    st::Fixture f;
    f.completion_bound.by_position = {0.0, 10.0, 0.0};

    bft::BestFirst best_first;
    best_first.initialize(f.context);
    EXPECT_EQ(best_first.next(f.context).label, nullptr);
    bft::Cheapest cheapest;
    cheapest.initialize(f.context);
    for (const auto& [node_id, cost] :
         std::vector<std::pair<size_t, double>>{{1, 1.0}, {2, 3.0}, {1, 0.5}, {0, 3.0}}) {
        const auto entry = f.label(node_id, cost);
        best_first.push(entry);
        cheapest.push(entry);
    }
    EXPECT_EQ(best_first.size(), 4U);
    // Keys 11, 3, 10.5, 3: the two of key 3 in creation order, then 10.5, then 11.
    EXPECT_EQ(bft::drain(&best_first, f.context),
              (std::vector<std::pair<size_t, double>>{{2, 3.0}, {0, 3.0}, {1, 0.5}, {1, 1.0}}));
    EXPECT_EQ(bft::drain(&cheapest, f.context),
              (std::vector<std::pair<size_t, double>>{{1, 0.5}, {1, 1.0}, {2, 3.0}, {0, 3.0}}));
}

/// @brief A failed bound (-infinity, a negative-cost cycle) counts as 0 in the order.
TEST(BestFirstSchedule, AFailedBoundCountsAsZero) {
    namespace st = schedules_test;
    namespace bft = best_first_test;
    st::Fixture f;
    f.completion_bound.by_position = {0.0, -std::numeric_limits<double>::infinity(), 0.0};
    bft::BestFirst best_first;
    best_first.initialize(f.context);
    best_first.push(f.label(2, 2.0));
    best_first.push(f.label(1, 3.0));
    best_first.push(f.label(1, 1.0));
    EXPECT_EQ(bft::drain(&best_first, f.context),
              (std::vector<std::pair<size_t, double>>{{1, 1.0}, {2, 2.0}, {1, 3.0}}));
}

/// @brief Over the quota a label is stored aside until the next phase, or, on a bidirectional
///        side, counted and dropped; a dominated one is released.
TEST(BestFirstSchedule, CutsWhatTheQuotaCutsAsTheRoleSays) {
    namespace st = schedules_test;
    namespace bft = best_first_test;
    for (const auto role : {detail::Role::Single, detail::Role::BidirectionalSide}) {
        st::Fixture f(role);
        f.quota = 1;
        bft::BestFirst best_first;
        best_first.initialize(f.context);
        best_first.push(f.label(1, 2.0));
        best_first.push(f.label(1, 1.0));
        best_first.push(f.label(1, 0.5, /*dominated=*/true));
        EXPECT_EQ(bft::drain(&best_first, f.context),
                  (std::vector<std::pair<size_t, double>>{{1, 1.0}}));
        EXPECT_EQ(f.in_use(), 2U) << "the dominated label is released";
        best_first.prepare_next_phase(f.context);
        if (role == detail::Role::Single) {
            EXPECT_EQ(f.number_of_abandoned_labels, 0U);
            EXPECT_EQ(bft::drain(&best_first, f.context),
                      (std::vector<std::pair<size_t, double>>{{1, 2.0}}));
        } else {
            EXPECT_EQ(f.number_of_abandoned_labels, 1U);
            EXPECT_EQ(best_first.size(), 0U);
        }
    }
}

/// @brief A trim keeps the best labels: of the excess, best first, the dominated are released and
///        the rest stored aside (released on request) or abandoned and counted. Below the cap
///        nothing is trimmed.
TEST(BestFirstSchedule, ATrimCutsAsTheRoleSays) {
    namespace st = schedules_test;
    namespace bft = best_first_test;
    for (const auto role : {detail::Role::Single, detail::Role::BidirectionalSide}) {
        st::Fixture f(role);
        f.quota = 5;
        bft::BestFirst best_first;
        best_first.initialize(f.context);
        for (const double cost : {5.0, 1.0, 4.0, 2.0}) {
            best_first.push(f.label(1, cost));
        }
        best_first.push(f.label(1, 0.5, /*dominated=*/true));
        best_first.trim(f.context, 1);
        EXPECT_EQ(best_first.size(), 3U);  // one per node, three nodes
        EXPECT_EQ(f.in_use(), 4U);         // the dominated one released
        f.quota = 1;                       // as memory pressure tightens it
        EXPECT_EQ(bft::drain(&best_first, f.context),
                  (std::vector<std::pair<size_t, double>>{{1, 1.0}}));
        size_t erased = 0;
        best_first.release_stored_aside(f.context, st::CountingErase{&erased});
        if (role == detail::Role::Single) {
            EXPECT_EQ(erased, 3U);  // the 5 by the trim, the 2 and the 4 by the quota
            EXPECT_EQ(f.in_use(), 1U);
        } else {
            EXPECT_EQ(erased, 0U);
            EXPECT_EQ(f.number_of_abandoned_labels, 3U);
        }
    }

    st::Fixture f;
    bft::BestFirst best_first;
    best_first.initialize(f.context);
    best_first.push(f.label(1, 1.0));
    best_first.push(f.label(2, 2.0));
    best_first.trim(f.context, 1);
    EXPECT_EQ(best_first.size(), 2U) << "under the cap: nothing trimmed";
}

/// @brief clear forgets every label and resets the counts.
TEST(BestFirstSchedule, ClearForgetsEverything) {
    namespace st = schedules_test;
    namespace bft = best_first_test;
    st::Fixture f;
    f.quota = 1;
    bft::BestFirst best_first;
    best_first.initialize(f.context);
    best_first.push(f.label(1, 1.0));
    best_first.push(f.label(1, 2.0));
    EXPECT_EQ(bft::drain(&best_first, f.context),
              (std::vector<std::pair<size_t, double>>{{1, 1.0}}));
    best_first.push(f.label(1, 3.0));
    best_first.clear();
    EXPECT_EQ(best_first.size(), 0U);
    best_first.prepare_next_phase(f.context);
    EXPECT_EQ(best_first.size(), 0U) << "nothing stored aside survives";
    best_first.push(f.label(1, 4.0));
    EXPECT_EQ(bft::drain(&best_first, f.context),
              (std::vector<std::pair<size_t, double>>{{1, 4.0}}))
        << "the count was reset";
}

/// @brief One Bellman-Ford run over each arc's share of the cost fills the bound by node
///        position: to the sinks for a forward search, from the sources for a backward one; a
///        negative-cost cycle leaves minus infinity everywhere.
TEST(CompletionBound, FillTheBoundFromOneBellmanFordRun) {
    namespace sst = search_step_test;
    auto graph = sst::four_nodes();
    EXPECT_EQ(detail::compute_completion_bound<ForwardDirection>(*graph).by_position,
              (std::vector<double>{2.0, 1.0, 1.0, 0.0}));
    EXPECT_EQ(detail::compute_completion_bound<BackwardDirection>(*graph).by_position,
              (std::vector<double>{0.0, 1.0, 1.0, 2.0}));

    auto cyclic = std::make_unique<ResourceGraph<RealResource>>();
    cyclic->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                       std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                       std::make_unique<ValueCostFunction<RealResource>>(),
                                       std::make_unique<ValueDominanceFunction<RealResource>>());
    cyclic->add_node(0, /*source=*/true, /*sink=*/false);
    cyclic->add_node(1);
    cyclic->add_node(2);
    cyclic->add_node(3, /*source=*/false, /*sink=*/true);
    cyclic->add_arc<RealResource>({0.0}, 0, 1, 0.0);
    cyclic->add_arc<RealResource>({-1.0}, 1, 2, -1.0);
    cyclic->add_arc<RealResource>({-1.0}, 2, 1, -1.0);
    cyclic->add_arc<RealResource>({0.0}, 2, 3, 0.0);
    cyclic->sort_nodes();
    EXPECT_EQ(detail::compute_completion_bound<ForwardDirection>(*cyclic).by_position,
              (std::vector<double>(4, -std::numeric_limits<double>::infinity())));
}

namespace dfs_test {

using Composed = ResourceTypeComposition<RealResource>;
using Dfs = parts::DepthFirstSchedule<Composed>;

static_assert(parts::LabelSchedule<Dfs, Composed>);
static_assert(parts::PlacesChildren<Dfs, Composed>);
static_assert(!parts::PlacesChildren<parts::FifoSchedule<Composed>, Composed>);
static_assert(
    !parts::reads_completion_bound_v<Dfs> &&
    parts::reads_completion_bound_v<parts::DepthFirstSchedule<Composed, parts::CostPlusBoundKey>>);

/// @brief Drops every child costing 2 or more.
struct DropsTheDear {
        void select(std::vector<parts::StoredLabel<Composed>>& children,
                    std::vector<parts::StoredLabel<Composed>>& rejected,
                    const detail::SearchContext<Composed>& /*context*/) const {
            for (const auto& child : children) {
                if (child.label->get_cost() >= 2.0) {
                    rejected.push_back(child);
                }
            }
            std::erase_if(children,
                          [](const auto& child) { return child.label->get_cost() >= 2.0; });
        }
};

/// @brief The nodes of the labels a search extends, in the order it extends them.
inline std::vector<size_t>& extended() {
    static std::vector<size_t> nodes;
    return nodes;
}

/// @brief Records the node of each label extended, once per label.
struct RecordsTheLabelsExtended {
        template <typename ResourceType>
        void on_extension(const Label<ResourceType>& label, const Arc<ResourceType>& /*arc*/,
                          parts::ExtensionOutcome /*outcome*/) {
            if (last != &label) {
                extended().push_back(label.get_end_node()->id);
                last = &label;
            }
        }
        const void* last = nullptr;
};

/// @brief A dive: depth first, every label kept, nothing behind; it records what it extends.
struct Dive {
        template <typename ResourceType, typename Direction>
        using schedule = parts::DepthFirstSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = parts::Retain<parts::KeepWhileWaiting>;
        template <typename ResourceType, typename Direction>
        using observer = RecordsTheLabelsExtended;
        static constexpr bool backward = false;
        static constexpr bool bidirectional = false;
};

}  // namespace dfs_test

/// @brief Labels pushed and not placed (the start labels) come out in the order pushed; a label's
///        children, once placed, come out next, cheapest first and in their order on ties, each
///        child's own children before its next sibling.
TEST(DepthFirstSchedule, HandsOutEachLabelsChildrenCheapestFirstBeforeTheirSiblings) {
    namespace st = schedules_test;
    namespace bft = best_first_test;
    st::Fixture f;
    dfs_test::Dfs dfs;
    dfs.initialize(f.context);
    EXPECT_EQ(dfs.next(f.context).label, nullptr);
    dfs.push(f.label(0, 0.0));
    dfs.push(f.label(0, 9.0));
    EXPECT_EQ(dfs.size(), 2U);
    EXPECT_EQ(dfs.next(f.context).label->get_cost(), 0.0);

    dfs.push(f.label(1, 3.0));
    dfs.push(f.label(1, 1.0));
    dfs.push(f.label(2, 1.0));
    dfs.place_children(f.context, parts::IgnoreErase<st::Composed>{});
    EXPECT_EQ(dfs.size(), 4U);
    const auto first = dfs.next(f.context);
    EXPECT_EQ(first.label->get_end_node()->id, 1U);
    EXPECT_EQ(first.label->get_cost(), 1.0);

    dfs.push(f.label(2, 0.5));
    dfs.place_children(f.context, parts::IgnoreErase<st::Composed>{});
    EXPECT_EQ(bft::drain(&dfs, f.context),
              (std::vector<std::pair<size_t, double>>{{2, 0.5}, {2, 1.0}, {1, 3.0}, {0, 9.0}}));
}

/// @brief The children the filter drops are released when they are placed; the others keep
///        their order.
TEST(DepthFirstSchedule, ReleasesTheChildrenTheFilterDrops) {
    namespace st = schedules_test;
    namespace bft = best_first_test;
    st::Fixture f;
    parts::DepthFirstSchedule<dfs_test::Composed, parts::CostKey, dfs_test::DropsTheDear> dfs;
    dfs.initialize(f.context);
    for (const double cost : {2.0, 1.5, 4.0, 0.5}) {
        dfs.push(f.label(1, cost));
    }
    dfs.place_children(f.context, parts::IgnoreErase<st::Composed>{});
    EXPECT_EQ(f.in_use(), 2U);
    EXPECT_EQ(bft::drain(&dfs, f.context),
              (std::vector<std::pair<size_t, double>>{{1, 0.5}, {1, 1.5}}));
}

/// @brief A dropped child is erased from its node, unless a sibling's admission already evicted
///        it (it is dominated, and no longer there): that one is only released.
TEST(DepthFirstSchedule, ErasesOnlyTheDroppedChildrenStillAtTheirNode) {
    namespace st = schedules_test;
    namespace bft = best_first_test;
    st::Fixture f;
    parts::DepthFirstSchedule<dfs_test::Composed, parts::CostKey, dfs_test::DropsTheDear> dfs;
    dfs.initialize(f.context);
    dfs.push(f.label(1, 2.0, /*dominated=*/true));
    dfs.push(f.label(1, 1.5));
    dfs.push(f.label(1, 4.0));
    size_t erased = 0;
    dfs.place_children(f.context, [&erased](const auto& /*position*/) { ++erased; });
    EXPECT_EQ(erased, 1U) << "the label at 4 is erased; the dominated one at 2 is not";
    EXPECT_EQ(f.in_use(), 1U) << "both dropped children are released";
    EXPECT_EQ(bft::drain(&dfs, f.context), (std::vector<std::pair<size_t, double>>{{1, 1.5}}));
}

/// @brief The tabu filter drops a child reached along a soft arc, unless every child is; with
///        no mask, or none soft, it keeps every child.
TEST(TabuChildFilter, DropsTabuChildrenUnlessEveryChildIsTabu) {
    namespace st = schedules_test;
    st::Fixture f;
    const auto source = f.label(0, 0.0);
    const auto at_one = f.child(source, 0);
    const auto at_two = f.child(at_one, 1);
    const parts::TabuChildFilter filter;
    const auto select = [&](const ArcMask* mask) {
        f.context.arc_mask = mask;
        std::vector<st::Entry> children{at_one, at_two};
        std::vector<st::Entry> rejected;
        filter.select(children, rejected, f.context);
        return std::make_pair(children.size(), rejected.size());
    };
    EXPECT_EQ(select(nullptr), std::make_pair(size_t{2}, size_t{0}));
    ArcMask mask(2);
    EXPECT_EQ(select(&mask), std::make_pair(size_t{2}, size_t{0}));

    mask.set(0, ArcMask::State::Soft);
    f.context.arc_mask = &mask;
    std::vector<st::Entry> children{at_one, at_two};
    std::vector<st::Entry> rejected;
    filter.select(children, rejected, f.context);
    ASSERT_EQ(children.size(), 1U);
    EXPECT_EQ(children.front().label, at_two.label);
    ASSERT_EQ(rejected.size(), 1U);
    EXPECT_EQ(rejected.front().label, at_one.label);

    mask.set(1, ArcMask::State::Soft);  // every child tabu: aspiration keeps them all
    EXPECT_EQ(select(&mask), std::make_pair(size_t{2}, size_t{0}));
}

/// @brief Over the quota a label is stored aside until the next phase, or, on a bidirectional
///        side, counted and dropped; a dominated one is released.
TEST(DepthFirstSchedule, CutsWhatTheQuotaCutsAsTheRoleSays) {
    namespace st = schedules_test;
    namespace bft = best_first_test;
    for (const auto role : {detail::Role::Single, detail::Role::BidirectionalSide}) {
        st::Fixture f(role);
        f.quota = 1;
        dfs_test::Dfs dfs;
        dfs.initialize(f.context);
        dfs.push(f.label(1, 2.0));
        dfs.push(f.label(1, 1.0));
        dfs.push(f.label(1, 0.5, /*dominated=*/true));
        dfs.place_children(f.context, parts::IgnoreErase<st::Composed>{});
        EXPECT_EQ(bft::drain(&dfs, f.context), (std::vector<std::pair<size_t, double>>{{1, 1.0}}));
        EXPECT_EQ(f.in_use(), 2U) << "the dominated label is released";
        dfs.prepare_next_phase(f.context);
        if (role == detail::Role::Single) {
            EXPECT_EQ(f.number_of_abandoned_labels, 0U);
            EXPECT_EQ(bft::drain(&dfs, f.context),
                      (std::vector<std::pair<size_t, double>>{{1, 2.0}}));
        } else {
            EXPECT_EQ(f.number_of_abandoned_labels, 1U);
            EXPECT_EQ(dfs.size(), 0U);
        }
    }
}

/// @brief A trim keeps the labels to be handed out first, and cuts those a dive would reach last;
///        below the cap nothing is trimmed; clear forgets everything.
TEST(DepthFirstSchedule, ATrimCutsTheLabelsReachedLast) {
    namespace st = schedules_test;
    namespace bft = best_first_test;
    st::Fixture f;
    dfs_test::Dfs dfs;
    dfs.initialize(f.context);
    for (const double cost : {1.0, 2.0, 3.0, 4.0}) {
        dfs.push(f.label(1, cost));
    }
    dfs.trim(f.context, 1);  // one per node, three nodes
    EXPECT_EQ(dfs.size(), 3U);
    EXPECT_EQ(bft::drain(&dfs, f.context),
              (std::vector<std::pair<size_t, double>>{{1, 1.0}, {1, 2.0}, {1, 3.0}}));
    size_t erased = 0;
    dfs.release_stored_aside(f.context, st::CountingErase{&erased});
    EXPECT_EQ(erased, 1U);
    EXPECT_EQ(f.in_use(), 3U);

    dfs.push(f.label(1, 5.0));
    dfs.trim(f.context, 1);
    EXPECT_EQ(dfs.size(), 1U) << "under the cap: nothing trimmed";
    dfs.clear();
    EXPECT_EQ(dfs.size(), 0U);
    EXPECT_EQ(dfs.next(f.context).label, nullptr);
}

/// @brief A dive takes the cheapest child first, goes back to the last label still waiting at a
///        dead end, records each path to the sink when it takes its label, and keeps nothing
///        behind: once the solve ends, every label is back in the pool.
TEST(Search, ADiveTakesTheCheapestChildFirstAndKeepsNothingBehind) {
    auto graph = std::make_unique<ResourceGraph<RealResource>>();
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<ValueCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    for (size_t node = 1; node <= 4; ++node) {
        graph->add_node(node);
    }
    graph->add_node(5, /*source=*/false, /*sink=*/true);
    // 0 -> 2 is cheaper than 0 -> 1; from 2, 3 is cheaper than 4, a dead end.
    for (const auto& [origin, destination, cost] :
         std::vector<std::tuple<size_t, size_t, double>>{{0, 1, 2.0},
                                                         {0, 2, 1.0},
                                                         {2, 3, 1.0},
                                                         {2, 4, 3.0},
                                                         {3, 5, 1.0},
                                                         {1, 5, 1.0}}) {
        graph->add_arc<RealResource>({cost}, origin, destination, cost);
    }
    AlgorithmParams<LabelList<dfs_test::Composed>> params;
    params.release_after_solve = false;
    auto dive = graph->create_algorithm<dfs_test::Dive>(params);
    dfs_test::extended().clear();
    const SolveResult result = graph->solve(dive.get(),
                                            std::numeric_limits<double>::infinity(),
                                            /*preprocess=*/false);
    EXPECT_EQ(dfs_test::extended(), (std::vector<size_t>{0, 2, 3, 1}));
    EXPECT_EQ(result.status, AlgorithmStatus::Complete);
    ASSERT_EQ(result.solutions.size(), 2U);
    EXPECT_EQ(result.solutions[0].cost, 3.0);
    EXPECT_EQ(result.solutions[1].cost, 3.0);
    EXPECT_EQ(dive->get_number_of_extended_labels(), 6U);
    const auto& pool = dive->get_label_pool();
    EXPECT_EQ(pool.get_nb_available_labels(), pool.get_nb_total_labels())
        << "a label is left behind";
    EXPECT_TRUE(pool.check_ref_count_consistency());
}

namespace node_queues_test {

using Composed = ResourceTypeComposition<RealResource>;
using Forward = parts::NodeQueues<Composed, ForwardDirection>;
using Backward = parts::NodeQueues<Composed, BackwardDirection>;

/// @brief The positions a sweep of @p number_of_nodes visits from its first, @p steps times, with a
///        `*` after a position reached by wrapping around.
template <typename QueuesType>
std::string sweep(size_t number_of_nodes, size_t steps) {
    QueuesType queues;
    queues.reset(number_of_nodes);
    std::string out = std::to_string(queues.node_position());
    for (size_t i = 0; i < steps; ++i) {
        const bool wrapped = queues.move_to_next_node();
        out += " " + std::to_string(queues.node_position()) + (wrapped ? "*" : "");
    }
    return out;
}

}  // namespace node_queues_test

/// @brief A forward sweep visits ascending positions, a backward one descending, each wrapping
///        around to its start; a new solve starts at the sweep's first position.
TEST(NodeQueues, SweepAscendingForwardAndDescendingBackward) {
    namespace nqt = node_queues_test;
    EXPECT_EQ(nqt::sweep<nqt::Forward>(3, 4), "0 1 2 0* 1");
    EXPECT_EQ(nqt::sweep<nqt::Backward>(3, 4), "2 1 0 2* 1");
}

/// @brief A cut keeps a node's cheapest labels; of the excess it releases the dominated ones and
///        stores the others aside (queued again by the next phase), or, on a bidirectional side,
///        counts them.
TEST(NodeQueues, ACutStoresAsideOrAbandonsAsTheRoleSays) {
    namespace st = schedules_test;
    namespace nqt = node_queues_test;
    for (const auto role : {detail::Role::Single, detail::Role::BidirectionalSide}) {
        st::Fixture f(role);
        nqt::Forward queues;
        queues.reset(3);
        for (const double cost : {3.0, 1.0, 2.0}) {
            queues.push(f.label(0, cost));
        }
        queues.push(f.label(0, 0.5, /*dominated=*/true));
        queues.cut_to(f.context, 1);
        ASSERT_EQ(queues.current().size(), 1U);
        EXPECT_EQ(queues.current().front().label->get_cost(), 1.0);
        EXPECT_EQ(queues.size(), 1U);
        EXPECT_EQ(f.in_use(), 3U) << "the dominated label is released";
        queues.restore_stored_aside();
        if (role == detail::Role::Single) {
            EXPECT_EQ(queues.size(), 3U) << "the two stored aside are back";
            EXPECT_EQ(f.number_of_abandoned_labels, 0U);
        } else {
            EXPECT_EQ(queues.size(), 1U);
            EXPECT_EQ(f.number_of_abandoned_labels, 2U);
        }
    }
}
