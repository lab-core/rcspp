// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// L9: a soft range read backward (PenaltyBounds::reads_backward, JoinedPenaltyCostFunction), and
// JoinCheck's probe of a joined cost. Needs test_penalty.hpp, test_finite_state_reversal.hpp and
// test_join_cost.hpp.

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

namespace soft_range_backward_test {

using rcspp::Charge;
using rcspp::PenalizedIntResource;
using rcspp::PenalizedRealResource;
using rcspp::Penalty;
using rcspp::RealResource;
inline constexpr double kInfinity = std::numeric_limits<double>::infinity();

/// @brief A soft range on an `int` total: at most 6 (1 per unit up to 2 over, then 5 per unit),
///        at least 4 at node 9 (3 per unit short).
inline auto int_range() -> rcspp::SharedPenaltyBounds<int> {
    return rcspp::make_penalty_bounds<int>({{9, {4, 6}}},
                                           {.below = rcspp::LinearPenalty<int>::make(3.0),
                                            .above = rcspp::PiecewiseLinearPenalty<int>::make(
                                                {{.slope = 1.0, .up_to = 2}, {.slope = 5.0}}),
                                            .charge = Charge::Worst},
                                           0,
                                           6);
}

/// @brief The ranges the solve test draws from: with and without a minimum, a hard maximum, a
///        limit on the excess, and a shortfall in tiers.
struct Range {
        std::string name;
        rcspp::PenaltyRange<double> range;
        bool with_minimum = true;
};

inline auto ranges() -> std::vector<Range> {
    const auto tiers =
        rcspp::PiecewiseLinearPenalty<double>::make({{.slope = 1.0, .up_to = 2.0}, {.slope = 5.0}});
    return {
        {"soft both",
         {.min = 5.0,
          .below = rcspp::LinearPenalty<double>::make(4.0),
          .max = 6.0,
          .above = tiers}},
        {"limited excess",
         {.min = 4.0,
          .below = rcspp::LinearPenalty<double>::make(2.0),
          .max = 5.0,
          .above = rcspp::LinearPenalty<double>::make(3.0, 2.5)}},
        {"hard maximum",
         {.min = 6.0, .below = rcspp::LinearPenalty<double>::make(1.5), .max = 7.0}},
        {"tiered shortfall",
         {.min = 6.0,
          .below = rcspp::PiecewiseLinearPenalty<double>::make(
              {{.slope = 0.5, .up_to = 2.0}, {.slope = 6.0}}),
          .max = 7.0,
          .above = rcspp::LinearPenalty<double>::make(2.0)}},
        {"quadratic",
         {.min = 5.0,
          .below = rcspp::QuadraticPenalty<double>::make(1.0, 1.0),
          .max = 6.0,
          .above = rcspp::QuadraticPenalty<double>::make(2.0, 0.5, 3.0)}},
        {"no minimum", {.max = 4.0, .above = tiers}, false},
    };
}

/// @brief The searches the solve test compares: forward, backward, and bidirectional with the
///        clock (component 1, the node index) halved early, midway and late.
inline auto runs(size_t n_nodes)
    -> std::vector<std::pair<std::string, rcspp::AlgorithmBaseParams>> {
    namespace fsr = finite_state_reversal_test;
    const auto nodes = static_cast<double>(n_nodes);
    return {
        {"forward", fsr::params(rcspp::SearchDirection::Forward, 0.0)},
        {"backward", fsr::params(rcspp::SearchDirection::Backward, 0.0)},
        {"bidirectional early", fsr::params(rcspp::SearchDirection::Bidirectional, 1.5)},
        {"bidirectional midway", fsr::params(rcspp::SearchDirection::Bidirectional, nodes / 2)},
        {"bidirectional late", fsr::params(rcspp::SearchDirection::Bidirectional, nodes - 2.5)}};
}

/// @brief Registers the cost, a clock (the node index, the half-way clock) and @p range with its
///        minimum at @p min_at, then the nodes (node 0 the source, @p sinks the sinks) and arcs.
template <typename GraphType>
void build(GraphType& graph, size_t n_nodes, const std::vector<penalty_test::LoadArc>& arcs,
           const std::set<size_t>& sinks, const rcspp::PenaltyRange<double>& range,
           const std::set<size_t>& min_at) {
    std::map<size_t, std::pair<double, double>> windows;
    for (size_t node = 0; node < n_nodes; ++node) {
        windows[node] = {0.0, static_cast<double>(n_nodes)};
    }
    rcspp::presets::add_cost_resource<RealResource>(graph);
    rcspp::presets::add_window_resource<RealResource>(graph, windows);
    penalty_test::add_range<PenalizedRealResource>(graph, range, min_at);
    for (size_t node = 0; node < n_nodes; ++node) {
        graph.add_node(node, node == 0, sinks.contains(node));
    }
    for (const auto& arc : arcs) {
        graph.template add_arc<RealResource, RealResource, PenalizedRealResource>(
            std::make_tuple(std::make_tuple(arc.cost),
                            std::make_tuple(static_cast<double>(arc.destination - arc.origin)),
                            std::make_tuple(arc.load)),
            arc.origin,
            arc.destination,
            arc.cost);
    }
}

using Graph = rcspp::ResourceGraph<RealResource, RealResource, PenalizedRealResource>;

inline auto make_component_wise_graph() -> std::unique_ptr<Graph> {
    return std::make_unique<Graph>(
        std::make_unique<rcspp::CompositionExtensionFunction<RealResource,
                                                             RealResource,
                                                             PenalizedRealResource>>(),
        std::make_unique<rcspp::CompositionFeasibilityFunction<RealResource,
                                                               RealResource,
                                                               PenalizedRealResource>>(),
        std::make_unique<
            rcspp::CompositionCostFunction<RealResource, RealResource, PenalizedRealResource>>(),
        std::make_unique<rcspp::CompositionDominanceFunction<RealResource,
                                                             RealResource,
                                                             PenalizedRealResource>>());
}

/// @brief The model checks' problems, one per line.
inline auto problems_of(const rcspp::ModelReport& report) -> std::string {
    std::string problems;
    for (const auto& problem : report.problems) {
        problems += problem + "\n";
    }
    return problems;
}

}  // namespace soft_range_backward_test

/// @brief Which rules read backward: a total that only grows, one upper side, at most one minimum,
///        charged.
TEST(PenaltyBounds, ASoftRangeReadsBackward) {
    namespace srb = soft_range_backward_test;
    using rcspp::Penalty;
    const auto range = srb::int_range();
    ASSERT_TRUE(range->reads_backward());
    EXPECT_EQ(range->sink_minimum(), std::optional<int>(4));
    EXPECT_DOUBLE_EQ(range->sink_shortfall().cost(2.0), 6.0);
    EXPECT_EQ(range->join_bounds()->at(3),
              (std::pair<int, int>{0, std::numeric_limits<int>::max()}));
    EXPECT_TRUE(range->join_bounds()->is_uniform());

    const auto soft = [](rcspp::SharedPenalty<int> below, rcspp::SharedPenalty<int> above) {
        return rcspp::PenaltyOptions<int>{.below = std::move(below),
                                          .above = std::move(above),
                                          .charge = Charge::Worst};
    };
    // No minimum; a hard maximum with a soft minimum; a limited excess; a limited shortfall that
    // does not make a floor above 0.
    const auto no_minimum = rcspp::make_penalty_bounds<int>(
        rcspp::make_node_bounds(0, 6),
        soft(Penalty<int>::hard(), rcspp::LinearPenalty<int>::make(1.0)));
    EXPECT_TRUE(no_minimum->reads_backward());
    EXPECT_FALSE(no_minimum->sink_minimum().has_value());
    const auto hard_maximum = rcspp::make_penalty_bounds<int>(
        {{9, {4, 6}}, {8, {4, 6}}},
        soft(rcspp::LinearPenalty<int>::make(1.0), Penalty<int>::hard()),
        0,
        6);
    EXPECT_TRUE(hard_maximum->reads_backward());
    EXPECT_EQ(hard_maximum->join_bounds()->at(9), (std::pair<int, int>{0, 6}));
    const auto limited = rcspp::make_penalty_bounds<int>(
        {{9, {4, 6}}},
        soft(rcspp::LinearPenalty<int>::make(1.0, 4), rcspp::LinearPenalty<int>::make(1.0, 3)),
        0,
        6);
    EXPECT_TRUE(limited->reads_backward());
    EXPECT_EQ(limited->join_bounds()->at(0), (std::pair<int, int>{0, 9}));

    // Forward only: a time window's rule, a hard minimum, a shortfall limit that makes a floor
    // above 0, two minimums, a per-node upper bound, a minimum at every node.
    const auto windows = rcspp::make_penalty_bounds<int>(
        {{9, {4, 6}}},
        {.below = rcspp::Below::wait(), .above = rcspp::LinearPenalty<int>::make(1.0)},
        0,
        6);
    EXPECT_FALSE(windows->reads_backward());
    EXPECT_FALSE(rcspp::make_penalty_bounds<int>(
                     {{9, {4, 6}}},
                     soft(Penalty<int>::hard(), rcspp::LinearPenalty<int>::make(1.0)),
                     0,
                     6)
                     ->reads_backward());
    EXPECT_FALSE(rcspp::make_penalty_bounds<int>({{9, {4, 6}}},
                                                 soft(rcspp::LinearPenalty<int>::make(1.0, 3),
                                                      rcspp::LinearPenalty<int>::make(1.0)),
                                                 0,
                                                 6)
                     ->reads_backward());
    EXPECT_FALSE(rcspp::make_penalty_bounds<int>({{9, {4, 6}}, {8, {3, 6}}},
                                                 soft(rcspp::LinearPenalty<int>::make(1.0),
                                                      rcspp::LinearPenalty<int>::make(1.0)),
                                                 0,
                                                 6)
                     ->reads_backward());
    EXPECT_FALSE(rcspp::make_penalty_bounds<int>(
                     {{9, {4, 6}}, {3, {0, 5}}},
                     soft(rcspp::LinearPenalty<int>::make(1.0), Penalty<int>::hard()),
                     0,
                     6)
                     ->reads_backward());
    EXPECT_FALSE(rcspp::make_penalty_bounds<int>(rcspp::make_node_bounds(2, 6),
                                                 soft(rcspp::LinearPenalty<int>::make(1.0),
                                                      rcspp::LinearPenalty<int>::make(1.0)))
                     ->reads_backward());
}

/// @brief The join pays what the two totals owe together: with each half's own excess, the
///        path's excess and shortfall, for every split of every total up to 12.
TEST(JoinedPenaltyCostFunction, TheJoinPaysWhatTheTotalsOweTogether) {
    namespace srb = soft_range_backward_test;
    const auto range = srb::int_range();
    const rcspp::JoinedPenaltyCostFunction<rcspp::PenalizedIntResource> cost(range);
    EXPECT_EQ(cost.cost_kind(), rcspp::CostKind::Joined);
    EXPECT_DOUBLE_EQ(cost.get_cost(rcspp::PenalizedIntResource(3, 2.5)), 2.5);
    const auto& above = range->default_sides().above;
    const auto excess = [&](int total) { return above->cost(static_cast<double>(total) - 6.0); };
    for (int prefix = 0; prefix <= 12; ++prefix) {
        for (int suffix = 0; prefix + suffix <= 12; ++suffix) {
            const double joined = excess(prefix) + excess(suffix) +
                                  cost.join_cost(rcspp::PenalizedIntResource(prefix),
                                                 rcspp::PenalizedIntResource(suffix));
            const double path = excess(prefix + suffix) + 3.0 * std::max(0, 4 - (prefix + suffix));
            EXPECT_NEAR(joined, path, 1e-12) << prefix << " + " << suffix;
        }
    }
    EXPECT_THROW(rcspp::JoinedPenaltyCostFunction<rcspp::PenalizedIntResource>{nullptr},
                 std::invalid_argument);
    const auto windows = rcspp::make_penalty_bounds<int>(
        rcspp::make_node_bounds(0, 6),
        {.below = rcspp::Below::wait(), .above = rcspp::LinearPenalty<int>::make(1.0)});
    EXPECT_THROW(rcspp::JoinedPenaltyCostFunction<rcspp::PenalizedIntResource>{windows},
                 std::invalid_argument);
}

/// @brief Going backward, a soft range adds the load and pays the growth of its own excess, no
///        shortfall; a rule that does not read backward declares no kind.
TEST(PenaltyExtensionFunction, ReadsASoftRangeBackward) {
    namespace srb = soft_range_backward_test;
    using rcspp::PenalizedIntResource;
    rcspp::PenaltyExtensionFunction<PenalizedIntResource> extension(srb::int_range());
    EXPECT_EQ(extension.directional_resource_kind(), rcspp::DirectionalResourceKind::Accumulate);
    PenalizedIntResource extended;
    // 5 + 4 = 9: 3 over 6, 1 + 1 + 5 = 7; from 5, nothing was owed.
    extension.extend_back(PenalizedIntResource(5, 0.5), PenalizedIntResource(4), &extended);
    EXPECT_EQ(extended.get_value(), 9);
    EXPECT_DOUBLE_EQ(extended.penalty(), 7.5);
    // 1 + 1 = 2: under the minimum, and nothing charged for it going backward.
    extension.extend_back(PenalizedIntResource(1), PenalizedIntResource(1), &extended);
    EXPECT_EQ(extended.get_value(), 2);
    EXPECT_DOUBLE_EQ(extended.penalty(), 0.0);

    rcspp::PenaltyExtensionFunction<PenalizedIntResource> windows(rcspp::make_penalty_bounds<int>(
        rcspp::make_node_bounds(0, 6),
        {.below = rcspp::Below::wait(), .above = rcspp::LinearPenalty<int>::make(1.0)}));
    EXPECT_EQ(windows.directional_resource_kind(), rcspp::DirectionalResourceKind::Unspecified);
}

/// @brief Soft ranges on random DAGs with several sinks, the minimum at every sink, against every
///        path: forward, backward and bidirectional halved early, midway and late; both
///        dominances; Simple and Pulling; preprocessing on and off.
TEST(SoftRangeBackward, SolvesMatchBruteForce) {
    namespace srb = soft_range_backward_test;
    namespace pt = penalty_test;
    namespace fst = finite_state_test;
    constexpr size_t kNodes = 10;
    const std::set<size_t> sinks{5, 8, kNodes - 1};
    size_t feasible = 0;
    size_t cases = 0;
    for (const auto& [name, range, with_minimum] : srb::ranges()) {
        const std::set<size_t> min_at = with_minimum ? sinks : std::set<size_t>{};
        for (unsigned seed = 0; seed < 6; ++seed) {
            const auto arcs = pt::random_dag(seed + 100, kNodes, sinks);
            const double expected =
                pt::brute_force_total(arcs, sinks, range.min, range.below, range.max, range.above);
            feasible += std::isinf(expected) ? 0 : 1;
            ++cases;
            // Each graph keeps its own type: the shortcut registers the range on the total-cost
            // graph, add_range by hand on the component-wise one.
            const auto check = [&](auto& graph, bool total_cost) {
                srb::build(graph, kNodes, arcs, sinks, range, min_at);
                const std::string where = name + ", seed " + std::to_string(seed) +
                                          (total_cost ? ", total cost" : ", component-wise");
                const auto report = graph.check_model(rcspp::SearchDirection::Bidirectional);
                ASSERT_TRUE(report.ok()) << where << ": " << srb::problems_of(report);
                for (const bool preprocess : {false, true}) {
                    for (const auto& [run_name, run] : srb::runs(kNodes)) {
                        const double simple = fst::best_of(
                            graph.template solve<rcspp::strategy::Simple>(run,
                                                                          srb::kInfinity,
                                                                          preprocess));
                        const double pulling = fst::best_of(
                            graph.template solve<rcspp::strategy::Pulling>(run,
                                                                           srb::kInfinity,
                                                                           preprocess));
                        for (const double found : {simple, pulling}) {
                            if (std::isinf(expected)) {
                                EXPECT_TRUE(std::isinf(found)) << where << ", " << run_name;
                            } else {
                                EXPECT_NEAR(found, expected, 1e-6)
                                    << where << ", " << run_name << ", preprocess " << preprocess;
                            }
                        }
                    }
                }
            };
            check(*srb::make_component_wise_graph(), false);
            check(*rcspp::make_total_cost_graph<RealResource,
                                                RealResource,
                                                rcspp::PenalizedRealResource>(),
                  true);
        }
    }
    EXPECT_GE(feasible, cases - 2);
}

/// @brief A soft minimum must apply at every sink and nowhere else: one left out of a sink, or set
///        at a node in the middle, is told by the model checks. Every load is 1, under the
///        minimum of 5 on every path.
TEST(SoftRangeBackward, AMinimumAtTheWrongNodesIsTold) {
    namespace srb = soft_range_backward_test;
    namespace pt = penalty_test;
    // 0 -> 1 -> 2 -> 3 (a sink), 1 -> 4 (a sink).
    const std::vector<pt::LoadArc> arcs{{0, 1, 1.0, 1.0},
                                        {1, 2, 1.0, 1.0},
                                        {2, 3, 1.0, 1.0},
                                        {1, 4, 1.0, 1.0}};
    const std::set<size_t> sinks{3, 4};
    const rcspp::PenaltyRange<double> range{.min = 5.0,
                                            .below = rcspp::LinearPenalty<double>::make(2.0),
                                            .max = 8.0,
                                            .above = rcspp::LinearPenalty<double>::make(1.0)};
    {
        auto graph = srb::make_component_wise_graph();
        srb::build(*graph, 5, arcs, sinks, range, sinks);
        for (const auto direction :
             {rcspp::SearchDirection::Backward, rcspp::SearchDirection::Bidirectional}) {
            const auto report = graph->check_model(direction);
            EXPECT_TRUE(report.ok()) << srb::problems_of(report);
        }
    }
    {
        // Sink 4 left out: the join charges a shortfall the forward search does not.
        auto graph = srb::make_component_wise_graph();
        srb::build(*graph, 5, arcs, sinks, range, {3});
        const auto bidirectional = graph->check_model(rcspp::SearchDirection::Bidirectional);
        EXPECT_FALSE(bidirectional.ok());
        EXPECT_NE(srb::problems_of(bidirectional).find("the join does not cost"), std::string::npos)
            << srb::problems_of(bidirectional);
        EXPECT_FALSE(graph->check_model(rcspp::SearchDirection::Backward).ok());
    }
    {
        // Node 2 too: the forward search charges a shortfall there that no backward label pays.
        auto graph = srb::make_component_wise_graph();
        srb::build(*graph, 5, arcs, sinks, range, {2, 3, 4});
        const auto backward = graph->check_model(rcspp::SearchDirection::Backward);
        EXPECT_FALSE(backward.ok());
        EXPECT_NE(srb::problems_of(backward).find("not the same read backward"), std::string::npos)
            << srb::problems_of(backward);
    }
}

namespace soft_range_backward_test {

/// @brief A total priced by its square whose join forgets the cross term `2 a b`.
class ForgetfulSquareCostFunction
    : public rcspp::Clonable<ForgetfulSquareCostFunction, rcspp::CostFunction<rcspp::IntResource>> {
    public:
        [[nodiscard]] auto get_cost(const rcspp::IntResource& resource) const -> double override {
            const auto value = static_cast<double>(resource.get_value());
            return value * value;
        }
        [[nodiscard]] auto cost_kind() const -> rcspp::CostKind override {
            return rcspp::CostKind::Joined;
        }
};

}  // namespace soft_range_backward_test

/// @brief JoinCheck's probe is generic: a joined cost whose join forgets what the halves owe
///        together is told; the square's own join passes.
TEST(JoinCheck, AJoinThatForgetsWhatTheHalvesOweIsTold) {
    namespace srb = soft_range_backward_test;
    namespace jct = join_cost_test;
    std::mt19937 rng(3);
    const auto instance = jct::random_load_instance(rng);
    for (const bool forgetful : {false, true}) {
        auto graph = jct::make_component_wise_load_graph();
        std::map<size_t, std::pair<double, double>> windows;
        for (size_t node = 0; node < instance.nodes; ++node) {
            windows[node] = {0.0, double(instance.nodes)};
        }
        rcspp::presets::add_cost_resource<RealResource>(*graph);
        rcspp::presets::add_window_resource<RealResource>(*graph, windows);
        std::unique_ptr<rcspp::CostFunction<rcspp::IntResource>> cost;
        if (forgetful) {
            cost = std::make_unique<srb::ForgetfulSquareCostFunction>();
        } else {
            cost = std::make_unique<jct::SquareCostFunction>();
        }
        graph->add_resource<rcspp::IntResource>(
            std::make_unique<rcspp::AdditionExtensionFunction<rcspp::IntResource>>(),
            std::make_unique<rcspp::TrivialFeasibilityFunction<rcspp::IntResource>>(),
            std::move(cost),
            std::make_unique<rcspp::ValueDominanceFunction<rcspp::IntResource>>());
        for (size_t node = 0; node < instance.nodes; ++node) {
            graph->add_node(node, node == 0, node + 1 == instance.nodes);
        }
        // A load of 1 on every arc, so that every pair owes 2 a b = 2 at the join.
        for (const auto& arc : instance.arcs) {
            graph->add_arc<RealResource, RealResource, rcspp::IntResource>(
                std::make_tuple(std::make_tuple(arc.cost),
                                std::make_tuple(double(arc.destination - arc.origin)),
                                std::make_tuple(1)),
                arc.origin,
                arc.destination,
                arc.cost);
        }
        const auto report = graph->check_model(rcspp::SearchDirection::Bidirectional);
        if (forgetful) {
            EXPECT_FALSE(report.ok());
            EXPECT_NE(srb::problems_of(report).find("the join does not cost"), std::string::npos)
                << srb::problems_of(report);
        } else {
            EXPECT_TRUE(report.ok()) << srb::problems_of(report);
        }
    }
}
