// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// Tests for strategy::Simple, strategy::AStar, TrivialCostFunction,
// and related dominance infrastructure using simple ResourceGraph<RealResource> graphs.

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "rcspp/rcspp.hpp"
#include "util/labelling.hpp"
#include "util/random_instance.hpp"

using namespace rcspp;  // NOLINT(google-build-using-namespace)

namespace {

// Named constants shared across dominance-algorithm tests.
constexpr double kCostA01 = -2.0;
constexpr double kCostA13 = -4.0;
constexpr double kCostA02 = -1.0;
constexpr double kCostA23 = -3.0;
constexpr double kBestCost = -6.0;
constexpr double kAltCost = -4.0;
constexpr double kSingleCost = -5.0;
constexpr double kSingleArc1 = -2.0;
constexpr double kSingleArc2 = -3.0;
constexpr double kDomVal42 = 42.0;

/// @brief Single-path graph: source(0)->mid(1)->sink(2).
///
/// Resource values equal arc costs so ValueCostFunction gives total -5.
///
/// @return Owning pointer to the configured graph.
inline std::unique_ptr<ResourceGraph<RealResource>> make_dom_linear_graph() {
    auto g = std::make_unique<ResourceGraph<RealResource>>();
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_node(0, /*source=*/true, /*sink=*/false);
    g->add_node(1, /*source=*/false, /*sink=*/false);
    g->add_node(2, /*source=*/false, /*sink=*/true);
    g->add_arc<RealResource>(std::make_tuple(kSingleArc1), 0, 1);
    g->add_arc<RealResource>(std::make_tuple(kSingleArc2), 1, 2);
    return g;
}

/// @brief Two-path graph: 0->1->3 (cost -6, best) and 0->2->3 (cost -4).
///
/// @return Owning pointer to the configured graph.
inline std::unique_ptr<ResourceGraph<RealResource>> make_dom_two_path_graph() {
    auto g = std::make_unique<ResourceGraph<RealResource>>();
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_node(0, /*source=*/true, /*sink=*/false);
    g->add_node(1, /*source=*/false, /*sink=*/false);
    g->add_node(2, /*source=*/false, /*sink=*/false);
    g->add_node(3, /*source=*/false, /*sink=*/true);
    g->add_arc<RealResource>(std::make_tuple(kCostA01), 0, 1);
    g->add_arc<RealResource>(std::make_tuple(kCostA13), 1, 3);
    g->add_arc<RealResource>(std::make_tuple(kCostA02), 0, 2);
    g->add_arc<RealResource>(std::make_tuple(kCostA23), 2, 3);
    return g;
}

/// @brief Graph with source only (no arcs, no sink) → no feasible path.
inline std::unique_ptr<ResourceGraph<RealResource>> make_dom_no_path_graph() {
    auto g = std::make_unique<ResourceGraph<RealResource>>();
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_node(0, /*source=*/true, /*sink=*/false);
    g->add_node(1, /*source=*/false, /*sink=*/true);
    return g;
}

/// @brief Graph with a trivial cost function instead of value-based cost.
///
/// Uses TrivialCostFunction (always returns 0.0) so solution cost is 0.
/// This exercises the TrivialCostFunction::get_cost code path.
///
/// @return Owning pointer to the configured graph.
inline std::unique_ptr<ResourceGraph<RealResource>> make_trivial_cost_graph() {
    auto g = std::make_unique<ResourceGraph<RealResource>>();
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<TrivialCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_node(0, /*source=*/true, /*sink=*/false);
    g->add_node(1, /*source=*/false, /*sink=*/true);
    g->add_arc<RealResource>(std::make_tuple(1.0), 0, 1);
    return g;
}

}  // namespace

// ============================================================================
// TrivialCostFunction tests
// ============================================================================

/// @brief TrivialCostFunction::get_cost returns 0 for any resource value.
TEST(TrivialCostFunction, GetCostReturnsZero) {
    TrivialCostFunction<RealResource> fn;
    RealResource r;
    r.set_value(kDomVal42);
    EXPECT_NEAR(fn.get_cost(r), 0.0, 1e-12);
}

/// @brief Solve using TrivialCostFunction — solution cost is always 0.
TEST(TrivialCostFunction, SolveWithTrivialCost) {
    auto g = make_trivial_cost_graph();
    const auto result = g->solve<strategy::Simple>(AlgorithmBaseParams{});
    ASSERT_FALSE(result.solutions.empty());
    EXPECT_NEAR(result.solutions[0].cost, 0.0, 1e-12);
}

// ============================================================================
// strategy::Simple tests
// ============================================================================

/// @brief strategy::Simple finds the optimal path on a single-path graph.
TEST(SimpleDominanceAlgorithmTest, SinglePathFindsOptimal) {
    auto g = make_dom_linear_graph();
    const auto result = g->solve<strategy::Simple>(AlgorithmBaseParams{});
    ASSERT_FALSE(result.solutions.empty());
    EXPECT_NEAR(result.solutions[0].cost, kSingleCost, 1e-9);
}

/// @brief strategy::Simple on a single-path graph reports Complete status.
TEST(SimpleDominanceAlgorithmTest, SinglePathStatusComplete) {
    auto g = make_dom_linear_graph();
    const auto result = g->solve<strategy::Simple>(AlgorithmBaseParams{});
    EXPECT_EQ(result.status, AlgorithmStatus::Complete);
}

/// @brief strategy::Simple finds the best path on a two-path graph.
TEST(SimpleDominanceAlgorithmTest, TwoPathFindsOptimal) {
    auto g = make_dom_two_path_graph();
    const auto result = g->solve<strategy::Simple>(AlgorithmBaseParams{});
    ASSERT_FALSE(result.solutions.empty());
    EXPECT_NEAR(result.solutions[0].cost, kBestCost, 1e-9);
}

/// @brief strategy::Simple: the dominated solution is pruned.
///
/// With ValueDominanceFunction, the label at sink with cost -6 dominates the
/// label with cost -4, so only the better solution should appear.
TEST(SimpleDominanceAlgorithmTest, DominatedSolutionPruned) {
    auto g = make_dom_two_path_graph();
    const auto result = g->solve<strategy::Simple>(AlgorithmBaseParams{});
    // The non-dominated path cost is -6; the -4 path is dominated.
    EXPECT_EQ(result.solutions.size(), 1U);
}

/// @brief strategy::Simple returns empty when no path exists.
TEST(SimpleDominanceAlgorithmTest, NoPathReturnsEmpty) {
    auto g = make_dom_no_path_graph();
    const auto result = g->solve<strategy::Simple>(AlgorithmBaseParams{});
    EXPECT_TRUE(result.solutions.empty());
}

/// @brief max_solutions=1 on two-path graph gives MaxSolutions status.
TEST(SimpleDominanceAlgorithmTest, StopAfterOneSolution) {
    auto g = make_dom_two_path_graph();
    AlgorithmBaseParams params;
    params.max_solutions = 1;
    const auto result = g->solve<strategy::Simple>(params);
    EXPECT_LE(result.solutions.size(), 1U);
}

/// @brief The graph of the incumbent-prune tests: 0->2 costs 0, 0->1 costs 5 and 1->2 costs -10.
///        The optimum is 0-1-2 at -5; first in, first out finds the path 0->2 (cost 0) first.
inline std::unique_ptr<ResourceGraph<RealResource>> make_prune_negative_arc_graph() {
    auto g = std::make_unique<ResourceGraph<RealResource>>();
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_node(0, /*source=*/true, /*sink=*/false);
    g->add_node(1, /*source=*/false, /*sink=*/false);
    g->add_node(2, /*source=*/false, /*sink=*/true);
    g->add_arc<RealResource>(std::make_tuple(0.0), 0, 2);  // FIFO takes this path first
    g->add_arc<RealResource>(std::make_tuple(5.0), 0, 1);
    g->add_arc<RealResource>(std::make_tuple(-10.0), 1, 2);
    return g;
}

/// @brief The cheapest solution's cost; +infinity when there is none.
template <typename ResultType>
double cheapest_cost(const ResultType& result) {
    double best = std::numeric_limits<double>::infinity();
    for (const auto& solution : result.solutions) {
        best = std::min(best, solution.cost);
    }
    return best;
}

/// @brief With prune_by_incumbent, a single-direction search adds the completion bound to a
///        label's cost before comparing it with the incumbent, so a label whose path goes on to a
///        negative arc is not pruned: the label at 1 (cost 5) leads to the optimum, -5, although
///        the path 0->2 (cost 0) is found first (@ref make_prune_negative_arc_graph).
TEST(SimpleDominanceAlgorithmTest, IncumbentPruneKeepsALabelThatLeadsToANegativeArc) {
    auto g = make_prune_negative_arc_graph();
    AlgorithmBaseParams params;
    params.prune_by_incumbent = true;
    const auto result = g->solve<strategy::Simple>(params);
    EXPECT_DOUBLE_EQ(cheapest_cost(result), -5.0);
    EXPECT_EQ(result.status, AlgorithmStatus::Complete);
}

/// @brief The same for A*, whose order already reads the bound: the prune keeps the optimum.
TEST(AStarDominanceAlgorithmTest, IncumbentPruneKeepsALabelThatLeadsToANegativeArc) {
    auto g = make_prune_negative_arc_graph();
    AlgorithmBaseParams params;
    params.prune_by_incumbent = true;
    const auto result = g->solve<strategy::AStar>(params);
    EXPECT_DOUBLE_EQ(cheapest_cost(result), -5.0);
    EXPECT_EQ(result.status, AlgorithmStatus::Complete);
}

/// @brief The same for Pushing.
TEST(PushingDominanceAlgorithmTest, IncumbentPruneKeepsALabelThatLeadsToANegativeArc) {
    auto g = make_prune_negative_arc_graph();
    AlgorithmBaseParams params;
    params.prune_by_incumbent = true;
    const auto result = g->solve<strategy::Pushing>(params);
    EXPECT_DOUBLE_EQ(cheapest_cost(result), -5.0);
    EXPECT_EQ(result.status, AlgorithmStatus::Complete);
}

/// @brief Backward, every labelling strategy keeps the optimum under the prune too.
TEST(LabellingStrategiesTest, IncumbentPruneKeepsALabelThatLeadsToANegativeArcBackward) {
    AlgorithmBaseParams params;
    params.prune_by_incumbent = true;
    params.direction = SearchDirection::Backward;
    const auto check = [&params](const auto& result, const char* name) {
        EXPECT_DOUBLE_EQ(cheapest_cost(result), -5.0) << name;
        EXPECT_EQ(result.status, AlgorithmStatus::Complete) << name;
    };
    check(make_prune_negative_arc_graph()->solve<strategy::Simple>(params), "Simple");
    check(make_prune_negative_arc_graph()->solve<strategy::AStar>(params), "AStar");
    check(make_prune_negative_arc_graph()->solve<strategy::Pushing>(params), "Pushing");
    check(make_prune_negative_arc_graph()->solve<strategy::Pulling>(params), "Pulling");
}

/// @brief Bidirectionally too (the half-way point off): each side adds its completion bound.
TEST(LabellingStrategiesTest, IncumbentPruneKeepsALabelThatLeadsToANegativeArcBidirectionally) {
    AlgorithmBaseParams params;
    params.prune_by_incumbent = true;
    params.direction = SearchDirection::Bidirectional;
    const auto check = [&params](const auto& result, const char* name) {
        EXPECT_DOUBLE_EQ(cheapest_cost(result), -5.0) << name;
        EXPECT_EQ(result.status, AlgorithmStatus::Complete) << name;
    };
    check(make_prune_negative_arc_graph()->solve<strategy::Simple>(params), "Simple");
    check(make_prune_negative_arc_graph()->solve<strategy::AStar>(params), "AStar");
    check(make_prune_negative_arc_graph()->solve<strategy::Pushing>(params), "Pushing");
    check(make_prune_negative_arc_graph()->solve<strategy::Pulling>(params), "Pulling");
}

/// @brief Greedy's dive shares the take rule: it takes the label at 2 (cost 0) first, then keeps
///        the label at 1 (cost 5), whose bound brings it to -5, and finds the optimum.
TEST(GreedyAlgorithmTest, IncumbentPruneKeepsALabelThatLeadsToANegativeArc) {
    auto g = make_prune_negative_arc_graph();
    AlgorithmBaseParams params;
    params.prune_by_incumbent = true;
    const auto result = g->solve<strategy::Greedy>(params);
    EXPECT_DOUBLE_EQ(cheapest_cost(result), -5.0);
    EXPECT_EQ(result.status, AlgorithmStatus::Complete);
}

/// @brief A cost the model does not declare additive: the value, but with no @c CostKind.
class UndeclaredValueCost : public Clonable<UndeclaredValueCost, CostFunction<RealResource>> {
    public:
        [[nodiscard]] auto get_cost(const RealResource& resource) const -> double override {
            return resource.get_value();
        }
};

/// @brief Under a cost that is not additive there is no valid completion bound: the incumbent
///        prune compares the cost alone, which drops the cheapest path here, and the solve says
///        its result is not a proof (@c ProofLoss::IncumbentPrune).
TEST(SimpleDominanceAlgorithmTest, IncumbentPruneOnANonAdditiveCostIsNotAProof) {
    auto g = std::make_unique<ResourceGraph<RealResource>>();
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<UndeclaredValueCost>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_node(0, /*source=*/true, /*sink=*/false);
    g->add_node(1, /*source=*/false, /*sink=*/false);
    g->add_node(2, /*source=*/false, /*sink=*/true);
    g->add_arc<RealResource>(std::make_tuple(0.0), 0, 2);
    g->add_arc<RealResource>(std::make_tuple(5.0), 0, 1);
    g->add_arc<RealResource>(std::make_tuple(-10.0), 1, 2);
    AlgorithmBaseParams params;
    const auto exact = g->solve<strategy::Simple>(params);
    EXPECT_DOUBLE_EQ(cheapest_cost(exact), -5.0);
    EXPECT_TRUE(exact.proven);
    params.prune_by_incumbent = true;
    const auto pruned = g->solve<strategy::Simple>(params);
    EXPECT_DOUBLE_EQ(cheapest_cost(pruned), 0.0) << "the cost alone prunes the label at 1";
    EXPECT_EQ(pruned.status, AlgorithmStatus::Complete);
    EXPECT_FALSE(pruned.proven);
    EXPECT_EQ(pruned.proof_lost_by, "incumbent_prune");
}

/// @brief The upper bound of the floor graph's tests: only the path 0-1-2 (cost 2) is below it.
constexpr double kFloorUpperBound = 2.5;

/// @brief A cost that declares itself additive but is not a sum: 0->1 adds 10, 1->2 adds -8 and
///        0->2 adds 3, under an @c AdditionExtensionFunction floored at @p floor (none: a plain
///        sum).
///
/// With the floor at 0, the path 0-1-2 costs max(0, 10 - 8) = 2, but the arc 1->2 adds nothing
/// from the start value (max(0, 0 - 8) = 0): its share of the cost overestimates what it takes
/// off after 0->1, so the completion bound at 1 is 0 instead of -8.
inline std::unique_ptr<ResourceGraph<RealResource>> make_floor_graph(std::optional<double> floor) {
    auto g = std::make_unique<ResourceGraph<RealResource>>();
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(floor),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_node(0, /*source=*/true, /*sink=*/false);
    g->add_node(1, /*source=*/false, /*sink=*/false);
    g->add_node(2, /*source=*/false, /*sink=*/true);
    g->add_arc<RealResource>(std::make_tuple(10.0), 0, 1);
    g->add_arc<RealResource>(std::make_tuple(-8.0), 1, 2);
    g->add_arc<RealResource>(std::make_tuple(3.0), 0, 2);
    return g;
}

/// @brief A bottleneck: the largest arc value seen. It extends backward the same way, so it
///        declares an accumulation, but it does not add.
class BottleneckExtension
    : public Clonable<BottleneckExtension,
                      DirectionalExtensionForm<ExtensionFunction<RealResource>,
                                               DirectionalResourceKind::Accumulate>,
                      ExtensionFunction<RealResource>> {
    public:
        void extend(const RealResource& resource, const RealResource& extender_value,
                    RealResource* extended_resource) override {
            extended_resource->set_value(
                std::max(resource.get_value(), extender_value.get_value()));
        }
};

/// @brief A distance plus a priced bottleneck load on the line 0 -> 1 -> 2, arcs {1, 3} then
///        {1, 5}: the path costs 2 + 5 = 7, but the arcs' shares are 4 and 6, 10 in all.
inline std::unique_ptr<ResourceGraph<RealResource>> make_priced_bottleneck_line() {
    auto g = std::make_unique<ResourceGraph<RealResource>>(
        std::make_unique<CompositionExtensionFunction<RealResource>>(),
        std::make_unique<CompositionFeasibilityFunction<RealResource>>(),
        std::make_unique<CompositionCostFunction<RealResource>>(),
        std::make_unique<CompositionDominanceFunction<RealResource>>());
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_resource<RealResource>(std::make_unique<BottleneckExtension>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    for (size_t node_id = 0; node_id < 3; ++node_id) {
        g->add_node(node_id, node_id == 0, node_id == 2);
    }
    g->add_arc<RealResource, RealResource>({1.0, 3.0}, 0, 1);
    g->add_arc<RealResource, RealResource>({1.0, 5.0}, 1, 2);
    return g;
}

/// @brief Under a floor, the cost is declared additive but an arc adds less than its share, so
///        the completion bound is not a lower bound: the incumbent prune compares the cost alone,
///        and the result is not a proof, rather than a proven "no path".
TEST(SimpleDominanceAlgorithmTest, IncumbentPruneUnderAFloorIsNotAProof) {
    AlgorithmBaseParams params;
    const auto exact = make_floor_graph(0.0)->solve<strategy::Simple>(params,
                                                                      kFloorUpperBound,
                                                                      /*preprocess=*/false);
    EXPECT_DOUBLE_EQ(cheapest_cost(exact), 2.0);
    EXPECT_TRUE(exact.proven);

    params.prune_by_incumbent = true;
    const auto pruned = make_floor_graph(0.0)->solve<strategy::Simple>(params,
                                                                       kFloorUpperBound,
                                                                       /*preprocess=*/false);
    EXPECT_EQ(pruned.status, AlgorithmStatus::Complete);
    EXPECT_FALSE(pruned.proven) << "a proven result would claim no path costs less than 2.5";
    EXPECT_EQ(pruned.proof_lost_by, "incumbent_prune");

    // With no upper bound, 0->2 sets the incumbent to 3 first; the result is still not a proof.
    const auto unbounded = make_floor_graph(0.0)->solve<strategy::Simple>(params);
    EXPECT_FALSE(unbounded.proven);
    EXPECT_EQ(unbounded.proof_lost_by, "incumbent_prune");
}

/// @brief The same for every labelling strategy: none claims a proof under a floor.
TEST(LabellingStrategiesTest, IncumbentPruneUnderAFloorIsNotAProof) {
    AlgorithmBaseParams params;
    params.prune_by_incumbent = true;
    const auto check = [](const auto& result, const char* name) {
        EXPECT_FALSE(result.proven) << name;
        EXPECT_EQ(result.proof_lost_by, "incumbent_prune") << name;
    };
    check(make_floor_graph(0.0)->solve<strategy::Simple>(params,
                                                         kFloorUpperBound,
                                                         /*preprocess=*/false),
          "Simple");
    check(make_floor_graph(0.0)->solve<strategy::AStar>(params,
                                                        kFloorUpperBound,
                                                        /*preprocess=*/false),
          "AStar");
    check(make_floor_graph(0.0)->solve<strategy::Pushing>(params,
                                                          kFloorUpperBound,
                                                          /*preprocess=*/false),
          "Pushing");
    check(make_floor_graph(0.0)->solve<strategy::Pulling>(params,
                                                          kFloorUpperBound,
                                                          /*preprocess=*/false),
          "Pulling");
}

/// @brief A priced bottleneck is declared additive too, and its arcs add less than their shares
///        after a larger load: the incumbent prune's result is not a proof.
TEST(SimpleDominanceAlgorithmTest, IncumbentPruneUnderAPricedBottleneckIsNotAProof) {
    constexpr double kUpperBound = 7.5;
    AlgorithmBaseParams params;
    const auto exact = make_priced_bottleneck_line()->solve<strategy::Simple>(params,
                                                                              kUpperBound,
                                                                              /*preprocess=*/false);
    EXPECT_DOUBLE_EQ(cheapest_cost(exact), 7.0);
    EXPECT_TRUE(exact.proven);

    params.prune_by_incumbent = true;
    const auto pruned =
        make_priced_bottleneck_line()->solve<strategy::Simple>(params,
                                                               kUpperBound,
                                                               /*preprocess=*/false);
    EXPECT_DOUBLE_EQ(cheapest_cost(pruned), 7.0) << "the bound would have dropped it at 1";
    EXPECT_FALSE(pruned.proven);
    EXPECT_EQ(pruned.proof_lost_by, "incumbent_prune");
}

/// @brief Without the floor the cost is a sum: the incumbent prune adds the bound, finds the
///        path and keeps the proof.
TEST(SimpleDominanceAlgorithmTest, IncumbentPruneOnASumKeepsTheProof) {
    AlgorithmBaseParams params;
    params.prune_by_incumbent = true;
    const auto result =
        make_floor_graph(std::nullopt)
            ->solve<strategy::Simple>(params, kFloorUpperBound, /*preprocess=*/false);
    EXPECT_DOUBLE_EQ(cheapest_cost(result), 2.0);
    EXPECT_TRUE(result.proven);
}

/// @brief The threshold prune needs a valid completion bound: under a floor, which makes the cost
///        not additive, it refuses to start; under a bottleneck, which the share test catches, it
///        says which arcs add less than their shares.
TEST(LabellingStrategiesTest, ThresholdPruneRefusesAFloor) {
    AlgorithmBaseParams params;
    params.prune_by_threshold = true;
    try {
        (void)make_floor_graph(0.0)->solve<strategy::Simple>(params,
                                                             kFloorUpperBound,
                                                             /*preprocess=*/false);
        FAIL() << "the threshold prune started under a floor";
    } catch (const std::invalid_argument& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("prune_by_threshold needs an additive cost"), std::string::npos)
            << message;
    }
    try {
        (void)make_priced_bottleneck_line()->solve<strategy::Simple>(params);
        FAIL() << "the threshold prune started under a bottleneck";
    } catch (const std::invalid_argument& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("prune_by_threshold needs every arc to add at least its share"),
                  std::string::npos)
            << message;
    }
    EXPECT_THROW((void)make_floor_graph(0.0)->solve<strategy::Greedy>(params,
                                                                      kFloorUpperBound,
                                                                      /*preprocess=*/false),
                 std::invalid_argument);
    EXPECT_THROW((void)make_priced_bottleneck_line()->solve<strategy::Simple>(params),
                 std::invalid_argument);

    // A plain sum: the prune runs, and returns the path.
    EXPECT_DOUBLE_EQ(
        cheapest_cost(
            make_floor_graph(std::nullopt)
                ->solve<strategy::Simple>(params, kFloorUpperBound, /*preprocess=*/false)),
        2.0);
}

/// @brief The share test itself (@c detail::find_share_shortfall): it names the arcs where the
///        cost is not a sum, and finds nothing on a sum.
TEST(CompletionBound, TheShareTestFindsWhereAnArcAddsLessThanItsShare) {
    const auto floor = detail::find_share_shortfall(*make_floor_graph(0.0));
    ASSERT_TRUE(floor.has_value());
    EXPECT_EQ(floor->first_origin_id, 0U);
    EXPECT_EQ(floor->first_destination_id, 1U);
    EXPECT_EQ(floor->second_origin_id, 1U);
    EXPECT_EQ(floor->second_destination_id, 2U);
    EXPECT_DOUBLE_EQ(floor->share, 0.0);
    EXPECT_DOUBLE_EQ(floor->added, -8.0);

    const auto bottleneck = detail::find_share_shortfall(*make_priced_bottleneck_line());
    ASSERT_TRUE(bottleneck.has_value());
    EXPECT_DOUBLE_EQ(bottleneck->share, 6.0);
    EXPECT_DOUBLE_EQ(bottleneck->added, 3.0);

    EXPECT_FALSE(detail::find_share_shortfall(*make_floor_graph(std::nullopt)).has_value());
    EXPECT_FALSE(detail::find_share_shortfall(*make_prune_negative_arc_graph()).has_value());
}

/// @brief A forward A* search that shows its completion bound and makes the promise that the
///        graph is unchanged, for the bound cache's test.
class CompletionBoundCacheProbe
    : public test_util::Labelling<strategy::AStar, ResourceTypeComposition<RealResource>> {
    public:
        using test_util::Labelling<strategy::AStar,
                                   ResourceTypeComposition<RealResource>>::LabellingAlgorithm;

        /// @brief The completion bound at node position @p pos, as the last solve left it.
        [[nodiscard]] double completion_bound_at(size_t pos) const {
            return this->search_.completion_bound.by_position.at(pos);
        }

        /// @brief Promises, or withdraws the promise, that the graph is unchanged.
        void promise_unchanged(bool unchanged) { this->set_graph_unchanged(unchanged); }
};

/// @brief The completion bound is kept while the graph is promised unchanged, and recomputed
///        once the promise is withdrawn: here a cheaper arc 1 -> 2 changes the bound at the
///        source from -5 to -15.
TEST(CompletionBoundCache, KeptWhileTheGraphIsPromisedUnchangedAndRecomputedOtherwise) {
    auto g = make_prune_negative_arc_graph();
    g->sort_nodes();
    g->build_csr();
    AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>> params;
    params.release_after_solve = false;
    CompletionBoundCacheProbe probe(&g->get_resource_factory(), params);
    const double kInf = std::numeric_limits<double>::infinity();
    const size_t source = g->get_node(0)->pos();

    (void)probe.solve(g.get(), kInf);
    EXPECT_DOUBLE_EQ(probe.completion_bound_at(source), -5.0);

    g->update_arc<RealResource>(g->get_arc(2), 0, {-20.0});  // 1 -> 2
    probe.promise_unchanged(true);
    (void)probe.solve(g.get(), kInf);
    EXPECT_DOUBLE_EQ(probe.completion_bound_at(source), -5.0)
        << "kept: the graph was promised unchanged";

    probe.promise_unchanged(false);
    (void)probe.solve(g.get(), kInf);
    EXPECT_DOUBLE_EQ(probe.completion_bound_at(source), -15.0) << "recomputed";
}

/// @brief A depth-first schedule with Tabu's child filter, and the default retention, which keeps
///        labels at the nodes.
struct FilteredDepthFirstAtNodes {
        template <typename ResourceType, typename Direction>
        using schedule =
            parts::DepthFirstSchedule<ResourceType, parts::CostKey, parts::TabuChildFilter>;
};

/// @brief The search that runs it forward, showing what its nodes hold.
class FilteredProbe : public test_util::Labelling<FilteredDepthFirstAtNodes,
                                                  ResourceTypeComposition<RealResource>> {
    public:
        using test_util::Labelling<FilteredDepthFirstAtNodes,
                                   ResourceTypeComposition<RealResource>>::LabellingAlgorithm;

        /// @brief How many labels node position @p pos holds.
        [[nodiscard]] size_t stored_at(size_t pos) const {
            return this->search_.labels.labels_at(pos).size();
        }
};

/// @brief A child the filter drops is erased from its node as well as released, so a retention
///        that keeps labels at the nodes holds no released label: 0 -> 1 is open and 0 -> 2 soft,
///        so the child at 2 is dropped, and node 2 holds nothing.
TEST(DepthFirstSchedule, AChildTheFilterDropsIsErasedFromItsNode) {
    auto g = std::make_unique<ResourceGraph<RealResource>>();
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_node(0, /*source=*/true, /*sink=*/false);
    g->add_node(1, /*source=*/false, /*sink=*/false);
    g->add_node(2, /*source=*/false, /*sink=*/false);
    g->add_node(3, /*source=*/false, /*sink=*/true);
    g->add_arc<RealResource>(std::make_tuple(1.0), 0, 1);  // arc 0
    g->add_arc<RealResource>(std::make_tuple(1.0), 0, 2);  // arc 1: soft
    g->add_arc<RealResource>(std::make_tuple(1.0), 1, 3);
    g->add_arc<RealResource>(std::make_tuple(1.0), 2, 3);
    g->sort_nodes();
    g->build_csr();
    ArcMask mask(g->get_arc_id_bound());
    mask.set(1, ArcMask::State::Soft);
    AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>> params;
    params.release_after_solve = false;
    FilteredProbe probe(&g->get_resource_factory(), params);
    probe.set_arc_mask(&mask);
    const auto result = probe.solve(g.get(), std::numeric_limits<double>::infinity());
    ASSERT_EQ(result.solutions.size(), 1U);
    EXPECT_EQ(result.solutions[0].path_arc_ids, (std::vector<size_t>{0, 2}));
    EXPECT_EQ(probe.stored_at(g->get_node(2)->pos()), 0U) << "the dropped child is erased";
    EXPECT_TRUE(probe.get_label_pool().check_ref_count_consistency());
}

/// @brief The same for Pulling.
TEST(PullingDominanceAlgorithmTest, IncumbentPruneKeepsALabelThatLeadsToANegativeArc) {
    auto g = make_prune_negative_arc_graph();
    AlgorithmBaseParams params;
    params.prune_by_incumbent = true;
    const auto result = g->solve<strategy::Pulling>(params);
    EXPECT_DOUBLE_EQ(cheapest_cost(result), -5.0);
    EXPECT_EQ(result.status, AlgorithmStatus::Complete);
}

/// @brief A cost floored at -3 that the share test misses, with a time limit of 5: arcs 0 -> 1
///        {cost 0, time 6} (infeasible) and {4, 0}, then 1 -> 2 {0, 0} and {-5, 0}, in that order.
///
/// The test pairs each arc with the first arc out of its head and the first arc into its tail, so
/// it never runs the second arc into 1 before the second arc out of it: from 4, that arc takes off
/// 5 (to -1), more than its share measured from 0, -3. The path through both costs -1.
inline std::unique_ptr<ResourceGraph<RealResource>> make_hidden_floor_graph() {
    constexpr double kFloor = -3.0;
    constexpr double kTimeLimit = 5.0;
    auto g = std::make_unique<ResourceGraph<RealResource>>(
        std::make_unique<CompositionExtensionFunction<RealResource>>(),
        std::make_unique<CompositionFeasibilityFunction<RealResource>>(),
        std::make_unique<CompositionCostFunction<RealResource>>(),
        std::make_unique<CompositionDominanceFunction<RealResource>>());
    g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(kFloor),
                                  std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                  std::make_unique<ValueCostFunction<RealResource>>(),
                                  std::make_unique<ValueDominanceFunction<RealResource>>());
    g->add_resource<RealResource>(
        std::make_unique<AdditionExtensionFunction<RealResource>>(),
        std::make_unique<MinMaxFeasibilityFunction<RealResource>>(0.0, kTimeLimit),
        std::make_unique<TrivialCostFunction<RealResource>>(),
        std::make_unique<ValueDominanceFunction<RealResource>>());
    for (size_t node_id = 0; node_id < 3; ++node_id) {
        g->add_node(node_id, node_id == 0, node_id == 2);
    }
    g->add_arc<RealResource, RealResource>({0.0, 6.0}, 0, 1);
    g->add_arc<RealResource, RealResource>({4.0, 0.0}, 0, 1);
    g->add_arc<RealResource, RealResource>({0.0, 0.0}, 1, 2);
    g->add_arc<RealResource, RealResource>({-5.0, 0.0}, 1, 2);
    return g;
}

/// @brief A floor makes the cost not additive by declaration (@c ExtensionFunction::is_clamped),
///        even where the share test, a sample of the arcs, finds nothing: no prune may then add
///        the completion bound.
TEST(CompletionBound, AFloorTheShareTestMissesStillMakesTheCostNotAdditive) {
    auto g = make_hidden_floor_graph();
    EXPECT_FALSE(detail::find_share_shortfall(*g).has_value()) << "the sample misses the floor";
    EXPECT_FALSE(g->get_node(0)->resource->is_cost_additive());
    EXPECT_TRUE(make_floor_graph(std::nullopt)->get_node(0)->resource->is_cost_additive());
}

/// @brief The threshold prune refuses a floor the share test misses: without the prune the solve
///        returns the path costing -1, which a bound measured from the start values (-3 at the
///        middle node) would cut, as its label there costs 4.
TEST(LabellingStrategiesTest, ThresholdPruneRefusesAFloorTheShareTestMisses) {
    AlgorithmBaseParams params;
    EXPECT_DOUBLE_EQ(
        cheapest_cost(make_hidden_floor_graph()->solve<strategy::Simple>(params,
                                                                         /*upper_bound=*/0.0,
                                                                         /*preprocess=*/false)),
        -1.0);
    params.prune_by_threshold = true;
    EXPECT_THROW((void)make_hidden_floor_graph()->solve<strategy::Simple>(params,
                                                                          /*upper_bound=*/0.0,
                                                                          /*preprocess=*/false),
                 std::invalid_argument);
}

/// @brief With no upper bound, the threshold prune drops a label at a node that reaches no end
///        node, whatever the tolerance: with a tolerance of 0 the margin is 0, not 0 times
///        infinity (NaN, under which nothing was dropped).
TEST(LabellingStrategiesTest, ThresholdPruneWithNoUpperBoundDropsWhatReachesNoEndNode) {
    // 0 -> 1 -> 3 reaches no end node; 0 -> 2 is the path.
    auto make_graph = [] {
        auto g = std::make_unique<ResourceGraph<RealResource>>();
        g->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<ValueCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
        g->add_node(0, /*source=*/true, /*sink=*/false);
        g->add_node(1, /*source=*/false, /*sink=*/false);
        g->add_node(2, /*source=*/false, /*sink=*/true);
        g->add_node(3, /*source=*/false, /*sink=*/false);
        g->add_arc<RealResource>(std::make_tuple(1.0), 0, 1);
        g->add_arc<RealResource>(std::make_tuple(1.0), 1, 3);
        g->add_arc<RealResource>(std::make_tuple(1.0), 0, 2);
        return g;
    };
    const auto extended = [&make_graph](bool pruning, double tolerance) {
        auto g = make_graph();
        AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>> params;
        params.prune_by_threshold = pruning;
        params.tolerance = tolerance;
        auto algorithm = g->create_algorithm<strategy::Simple>(params);
        const auto result = g->solve(algorithm.get(),
                                     std::numeric_limits<double>::infinity(),
                                     /*preprocess=*/false);
        EXPECT_EQ(result.solutions.size(), 1U);
        return algorithm->get_number_of_extended_labels();
    };
    constexpr double kDefaultTolerance = 1e-9;
    const size_t unpruned = extended(/*pruning=*/false, kDefaultTolerance);
    const size_t pruned = extended(/*pruning=*/true, kDefaultTolerance);
    EXPECT_LT(pruned, unpruned) << "the label at 1 is dropped";
    EXPECT_EQ(extended(/*pruning=*/true, 0.0), pruned);
    EXPECT_EQ(extended(/*pruning=*/true, -1.0), pruned);
}

/// @brief Timeout=0 returns Timeout status.
TEST(SimpleDominanceAlgorithmTest, ZeroTimeoutReportsTimeout) {
    auto g = make_dom_two_path_graph();
    AlgorithmBaseParams params;
    params.timeout_s = 0.0;
    const auto result = g->solve<strategy::Simple>(params);
    EXPECT_EQ(result.status, AlgorithmStatus::Timeout);
}

/// @brief return_dominated_solutions=true includes non-optimal solutions.
TEST(SimpleDominanceAlgorithmTest, ReturnDominatedSolutions) {
    auto g = make_dom_two_path_graph();
    AlgorithmBaseParams params;
    params.return_dominated_solutions = true;
    params.max_solutions = 2;
    const auto result = g->solve<strategy::Simple>(params);
    EXPECT_GE(result.solutions.size(), 1U);
}

/// @brief upper_bound prunes solutions whose cost exceeds the bound.
TEST(SimpleDominanceAlgorithmTest, UpperBoundPrunePoorSolution) {
    auto g = make_dom_two_path_graph();
    // upper_bound=-5 means: only accept cost <= -5. Path 0->2->3 (cost -4) is pruned.
    // Path 0->1->3 (cost -6) is accepted.
    AlgorithmBaseParams params;
    const auto result = g->solve<strategy::Simple>(params, /*upper_bound=*/-5.0);
    ASSERT_FALSE(result.solutions.empty());
    EXPECT_NEAR(result.solutions[0].cost, kBestCost, 1e-9);
}

// ============================================================================
// strategy::AStar tests
// ============================================================================

/// @brief strategy::AStar finds the optimal path on a single-path graph.
TEST(AStarDominanceAlgorithmTest, SinglePathFindsOptimal) {
    auto g = make_dom_linear_graph();
    const auto result = g->solve<strategy::AStar>(AlgorithmBaseParams{});
    ASSERT_FALSE(result.solutions.empty());
    EXPECT_NEAR(result.solutions[0].cost, kSingleCost, 1e-9);
}

/// @brief strategy::AStar on two-path graph finds the best path.
TEST(AStarDominanceAlgorithmTest, TwoPathFindsOptimal) {
    auto g = make_dom_two_path_graph();
    const auto result = g->solve<strategy::AStar>(AlgorithmBaseParams{});
    ASSERT_FALSE(result.solutions.empty());
    EXPECT_NEAR(result.solutions[0].cost, kBestCost, 1e-9);
}

/// @brief strategy::AStar: Complete status on single-path graph.
TEST(AStarDominanceAlgorithmTest, StatusComplete) {
    auto g = make_dom_linear_graph();
    const auto result = g->solve<strategy::AStar>(AlgorithmBaseParams{});
    EXPECT_EQ(result.status, AlgorithmStatus::Complete);
}

/// @brief strategy::AStar: zero timeout gives Timeout status.
TEST(AStarDominanceAlgorithmTest, ZeroTimeoutReportsTimeout) {
    auto g = make_dom_two_path_graph();
    AlgorithmBaseParams params;
    params.timeout_s = 0.0;
    const auto result = g->solve<strategy::AStar>(params);
    EXPECT_EQ(result.status, AlgorithmStatus::Timeout);
}

/// @brief strategy::AStar: no path → empty result.
TEST(AStarDominanceAlgorithmTest, NoPathReturnsEmpty) {
    auto g = make_dom_no_path_graph();
    const auto result = g->solve<strategy::AStar>(AlgorithmBaseParams{});
    EXPECT_TRUE(result.solutions.empty());
}

// ============================================================================
// Memory pressure and per-solve diagnostics
// ============================================================================

namespace memory_pressure_test {

/// @brief Six hops of two parallel arcs, one cheap and heavy, one dear and light, so every node
///        holds several non-dominated labels and a quota of 2 has something to refuse.
inline std::unique_ptr<ResourceGraph<RealResource>> fan() {
    constexpr size_t kHops = 6;
    auto graph = std::make_unique<ResourceGraph<RealResource>>();
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<ValueCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    graph->add_resource<RealResource>(
        std::make_unique<AdditionExtensionFunction<RealResource>>(),
        std::make_unique<MinMaxFeasibilityFunction<RealResource>>(0.0, 1000.0),
        std::make_unique<TrivialCostFunction<RealResource>>(),
        std::make_unique<ValueDominanceFunction<RealResource>>());
    for (size_t node_id = 0; node_id <= kHops; ++node_id) {
        graph->add_node(node_id, node_id == 0, node_id == kHops);
    }
    for (size_t node_id = 0; node_id < kHops; ++node_id) {
        graph->add_arc<RealResource, RealResource>({1.0, 4.0}, node_id, node_id + 1, 1.0);
        graph->add_arc<RealResource, RealResource>({3.0, 1.0}, node_id, node_id + 1, 3.0);
    }
    return graph;
}

/// @brief Makes @p params report memory pressure on every check without ever stopping the solve.
inline void put_under_pressure(
    AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>>* params) {
    constexpr double kHugeLimitGiB = 1e9;
    params->max_memory_gb = kHugeLimitGiB;
    params->memory_pressure_fraction = 0.0;
    params->memory_check_interval = 1;
}

/// @brief Labels extended under a per-node quota of 2, with or without memory pressure.
template <typename Algorithm>
size_t extended_labels(bool pressure) {
    auto graph = fan();
    AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>> params;
    params.max_extended_labels_per_node = 2;
    if (pressure) {
        put_under_pressure(&params);
        params.memory_pressure_max_labels_per_node = 200;
    }
    auto algorithm = graph->template create_algorithm<Algorithm>(params);
    const auto result = graph->solve(algorithm.get());
    EXPECT_EQ(result.memory_pressure_triggered, pressure);
    return algorithm->get_number_of_extended_labels();
}

/// @brief A graph with a cost and a load on which a label stored aside at node 1 is then removed
///        by dominance there, for a search that takes labels one at a time (Simple, A*).
///
/// With a quota of 1, three labels reach node 1, in the order of their path lengths:
/// - P (cost 1, load 5), along 0 -> 1, is extended and spends node 1's quota;
/// - Q (cost 2, load 1), along 0 -> 3 -> 1, neither dominates P nor is dominated by it: it is
///   kept, and stored aside when taken, over the quota;
/// - R (cost 0.5, load 0), along 0 -> 4 -> 5 -> 1, dominates both and removes them.
/// A chain 0 -> 6 -> ... -> 15 -> 2 keeps labels waiting, so memory checks go on after R.
inline std::unique_ptr<ResourceGraph<RealResource>> quota_cut_then_dominated() {
    auto graph = std::make_unique<ResourceGraph<RealResource>>();
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<ValueCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<TrivialCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    graph->add_node(1);
    graph->add_node(2, /*source=*/false, /*sink=*/true);
    for (size_t node_id = 3; node_id <= 15; ++node_id) {
        graph->add_node(node_id);
    }
    const auto arc = [&graph](size_t origin, size_t destination, double cost, double load) {
        graph->add_arc<RealResource, RealResource>({cost, load}, origin, destination, cost);
    };
    arc(0, 1, 1.0, 5.0);  // P
    arc(0, 3, 0.0, 0.0);
    arc(0, 4, 0.0, 0.0);
    arc(0, 6, 0.0, 0.0);
    arc(3, 1, 2.0, 1.0);  // Q
    arc(4, 5, 0.0, 0.0);
    arc(5, 1, 0.5, 0.0);  // R
    arc(1, 2, 0.0, 0.0);
    for (size_t node_id = 6; node_id < 15; ++node_id) {
        arc(node_id, node_id + 1, 0.0, 0.0);
    }
    arc(15, 2, 10.0, 0.0);
    return graph;
}

/// @brief A graph with a cost and a load on which a label the memory trim stores aside at node 2
///        is then removed by dominance there, for a search that sweeps the nodes (Pushing).
///
/// Node 2 receives A (cost 1, load 5) and B (cost 2, load 1) from the source, which dominate each
/// other neither way; a trim to one label per node, before node 1 is swept, stores B aside; node
/// 1 then sends R (cost 0.5, load 0), which dominates both and removes them.
inline std::unique_ptr<ResourceGraph<RealResource>> trimmed_then_dominated() {
    auto graph = std::make_unique<ResourceGraph<RealResource>>();
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<ValueCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<TrivialCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    graph->add_node(1);
    graph->add_node(2);
    graph->add_node(3, /*source=*/false, /*sink=*/true);
    const auto arc = [&graph](size_t origin, size_t destination, double cost, double load) {
        graph->add_arc<RealResource, RealResource>({cost, load}, origin, destination, cost);
    };
    arc(0, 1, 0.0, 0.0);
    arc(0, 2, 1.0, 5.0);  // A
    arc(0, 2, 2.0, 1.0);  // B
    arc(1, 2, 0.5, 0.0);  // R
    arc(2, 3, 0.0, 0.0);
    return graph;
}

/// @brief Solves @p graph with @p Strategy under memory pressure on every check, with @p params,
///        and expects the solve to finish with a path.
template <typename Strategy>
void expect_survives_pressure(
    ResourceGraph<RealResource>* graph,
    AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>> params, const char* name) {
    put_under_pressure(&params);
    const auto result = graph->template solve<Strategy>(std::numeric_limits<double>::infinity(),
                                                        params,
                                                        /*preprocess=*/false);
    EXPECT_TRUE(result.memory_pressure_triggered) << name;
    EXPECT_FALSE(result.solutions.empty()) << name;
}

}  // namespace memory_pressure_test

/// @brief A memory-pressure event after the first releases the labels stored aside, erasing each
///        from its node. One that dominance has since removed there is not erased again: its
///        stored position was erased with it. One test per search, as each reaches the release
///        its own way: Simple over the quota, Pushing in the trim, A* on a graph with cycles.
///
/// Before the fix, the release erased through that position, undefined behaviour: with
/// _GLIBCXX_DEBUG, Simple and Pushing abort on the singular iterator; in a release build on
/// Windows, the heap is corrupted, in Simple's, Pushing's and A*'s test. Every search now releases
/// through StoredAsideLabels::release; no graph tried brought Pulling to a dominated label stored
/// aside.
TEST(MemoryPressureRelease, Simple) {
    namespace mp = memory_pressure_test;
    AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>> quota;
    quota.max_extended_labels_per_node = 1;
    mp::expect_survives_pressure<strategy::Simple>(mp::quota_cut_then_dominated().get(),
                                                   quota,
                                                   "Simple");
}

/// @brief As @c MemoryPressureRelease.Simple, for A*, the labels stored aside by the trim on a
///        random 12-node instance with cycles (seed 10), where the release reaches one.
///
/// Under _GLIBCXX_DEBUG, A*'s heap copies the position of every dominated label it moves, which
/// that mode refuses whether or not this is fixed: check this one in a release build.
TEST(MemoryPressureRelease, AStar) {
    namespace mp = memory_pressure_test;
    test_util::InstanceConfig config;
    config.num_nodes = 12;
    config.with_time_window = true;
    config.with_capacity = true;
    config.capacity_binds = true;
    config.mixed_sign_costs = true;
    config.back_arc_density = 0.3;
    config.seed = 10;
    auto graph = test_util::build_instance(config).graph;
    AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>> trim;
    trim.memory_pressure_max_labels_per_node = 1;
    mp::expect_survives_pressure<strategy::AStar>(graph.get(), trim, "A*");
}

/// @brief As @c MemoryPressureRelease.Simple, for Pushing, the labels stored aside by the trim.
TEST(MemoryPressureRelease, Pushing) {
    namespace mp = memory_pressure_test;
    AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>> trim;
    trim.memory_pressure_max_labels_per_node = 1;
    mp::expect_survives_pressure<strategy::Pushing>(mp::trimmed_then_dominated().get(),
                                                    trim,
                                                    "Pushing");
}

/// @brief Memory pressure lowers the per-node quota to its own limit, never raises it.
///
/// The caller's quota (2) is below the pressure limit (200), so pressure must not change how many
/// labels are extended.
TEST(MemoryPressure, NeverLoosensTheCallersQuota) {
    namespace mp = memory_pressure_test;
    EXPECT_EQ(mp::extended_labels<strategy::Simple>(true),
              mp::extended_labels<strategy::Simple>(false))
        << "Simple";
    EXPECT_EQ(mp::extended_labels<strategy::Pushing>(true),
              mp::extended_labels<strategy::Pushing>(false))
        << "Pushing";
}

/// @brief A solve that memory pressure trimmed says so on its result, though its status can still
///        read complete.
TEST(MemoryPressure, IsReportedOnTheResult) {
    namespace mp = memory_pressure_test;
    AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>> pressed;
    mp::put_under_pressure(&pressed);
    pressed.memory_pressure_max_labels_per_node = 0;
    EXPECT_TRUE(mp::fan()->solve<strategy::Simple>(pressed).memory_pressure_triggered);
    EXPECT_FALSE(
        mp::fan()->solve<strategy::Simple>(AlgorithmBaseParams{}).memory_pressure_triggered);
}

/// @brief The extended-label count describes the last solve, not every solve so far.
TEST(DominanceAlgorithms, ExtendedLabelCountIsPerSolve) {
    namespace mp = memory_pressure_test;
    auto graph = mp::fan();
    auto algorithm = graph->create_algorithm<strategy::Simple>(
        AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>>{});
    static_cast<void>(graph->solve(algorithm.get()));
    const size_t first = algorithm->get_number_of_extended_labels();
    static_cast<void>(graph->solve(algorithm.get()));
    EXPECT_GT(first, 0U);
    EXPECT_EQ(algorithm->get_number_of_extended_labels(), first);
}

// ============================================================================
// An observer sees what the admission rule decides
// ============================================================================

namespace dominance_override_test {

/// @brief How many outcomes the counting observer saw.
inline int calls = 0;

/// @brief A three-arc line, so three labels are tested for dominance.
inline std::unique_ptr<ResourceGraph<RealResource>> line() {
    auto graph = std::make_unique<ResourceGraph<RealResource>>();
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<ValueCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    for (size_t node_id = 0; node_id < 4; ++node_id) {
        graph->add_node(node_id, node_id == 0, node_id == 3);
    }
    for (size_t node_id = 0; node_id < 3; ++node_id) {
        graph->add_arc<RealResource>({1.0}, node_id, node_id + 1, 1.0);
    }
    return graph;
}

/// @brief Counts the extensions the admission rule decided on: the feasible candidates.
struct CountingObserver {
        template <typename ResourceType>
        void on_extension(const Label<ResourceType>& /*label*/, const Arc<ResourceType>& /*arc*/,
                          parts::ExtensionOutcome outcome) {
            if (outcome == parts::ExtensionOutcome::Rejected ||
                outcome == parts::ExtensionOutcome::Accepted) {
                ++calls;
            }
        }
};

/// @brief Simple, with the counting observer: a strategy of one's own.
struct CountedSimple : strategy::Simple {
        template <typename ResourceType, typename Direction>
        using observer = CountingObserver;
};

/// @brief Pushing, with the counting observer.
struct CountedPushing : strategy::Pushing {
        template <typename ResourceType, typename Direction>
        using observer = CountingObserver;
};

}  // namespace dominance_override_test

/// @brief Simple's and Pushing's searches, built with an observer, tell it of each feasible
///        candidate their admission rule decides on: three on the three-arc line.
TEST(DominanceAlgorithms, TheAdmissionRuleSeesEveryFeasibleCandidate) {
    namespace dot = dominance_override_test;
    dot::calls = 0;
    auto simple = dot::line()->solve<dot::CountedSimple>(AlgorithmBaseParams{});
    EXPECT_EQ(simple.solutions.size(), 1U);
    EXPECT_EQ(dot::calls, 3) << "Simple";

    dot::calls = 0;
    auto pushing = dot::line()->solve<dot::CountedPushing>(AlgorithmBaseParams{});
    EXPECT_EQ(pushing.solutions.size(), 1U);
    EXPECT_EQ(dot::calls, 3) << "Pushing";
}

// ============================================================================
// A label of infinite cost at a sink stays in its container
// ============================================================================

namespace infinite_cost_at_end_node_test {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

/// @brief Reads the labels left at the sinks after a solve, on top of @p Base.
template <typename Base>
struct Exposing {
        template <typename ResourceType, typename LabelContainerType>
        class Algo : public test_util::Labelling<Base, ResourceType, LabelContainerType> {
                using Search = test_util::Labelling<Base, ResourceType, LabelContainerType>;

            public:
                using Search::Search;

                /// @brief The costs of the labels at the sinks.
                [[nodiscard]] std::vector<double> end_node_costs() const {
                    std::vector<double> costs;
                    for (const auto* label : this->labels_at_end_nodes()) {
                        costs.push_back(label->get_cost());
                    }
                    return costs;
                }
        };
};

/// @brief The costs a @p Base solve that keeps its labels leaves at the sink of a one-arc graph
///        whose only path costs infinity.
template <typename Base>
std::vector<double> end_node_costs() {
    auto graph = std::make_unique<ResourceGraph<RealResource>>();
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<ValueCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    graph->add_node(1, /*source=*/false, /*sink=*/true);
    graph->add_arc<RealResource>({kInfinity}, 0, 1, kInfinity);

    using Resources = ResourceTypeComposition<RealResource>;
    using Container = LabelList<Resources>;
    AlgorithmBaseParams base;
    base.release_after_solve = false;
    auto algorithm = std::make_unique<typename Exposing<Base>::template Algo<Resources, Container>>(
        &graph->get_resource_factory(),
        AlgorithmParams<Container>(base));
    const SolveResult result = graph->solve(algorithm.get(), kInfinity, /*preprocess=*/false);
    EXPECT_TRUE(result.solutions.empty());
    return algorithm->end_node_costs();
}

}  // namespace infinite_cost_at_end_node_test

/// @brief Simple, Pushing and Pulling keep a label of infinite cost at a sink, and return no
///        solution for it.
TEST(DominanceAlgorithms, AnInfiniteCostLabelAtASinkStays) {
    namespace ect = infinite_cost_at_end_node_test;
    const std::vector<double> kept{ect::kInfinity};
    EXPECT_EQ(ect::end_node_costs<strategy::Simple>(), kept) << "Simple";
    EXPECT_EQ(ect::end_node_costs<strategy::Pushing>(), kept) << "Pushing";
    EXPECT_EQ(ect::end_node_costs<strategy::Pulling>(), kept) << "Pulling";
}
