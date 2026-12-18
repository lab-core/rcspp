// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// The library strategies that give the dives dominance: strategy::DominanceDive, a dive that keeps
// its labels at the nodes and compares them there, so that it reads the admission rule, and
// strategy::DominanceTabu and strategy::DominanceImprovingTabu, the tabu searches with the same
// admission and retention.
//
// Its own translation unit: these strategies instantiate searches nothing else needs.

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "rcspp/rcspp.hpp"
#include "rcspp/test_support/optimum_problem.hpp"
#include "util/random_instance.hpp"

using namespace rcspp;  // NOLINT(google-build-using-namespace)

namespace dominance_heuristics_test {

using Composed = ResourceTypeComposition<RealResource>;
using List = LabelList<Composed>;

/// @brief A random model with a time window and a binding capacity, and the params of a solve on
///        it, its clock set for a bidirectional search.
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

/// @brief The first path of @p result that does not replay through @p graph's model, described;
///        "" when every path replays.
template <typename GraphType>
std::string first_path_problem(const GraphType& graph, const SolveResult& result) {
    for (const auto& solution : result.solutions) {
        const std::string problem = test_support::path_problem(graph, solution);
        if (!problem.empty()) {
            return problem;
        }
    }
    return "";
}

constexpr uint32_t kSeeds = 6;

/// @brief The tabu searches' budget in these tests: episodes, and no noise on the tenure.
inline AlgorithmParams<List> tabu_params(const Model& m) {
    auto params = m.params;
    params.max_iterations = 20;  // NOLINT(readability-magic-numbers)
    params.tabu_random_noise = false;
    return params;
}

/// @brief Two ways from the source to node 1: directly (arc 0, cost -5), or through node 3
///        (arcs 1 and 2, cost 0 then -3); then one arc to the sink (arc 3, cost 0). At node 1 the
///        label along arc 0 dominates the one through node 3.
inline std::unique_ptr<ResourceGraph<RealResource>> make_dominated_second_path_graph() {
    auto g = std::make_unique<ResourceGraph<RealResource>>();
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_node(0, /*source=*/true, /*sink=*/false);
    g->add_node(1, /*source=*/false, /*sink=*/false);
    g->add_node(2, /*source=*/false, /*sink=*/true);
    g->add_node(3, /*source=*/false, /*sink=*/false);
    g->add_arc<RealResource>(std::make_tuple(-5.0), 0, 1);  // NOLINT(readability-magic-numbers)
    g->add_arc<RealResource>(std::make_tuple(0.0), 0, 3);
    g->add_arc<RealResource>(std::make_tuple(-3.0), 3, 1);  // NOLINT(readability-magic-numbers)
    g->add_arc<RealResource>(std::make_tuple(0.0), 1, 2);
    return g;
}

/// @brief Two arcs from the source to node 1, a cheap one (arc 0, cost -5) and a dearer one
///        (arc 1, cost -3), then one arc to the sink (arc 2, cost 0).
inline std::unique_ptr<ResourceGraph<RealResource>> make_parallel_arcs_graph() {
    auto g = std::make_unique<ResourceGraph<RealResource>>();
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_node(0, /*source=*/true, /*sink=*/false);
    g->add_node(1, /*source=*/false, /*sink=*/false);
    g->add_node(2, /*source=*/false, /*sink=*/true);
    g->add_arc<RealResource>(std::make_tuple(-5.0), 0, 1);  // NOLINT(readability-magic-numbers)
    g->add_arc<RealResource>(std::make_tuple(-3.0), 0, 1);  // NOLINT(readability-magic-numbers)
    g->add_arc<RealResource>(std::make_tuple(0.0), 1, 2);
    return g;
}

/// @brief Whether @p result holds the path along @p arc_ids.
inline bool has_path(const SolveResult& result, const std::vector<size_t>& arc_ids) {
    for (const auto& solution : result.solutions) {
        if (solution.path_arc_ids == arc_ids) {
            return true;
        }
    }
    return false;
}

}  // namespace dominance_heuristics_test

/// @brief With no budget and the exact rule, DominanceDive finds forward Simple's optimum, along
///        paths that replay, in every direction it searches.
TEST(DominanceDiveTest, FindsTheOptimumInEveryDirection) {
    namespace dh = dominance_heuristics_test;
    for (uint32_t seed = 1; seed <= dh::kSeeds; ++seed) {
        auto m = dh::model(seed);
        EXPECT_EQ(test_support::optimum_problem<strategy::DominanceDive>(*m.built.graph, m.params),
                  "")
            << "seed " << seed;
    }
}

/// @brief DominanceDive reads the admission rule: under KBest with k = 1 it keeps fewer labels than
///        under the exact rule on some model, every path it returns replays, and its result is
///        not a proof.
TEST(DominanceDiveTest, ReadsTheKBestRule) {
    namespace dh = dominance_heuristics_test;
    bool fewer_somewhere = false;
    for (uint32_t seed = 1; seed <= dh::kSeeds; ++seed) {
        auto m = dh::model(seed);
        auto exact_params = m.params;
        exact_params.release_after_solve = false;
        auto exact = m.built.graph->create_algorithm<strategy::DominanceDive>(exact_params);
        (void)m.built.graph->solve(exact.get());

        auto kbest_params = exact_params;
        kbest_params.admission_rule = parts::AdmissionRule::KBest;
        kbest_params.max_admitted_labels_per_node = 1;
        auto kbest = m.built.graph->create_algorithm<strategy::DominanceDive>(kbest_params);
        const SolveResult result = m.built.graph->solve(kbest.get());

        EXPECT_EQ(dh::first_path_problem(*m.built.graph, result), "") << "seed " << seed;
        EXPECT_FALSE(result.proven) << "seed " << seed;
        if (result.status == AlgorithmStatus::Complete) {
            EXPECT_EQ(result.proof_lost_by, "relaxed_admission") << "seed " << seed;
        }
        fewer_somewhere = fewer_somewhere || kbest->get_number_of_extended_labels() <
                                                 exact->get_number_of_extended_labels();
    }
    EXPECT_TRUE(fewer_somewhere) << "KBest never changed the work: the rule was not read";
}

/// @brief Under a label budget, DominanceDive ends Truncated and returns the paths it holds at the
///        end nodes, which replay: its first paths come early, so it can be stopped at any time.
TEST(DominanceDiveTest, ABudgetLeavesPathsThatReplay) {
    namespace dh = dominance_heuristics_test;
    bool found_some = false;
    for (uint32_t seed = 1; seed <= dh::kSeeds; ++seed) {
        auto m = dh::model(seed);
        auto params = m.params;
        params.max_iterations = 20;  // NOLINT(readability-magic-numbers): a few dives' worth
        auto uncut = m.built.graph->create_algorithm<strategy::DominanceDive>(m.params);
        const SolveResult full = m.built.graph->solve(uncut.get());
        auto budgeted = m.built.graph->create_algorithm<strategy::DominanceDive>(params);
        const SolveResult cut = m.built.graph->solve(budgeted.get());
        EXPECT_EQ(dh::first_path_problem(*m.built.graph, cut), "") << "seed " << seed;
        EXPECT_FALSE(cut.proven && cut.status != AlgorithmStatus::Complete) << "seed " << seed;
        if (cut.status == AlgorithmStatus::Truncated) {
            found_some = found_some || !cut.solutions.empty();
        } else {
            EXPECT_EQ(cut.status, full.status) << "seed " << seed << ": a budget it did not reach";
        }
    }
    EXPECT_TRUE(found_some) << "no truncated solve returned a path";
}

/// @brief The dominance tabu searches return paths that replay, forward and backward, and refuse
///        a bidirectional search, as every driven strategy does.
TEST(DominanceTabuTest, ItsPathsReplayAndItRefusesBidirectional) {
    namespace dh = dominance_heuristics_test;
    for (uint32_t seed = 1; seed <= dh::kSeeds; ++seed) {
        auto m = dh::model(seed);
        for (const auto direction : {SearchDirection::Forward, SearchDirection::Backward}) {
            auto params = dh::tabu_params(m);
            params.direction = direction;
            auto tabu = m.built.graph->create_algorithm<strategy::DominanceTabu>(params);
            EXPECT_EQ(dh::first_path_problem(*m.built.graph, m.built.graph->solve(tabu.get())), "")
                << "seed " << seed;
            auto improving =
                m.built.graph->create_algorithm<strategy::DominanceImprovingTabu>(params);
            EXPECT_EQ(dh::first_path_problem(*m.built.graph, m.built.graph->solve(improving.get())),
                      "")
                << "seed " << seed;
        }
    }
    auto m = dh::model(1);
    auto params = dh::tabu_params(m);
    params.direction = SearchDirection::Bidirectional;
    EXPECT_THROW((void)m.built.graph->create_algorithm<strategy::DominanceTabu>(params),
                 std::invalid_argument);
    EXPECT_THROW((void)m.built.graph->create_algorithm<strategy::DominanceImprovingTabu>(params),
                 std::invalid_argument);
}

/// @brief DominanceTabu reads the admission rule: under KBest with k = 1 it extends fewer labels
///        than under the exact rule on some model, which Tabu, keeping every label, never does.
TEST(DominanceTabuTest, ReadsTheKBestRule) {
    namespace dh = dominance_heuristics_test;
    bool fewer_somewhere = false;
    for (uint32_t seed = 1; seed <= dh::kSeeds; ++seed) {
        auto m = dh::model(seed);
        auto exact_params = dh::tabu_params(m);
        exact_params.release_after_solve = false;
        auto exact = m.built.graph->create_algorithm<strategy::DominanceTabu>(exact_params);
        (void)m.built.graph->solve(exact.get());

        auto kbest_params = exact_params;
        kbest_params.admission_rule = parts::AdmissionRule::KBest;
        kbest_params.max_admitted_labels_per_node = 1;
        auto kbest = m.built.graph->create_algorithm<strategy::DominanceTabu>(kbest_params);
        const SolveResult result = m.built.graph->solve(kbest.get());
        EXPECT_EQ(dh::first_path_problem(*m.built.graph, result), "") << "seed " << seed;
        EXPECT_FALSE(result.proven) << "seed " << seed;
        fewer_somewhere = fewer_somewhere || kbest->get_number_of_extended_labels() <
                                                 exact->get_number_of_extended_labels();
    }
    EXPECT_TRUE(fewer_somewhere) << "KBest never changed the work: the rule was not read";
}

/// @brief The tabu searches with dominance refuse the default params, whose max_iterations has no
///        limit, as Tabu and ImprovingTabu do.
TEST(DominanceTabuTest, DefaultMaxIterationsThrows) {
    namespace dh = dominance_heuristics_test;
    auto g = dh::make_dominated_second_path_graph();
    const AlgorithmBaseParams params;
    EXPECT_THROW(static_cast<void>(g->solve<strategy::DominanceTabu>(params)),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(g->solve<strategy::DominanceImprovingTabu>(params)),
                 std::invalid_argument);
}

/// @brief Dominance does not carry over from one episode to the next. The first episode finds the
///        path along arcs 0 and 3. With those arcs tabu, the second episode reaches node 1 through
///        node 3: had the first episode's label stayed at node 1, it would have dominated this one,
///        and the second path would be lost.
TEST(DominanceTabuTest, DominanceHoldsWithinOneEpisode) {
    namespace dh = dominance_heuristics_test;
    auto g = dh::make_dominated_second_path_graph();
    AlgorithmBaseParams params;
    params.max_iterations = 2;
    params.tabu_random_noise = false;
    const SolveResult tabu = g->solve<strategy::DominanceTabu>(params);
    EXPECT_TRUE(dh::has_path(tabu, {0, 3}));
    EXPECT_TRUE(dh::has_path(tabu, {1, 2, 3})) << "the second episode lost its path";

    params.max_iterations = 1;  // the construction, then one episode
    const SolveResult improving = g->solve<strategy::DominanceImprovingTabu>(params);
    EXPECT_TRUE(dh::has_path(improving, {0, 3}));
    EXPECT_TRUE(dh::has_path(improving, {1, 2, 3})) << "the episode lost its path";
}

/// @brief A child reached along a tabu arc takes part in dominance before the tabu filter drops
///        it. In the second episode both children of the source reach node 1: the one along tabu
///        arc 0 dominates, and so evicts, the one along arc 1, and is then dropped, so the episode
///        finds no path. Tabu, which keeps every label, finds the path along arcs 1 and 2.
TEST(DominanceTabuTest, ATabuChildStillDominatesItsSiblings) {
    namespace dh = dominance_heuristics_test;
    auto g = dh::make_parallel_arcs_graph();
    AlgorithmBaseParams params;
    params.max_iterations = 2;
    params.tabu_random_noise = false;
    const SolveResult dominance = g->solve<strategy::DominanceTabu>(params);
    EXPECT_TRUE(dh::has_path(dominance, {0, 2}));
    EXPECT_FALSE(dh::has_path(dominance, {1, 2}));
    const SolveResult tabu = g->solve<strategy::Tabu>(params);
    EXPECT_TRUE(dh::has_path(tabu, {1, 2}));
}

/// @brief Building a strategy whose admission ignores admission_rule (Greedy) under a rule other
///        than Exact logs a warning; one that reads the rule (DominanceDive) does not, and neither
///        does Greedy under the exact rule.
TEST(AdmissionRuleWarningTest, WarnsWhenTheStrategyIgnoresTheRule) {
    namespace dh = dominance_heuristics_test;
    auto m = dh::model(1);
    auto kbest = m.params;
    kbest.admission_rule = parts::AdmissionRule::KBest;
    kbest.max_admitted_labels_per_node = 2;
    const auto output_of = [&](auto build) {
        testing::internal::CaptureStdout();
        build();
        return testing::internal::GetCapturedStdout();
    };
    auto& logger = Logger::instance();
    const LogLevel level = logger.level();
    logger.set_level(LogLevel::Warn);
    const std::string greedy =
        output_of([&] { (void)m.built.graph->create_algorithm<strategy::Greedy>(kbest); });
    const std::string dive =
        output_of([&] { (void)m.built.graph->create_algorithm<strategy::DominanceDive>(kbest); });
    const std::string exact =
        output_of([&] { (void)m.built.graph->create_algorithm<strategy::Greedy>(m.params); });
    logger.set_level(level);

    const std::string warning = "admission_rule is not Exact";
    EXPECT_NE(greedy.find(warning), std::string::npos) << greedy;
    EXPECT_EQ(dive.find(warning), std::string::npos) << dive;
    EXPECT_EQ(exact.find(warning), std::string::npos) << exact;
}
