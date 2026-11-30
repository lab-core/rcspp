// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment.
// All rights reserved.

// The library strategies that give the dives dominance: strategy::DominanceDive, a dive that keeps
// its labels at the nodes and compares them there, so that it reads the admission rule.
//
// Its own translation unit: these strategies instantiate searches nothing else needs.

#include <gtest/gtest.h>

#include <cstdint>
#include <string>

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
