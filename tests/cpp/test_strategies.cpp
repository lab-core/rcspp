// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// A strategy of one's own: a descriptor written from the public parts (rcspp::parts) solves in
// every direction it searches, a part of one's own meets its concept, a malformed part is refused
// by the concept it fails, and rcspp::test_support::optimum_problem checks an exact strategy
// against forward Simple.
//
// Its own translation unit: the user strategies instantiate searches nothing else needs.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <type_traits>
#include <vector>

#include "rcspp/rcspp.hpp"
#include "rcspp/test_support/optimum_problem.hpp"
#include "util/random_instance.hpp"

using namespace rcspp;  // NOLINT(google-build-using-namespace)

namespace strategies_test {

using Composed = ResourceTypeComposition<RealResource>;
using List = LabelList<Composed>;

/// @brief Best first forward, first in, first out backward; the library's other parts.
struct BestFirstForward {
        template <typename ResourceType, typename Direction>
        using schedule = std::conditional_t<Direction::backward, parts::FifoSchedule<ResourceType>,
                                            parts::BestFirstSchedule<ResourceType>>;
};

/// @brief An admission rule of one's own: dominance, and at most three labels per node. Not
///        exact, and it says so.
struct AtMostThree {
        static bool is_exact(const parts::AdmissionContext& /*context*/) { return false; }

        template <typename ResourceType, typename NodeView>
        bool admit(const Label<ResourceType>& candidate, NodeView& node,
                   const parts::AdmissionContext& /*context*/) const {
            if (node.is_dominated(candidate) || node.size() >= 3) {
                return false;
            }
            node.evict_dominated_by(candidate);
            return true;
        }
};

/// @brief Simple's order with the rule of at most three labels per node; forward and backward
///        only.
struct SimpleAtMostThree {
        template <typename ResourceType, typename Direction>
        using schedule = parts::FifoSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = AtMostThree;
        static constexpr bool bidirectional = false;
};

/// @brief A schedule that hands out nothing and cannot trim: not a schedule.
struct NotASchedule {
        void initialize(parts::SearchContext<Composed>& /*context*/) {}
        void push(const parts::StoredLabel<Composed>& /*stored*/) {}
        [[nodiscard]] size_t size() const { return 0; }
};

/// @brief An admission rule that does not say whether it is exact.
struct NoExact {
        template <typename ResourceType, typename NodeView>
        bool admit(const Label<ResourceType>& /*candidate*/, NodeView& /*node*/,
                   const parts::AdmissionContext& /*context*/) const {
            return true;
        }
};

/// @brief First in, first out, with a release of the labels stored aside of its own: it erases
///        each through the callable it is handed, by the stored label it holds, and counts them.
template <typename ResourceType>
class CountingReleaseFifo : public parts::FifoSchedule<ResourceType> {
    public:
        static inline size_t erased = 0;

        template <typename EraseCallable>
        void release_stored_aside(detail::SearchContext<ResourceType>& context,
                                  const EraseCallable& erase) {
            static_assert(
                std::is_invocable_v<const EraseCallable&, const parts::StoredLabel<ResourceType>&>,
                "an erase callable takes the stored label");
            parts::FifoSchedule<ResourceType>::release_stored_aside(
                context,
                [&erase](const parts::StoredLabel<ResourceType>& stored) {
                    ++erased;
                    erase(stored);
                });
        }
};

/// @brief Simple's parts, with the schedule above; forward and backward only.
struct SimpleCountingRelease {
        template <typename ResourceType, typename Direction>
        using schedule = CountingReleaseFifo<ResourceType>;
        static constexpr bool bidirectional = false;
};

/// @brief A model with a usable clock, and the params of a solve on it: the clock and its
///        half-way point set, for a bidirectional search.
struct Model {
        test_util::GeneratedInstance built;
        AlgorithmParams<List> params;
};

inline Model model(uint32_t seed) {
    test_util::InstanceConfig config;
    config.num_nodes = 12;
    config.with_time_window = true;
    config.with_capacity = true;
    config.capacity_binds = true;
    config.mixed_sign_costs = true;
    config.seed = seed;
    Model m{.built = test_util::build_instance(config), .params = AlgorithmParams<List>{}};
    m.params.critical_resource_index = m.built.clock_index;
    m.params.half_way_point = m.built.clock_is_usable ? m.built.clock_upper_bound / 2.0 : 0.0;
    return m;
}

/// @brief Best first by cost plus completion bound, keeping every feasible label and storing none
///        at the nodes: with @c max_solutions = k, the k cheapest feasible paths (the docs'
///        example).
struct KCheapest {
        template <typename ResourceType, typename Direction>
        using schedule = parts::BestFirstSchedule<ResourceType, parts::CostPlusBoundKey>;
        template <typename ResourceType, typename Direction>
        using admission = parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = parts::Retain<parts::KeepWhileWaiting>;
        static constexpr bool bidirectional = false;
};

/// @brief The parts and strategies of the docs' "A strategy of one's own", as written there.
struct UniformCost {
        template <typename ResourceType, typename Direction>
        using schedule = parts::BestFirstSchedule<ResourceType, parts::CostKey>;
};

struct CostPlusTwiceBound {
        static constexpr bool reads_completion_bound = true;

        template <typename ResourceType>
        double operator()(const Label<ResourceType>& label,
                          const parts::SearchContext<ResourceType>& context) const {
            return label.get_cost() + 2.0 * context.completion_bound->order_term(label);
        }
};

struct WeightedAStar {
        template <typename ResourceType, typename Direction>
        using schedule = parts::BestFirstSchedule<ResourceType, CostPlusTwiceBound>;
};

struct TwoCheapestChildren {
        template <typename ResourceType>
        void select(std::vector<parts::StoredLabel<ResourceType>>& children,
                    std::vector<parts::StoredLabel<ResourceType>>& rejected,
                    const parts::SearchContext<ResourceType>& /*context*/) const {
            if (children.size() <= 2) {
                return;
            }
            std::vector<double> costs;
            for (const auto& child : children) {
                costs.push_back(child.label->get_cost());
            }
            std::nth_element(costs.begin(), costs.begin() + 1, costs.end());
            const double second_cheapest = costs[1];
            std::vector<parts::StoredLabel<ResourceType>> kept;
            for (const auto& child : children) {
                if (kept.size() < 2 && child.label->get_cost() <= second_cheapest) {
                    kept.push_back(child);
                } else {
                    rejected.push_back(child);
                }
            }
            children = std::move(kept);
        }
};

struct RecordsTheLossOfProof {
        explicit RecordsTheLossOfProof(const AlgorithmBaseParams& /*params*/) {}

        template <typename SearchType>
        bool begin(SearchType& search) {
            search.lose_proof(ProofLoss::HeuristicDriver);
            return true;
        }

        template <typename SearchType>
        bool after_run(SearchType& /*search*/, size_t /*number_of_runs*/) {
            return false;  // one run
        }
};

struct NarrowDive {
        template <typename ResourceType, typename Direction>
        using schedule =
            parts::DepthFirstSchedule<ResourceType, parts::CostKey, TwoCheapestChildren>;
        template <typename ResourceType, typename Direction>
        using admission = parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = parts::Retain<parts::KeepWhileWaiting>;
        using driver = RecordsTheLossOfProof;
};

template <typename ResourceType>
class LastInFirstOut {
    public:
        using Stored = parts::StoredLabel<ResourceType>;
        using Context = parts::SearchContext<ResourceType>;

        void initialize(Context& context) { taken_.reset(context.graph->get_number_of_nodes()); }

        void push(const Stored& stored) { stack_.push_back(stored); }

        [[nodiscard]] size_t size() const { return stack_.size(); }

        Stored next(Context& context) {
            while (!stack_.empty()) {
                const Stored stored = stack_.back();
                stack_.pop_back();
                if (stored.label->dominated) {  // evicted since it was pushed
                    context.pool->release_with_ref_count(stored.label);
                    continue;
                }
                if (taken_.try_take(stored.label->get_end_node()->pos(), *context.quota)) {
                    return stored;
                }
                stored_aside_.store_aside(context, stored);  // over the per-node quota
            }
            return {};  // none left
        }

        void prepare_next_phase(Context& /*context*/) {
            taken_.restart();
            stored_aside_.restore_into([this](const Stored& stored) { push(stored); });
        }

        void trim(Context& context, size_t limit) {  // under memory pressure
            const size_t keep = limit * context.graph->get_number_of_nodes();
            while (stack_.size() > keep) {  // the oldest first
                const Stored stored = stack_.front();
                stack_.pop_front();
                if (stored.label->dominated) {
                    context.pool->release_with_ref_count(stored.label);
                } else {
                    stored_aside_.store_aside(context, stored);
                }
            }
        }

        template <typename EraseCallable>
        void release_stored_aside(Context& context, const EraseCallable& erase) {
            stored_aside_.release(context.pool, erase);
        }

        void clear() {
            stack_.clear();
            stored_aside_.clear();
            taken_.restart();
        }

    private:
        std::deque<Stored> stack_;
        parts::StoredAsideLabels<ResourceType> stored_aside_;
        parts::PerNodeQuota taken_;
};

struct LastInFirstOutSearch {
        template <typename ResourceType, typename Direction>
        using schedule = LastInFirstOut<ResourceType>;
};

/// @brief A descriptor that names its admission rule as a plain type, which would be ignored.
struct PlainAdmission {
        template <typename ResourceType, typename Direction>
        using schedule = parts::FifoSchedule<ResourceType>;
        using admission = AtMostThree;
};

/// @brief The same, written correctly: a template on the resource type and the direction.
struct TemplatedAdmission {
        template <typename ResourceType, typename Direction>
        using schedule = parts::FifoSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = AtMostThree;
};

}  // namespace strategies_test

/// @brief A descriptor that names a templated part as a plain type is refused (it would be
///        ignored); the library's strategies and a correct one are not.
TEST(Strategies, APlainTypePartIsRefused) {
    namespace st = strategies_test;
    static_assert(!detail::NoPlainTypeParts<st::PlainAdmission>);
    static_assert(detail::NoPlainTypeParts<st::TemplatedAdmission>);
    static_assert(detail::NoPlainTypeParts<strategy::Simple>);
    static_assert(detail::NoPlainTypeParts<strategy::AStar>);
    static_assert(detail::NoPlainTypeParts<strategy::Pushing>);
    static_assert(detail::NoPlainTypeParts<strategy::Pulling>);
    static_assert(detail::NoPlainTypeParts<strategy::Greedy>);
    static_assert(detail::NoPlainTypeParts<st::SimpleAtMostThree>);
}

/// @brief The parts of the library meet their concepts; a malformed part fails the concept it
///        breaks, which is the check make_algorithm runs and names in its message.
TEST(Strategies, ThePartsMeetTheirConceptsAndAMalformedPartDoesNot) {
    namespace st = strategies_test;
    using R = st::Composed;
    static_assert(parts::LabelSchedule<parts::FifoSchedule<R>, R>);
    static_assert(parts::LabelSchedule<parts::BestFirstSchedule<R>, R>);
    static_assert(parts::LabelSchedule<parts::SweepSchedule<R, ForwardDirection>, R>);
    static_assert(parts::PullingSchedule<parts::PullSchedule<R, BackwardDirection>, R>);
    static_assert(parts::Admission<parts::DominanceAdmission, R>);
    static_assert(parts::Admission<st::AtMostThree, R>);
    static_assert(parts::Retention<parts::KeepAtNodes<st::List>, R, st::List>);
    static_assert(parts::Observer<parts::NoObserver, R>);

    static_assert(!parts::Schedule<st::NotASchedule, R>, "no trim, no next phase, no clear");
    static_assert(!parts::Admission<st::NoExact, R>, "no exact");

    static_assert(detail::can_search<st::BestFirstForward>(SearchDirection::Bidirectional));
    static_assert(detail::can_search<st::SimpleAtMostThree>(SearchDirection::Backward));
    static_assert(!detail::can_search<st::SimpleAtMostThree>(SearchDirection::Bidirectional));
    static_assert(detail::can_search<strategy::Greedy>(SearchDirection::Backward));
    static_assert(!detail::can_search<strategy::Greedy>(SearchDirection::Bidirectional));
    static_assert(detail::can_search<strategy::Tabu>(SearchDirection::Backward));
    static_assert(!detail::can_search<strategy::Tabu>(SearchDirection::Bidirectional));
    static_assert(std::is_same_v<detail::search_parts_t<strategy::Simple, R, ForwardDirection>,
                                 detail::SearchParts<parts::FifoSchedule<R>>>,
                  "a strategy that names only its schedule gets the exact search's parts");
}

/// @brief A strategy of one's own, from public parts only, solves in every direction, and runs a
///        best-first forward side and a first-in, first-out backward side bidirectionally.
TEST(Strategies, AStrategyOfOnesOwnSolvesInEveryDirection) {
    namespace st = strategies_test;
    auto m = st::model(1);
    for (const auto direction :
         {SearchDirection::Forward, SearchDirection::Backward, SearchDirection::Bidirectional}) {
        auto params = m.params;
        params.direction = direction;
        auto algorithm = m.built.graph->create_algorithm<st::BestFirstForward>(params);
        EXPECT_EQ(algorithm->direction(), direction);
        (void)m.built.graph->solve(algorithm.get());
    }
    auto params = m.params;
    params.direction = SearchDirection::Bidirectional;
    auto algorithm = m.built.graph->create_algorithm<st::BestFirstForward>(params);
    using Sides = detail::BidirectionalLabellingAlgorithm<
        st::Composed,
        st::List,
        RealResource,
        detail::SearchParts<parts::BestFirstSchedule<st::Composed>>,
        detail::SearchParts<parts::FifoSchedule<st::Composed>>>;
    EXPECT_NE(dynamic_cast<Sides*>(algorithm.get()), nullptr);
}

/// @brief The exact strategy of one's own finds forward Simple's optimum in every direction, along
///        paths that replay; so do the library's.
TEST(Strategies, OptimumProblemIsEmptyForExactStrategies) {
    namespace st = strategies_test;
    for (const uint32_t seed : {1U, 2U, 3U}) {
        auto m = st::model(seed);
        EXPECT_EQ(
            rcspp::test_support::optimum_problem<st::BestFirstForward>(*m.built.graph, m.params),
            "")
            << "seed " << seed;
        EXPECT_EQ(rcspp::test_support::optimum_problem<strategy::AStar>(*m.built.graph, m.params),
                  "");
        EXPECT_EQ(rcspp::test_support::optimum_problem<strategy::Pulling>(*m.built.graph, m.params),
                  "");
    }
}

/// @brief A strategy that refuses a direction is refused there, by name; one with an admission rule
///        of its own keeps at most what the rule admits.
TEST(Strategies, ARefusedDirectionAndAnAdmissionOfOnesOwn) {
    namespace st = strategies_test;
    auto m = st::model(2);
    auto params = m.params;
    params.direction = SearchDirection::Bidirectional;
    EXPECT_THROW((void)m.built.graph->create_algorithm<st::SimpleAtMostThree>(params),
                 std::invalid_argument);

    params.direction = SearchDirection::Forward;
    params.release_after_solve = false;
    auto algorithm = m.built.graph->create_algorithm<st::SimpleAtMostThree>(params);
    const auto result = m.built.graph->solve(algorithm.get());
    const auto exact = m.built.graph->solve<strategy::Simple>(m.params);
    ASSERT_FALSE(exact.solutions.empty());
    if (!result.solutions.empty()) {
        EXPECT_GE(result.solutions.front().cost, exact.solutions.front().cost - 1e-9)
            << "an inexact rule never beats the exact optimum";
    }
}

/// @brief On a model whose completion bound is finite (an acyclic one), KCheapest with
///        max_solutions = k returns the k cheapest feasible paths: the first k costs of every
///        feasible path, which Greedy with no budget enumerates.
TEST(Strategies, KCheapestReturnsTheKCheapestPaths) {
    namespace st = strategies_test;
    constexpr size_t kPaths = 5;
    for (const uint32_t seed : {1U, 2U, 3U, 4U}) {
        auto m = st::model(seed);
        const SolveResult every = m.built.graph->solve<strategy::Greedy>(m.params);
        ASSERT_EQ(every.status, AlgorithmStatus::Complete) << "seed " << seed;
        std::vector<double> costs;
        for (const auto& solution : every.solutions) {
            costs.push_back(solution.cost);
        }
        std::sort(costs.begin(), costs.end());

        auto params = m.params;
        params.max_solutions = kPaths;
        auto algorithm = m.built.graph->create_algorithm<st::KCheapest>(params);
        const SolveResult cheapest = m.built.graph->solve(algorithm.get());
        ASSERT_EQ(cheapest.solutions.size(), std::min(kPaths, costs.size())) << "seed " << seed;
        for (size_t i = 0; i < cheapest.solutions.size(); ++i) {
            EXPECT_NEAR(cheapest.solutions[i].cost, costs[i], 1e-9)
                << "seed " << seed << ", path " << i;
            EXPECT_EQ(test_support::path_problem(*m.built.graph, cheapest.solutions[i]), "")
                << "seed " << seed;
        }
    }
}

/// @brief The docs' exact strategies of one's own (a key, a schedule, a schedule's key swapped)
///        find forward Simple's optimum in every direction they search.
TEST(Strategies, TheDocsExactStrategiesFindTheOptimum) {
    namespace st = strategies_test;
    for (const uint32_t seed : {1U, 2U, 3U}) {
        auto m = st::model(seed);
        EXPECT_EQ(test_support::optimum_problem<st::UniformCost>(*m.built.graph, m.params), "")
            << "seed " << seed;
        EXPECT_EQ(test_support::optimum_problem<st::WeightedAStar>(*m.built.graph, m.params), "")
            << "seed " << seed;
        EXPECT_EQ(test_support::optimum_problem<st::LastInFirstOutSearch>(*m.built.graph, m.params),
                  "")
            << "seed " << seed;
    }
}

/// @brief The docs' narrow dive (a child filter of one's own, and a driver that records the loss
///        of proof) returns paths that replay, and never a proof, even when it completes.
TEST(Strategies, TheDocsNarrowDiveIsNeverAProof) {
    namespace st = strategies_test;
    for (const uint32_t seed : {1U, 2U, 3U}) {
        auto m = st::model(seed);
        auto algorithm = m.built.graph->create_algorithm<st::NarrowDive>(m.params);
        const SolveResult result = m.built.graph->solve(algorithm.get());
        for (const auto& solution : result.solutions) {
            EXPECT_EQ(test_support::path_problem(*m.built.graph, solution), "") << "seed " << seed;
        }
        EXPECT_FALSE(result.proven) << "seed " << seed;
    }
}

/// @brief A schedule of one's own erases the labels it stored aside through the callable it is
///        handed, by the stored label: under memory pressure from the second event on, as the
///        library's schedules do, and the solve then reports the pressure.
TEST(Strategies, AScheduleOfOnesOwnErasesByTheStoredLabel) {
    namespace st = strategies_test;
    static_assert(parts::LabelSchedule<st::CountingReleaseFifo<st::Composed>, st::Composed>);
    st::CountingReleaseFifo<st::Composed>::erased = 0;
    for (const uint32_t seed : {1U, 2U, 3U}) {
        auto m = st::model(seed);
        auto params = m.params;
        constexpr double kHugeLimitGiB = 1e9;  // pressure on every check, never a stop
        params.max_memory_gb = kHugeLimitGiB;
        params.memory_pressure_fraction = 0.0;
        params.memory_check_interval = 1;
        params.memory_pressure_max_labels_per_node = 1;
        auto algorithm = m.built.graph->create_algorithm<st::SimpleCountingRelease>(params);
        const auto result = m.built.graph->solve(algorithm.get());
        EXPECT_TRUE(result.memory_pressure_triggered) << "seed " << seed;
    }
    EXPECT_GT(st::CountingReleaseFifo<st::Composed>::erased, 0U)
        << "the labels stored aside were erased through the callable";
}
