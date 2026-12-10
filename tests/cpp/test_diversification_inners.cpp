// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// strategy::Diversification<Inner> with inner strategies other than Greedy: a labelling search
// (AStar), a dive with dominance (DominanceDive), a bound-guided dive (BoundGuidedGreedy) and a
// driven search (Tabu). Each returns distinct paths that replay, and never a proof.
//
// Its own translation unit: each inner strategy instantiates a DiversificationSearch nothing else
// needs.

#include <gtest/gtest.h>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "rcspp/rcspp.hpp"
#include "rcspp/test_support/optimum_problem.hpp"
#include "util/random_instance.hpp"

using namespace rcspp;  // NOLINT(google-build-using-namespace)

namespace diversification_inners_test {

using Composed = ResourceTypeComposition<RealResource>;
using List = LabelList<Composed>;

constexpr uint32_t kSeeds = 4;
constexpr size_t kInnerSolves = 6;

inline test_util::GeneratedInstance model(uint32_t seed) {
    test_util::InstanceConfig config;
    config.num_nodes = 12;
    config.with_time_window = true;
    config.with_capacity = true;
    config.capacity_binds = true;
    config.mixed_sign_costs = true;
    config.seed = seed;
    return test_util::build_instance(config);
}

/// @brief Solves each model with Diversification<Inner>, and checks every result: its paths
///        replay and are distinct, it holds at most @c kInnerSolves of them, and it is not a
///        proof. Returns how many paths the solves found in all.
template <typename Inner>
size_t check_diversification() {
    size_t found = 0;
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
        const auto built = model(seed);
        AlgorithmParams<List> params;
        params.max_iterations = kInnerSolves;
        params.tabu_random_noise = false;
        auto algorithm = built.graph->create_algorithm<strategy::Diversification<Inner>>(params);
        const SolveResult result = built.graph->solve(algorithm.get());

        std::set<std::vector<size_t>> paths;
        for (const auto& solution : result.solutions) {
            EXPECT_EQ(test_support::path_problem(*built.graph, solution), "") << "seed " << seed;
            EXPECT_TRUE(paths.insert(solution.path_arc_ids).second)
                << "seed " << seed << ": a path returned twice";
        }
        EXPECT_LE(result.solutions.size(), kInnerSolves) << "seed " << seed;
        EXPECT_FALSE(result.proven) << "seed " << seed;
        EXPECT_NE(result.status, AlgorithmStatus::Complete) << "seed " << seed;
        found += result.solutions.size();

        // The inner solves' work is counted, and each solve adds to it: with one inner solve, the
        // count is that solve's alone.
        EXPECT_GT(result.number_of_extended_labels, 0U) << "seed " << seed;
        EXPECT_EQ(result.number_of_extended_labels, algorithm->get_number_of_extended_labels())
            << "seed " << seed;
        params.max_iterations = 1;
        auto single = built.graph->create_algorithm<strategy::Diversification<Inner>>(params);
        const SolveResult first = built.graph->solve(single.get());
        EXPECT_GT(first.number_of_extended_labels, 0U) << "seed " << seed;
        EXPECT_LE(first.number_of_extended_labels, result.number_of_extended_labels)
            << "seed " << seed;
        if (result.solutions.size() > 1) {
            EXPECT_LT(first.number_of_extended_labels, result.number_of_extended_labels)
                << "seed " << seed;
        }
    }
    return found;
}

}  // namespace diversification_inners_test

/// @brief An exact labelling search as the inner strategy: each solve returns the cheapest path
///        left with the arcs found so far left out.
TEST(DiversificationInnersTest, AStar) {
    EXPECT_GT(diversification_inners_test::check_diversification<strategy::AStar>(), 0U);
}

/// @brief A dive with dominance as the inner strategy.
TEST(DiversificationInnersTest, DominanceDive) {
    EXPECT_GT(diversification_inners_test::check_diversification<strategy::DominanceDive>(), 0U);
}

/// @brief A bound-guided dive as the inner strategy.
TEST(DiversificationInnersTest, BoundGuidedGreedy) {
    EXPECT_GT(diversification_inners_test::check_diversification<strategy::BoundGuidedGreedy>(),
              0U);
}

/// @brief A driven search as the inner strategy: its budget counts episodes (1000 per inner
///        solve), not labels.
TEST(DiversificationInnersTest, Tabu) {
    EXPECT_GT(diversification_inners_test::check_diversification<strategy::Tabu>(), 0U);
    using Search = DiversificationSearch<ResourceTypeComposition<RealResource>,
                                         diversification_inners_test::List,
                                         strategy::Tabu>;
    EXPECT_EQ(Search::inner_iteration_budget(10'000), 1000U);
}
