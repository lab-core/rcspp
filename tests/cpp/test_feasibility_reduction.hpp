// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// The feasibility reduction (preprocess=true) and the lower bounds: a minimum on a running total,
// a minimum size of a set, a value the path must have collected. The reduction tests each arc from
// the values one step from a source, which are the smallest a path brings, so a lower bound is
// hardest to meet there and used to remove arcs that feasible paths take.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

namespace feasibility_reduction_test {

using rcspp::IntResource;
using rcspp::RealResource;
using rcspp::SetResource;

inline constexpr double kInfinity = std::numeric_limits<double>::infinity();

/// @brief The best cost a solve found; infinity when it found no path.
inline double best_of(const rcspp::SolveResult& result) {
    double best = kInfinity;
    for (const auto& solution : result.solutions) {
        best = std::min(best, solution.cost);
    }
    return best;
}

/// @brief Solves with Simple, with the graph preprocessing on or off.
template <typename GraphType>
rcspp::SolveResult solve(GraphType& graph, bool preprocess) {
    return graph.template solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                                         kInfinity,
                                                         preprocess);
}

/// @brief A dominance that compares nothing but equal values: sound under any bound, so that a
///        solve's answer depends on the preprocessing alone. (A smaller total does not dominate a
///        larger one under a minimum ahead.)
template <typename ResourceType>
class EqualValueDominance : public rcspp::Clonable<EqualValueDominance<ResourceType>,
                                                   rcspp::DominanceFunction<ResourceType>> {
    public:
        [[nodiscard]] bool check_dominance(const ResourceType& lhs,
                                           const ResourceType& rhs) override {
            return lhs.get_value() == rhs.get_value();
        }
        bool fast_check_dominance(const ResourceType& lhs, const ResourceType& rhs,
                                  double /*delta*/) override {
            return lhs.get_value() == rhs.get_value();
        }
};

/// @brief A cost and a running total (each arc adds its load) bounded by @p bounds per node, on
///        the path 0-1-2-3 (cost 1 and load 1 per arc) plus the arcs @p extra (origin,
///        destination, load).
inline auto make_total_graph(std::map<size_t, std::pair<int, int>> bounds,
                             const std::vector<std::tuple<size_t, size_t, int>>& extra = {}) {
    auto graph = std::make_unique<rcspp::ResourceGraph<RealResource, IntResource>>();
    rcspp::presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<IntResource>(
        std::make_unique<rcspp::AdditionExtensionFunction<IntResource>>(),
        std::make_unique<rcspp::MinMaxFeasibilityFunction<IntResource>>(0, 100, std::move(bounds)),
        std::make_unique<rcspp::TrivialCostFunction<IntResource>>(),
        std::make_unique<rcspp::ValueDominanceFunction<IntResource>>());
    graph->add_node(0, true, false);
    graph->add_node(1);
    graph->add_node(2);
    graph->add_node(3, false, true);
    for (size_t node = 0; node < 3; ++node) {
        graph->add_arc<RealResource, IntResource>({1.0, 1}, node, node + 1, 1.0);
    }
    for (const auto& [origin, destination, load] : extra) {
        graph->add_arc<RealResource, IntResource>({1.0, load}, origin, destination, 1.0);
    }
    return graph;
}

/// @brief A cost and the set of nodes visited (each arc adds its origin) checked by @p
///        feasibility, on the path 0-1-2-3 (cost 1 per arc).
inline auto make_visited_graph(
    std::unique_ptr<rcspp::FeasibilityFunction<SetResource<int>>> feasibility) {
    auto graph = std::make_unique<rcspp::ResourceGraph<RealResource, SetResource<int>>>();
    rcspp::presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<SetResource<int>>(
        std::make_unique<rcspp::UnionExtensionFunction<SetResource<int>>>(),
        std::move(feasibility),
        std::make_unique<rcspp::TrivialCostFunction<SetResource<int>>>(),
        std::make_unique<rcspp::SubsetDominanceFunction<SetResource<int>>>());
    graph->add_node(0, true, false);
    graph->add_node(1);
    graph->add_node(2);
    graph->add_node(3, false, true);
    for (size_t node = 0; node < 3; ++node) {
        graph->add_arc<RealResource, SetResource<int>>(
            std::make_tuple(std::make_tuple(1.0), std::make_tuple(std::set<int>{int(node)})),
            node,
            node + 1,
            1.0);
    }
    return graph;
}

/// @brief Expects the only path, of cost 3, with the preprocessing on, twice (a reduction's
///        removals are kept for the next solve), and no arc removed.
template <typename GraphType>
void expect_the_path_is_kept(GraphType& graph) {
    for (int round = 0; round < 2; ++round) {
        const auto result = solve(graph, true);
        ASSERT_EQ(result.solutions.size(), 1U) << "solve " << round;
        EXPECT_DOUBLE_EQ(result.solutions.front().cost, 3.0);
    }
    EXPECT_TRUE(graph.get_removed_arc_ids().empty());
}

}  // namespace feasibility_reduction_test

/// @brief The defect report's reproduction: at least 3 at the sink, on a path that loads exactly 3.
///        The reduction gave node 2 the value 1, one step from the source, and removed arc 2-3.
TEST(FeasibilityReduction, KeepsAPathThatMeetsAMinimumAtTheSink) {
    namespace frt = feasibility_reduction_test;
    auto graph = frt::make_total_graph({{3, {3, 100}}});
    frt::expect_the_path_is_kept(*graph);
}

/// @brief A minimum on the way, at node 2, which only the path through node 1 meets.
TEST(FeasibilityReduction, KeepsAPathThatMeetsAMinimumOnTheWay) {
    namespace frt = feasibility_reduction_test;
    auto graph = frt::make_total_graph({{2, {2, 100}}});
    frt::expect_the_path_is_kept(*graph);
}

/// @brief A set that must hold 3 nodes at the sink (@c SizeFeasibilityFunction).
TEST(FeasibilityReduction, KeepsAPathThatMeetsASizeMinimum) {
    namespace frt = feasibility_reduction_test;
    auto graph = frt::make_visited_graph(
        std::make_unique<rcspp::SizeFeasibilityFunction<frt::SetResource<int>>>(
            0U,
            100U,
            std::map<size_t, std::pair<size_t, size_t>>{{3, {3U, 100U}}}));
    frt::expect_the_path_is_kept(*graph);
}

/// @brief A value the path must have collected before the sink: node 0, which the value one arc
///        from node 1 does not hold at node 2 (@c IntersectionFeasibilityFunction with required
///        values).
TEST(FeasibilityReduction, KeepsAPathThatCollectsARequiredValue) {
    namespace frt = feasibility_reduction_test;
    auto graph = frt::make_visited_graph(
        std::make_unique<rcspp::IntersectionFeasibilityFunction<frt::SetResource<int>>>(
            std::map<size_t, std::set<int>>{{3, {0}}},
            /*forbidden=*/false));
    frt::expect_the_path_is_kept(*graph);
}

/// @brief The reduction still tests the maximum next to a minimum: an arc that loads more than the
///        sink allows is removed, the path that meets both bounds kept.
TEST(FeasibilityReduction, StillRemovesAnArcOverTheMaximum) {
    namespace frt = feasibility_reduction_test;
    auto graph = frt::make_total_graph({{3, {3, 5}}}, {{2, 3, 10}});
    const auto result = frt::solve(*graph, true);
    ASSERT_EQ(result.solutions.size(), 1U);
    EXPECT_DOUBLE_EQ(result.solutions.front().cost, 3.0);
    EXPECT_EQ(graph->get_removed_arc_ids().size(), 1U);
}

namespace feasibility_reduction_test {

/// @brief A random graph (arcs from lower to higher node ids, node 0 the source, the last node the
///        sink) with a cost and a running total bounded per node, some bounds with a minimum.
struct Instance {
        size_t nodes = 0;
        std::vector<std::tuple<size_t, size_t, double, int>> arcs;  ///< origin, dest, cost, load
        std::map<size_t, std::pair<int, int>> bounds;               ///< nodes absent: [0, 100]
};

inline Instance random_instance(unsigned seed) {
    std::mt19937 generator(seed);
    std::uniform_int_distribution<int> coin(0, 99);
    std::uniform_int_distribution<int> load(0, 3);
    std::uniform_int_distribution<int> cost(1, 9);
    Instance instance;
    instance.nodes = 8;
    for (size_t origin = 0; origin + 1 < instance.nodes; ++origin) {
        for (size_t destination = origin + 1; destination < instance.nodes; ++destination) {
            if (destination == origin + 1 || coin(generator) < 35) {
                instance.arcs.emplace_back(origin,
                                           destination,
                                           double(cost(generator)),
                                           load(generator));
            }
        }
    }
    for (size_t node = 1; node < instance.nodes; ++node) {
        const int draw = coin(generator);
        if (draw < 30) {
            const int minimum = 1 + coin(generator) % 6;
            instance.bounds.emplace(node, std::pair<int, int>{minimum, minimum + 2 + draw % 5});
        } else if (draw < 45) {
            instance.bounds.emplace(node, std::pair<int, int>{0, 2 + draw % 4});
        }
    }
    return instance;
}

/// @brief The best cost over every path whose total stays within each node's bounds.
inline double brute_force(const Instance& instance) {
    double best = kInfinity;
    auto within = [&](size_t node, int total) {
        const auto it = instance.bounds.find(node);
        const auto [minimum, maximum] =
            it != instance.bounds.end() ? it->second : std::pair<int, int>{0, 100};
        return minimum <= total && total <= maximum;
    };
    auto visit = [&](auto&& self, size_t node, double cost, int total) -> void {
        if (node + 1 == instance.nodes) {
            best = std::min(best, cost);
            return;
        }
        for (const auto& [origin, destination, arc_cost, arc_load] : instance.arcs) {
            if (origin == node && within(destination, total + arc_load)) {
                self(self, destination, cost + arc_cost, total + arc_load);
            }
        }
    };
    visit(visit, 0, 0.0, 0);
    return best;
}

inline auto build(const Instance& instance) {
    auto graph = std::make_unique<rcspp::ResourceGraph<RealResource, IntResource>>();
    rcspp::presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<IntResource>(
        std::make_unique<rcspp::AdditionExtensionFunction<IntResource>>(),
        std::make_unique<rcspp::MinMaxFeasibilityFunction<IntResource>>(0, 100, instance.bounds),
        std::make_unique<rcspp::TrivialCostFunction<IntResource>>(),
        std::make_unique<EqualValueDominance<IntResource>>());
    for (size_t node = 0; node < instance.nodes; ++node) {
        graph->add_node(node, node == 0, node + 1 == instance.nodes);
    }
    for (const auto& [origin, destination, cost, load] : instance.arcs) {
        graph->add_arc<RealResource, IntResource>({cost, load}, origin, destination, cost);
    }
    return graph;
}

}  // namespace feasibility_reduction_test

/// @brief Per-node minimums and maximums on random graphs: the best path with the preprocessing
///        on, solved twice, is the best of every path; the maximums still let the reduction
///        remove arcs.
TEST(FeasibilityReduction, MinimumsMatchBruteForceOnRandomGraphs) {
    namespace frt = feasibility_reduction_test;
    size_t feasible = 0;
    size_t removed = 0;
    for (unsigned seed = 0; seed < 60; ++seed) {
        const auto instance = frt::random_instance(seed);
        const double expected = frt::brute_force(instance);
        feasible += std::isinf(expected) ? 0 : 1;
        auto graph = frt::build(instance);
        for (int round = 0; round < 2; ++round) {
            const double found = frt::best_of(frt::solve(*graph, true));
            if (std::isinf(expected)) {
                EXPECT_TRUE(std::isinf(found)) << "seed " << seed << ", solve " << round;
            } else {
                EXPECT_DOUBLE_EQ(found, expected) << "seed " << seed << ", solve " << round;
            }
        }
        removed += graph->get_removed_arc_ids().size();
    }
    EXPECT_GE(feasible, 30U);
    EXPECT_GT(removed, 0U);
}

namespace feasibility_reduction_test {

/// @brief A user's feasibility function with a minimum, written before the reduction's test
///        existed: it keeps today's test there.
class AtLeastTwo : public rcspp::Clonable<AtLeastTwo, rcspp::FeasibilityFunction<IntResource>> {
    public:
        [[nodiscard]] auto is_feasible(const IntResource& resource) -> bool override {
            return resource.get_value() >= 2;
        }
};

inline SetResource<int> set_of(std::set<int> values) {
    SetResource<int> resource;
    resource.set_value(std::move(values));
    return resource;
}

}  // namespace feasibility_reduction_test

/// @brief Each function's test for the reduction: the maximum without the minimum, forbidden
///        values without required ones, and today's test for a function that does not override it.
TEST(FeasibilityReduction, EachFunctionLeavesItsMinimumOut) {
    namespace frt = feasibility_reduction_test;
    using frt::IntResource;
    using frt::SetResource;

    auto min_max = rcspp::MinMaxFeasibilityFunction<IntResource>(
                       0,
                       100,
                       std::map<size_t, std::pair<int, int>>{{3, {3, 5}}})
                       .create(3);
    EXPECT_FALSE(min_max->is_feasible(IntResource(1)));
    EXPECT_TRUE(min_max->is_feasible_for_reduction(IntResource(1)));
    EXPECT_TRUE(min_max->is_feasible_for_reduction(IntResource(5)));
    EXPECT_FALSE(min_max->is_feasible_for_reduction(IntResource(6)));

    auto size = rcspp::SizeFeasibilityFunction<SetResource<int>>(
                    0U,
                    100U,
                    std::map<size_t, std::pair<size_t, size_t>>{{3, {2U, 3U}}})
                    .create(3);
    EXPECT_FALSE(size->is_feasible(frt::set_of({7})));
    EXPECT_TRUE(size->is_feasible_for_reduction(frt::set_of({7})));
    EXPECT_TRUE(size->is_feasible_for_reduction(frt::set_of({1, 2, 3})));
    EXPECT_FALSE(size->is_feasible_for_reduction(frt::set_of({1, 2, 3, 4})));

    auto required = rcspp::IntersectionFeasibilityFunction<SetResource<int>>(
                        std::map<size_t, std::set<int>>{{3, {1}}},
                        /*forbidden=*/false)
                        .create(3);
    EXPECT_FALSE(required->is_feasible(frt::set_of({2})));
    EXPECT_TRUE(required->is_feasible_for_reduction(frt::set_of({2})));

    auto forbidden = rcspp::IntersectionFeasibilityFunction<SetResource<int>>(
                         std::map<size_t, std::set<int>>{{3, {1}}},
                         /*forbidden=*/true)
                         .create(3);
    EXPECT_FALSE(forbidden->is_feasible_for_reduction(frt::set_of({1, 2})));
    EXPECT_TRUE(forbidden->is_feasible_for_reduction(frt::set_of({2})));

    frt::AtLeastTwo user;
    EXPECT_FALSE(user.is_feasible_for_reduction(IntResource(1)));
    EXPECT_TRUE(user.is_feasible_for_reduction(IntResource(2)));
}
