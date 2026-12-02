// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// The status a solve reports, and is_optimal() after it, must not depend on whether the labels are
// released when it ends (release_after_solve, true by default). Releasing empties the label
// queues, so anything read from them afterwards reads "nothing left": a timed-out solve looked
// optimal, and a truncated run that used up its phases reported Complete.
//
// Nor may a solve depend on the one before it on the same object: each starts with empty queues.

#include <gtest/gtest.h>

#include <memory>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

namespace solve_status_test {

using namespace rcspp;

using Resources = ResourceTypeComposition<RealResource, IntResource>;

/// @brief Source 0, sink 3. Node 1 gets two labels neither of which dominates the other: 0 -> 1
///        (cost 1, time 10) and 0 -> 2 -> 1 (cost 2, time 2), so a quota of one extension per node
///        and phase holds labels back.
inline std::unique_ptr<ResourceGraph<RealResource, IntResource>> two_routes() {
    auto graph = std::make_unique<ResourceGraph<RealResource, IntResource>>();
    presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<IntResource>(
        std::make_unique<AdditionExtensionFunction<IntResource>>(),
        std::make_unique<MinMaxFeasibilityFunction<IntResource>>(0, 100),
        std::make_unique<TrivialCostFunction<IntResource>>(),
        std::make_unique<ValueDominanceFunction<IntResource>>());
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    graph->add_node(1);
    graph->add_node(2);
    graph->add_node(3, /*source=*/false, /*sink=*/true);
    graph->add_arc<RealResource, IntResource>({1.0, 10}, 0, 1, 1.0);
    graph->add_arc<RealResource, IntResource>({1.0, 1}, 0, 2, 1.0);
    graph->add_arc<RealResource, IntResource>({1.0, 1}, 2, 1, 1.0);
    graph->add_arc<RealResource, IntResource>({1.0, 1}, 1, 3, 1.0);
    return graph;
}

struct Outcome {
        AlgorithmStatus status;
        bool optimal;
};

/// @brief Solves @ref two_routes with @p AlgorithmType and @p params, and reads is_optimal()
///        after the solve.
template <typename AlgorithmType>
inline Outcome solve(const AlgorithmBaseParams& params) {
    auto graph = two_routes();
    auto algorithm =
        graph->create_algorithm<AlgorithmType>(params.with_container<LabelList<Resources>>());
    const SolveResult result = graph->solve(algorithm.get());
    return {.status = result.status, .optimal = algorithm->is_optimal()};
}

/// @brief One extension per node and phase, and a single phase: labels are stored aside.
inline AlgorithmBaseParams truncated(bool release_after_solve) {
    AlgorithmBaseParams params;
    params.max_extended_labels_per_node = 1;
    params.max_phases = 1;
    params.release_after_solve = release_after_solve;
    return params;
}

/// @brief The status and is_optimal() of a truncated run, with and without releasing the labels.
template <typename AlgorithmType>
inline void expect_release_changes_nothing() {
    const Outcome released = solve<AlgorithmType>(truncated(true));
    const Outcome kept = solve<AlgorithmType>(truncated(false));
    EXPECT_EQ(released.status, kept.status);
    EXPECT_EQ(released.optimal, kept.optimal);
    EXPECT_EQ(released.optimal, released.status == AlgorithmStatus::Complete);
}

/// @brief What a solve found, and the work it did, in a form two solves can be compared by.
struct Run {
        AlgorithmStatus status;
        size_t extended_labels;
        std::vector<std::pair<double, std::vector<size_t>>> solutions;  // cost, arc ids
        bool reference_counts_consistent;
};

template <typename AlgorithmPtr>
inline Run run(ResourceGraph<RealResource, IntResource>* graph, AlgorithmPtr& algorithm) {
    const SolveResult result = graph->solve(algorithm.get());
    Run r{.status = result.status,
          .extended_labels = algorithm->get_number_of_extended_labels(),
          .solutions = {},
          .reference_counts_consistent = algorithm->get_label_pool().check_ref_count_consistency()};
    for (const Solution& solution : result.solutions) {
        r.solutions.emplace_back(solution.cost, solution.path_arc_ids);
    }
    return r;
}

/// @brief Solves @ref two_routes three times on one object that keeps its labels, under a quota
///        that stores labels aside, and expects each solve to match a fresh object's.
template <typename AlgorithmType>
inline void expect_each_solve_starts_afresh() {
    const auto params =
        truncated(/*release_after_solve=*/false).with_container<LabelList<Resources>>();
    auto fresh_graph = two_routes();
    auto fresh = fresh_graph->create_algorithm<AlgorithmType>(params);
    const Run expected = run(fresh_graph.get(), fresh);
    ASSERT_TRUE(expected.reference_counts_consistent);

    auto graph = two_routes();
    auto algorithm = graph->create_algorithm<AlgorithmType>(params);
    for (int solve = 1; solve <= 3; ++solve) {
        const Run again = run(graph.get(), algorithm);
        EXPECT_EQ(again.status, expected.status) << "solve " << solve;
        EXPECT_EQ(again.extended_labels, expected.extended_labels) << "solve " << solve;
        EXPECT_EQ(again.solutions, expected.solutions) << "solve " << solve;
        EXPECT_TRUE(again.reference_counts_consistent) << "solve " << solve;
    }
}

/// @brief Keeps at most one label per node: not exact, and says so.
struct AtMostOne {
        static bool is_exact(const parts::AdmissionContext& /*context*/) { return false; }

        template <typename ResourceType, typename NodeViewType>
        bool admit(const Label<ResourceType>& candidate, NodeViewType& node,
                   const parts::AdmissionContext& /*context*/) const {
            if (node.is_dominated(candidate) || node.size() >= 1) {
                return false;
            }
            node.evict_dominated_by(candidate);
            return true;
        }
};

/// @brief Simple's order with @ref AtMostOne, in every direction.
struct SimpleAtMostOne {
        template <typename ResourceType, typename Direction>
        using schedule = parts::FifoSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = AtMostOne;
};

/// @brief Solves @ref two_routes with @p Strategy and @p params, the labels kept, with @p mask
///        when one is given; returns the result, and expects is_optimal() to read its proof.
template <typename Strategy>
inline SolveResult solve_for_proof(const AlgorithmBaseParams& params,
                                   const ArcMask* mask = nullptr) {
    auto graph = two_routes();
    auto algorithm =
        graph->create_algorithm<Strategy>(params.with_container<LabelList<Resources>>());
    algorithm->set_arc_mask(mask);
    SolveResult result = graph->solve(algorithm.get());
    EXPECT_EQ(algorithm->is_optimal(), result.proven);
    EXPECT_EQ(result.proven, result.proof_lost_by.empty());
    return result;
}

}  // namespace solve_status_test

/// @brief A complete exact solve is a proof, with nothing lost.
TEST(SolveProof, ACompleteExactSolveIsProven) {
    namespace sst = solve_status_test;
    const auto result = sst::solve_for_proof<rcspp::strategy::Simple>({});
    EXPECT_EQ(result.status, rcspp::AlgorithmStatus::Complete);
    EXPECT_TRUE(result.proven);
    EXPECT_EQ(result.proof_lost_by, "");
}

/// @brief A quota that cut nothing leaves the proof; one that cut is not a proof, through the
///        status.
TEST(SolveProof, AQuotaIsAProofLossOnlyWhenItCuts) {
    namespace sst = solve_status_test;
    rcspp::AlgorithmBaseParams roomy;
    roomy.max_extended_labels_per_node = 5;
    EXPECT_TRUE(sst::solve_for_proof<rcspp::strategy::Simple>(roomy).proven);

    const auto cut = sst::solve_for_proof<rcspp::strategy::Simple>(sst::truncated(false));
    EXPECT_EQ(cut.status, rcspp::AlgorithmStatus::Truncated);
    EXPECT_FALSE(cut.proven);
    EXPECT_EQ(cut.proof_lost_by, "truncated");
}

/// @brief A mask that leaves an arc out loses the proof, though the search finishes; an empty
///        one does not.
TEST(SolveProof, AMaskedSolveIsNotProven) {
    namespace sst = solve_status_test;
    rcspp::ArcMask mask(sst::two_routes()->get_arc_id_bound());
    EXPECT_TRUE(sst::solve_for_proof<rcspp::strategy::Simple>({}, &mask).proven);

    mask.set(1, rcspp::ArcMask::State::Hard);  // 0 -> 2
    const auto masked = sst::solve_for_proof<rcspp::strategy::Simple>({}, &mask);
    EXPECT_EQ(masked.status, rcspp::AlgorithmStatus::Complete);
    EXPECT_FALSE(masked.solutions.empty());
    EXPECT_FALSE(masked.proven);
    EXPECT_EQ(masked.proof_lost_by, "arcs_masked");
}

/// @brief An admission rule that is not exact loses the proof, in every direction.
TEST(SolveProof, ARelaxedAdmissionIsNotProven) {
    namespace sst = solve_status_test;
    for (const auto direction : {rcspp::SearchDirection::Forward,
                                 rcspp::SearchDirection::Backward,
                                 rcspp::SearchDirection::Bidirectional}) {
        rcspp::AlgorithmBaseParams params;
        params.direction = direction;
        const auto result = sst::solve_for_proof<sst::SimpleAtMostOne>(params);
        EXPECT_EQ(result.status, rcspp::AlgorithmStatus::Complete) << rcspp::to_string(direction);
        EXPECT_FALSE(result.proven) << rcspp::to_string(direction);
        EXPECT_EQ(result.proof_lost_by, "relaxed_admission") << rcspp::to_string(direction);
    }
}

/// @brief Memory pressure loses the proof, though the search finishes.
TEST(SolveProof, MemoryPressureIsNotProven) {
    namespace sst = solve_status_test;
    rcspp::AlgorithmBaseParams params;
    params.max_memory_gb = 1000.0;          // never exceeded
    params.memory_pressure_fraction = 0.0;  // under pressure at every check
    params.memory_check_interval = 1;
    const auto result = sst::solve_for_proof<rcspp::strategy::Simple>(params);
    ASSERT_TRUE(result.memory_pressure_triggered);
    EXPECT_EQ(result.status, rcspp::AlgorithmStatus::Complete);
    EXPECT_FALSE(result.proven);
    EXPECT_EQ(result.proof_lost_by, "memory_pressure");
}

TEST(SolveStatus, AFullSolveIsCompleteAndOptimal) {
    namespace sst = solve_status_test;
    const sst::Outcome outcome = sst::solve<rcspp::strategy::Simple>({});
    EXPECT_EQ(outcome.status, rcspp::AlgorithmStatus::Complete);
    EXPECT_TRUE(outcome.optimal);
}

TEST(SolveStatus, IsOptimalIsFalseBeforeAnySolve) {
    namespace sst = solve_status_test;
    auto graph = sst::two_routes();
    auto algorithm = graph->create_algorithm<rcspp::strategy::Simple>(
        rcspp::AlgorithmBaseParams{}.with_container<rcspp::LabelList<sst::Resources>>());
    EXPECT_FALSE(algorithm->is_optimal());
}

// Releasing the labels used to make is_optimal() read an empty queue after the timeout.
TEST(SolveStatus, ATimedOutSolveIsNotOptimal) {
    namespace sst = solve_status_test;
    rcspp::AlgorithmBaseParams params;
    params.timeout_s = 0.0;  // stops before the first extension
    const sst::Outcome outcome = sst::solve<rcspp::strategy::Simple>(params);
    EXPECT_EQ(outcome.status, rcspp::AlgorithmStatus::Timeout);
    EXPECT_FALSE(outcome.optimal);
}

// Releasing the labels used to hide the ones a phase stored aside: Complete instead of Truncated.
TEST(SolveStatus, ATruncatedRunThatUsesUpItsPhasesIsNotComplete) {
    namespace sst = solve_status_test;
    const sst::Outcome outcome = sst::solve<rcspp::strategy::Simple>(sst::truncated(true));
    EXPECT_EQ(outcome.status, rcspp::AlgorithmStatus::Truncated);
    EXPECT_FALSE(outcome.optimal);
}

TEST(SolveStatus, ReleasingTheLabelsChangesNeitherStatusNorOptimality) {
    namespace sst = solve_status_test;
    sst::expect_release_changes_nothing<rcspp::strategy::Simple>();
    sst::expect_release_changes_nothing<rcspp::strategy::Pushing>();
    sst::expect_release_changes_nothing<rcspp::strategy::Pulling>();
    sst::expect_release_changes_nothing<rcspp::strategy::AStar>();
}

// A solve that stored labels aside, on an object that keeps its labels, used to leave them queued;
// the next solve recycled them and then took them from the queue.
TEST(SolveStatus, SimpleStartsEachSolveAfresh) {
    solve_status_test::expect_each_solve_starts_afresh<rcspp::strategy::Simple>();
}

TEST(SolveStatus, PushingStartsEachSolveAfresh) {
    solve_status_test::expect_each_solve_starts_afresh<rcspp::strategy::Pushing>();
}

TEST(SolveStatus, PullingStartsEachSolveAfresh) {
    solve_status_test::expect_each_solve_starts_afresh<rcspp::strategy::Pulling>();
}

TEST(SolveStatus, AStarStartsEachSolveAfresh) {
    solve_status_test::expect_each_solve_starts_afresh<rcspp::strategy::AStar>();
}
