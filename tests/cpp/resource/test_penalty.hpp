// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// Soft and hard bounds with one rule: Penalty (what a violation costs), PenaltyBounds (the rule),
// PenaltyExtensionFunction, MinMaxDominanceFunction, TotalCostDominanceFunction and the shortcuts.
// Hard rules must solve exactly as today's presets, forward, backward and bidirectionally; soft
// ones must find the cheapest path that enumerating every path finds, under both label dominances,
// several strategies and containers, preprocessing on and off. The Debug builds of the suite define
// RCSPP_VERIFY_COST_CACHE and RCSPP_VERIFY_COST_ORDER, which check every kept cost and every pair
// a cost-ordered container skips in these solves.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

namespace penalty_test {

using rcspp::Below;
using rcspp::Charge;
using rcspp::IntResource;
using rcspp::PenalizedIntResource;
using rcspp::PenalizedRealResource;
using rcspp::Penalty;
using rcspp::RealResource;
using rcspp::SharedPenalty;

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// ── Random instances ─────────────────────────────────────────────────────────────────────────

/// @brief One arc: cost, travel time, load.
struct Arc {
        size_t origin;
        size_t destination;
        double cost;
        double time;
        int load;
};

/// @brief A random layered instance: source 0, @c layers layers of @c width nodes, sink last; a
///        time window per node; costs in [-10, 10], travel times in [1, 4], loads in [0, 3].
struct Instance {
        size_t n_nodes = 0;
        std::vector<Arc> arcs;
        std::map<size_t, std::pair<double, double>> windows;
        double horizon = 40.0;

        [[nodiscard]] size_t sink() const { return n_nodes - 1; }
};

inline Instance random_instance(unsigned seed, size_t layers = 4, size_t width = 3) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> cost(-10.0, 10.0);
    std::uniform_real_distribution<double> travel(1.0, 4.0);
    std::uniform_int_distribution<int> load(0, 3);
    std::uniform_real_distribution<double> opening(0.0, 12.0);
    std::uniform_real_distribution<double> width_of(1.0, 6.0);
    std::bernoulli_distribution keep(0.6);
    std::bernoulli_distribution skip(0.25);
    Instance instance;
    instance.n_nodes = 2 + layers * width;
    auto layer_nodes = [&](size_t layer) {
        std::vector<size_t> nodes;
        if (layer == 0) {
            nodes.push_back(0);
        } else if (layer == layers + 1) {
            nodes.push_back(instance.n_nodes - 1);
        } else {
            for (size_t i = 0; i < width; ++i) {
                nodes.push_back(1 + (layer - 1) * width + i);
            }
        }
        return nodes;
    };
    for (size_t layer = 0; layer <= layers; ++layer) {
        for (const size_t origin : layer_nodes(layer)) {
            bool linked = false;
            for (const size_t destination : layer_nodes(layer + 1)) {
                if (keep(rng)) {
                    instance.arcs.push_back(
                        {origin, destination, cost(rng), travel(rng), load(rng)});
                    linked = true;
                }
            }
            if (!linked) {
                instance.arcs.push_back(
                    {origin, layer_nodes(layer + 1).front(), cost(rng), travel(rng), load(rng)});
            }
            if (layer + 2 <= layers + 1 && skip(rng)) {
                instance.arcs.push_back(
                    {origin, layer_nodes(layer + 2).back(), cost(rng), travel(rng), load(rng)});
            }
        }
    }
    for (size_t node = 1; node + 1 < instance.n_nodes; ++node) {
        const double open = opening(rng);
        instance.windows.emplace(node, std::pair<double, double>{open, open + width_of(rng)});
    }
    instance.windows.emplace(0, std::pair<double, double>{0.0, instance.horizon});
    instance.windows.emplace(instance.sink(), std::pair<double, double>{0.0, instance.horizon});
    return instance;
}

// ── The model, and its brute force ───────────────────────────────────────────────────────────

/// @brief A model: soft or hard windows (late arrivals; early ones waited for, or charged), and a
///        total load in a range (its maximum everywhere, its minimum at the sink).
struct Model {
        SharedPenalty<double> late = Penalty<double>::hard();
        SharedPenalty<double> early;  ///< charged instead of waited for when set
        int max_load = 6;
        SharedPenalty<int> over = Penalty<int>::hard();
        int min_load = 0;
        SharedPenalty<int> under = Penalty<int>::hard();
};

/// @brief The cheapest path cost, enumerating every path and charging what the model says,
///        written independently of the functions under test.
inline double brute_force(const Instance& instance, const Model& model) {
    double best = kInfinity;
    auto visit =
        [&](auto&& self, size_t node, double cost, double time, int load, double penalty) -> void {
        if (node == instance.sink()) {
            // The load: its largest excess (the final one, as it only grows), its shortfall here.
            const double over = static_cast<double>(load - model.max_load);
            const double under = static_cast<double>(model.min_load - load);
            if (!model.over->allows(over) || !model.under->allows(under)) {
                return;
            }
            best =
                std::min(best, cost + penalty + model.over->cost(over) + model.under->cost(under));
            return;
        }
        for (const auto& arc : instance.arcs) {
            if (arc.origin != node) {
                continue;
            }
            const auto [open, close] = instance.windows.at(arc.destination);
            double next_time = time + arc.time;
            double next_penalty = penalty;
            if (model.early != nullptr) {
                if (!model.early->allows(open - next_time)) {
                    continue;
                }
                next_penalty += model.early->cost(open - next_time);
            } else {
                next_time = std::max(open, next_time);
            }
            if (!model.late->allows(next_time - close)) {
                continue;
            }
            next_penalty += model.late->cost(next_time - close);
            const int next_load = load + arc.load;
            if (!model.over->allows(static_cast<double>(next_load - model.max_load))) {
                continue;
            }
            self(self, arc.destination, cost + arc.cost, next_time, next_load, next_penalty);
        }
    };
    visit(visit, 0, 0.0, 0.0, 0, 0.0);
    return best;
}

/// @brief The graph's resource types: cost, time, load.
using Composition =
    rcspp::ResourceTypeComposition<RealResource, PenalizedRealResource, PenalizedIntResource>;
/// @brief A graph comparing each component on its own, its cost the sum of every component's.
using ComponentWiseGraph =
    rcspp::ResourceGraph<RealResource, PenalizedRealResource, PenalizedIntResource>;

/// @brief Registers @p rule on @p graph: with the shortcut on a graph from
///        @c make_total_cost_graph, or where nothing charges; otherwise (a component-wise graph of
///        the test's own, which the shortcut refuses) by hand, the shortcut's functions with a
///        dominance that compares the penalties one by one.
template <typename ResourceType, typename GraphType, typename V>
void add_rule(GraphType& graph, const rcspp::SharedPenaltyBounds<V>& rule) {
    if (rcspp::is_total_cost_graph_v<GraphType> || !rule->can_charge()) {
        rcspp::add_penalized_resource<ResourceType>(graph, rule);
        return;
    }
    // A soft range reads backward: the join tests the halves' sum and pays what they owe together.
    auto extension = std::make_unique<rcspp::PenaltyExtensionFunction<ResourceType>>(rule);
    const bool reads_backward = extension->reads_backward();
    std::unique_ptr<rcspp::CostFunction<ResourceType>> cost;
    if (reads_backward) {
        cost = std::make_unique<rcspp::JoinedPenaltyCostFunction<ResourceType>>(rule);
    } else {
        cost = std::make_unique<rcspp::PenaltyCostFunction<ResourceType>>();
    }
    graph.template add_resource<ResourceType>(
        std::move(extension),
        std::make_unique<rcspp::MinMaxFeasibilityFunction<ResourceType, V>>(
            reads_backward ? rule->join_bounds() : rule->hard_bounds()),
        std::move(cost),
        std::make_unique<rcspp::MinMaxDominanceFunction<ResourceType, V>>(
            rule->requirement_bounds(),
            rcspp::PenaltyComparison::Compared));
}

/// @brief @c add_penalized_window_resource on a total-cost graph; its rule, by @ref add_rule, on
///        any other.
template <typename ResourceType, typename GraphType, typename V>
void add_windows(GraphType& graph, const std::map<size_t, std::pair<V, V>>& windows,
                 const SharedPenalty<V>& late, V default_max) {
    if constexpr (rcspp::is_total_cost_graph_v<GraphType>) {
        rcspp::add_penalized_window_resource<ResourceType>(graph, windows, late, default_max);
    } else {
        add_rule<ResourceType>(
            graph,
            rcspp::make_penalty_bounds<V>(
                rcspp::make_node_bounds<V>(V{}, default_max, windows),
                {.below = Below::wait(), .above = late, .charge = Charge::EachVisit}));
    }
}

/// @brief @c add_penalized_range_resource on a total-cost graph; its rule, by @ref add_rule, on
///        any other.
template <typename ResourceType, typename GraphType, typename V>
void add_range(GraphType& graph, const rcspp::PenaltyRange<V>& range,
               const std::set<size_t>& min_at) {
    if constexpr (rcspp::is_total_cost_graph_v<GraphType>) {
        rcspp::add_penalized_range_resource<ResourceType>(graph, range, min_at);
    } else {
        std::map<size_t, std::pair<V, V>> by_node;
        for (const size_t node : min_at) {
            by_node.emplace(node, std::pair<V, V>{range.min, range.max});
        }
        add_rule<ResourceType>(
            graph,
            rcspp::make_penalty_bounds<V>(
                rcspp::make_node_bounds<V>(V{}, range.max, std::move(by_node)),
                {.below = range.below, .above = range.above, .charge = Charge::Worst}));
    }
}

/// @brief Builds @p instance and @p model on @p graph, with the shortcuts.
template <typename GraphType>
void build(GraphType& graph, const Instance& instance, const Model& model) {
    rcspp::presets::add_cost_resource<RealResource>(graph);
    if (model.early != nullptr) {
        add_rule<PenalizedRealResource>(
            graph,
            rcspp::make_penalty_bounds<double>(
                instance.windows,
                {.below = model.early, .above = model.late, .charge = Charge::EachVisit},
                0.0,
                instance.horizon));
    } else {
        add_windows<PenalizedRealResource>(graph, instance.windows, model.late, instance.horizon);
    }
    add_range<PenalizedIntResource>(graph,
                                    rcspp::PenaltyRange<int>{.min = model.min_load,
                                                             .below = model.under,
                                                             .max = model.max_load,
                                                             .above = model.over},
                                    {instance.sink()});
    for (size_t node = 0; node < instance.n_nodes; ++node) {
        graph.add_node(node, node == 0, node == instance.sink());
    }
    for (const auto& arc : instance.arcs) {
        graph.template add_arc<RealResource, PenalizedRealResource, PenalizedIntResource>(
            std::make_tuple(std::make_tuple(arc.cost),
                            std::make_tuple(arc.time),
                            std::make_tuple(arc.load)),
            arc.origin,
            arc.destination,
            arc.cost);
    }
}

/// @brief A component-wise graph whose cost is the sum of every component's: the shortcuts refuse
///        it for a rule that charges, so the tests register on it by hand (@ref add_rule).
inline std::unique_ptr<ComponentWiseGraph> make_component_wise_graph() {
    return std::make_unique<ComponentWiseGraph>(
        std::make_unique<rcspp::CompositionExtensionFunction<RealResource,
                                                             PenalizedRealResource,
                                                             PenalizedIntResource>>(),
        std::make_unique<rcspp::CompositionFeasibilityFunction<RealResource,
                                                               PenalizedRealResource,
                                                               PenalizedIntResource>>(),
        std::make_unique<rcspp::CompositionCostFunction<RealResource,
                                                        PenalizedRealResource,
                                                        PenalizedIntResource>>(),
        std::make_unique<rcspp::CompositionDominanceFunction<RealResource,
                                                             PenalizedRealResource,
                                                             PenalizedIntResource>>());
}

/// @brief The best cost a solve finds, or infinity.
inline double best_of(const rcspp::SolveResult& result) {
    return result.solutions.empty() ? kInfinity : result.solutions.front().cost;
}

/// @brief Solves @p instance under @p model with every dominance, strategy and container the
///        test covers, and checks each against @p expected.
inline void expect_all_solves_find(const Instance& instance, const Model& model, double expected,
                                   const std::string& what) {
    auto check = [&](double found, const std::string& how) {
        if (std::isinf(expected)) {
            EXPECT_TRUE(std::isinf(found)) << what << ", " << how << ": found " << found;
        } else {
            EXPECT_NEAR(found, expected, 1e-6) << what << ", " << how;
        }
    };
    for (const bool total_cost : {false, true}) {
        const std::string dominance = total_cost ? "total cost" : "component-wise";
        auto solve = [&]<typename Strategy, typename Container>(Container container,
                                                                double upper_bound,
                                                                bool preprocess) {
            rcspp::AlgorithmParams<Container> params(std::move(container));
            if (total_cost) {
                auto graph = rcspp::make_total_cost_graph<RealResource,
                                                          PenalizedRealResource,
                                                          PenalizedIntResource>();
                build(*graph, instance, model);
                return best_of(
                    graph->template solve<Strategy, Container>(upper_bound, params, preprocess));
            }
            auto graph = make_component_wise_graph();
            build(*graph, instance, model);
            return best_of(
                graph->template solve<Strategy, Container>(upper_bound, params, preprocess));
        };
        using List = rcspp::LabelList<Composition>;
        using Buckets = rcspp::LabelBuckets<PenalizedRealResource, RealResource, Composition>;
        for (const bool preprocess : {false, true}) {
            const std::string pre = preprocess ? ", preprocessed" : "";
            check(solve.template operator()<rcspp::strategy::Simple>(List(), kInfinity, preprocess),
                  dominance + ", Simple" + pre);
            check(
                solve.template operator()<rcspp::strategy::Pulling>(List(), kInfinity, preprocess),
                dominance + ", Pulling" + pre);
        }
        check(solve.template operator()<rcspp::strategy::Simple>(List(rcspp::LabelOrder::Cost),
                                                                 kInfinity,
                                                                 true),
              dominance + ", Simple, cost-ordered container");
        check(solve.template operator()<rcspp::strategy::Simple>(Buckets(2, 0, 0), kInfinity, true),
              dominance + ", Simple, buckets on the time");
        // A finite bound just above the optimum, which prunes the most.
        if (!std::isinf(expected)) {
            check(solve.template operator()<rcspp::strategy::Simple>(List(), expected + 1e-6, true),
                  dominance + ", Simple, bound just above the optimum");
        }
    }
}

}  // namespace penalty_test

// ============================================================================
// Penalty: what a violation costs
// ============================================================================

TEST(Penalty, HardLinearPiecewiseAndQuadraticShapes) {
    using rcspp::LinearPenalty;
    using rcspp::Penalty;
    using rcspp::PiecewiseLinearPenalty;
    using rcspp::QuadraticPenalty;
    const auto hard = Penalty<double>::hard();
    EXPECT_TRUE(hard->is_hard());
    EXPECT_TRUE(hard->allows(0.0));
    EXPECT_FALSE(hard->allows(0.5));
    EXPECT_DOUBLE_EQ(hard->cost(-3.0), 0.0);
    EXPECT_DOUBLE_EQ(hard->cost(2.0), 0.0) << "beyond the limit: the cost at the limit";
    EXPECT_EQ(hard, Penalty<double>::hard()) << "one instance, shared";

    const auto linear = LinearPenalty<double>::make(10.0);
    EXPECT_FALSE(linear->is_hard());
    EXPECT_FALSE(linear->limit().has_value());
    EXPECT_DOUBLE_EQ(linear->cost(2.5), 25.0);
    EXPECT_DOUBLE_EQ(linear->cost(-1.0), 0.0);
    EXPECT_TRUE(linear->allows(1e9));
    EXPECT_EQ(linear->constant_rate_from(), std::optional<double>(0.0));

    const auto capped = LinearPenalty<double>::make(10.0, 30.0);
    EXPECT_TRUE(capped->allows(30.0));
    EXPECT_FALSE(capped->allows(30.5));
    EXPECT_DOUBLE_EQ(capped->cost(30.0), 300.0);
    EXPECT_DOUBLE_EQ(capped->cost(40.0), 300.0) << "beyond the limit: the cost at the limit";

    // The example of the design: 2 per unit up to 1, then 3 per unit up to 3, then refused.
    const auto tiers =
        PiecewiseLinearPenalty<int>::make({{.slope = 2.0, .up_to = 1}, {.slope = 3.0, .up_to = 3}});
    EXPECT_DOUBLE_EQ(tiers->cost(0.5), 1.0);
    EXPECT_DOUBLE_EQ(tiers->cost(1.0), 2.0);
    EXPECT_DOUBLE_EQ(tiers->cost(2.0), 5.0);
    EXPECT_DOUBLE_EQ(tiers->cost(3.0), 8.0);
    EXPECT_DOUBLE_EQ(tiers->cost(9.0), 8.0);
    EXPECT_FALSE(tiers->allows(4.0));
    EXPECT_EQ(tiers->limit(), std::optional<int>(3));
    EXPECT_EQ(tiers->constant_rate_from(), std::optional<int>(1)) << "where the last piece starts";
    const auto* piecewise = dynamic_cast<const PiecewiseLinearPenalty<int>*>(tiers.get());
    ASSERT_NE(piecewise, nullptr);
    EXPECT_EQ(piecewise->pieces().size(), 2U);
    const auto open = PiecewiseLinearPenalty<double>::make(
        {{.slope = 1.0, .up_to = 2.0}, {.slope = 1.5, .up_to = 3.0}, {.slope = 4.0}});
    EXPECT_FALSE(open->limit().has_value());
    EXPECT_DOUBLE_EQ(open->cost(5.0), 2.0 + 1.5 + 8.0);
    EXPECT_EQ(open->constant_rate_from(), std::optional<double>(3.0));

    // a e² + b e: 2 e² + e, refused beyond 4.
    const auto quadratic = QuadraticPenalty<int>::make(2.0, 1.0, 4);
    EXPECT_DOUBLE_EQ(quadratic->cost(1.0), 3.0);
    EXPECT_DOUBLE_EQ(quadratic->cost(3.0), 21.0);
    EXPECT_DOUBLE_EQ(quadratic->cost(6.0), 36.0) << "beyond the limit: the cost at the limit";
    EXPECT_FALSE(quadratic->allows(5.0));
    EXPECT_FALSE(quadratic->constant_rate_from().has_value()) << "its rate keeps growing";
    EXPECT_FALSE(QuadraticPenalty<double>::make(1.0)->limit().has_value());
}

/// @brief Each make returns the simplest class for the function, so that equal functions compare
///        equal.
TEST(Penalty, MakeReturnsTheSimplestShape) {
    using rcspp::LinearPenalty;
    using rcspp::Penalty;
    using rcspp::PiecewiseLinearPenalty;
    using rcspp::QuadraticPenalty;
    EXPECT_EQ(LinearPenalty<int>::make(5.0, 0), Penalty<int>::hard()) << "no excess allowed";
    EXPECT_EQ(QuadraticPenalty<int>::make(5.0, 1.0, 0), Penalty<int>::hard());
    EXPECT_EQ(*PiecewiseLinearPenalty<int>::make({{.slope = 4.0, .up_to = 0}}),
              *Penalty<int>::hard());
    EXPECT_EQ(*PiecewiseLinearPenalty<int>::make({{.slope = 4.0}}), *LinearPenalty<int>::make(4.0));
    EXPECT_NE(dynamic_cast<const LinearPenalty<int>*>(
                  PiecewiseLinearPenalty<int>::make({{.slope = 4.0, .up_to = 6}}).get()),
              nullptr)
        << "a single piece is linear";
    EXPECT_EQ(*PiecewiseLinearPenalty<int>::make(
                  {{.slope = 2.0, .up_to = 1}, {.slope = 2.0, .up_to = 3}, {.slope = 5.0}}),
              *PiecewiseLinearPenalty<int>::make({{.slope = 2.0, .up_to = 3}, {.slope = 5.0}}))
        << "pieces of equal slopes merge";
    EXPECT_EQ(*PiecewiseLinearPenalty<int>::make({{.slope = 2.0, .up_to = 1}, {.slope = 2.0}}),
              *LinearPenalty<int>::make(2.0));
    EXPECT_EQ(*QuadraticPenalty<int>::make(0.0, 3.0, 5), *LinearPenalty<int>::make(3.0, 5))
        << "no quadratic term: linear";
    EXPECT_EQ(*QuadraticPenalty<int>::make(1.0, 3.0, 5), *QuadraticPenalty<int>::make(1.0, 3.0, 5));

    // Different functions differ.
    EXPECT_NE(*LinearPenalty<int>::make(3.0, 5), *LinearPenalty<int>::make(3.0, 6));
    EXPECT_NE(*LinearPenalty<int>::make(3.0, 5), *LinearPenalty<int>::make(4.0, 5));
    EXPECT_NE(*LinearPenalty<int>::make(3.0), *QuadraticPenalty<int>::make(1.0, 3.0));
    EXPECT_NE(*QuadraticPenalty<int>::make(1.0, 3.0), *QuadraticPenalty<int>::make(2.0, 3.0));
    EXPECT_NE(*PiecewiseLinearPenalty<int>::make({{.slope = 2.0, .up_to = 1}, {.slope = 3.0}}),
              *PiecewiseLinearPenalty<int>::make({{.slope = 2.0, .up_to = 2}, {.slope = 3.0}}));
    EXPECT_NE(*LinearPenalty<int>::make(0.0, 3), *Penalty<int>::hard());
}

TEST(Penalty, RefusesWhatIsNotConvexOrNotACost) {
    using rcspp::LinearPenalty;
    using rcspp::PiecewiseLinearPenalty;
    using rcspp::QuadraticPenalty;
    EXPECT_THROW(static_cast<void>(LinearPenalty<double>::make(-1.0)), std::invalid_argument);
    EXPECT_THROW(
        static_cast<void>(LinearPenalty<double>::make(std::numeric_limits<double>::infinity())),
        std::invalid_argument);
    EXPECT_THROW(static_cast<void>(LinearPenalty<int>::make(1.0, -1)), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(
                     LinearPenalty<double>::make(1.0, std::numeric_limits<double>::quiet_NaN())),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(QuadraticPenalty<int>::make(-1.0)), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(QuadraticPenalty<int>::make(1.0, -0.5)), std::invalid_argument);

    using Pieces = std::vector<PiecewiseLinearPenalty<int>::Piece>;
    auto refused = [](Pieces pieces) {
        EXPECT_THROW(static_cast<void>(PiecewiseLinearPenalty<int>::make(std::move(pieces))),
                     std::invalid_argument);
    };
    refused({});
    refused({{.slope = 3.0, .up_to = 2}, {.slope = 1.0}});  // a decreasing slope: not convex
    refused({{.slope = 1.0}, {.slope = 2.0, .up_to = 3}});  // only the last piece may be open
    refused({{.slope = 1.0, .up_to = 2}, {.slope = 2.0, .up_to = 2}});  // ends must increase
    refused({{.slope = 1.0, .up_to = 0}, {.slope = 2.0, .up_to = 2}});  // a piece of no length
    refused({{.slope = 1.0, .up_to = -1}});
    refused({{.slope = -1.0, .up_to = 2}});
}

namespace penalty_test {

/// @brief A shape of one's own: `f(e) = s(e)`, given on the integers by @p increments (the cost of
///        each unit), constant after the last.
class TabulatedPenalty final : public rcspp::Penalty<int> {
    public:
        TabulatedPenalty(std::vector<double> increments, std::optional<int> limit)
            : Penalty<int>(limit), increments_(std::move(increments)) {}

        [[nodiscard]] auto constant_rate_from() const -> std::optional<int> override {
            return static_cast<int>(increments_.size()) - 1;
        }

    protected:
        [[nodiscard]] auto cost_of_excess(double excess) const -> double override {
            double total = 0.0;
            for (int unit = 0; unit < static_cast<int>(std::ceil(excess)); ++unit) {
                const double share = std::min(1.0, excess - unit);
                total += share * increments_[std::min<size_t>(unit, increments_.size() - 1)];
            }
            return total;
        }

        [[nodiscard]] auto equals(const rcspp::Penalty<int>& other) const -> bool override {
            const auto* tabulated = dynamic_cast<const TabulatedPenalty*>(&other);
            return tabulated != nullptr && tabulated->increments_ == increments_;
        }

    private:
        std::vector<double> increments_;
};

}  // namespace penalty_test

/// @brief A shape of one's own plugs in where rcspp's do, and the rules check it on the integers.
TEST(Penalty, TheRulesCheckAShapeOfOnesOwnOnTheIntegers) {
    namespace pt = penalty_test;
    const rcspp::SharedPenalty<int> convex =
        std::make_shared<const pt::TabulatedPenalty>(std::vector<double>{1.0, 2.0, 4.0}, 6);
    const rcspp::SharedPenalty<int> concave =
        std::make_shared<const pt::TabulatedPenalty>(std::vector<double>{100.0, 1.0}, 6);
    const rcspp::SharedPenalty<int> decreasing =
        std::make_shared<const pt::TabulatedPenalty>(std::vector<double>{2.0, -1.0}, 6);
    EXPECT_NO_THROW(rcspp::check_penalty(convex, "test"));
    EXPECT_THROW(rcspp::check_penalty(concave, "test"), std::invalid_argument);
    EXPECT_THROW(rcspp::check_penalty(decreasing, "test"), std::invalid_argument);
    EXPECT_THROW(rcspp::check_penalty(rcspp::SharedPenalty<int>{}, "test"), std::invalid_argument);
    // The check stops at kPenaltyCheckSpan: a shape that bends down only past it is not seen.
    std::vector<double> increments(static_cast<size_t>(rcspp::kPenaltyCheckSpan) + 1, 1.0);
    increments.push_back(0.5);
    const rcspp::SharedPenalty<int> late_concave =
        std::make_shared<const pt::TabulatedPenalty>(increments, std::nullopt);
    EXPECT_NO_THROW(rcspp::check_penalty(late_concave, "test"));

    // The rule calls it, on both sides and per node; a shape of one's own converts to a side.
    auto rule = [](rcspp::SharedPenalty<int> below, rcspp::SharedPenalty<int> above) {
        return rcspp::make_penalty_bounds<int>(
            {{2, {3, 10}}},
            {.below = std::move(below), .above = std::move(above), .charge = Charge::Worst},
            0,
            10);
    };
    EXPECT_NO_THROW(static_cast<void>(rule(convex, convex)));
    EXPECT_THROW(static_cast<void>(rule(concave, rcspp::Penalty<int>::hard())),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rule(rcspp::Penalty<int>::hard(), concave)),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rule(rcspp::SharedPenalty<int>{}, rcspp::Penalty<int>::hard())),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rcspp::make_penalty_bounds<int>(
                     rcspp::make_node_bounds(0, 10),
                     {.by_node = {{4, rcspp::PenaltySides<int>{.above = concave}}}})),
                 std::invalid_argument)
        << "per-node sides are checked too";
    const rcspp::LowerSide<int> side =
        std::make_shared<pt::TabulatedPenalty>(std::vector<double>{1.0},
                                               std::nullopt);  // a non-const shape of one's own
    EXPECT_TRUE(side.charges());
}

// ============================================================================
// PenaltyBounds: the rule
// ============================================================================

TEST(PenaltyBounds, HardAndRequirementBoundsFollowTheSides) {
    using rcspp::Penalty;
    // Windows: early arrivals wait; late ones cost 10 per unit, up to 5 late.
    const auto windows =
        rcspp::make_penalty_bounds<double>({{1, {2.0, 6.0}}},
                                           {.below = rcspp::Below::wait(),
                                            .above = rcspp::LinearPenalty<double>::make(10.0, 5.0),
                                            .charge = rcspp::Charge::EachVisit},
                                           0.0,
                                           100.0);
    EXPECT_TRUE(windows->can_charge());
    EXPECT_TRUE(windows->all_wait());
    EXPECT_FALSE(windows->none_waits());
    EXPECT_FALSE(windows->has_hard_minimum());
    EXPECT_EQ(windows->hard_bounds()->at(1), (std::pair<double, double>{2.0, 11.0}));
    EXPECT_EQ(windows->hard_bounds()->at(7), (std::pair<double, double>{0.0, 105.0}));
    EXPECT_EQ(windows->requirement_bounds()->lower(1), std::numeric_limits<double>::lowest())
        << "a waited-for opening is no requirement";

    // A total: at most 10 (excess at 3 per unit), at least 4 at node 9 (shortfall at 5 per unit).
    const auto total =
        rcspp::make_penalty_bounds<int>({{9, {4, 10}}},
                                        {.below = rcspp::LinearPenalty<int>::make(5.0),
                                         .above = rcspp::LinearPenalty<int>::make(3.0),
                                         .charge = rcspp::Charge::Worst},
                                        0,
                                        10);
    EXPECT_TRUE(total->none_waits());
    EXPECT_EQ(
        total->hard_bounds()->at(9),
        (std::pair<int, int>{std::numeric_limits<int>::lowest(), std::numeric_limits<int>::max()}));
    EXPECT_EQ(total->requirement_bounds()->lower(9), 4);
    EXPECT_FALSE(total->has_hard_minimum()) << "a soft minimum has no hard limit";

    // All hard: nothing charges.
    const auto hard = rcspp::make_penalty_bounds<int>(rcspp::make_node_bounds(0, 10), {});
    EXPECT_FALSE(hard->can_charge());
    EXPECT_EQ(hard->hard_bounds()->at(3), (std::pair<int, int>{0, 10}));

    // A hard minimum above 0 is flagged (the shortcuts then use MinMaxDominanceFunction).
    const auto minimum = rcspp::make_penalty_bounds<int>({{9, {4, 10}}}, {}, 0, 10);
    EXPECT_TRUE(minimum->has_hard_minimum());
}

TEST(PenaltyBounds, RefusesWhatChargeWorstCannotCharge) {
    using rcspp::Penalty;
    // A waiting lower side is a window's.
    EXPECT_THROW(static_cast<void>(
                     rcspp::make_penalty_bounds<int>(rcspp::make_node_bounds(0, 10),
                                                     {.below = rcspp::Below::wait(),
                                                      .above = rcspp::LinearPenalty<int>::make(1.0),
                                                      .charge = rcspp::Charge::Worst})),
                 std::invalid_argument);
    // A charging upper side with a per-node bound of its own.
    EXPECT_THROW(
        static_cast<void>(rcspp::make_penalty_bounds<int>(
            {{3, {0, 8}}},
            {.above = rcspp::LinearPenalty<int>::make(1.0), .charge = rcspp::Charge::Worst},
            0,
            10)),
        std::invalid_argument);
    // A per-node hard upper bound is fine.
    EXPECT_NO_THROW(static_cast<void>(
        rcspp::make_penalty_bounds<int>({{3, {0, 8}}},
                                        {.above = rcspp::LinearPenalty<int>::make(1.0),
                                         .charge = rcspp::Charge::Worst,
                                         .by_node = {{3, rcspp::PenaltySides<int>{}}}},
                                        0,
                                        10)));
    // Bounds upside down.
    EXPECT_THROW(
        static_cast<void>(rcspp::make_penalty_bounds<int>(rcspp::make_node_bounds(5, 4), {})),
        std::invalid_argument);
}

// ============================================================================
// PenaltyExtensionFunction: the step and the charges
// ============================================================================

TEST(PenaltyExtensionFunction, WaitsChargesAndPaysTheGrowthOfTheWorstExcess) {
    using rcspp::PenalizedIntResource;
    using rcspp::PenalizedRealResource;
    using rcspp::Penalty;
    // A window [5, 8] at node 1: early arrivals wait, late ones cost 10 per unit.
    const auto windows =
        rcspp::make_penalty_bounds<double>({{1, {5.0, 8.0}}},
                                           {.below = rcspp::Below::wait(),
                                            .above = rcspp::LinearPenalty<double>::make(10.0),
                                            .charge = rcspp::Charge::EachVisit},
                                           0.0,
                                           100.0);
    // Binds the function to an arc, as the graph does when it builds the arc's extender.
    struct Probe : rcspp::PenaltyExtensionFunction<PenalizedRealResource> {
            using PenaltyExtensionFunction::PenaltyExtensionFunction;
            void bind(size_t origin, size_t destination) { preprocess(origin, destination); }
    };
    Probe probe(windows);
    probe.bind(0, 1);
    PenalizedRealResource extended;
    probe.extend(PenalizedRealResource(1.0, 2.0), PenalizedRealResource(2.0), &extended);
    EXPECT_DOUBLE_EQ(extended.get_value(), 5.0) << "waits for the opening";
    EXPECT_DOUBLE_EQ(extended.penalty(), 2.0);
    probe.extend(PenalizedRealResource(7.0, 2.0), PenalizedRealResource(2.5), &extended);
    EXPECT_DOUBLE_EQ(extended.get_value(), 9.5);
    EXPECT_DOUBLE_EQ(extended.penalty(), 2.0 + 15.0) << "1.5 late at 10 per unit";
    EXPECT_THROW(probe.extend(PenalizedRealResource(1.0), PenalizedRealResource(-1.0), &extended),
                 std::invalid_argument);

    // A total at most 4 (an excess at 3 per unit, charged once for the worst), and at least 3 at
    // node 2 (a shortfall at 5 per unit).
    const auto total =
        rcspp::make_penalty_bounds<int>({{2, {3, 4}}},
                                        {.below = rcspp::LinearPenalty<int>::make(5.0),
                                         .above = rcspp::LinearPenalty<int>::make(3.0),
                                         .charge = rcspp::Charge::Worst},
                                        0,
                                        4);
    struct TotalProbe : rcspp::PenaltyExtensionFunction<PenalizedIntResource> {
            using PenaltyExtensionFunction::PenaltyExtensionFunction;
            void bind(size_t origin, size_t destination) { preprocess(origin, destination); }
    };
    TotalProbe load(total);
    PenalizedIntResource next;
    load.bind(0, 1);
    load.extend(PenalizedIntResource(2), PenalizedIntResource(1), &next);
    EXPECT_EQ(next.get_value(), 3);
    EXPECT_DOUBLE_EQ(next.penalty(), 0.0);
    load.extend(PenalizedIntResource(3), PenalizedIntResource(3), &next);
    EXPECT_EQ(next.get_value(), 6);
    EXPECT_DOUBLE_EQ(next.penalty(), 6.0) << "2 over the maximum, at 3 per unit";
    load.bind(1, 2);
    load.extend(PenalizedIntResource(6, 6.0), PenalizedIntResource(1), &next);
    EXPECT_EQ(next.get_value(), 7);
    EXPECT_DOUBLE_EQ(next.penalty(), 9.0) << "the worst excess grew by 1: 3 more";
    load.extend(PenalizedIntResource(1), PenalizedIntResource(1), &next);
    EXPECT_EQ(next.get_value(), 2);
    EXPECT_DOUBLE_EQ(next.penalty(), 5.0) << "1 short of the minimum at node 2, at 5 per unit";
}

// ============================================================================
// MinMaxDominanceFunction: sound under a minimum, on plain numerical resources too
// ============================================================================

namespace penalty_test {

/// @brief The second MinMax defect's graph: a minimum of 3 at sink 3, load 1 on every arc;
///        0-1-2-3 (cost 3, load 3) is feasible, 0-2-3 (load 2) is not, and at node 2 its label
///        (value 1, cost @p shortcut_cost) dominates the other (value 2, cost 2) by value alone.
template <typename DominanceType>
size_t solutions_under_a_minimum(double shortcut_cost) {
    rcspp::ResourceGraph<RealResource, IntResource> graph;
    rcspp::presets::add_cost_resource<RealResource>(graph);
    graph.add_resource<IntResource>(
        std::make_unique<rcspp::AdditionExtensionFunction<IntResource>>(),
        std::make_unique<rcspp::MinMaxFeasibilityFunction<IntResource>>(
            0,
            100,
            std::map<size_t, std::pair<int, int>>{{3, {3, 100}}}),
        std::make_unique<rcspp::TrivialCostFunction<IntResource>>(),
        std::make_unique<DominanceType>(0,
                                        100,
                                        std::map<size_t, std::pair<int, int>>{{3, {3, 100}}}));
    graph.add_node(0, true, false);
    graph.add_node(1);
    graph.add_node(2);
    graph.add_node(3, false, true);
    graph.add_arc<RealResource, IntResource>({1.0, 1}, 0, 1, 1.0);
    graph.add_arc<RealResource, IntResource>({1.0, 1}, 1, 2, 1.0);
    graph.add_arc<RealResource, IntResource>({1.0, 1}, 2, 3, 1.0);
    graph.add_arc<RealResource, IntResource>({shortcut_cost, 1}, 0, 2, shortcut_cost);
    return graph
        .solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                        kInfinity,
                                        /*preprocess=*/false)
        .solutions.size();
}

/// @brief ValueDominanceFunction with the bounds' constructor signature, for the comparison.
class ValueDominanceForTest : public rcspp::ValueDominanceFunction<IntResource> {
    public:
        ValueDominanceForTest(int /*min*/, int /*max*/,
                              const std::map<size_t, std::pair<int, int>>& /*bounds*/) {}
};

}  // namespace penalty_test

/// @brief The defect report's probe as a regression test: value dominance drops the only feasible
///        path when a shortcut costs no more; MinMaxDominanceFunction keeps it.
TEST(MinMaxDominanceFunction, KeepsThePathThatCanStillMeetAMinimum) {
    namespace pt = penalty_test;
    for (const double shortcut_cost : {1.0, 2.0}) {
        EXPECT_EQ(pt::solutions_under_a_minimum<rcspp::MinMaxDominanceFunction<IntResource>>(
                      shortcut_cost),
                  1U)
            << "shortcut cost " << shortcut_cost;
        EXPECT_EQ(pt::solutions_under_a_minimum<pt::ValueDominanceForTest>(shortcut_cost), 0U)
            << "the defect, documented: shortcut cost " << shortcut_cost;
    }
    EXPECT_EQ(pt::solutions_under_a_minimum<rcspp::MinMaxDominanceFunction<IntResource>>(5.0), 1U);
}

TEST(MinMaxDominanceFunction, ComparesValuesTheMinimumAndThePenalty) {
    using rcspp::IntResource;
    using rcspp::PenalizedIntResource;
    rcspp::MinMaxDominanceFunction<IntResource> plain(0, 10, {{4, {3, 10}}});
    EXPECT_EQ(plain.minimum_ahead(), 3);
    EXPECT_TRUE(plain.check_dominance(IntResource(3), IntResource(5)));
    EXPECT_FALSE(plain.check_dominance(IntResource(2), IntResource(5))) << "2 may stay short of 3";
    EXPECT_TRUE(plain.check_dominance(IntResource(2), IntResource(2)));
    EXPECT_FALSE(plain.check_dominance(IntResource(6), IntResource(5)));
    EXPECT_TRUE(plain.fast_check_dominance(IntResource(2), IntResource(5), 0.0))
        << "the fast check is the value order, for LabelBuckets";
    EXPECT_EQ(plain.value_order_tolerance(), std::optional<double>(0.0));

    // No minimum above 0: the value order alone, as ValueDominanceFunction.
    rcspp::MinMaxDominanceFunction<IntResource> capacity(0, 10);
    EXPECT_TRUE(capacity.check_dominance(IntResource(1), IntResource(5)));

    rcspp::MinMaxDominanceFunction<PenalizedIntResource> compared(rcspp::make_node_bounds(0, 10));
    EXPECT_TRUE(
        compared.check_dominance(PenalizedIntResource(1, 2.0), PenalizedIntResource(5, 3.0)));
    EXPECT_FALSE(
        compared.check_dominance(PenalizedIntResource(1, 4.0), PenalizedIntResource(5, 3.0)));
    rcspp::MinMaxDominanceFunction<PenalizedIntResource> through_total(
        rcspp::make_node_bounds(0, 10),
        rcspp::PenaltyComparison::ThroughTotalCost);
    EXPECT_TRUE(
        through_total.check_dominance(PenalizedIntResource(1, 4.0), PenalizedIntResource(5, 3.0)));

    // Backward: equal values only.
    EXPECT_TRUE(plain.check_back_dominance(IntResource(4), IntResource(4)));
    EXPECT_FALSE(plain.check_back_dominance(IntResource(4), IntResource(5)));
}

// ============================================================================
// Hard rules: today's functions, exactly
// ============================================================================

namespace penalty_test {

/// @brief The best cost and path of a solve.
struct Outcome {
        double cost = kInfinity;
        std::vector<size_t> path;
};

/// @brief Adds @p instance's nodes and arcs to @p graph.
template <typename GraphType>
void add_nodes_and_arcs(GraphType& graph, const Instance& instance) {
    for (size_t node = 0; node < instance.n_nodes; ++node) {
        graph.add_node(node, node == 0, node == instance.sink());
    }
    for (const auto& arc : instance.arcs) {
        graph.template add_arc<RealResource, PenalizedRealResource, PenalizedIntResource>(
            std::make_tuple(std::make_tuple(arc.cost),
                            std::make_tuple(arc.time),
                            std::make_tuple(arc.load)),
            arc.origin,
            arc.destination,
            arc.cost);
    }
}

/// @brief Solves @p instance with hard windows and a hard capacity of @p capacity in
///        @p direction: with today's presets when @p kShortcuts is false, with the penalty
///        shortcuts and hard penalties otherwise. Same types either way.
template <bool kShortcuts>
Outcome solve_hard(const Instance& instance, int capacity, rcspp::SearchDirection direction) {
    rcspp::ResourceGraph<RealResource, PenalizedRealResource, PenalizedIntResource> graph;
    rcspp::presets::add_cost_resource<RealResource>(graph);
    if constexpr (kShortcuts) {
        rcspp::add_penalized_window_resource<PenalizedRealResource>(graph,
                                                                    instance.windows,
                                                                    Penalty<double>::hard(),
                                                                    instance.horizon);
        rcspp::add_penalized_range_resource<PenalizedIntResource>(graph, {.max = capacity});
    } else {
        rcspp::presets::add_window_resource<PenalizedRealResource>(graph,
                                                                   instance.windows,
                                                                   instance.horizon);
        rcspp::presets::add_capacity_resource<PenalizedIntResource>(graph, capacity);
    }
    add_nodes_and_arcs(graph, instance);
    rcspp::AlgorithmParams<rcspp::LabelList<Composition>> params;
    params.direction = direction;
    if (direction == rcspp::SearchDirection::Bidirectional) {
        params.critical_resource_index = 0;
        params.half_way_point = instance.horizon / 2.0;
    }
    const auto result = graph.solve<rcspp::strategy::Simple,
                                    rcspp::LabelList<Composition>,
                                    RealResource,
                                    PenalizedRealResource>(kInfinity, params);
    Outcome outcome;
    if (!result.solutions.empty()) {
        outcome.cost = result.solutions.front().cost;
        outcome.path = result.solutions.front().path_arc_ids;
    }
    return outcome;
}

}  // namespace penalty_test

/// @brief The guarantee of the one-line switch: with hard penalties, the shortcuts register
///        today's functions, so a hard model solves exactly as with today's presets, forward,
///        backward and bidirectionally.
TEST(PenalizedShortcuts, HardRulesSolveAsTodaysPresets) {
    namespace pt = penalty_test;
    size_t compared = 0;
    for (unsigned seed = 0; seed < 30; ++seed) {
        const auto instance = pt::random_instance(seed);
        for (const auto direction : {rcspp::SearchDirection::Forward,
                                     rcspp::SearchDirection::Backward,
                                     rcspp::SearchDirection::Bidirectional}) {
            const auto presets = pt::solve_hard<false>(instance, 6, direction);
            const auto shortcuts = pt::solve_hard<true>(instance, 6, direction);
            const std::string where = "seed " + std::to_string(seed) + ", direction " +
                                      std::to_string(static_cast<int>(direction));
            ASSERT_EQ(std::isinf(presets.cost), std::isinf(shortcuts.cost)) << where;
            if (!std::isinf(presets.cost)) {
                EXPECT_NEAR(presets.cost, shortcuts.cost, 1e-9) << where;
                EXPECT_EQ(presets.path, shortcuts.path) << where;
                ++compared;
            }
        }
    }
    EXPECT_GE(compared, 30U) << "too few feasible instances to compare";
}

/// @brief A hard rule's model passes the backward and bidirectional model checks, as today's.
TEST(PenalizedShortcuts, HardRulesPassTheBackwardModelChecks) {
    namespace pt = penalty_test;
    const auto instance = pt::random_instance(3);
    rcspp::ResourceGraph<pt::RealResource, pt::PenalizedRealResource, pt::PenalizedIntResource>
        graph;
    rcspp::presets::add_cost_resource<pt::RealResource>(graph);
    rcspp::add_penalized_window_resource<pt::PenalizedRealResource>(graph,
                                                                    instance.windows,
                                                                    pt::Penalty<double>::hard(),
                                                                    instance.horizon);
    rcspp::add_penalized_range_resource<pt::PenalizedIntResource>(graph, {.max = 6});
    pt::add_nodes_and_arcs(graph, instance);
    EXPECT_TRUE(graph.check_model(rcspp::SearchDirection::Backward).ok());
    EXPECT_TRUE(graph.check_model(rcspp::SearchDirection::Bidirectional).ok());
}

// ============================================================================
// Soft rules: against every path
// ============================================================================

/// @brief Soft windows (per unit; tiers with a limit; earliness charged instead of waited for;
///        quadratic) and a soft load (an excess charged once for the worst, a minimum at the sink;
///        linear or quadratic), against
///        every path: both label dominances, Simple and Pulling, three containers, preprocessing
///        on and off, and a bound just above the optimum.
TEST(PenalizedShortcuts, SoftModelsMatchBruteForce) {
    namespace pt = penalty_test;
    using pt::Penalty;
    std::vector<std::pair<std::string, pt::Model>> models;
    {
        pt::Model model;
        model.late = rcspp::LinearPenalty<double>::make(3.0);
        models.emplace_back("soft windows", model);
    }
    {
        pt::Model model;
        model.late = rcspp::PiecewiseLinearPenalty<double>::make(
            {{.slope = 1.0, .up_to = 2.0}, {.slope = 4.0, .up_to = 5.0}});
        model.max_load = 5;
        model.over = rcspp::LinearPenalty<int>::make(2.5);
        models.emplace_back("tiered windows, soft capacity", model);
    }
    {
        pt::Model model;
        model.max_load = 4;
        model.over = rcspp::LinearPenalty<int>::make(3.0, 3);
        model.min_load = 3;
        model.under = rcspp::LinearPenalty<int>::make(4.0);
        models.emplace_back("hard windows, soft range", model);
    }
    {
        pt::Model model;
        model.late = rcspp::LinearPenalty<double>::make(2.0);
        model.early = rcspp::LinearPenalty<double>::make(0.5);
        models.emplace_back("earliness without waiting", model);
    }
    // Another shape through the same functions, none of which knows it.
    {
        pt::Model model;
        model.late = rcspp::QuadraticPenalty<double>::make(0.5, 1.0);
        model.max_load = 5;
        model.over = rcspp::QuadraticPenalty<int>::make(1.0, 0.0, 4);
        models.emplace_back("quadratic windows and capacity", model);
    }
    {
        pt::Model model;
        model.max_load = 4;
        model.over = rcspp::QuadraticPenalty<int>::make(1.0, 1.0);
        model.min_load = 3;
        model.under = rcspp::QuadraticPenalty<int>::make(2.0, 0.0, 3);
        models.emplace_back("hard windows, quadratic range", model);
    }
    size_t feasible = 0;
    for (const auto& [name, model] : models) {
        for (unsigned seed = 0; seed < 12; ++seed) {
            const auto instance = pt::random_instance(seed);
            const double expected = pt::brute_force(instance, model);
            if (!std::isinf(expected)) {
                ++feasible;
            }
            pt::expect_all_solves_find(instance,
                                       model,
                                       expected,
                                       name + ", seed " + std::to_string(seed));
        }
    }
    EXPECT_GT(feasible, 30U);
}

// ============================================================================
// The hard range: a hard minimum above 0
// ============================================================================

/// @brief Hard minimums (a total that must reach a minimum at the sink, arrivals too early refused,
///        a soft shortfall with a limit beyond which it is refused), alone and next to
///        soft sides, against every path: both label dominances, Simple and Pulling, three
///        containers, preprocessing on and off, and a bound just above the optimum.
TEST(PenalizedShortcuts, HardMinimumsMatchBruteForce) {
    namespace pt = penalty_test;
    std::vector<std::pair<std::string, pt::Model>> models;
    {
        pt::Model model;
        model.min_load = 4;
        models.emplace_back("hard range", model);
    }
    {
        pt::Model model;
        model.late = rcspp::LinearPenalty<double>::make(2.0);
        model.max_load = 5;
        model.min_load = 3;
        models.emplace_back("hard range, soft windows", model);
    }
    {
        pt::Model model;
        model.max_load = 4;
        model.over = rcspp::LinearPenalty<int>::make(1.5);
        model.min_load = 3;
        models.emplace_back("hard minimum, soft excess", model);
    }
    {
        pt::Model model;
        model.max_load = 7;
        model.min_load = 5;
        model.under = rcspp::LinearPenalty<int>::make(2.0, 2);
        models.emplace_back("soft shortfall refused beyond 2", model);
    }
    {
        pt::Model model;
        model.late = rcspp::LinearPenalty<double>::make(1.0);
        model.early = rcspp::LinearPenalty<double>::make(1.0, 4.0);
        models.emplace_back("arrivals more than 4 before an opening refused", model);
    }
    size_t feasible = 0;
    for (const auto& [name, model] : models) {
        size_t feasible_here = 0;
        for (unsigned seed = 0; seed < 12; ++seed) {
            const auto instance = pt::random_instance(seed);
            const double expected = pt::brute_force(instance, model);
            if (!std::isinf(expected)) {
                ++feasible_here;
            }
            pt::expect_all_solves_find(instance,
                                       model,
                                       expected,
                                       name + ", seed " + std::to_string(seed));
        }
        EXPECT_GE(feasible_here, 3U) << name << ": too few feasible instances";
        feasible += feasible_here;
    }
    EXPECT_GT(feasible, 30U);
}

namespace penalty_test {

/// @brief The path 0-1-2-3 (cost 1, load 1 per arc) and a shortcut 0-2 (cost 1, load 1), with a
///        hard range: at least 3 at sink 3, at most 10. Only the long path reaches 3; at node 2,
///        the shortcut's label (load 1, cost 1) is cheaper and smaller, so a value dominance
///        drops the long path's (load 2, cost 2).
inline auto make_hard_minimum_graph() {
    auto graph = std::make_unique<rcspp::ResourceGraph<RealResource, PenalizedIntResource>>();
    rcspp::presets::add_cost_resource<RealResource>(*graph);
    rcspp::add_penalized_range_resource<PenalizedIntResource>(*graph, {.min = 3, .max = 10}, {3});
    for (size_t node = 0; node < 4; ++node) {
        graph->add_node(node, node == 0, node == 3);
    }
    for (const auto& [origin, destination] :
         std::vector<std::pair<size_t, size_t>>{{0, 1}, {1, 2}, {2, 3}, {0, 2}}) {
        graph->add_arc<RealResource, PenalizedIntResource>({1.0, 1}, origin, destination, 1.0);
    }
    return graph;
}

}  // namespace penalty_test

/// @brief The hard range registers MinMaxDominanceFunction, not ValueDominanceFunction: the only
///        path that meets the minimum is kept, with preprocessing on (twice: the reduction's
///        removals are kept) and off.
TEST(PenalizedShortcuts, AHardMinimumKeepsThePathAValueDominanceWouldDrop) {
    namespace pt = penalty_test;
    for (const bool preprocess : {false, true}) {
        auto graph = pt::make_hard_minimum_graph();
        for (int round = 0; round < 2; ++round) {
            for (const auto& result :
                 {graph->solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                                        pt::kInfinity,
                                                        preprocess),
                  graph->solve<rcspp::strategy::Pulling>(rcspp::AlgorithmBaseParams{},
                                                         pt::kInfinity,
                                                         preprocess)}) {
                ASSERT_EQ(result.solutions.size(), 1U)
                    << "preprocess " << preprocess << ", solve " << round;
                EXPECT_DOUBLE_EQ(result.solutions.front().cost, 3.0);
            }
        }
    }
}

/// @brief A hard minimum makes the model forward only: a backward label cannot check a floor, and
///        the model checks say so.
TEST(PenalizedShortcuts, AHardMinimumIsForwardOnly) {
    namespace pt = penalty_test;
    auto graph = pt::make_hard_minimum_graph();
    EXPECT_TRUE(graph->check_model(rcspp::SearchDirection::Forward).ok());
    EXPECT_FALSE(graph->check_model(rcspp::SearchDirection::Backward).ok());
    EXPECT_FALSE(graph->check_model(rcspp::SearchDirection::Bidirectional).ok());
}

// ============================================================================
// Refusals
// ============================================================================

TEST(PenalizedShortcuts, RefuseWhatTheyCannotSolve) {
    namespace pt = penalty_test;
    using pt::Penalty;
    const auto instance = pt::random_instance(1);
    // A soft model is forward only.
    pt::Model soft;
    soft.late = rcspp::LinearPenalty<double>::make(1.0);
    auto graph = rcspp::make_total_cost_graph<pt::RealResource,
                                              pt::PenalizedRealResource,
                                              pt::PenalizedIntResource>();
    pt::build(*graph, instance, soft);
    EXPECT_TRUE(graph->check_model(rcspp::SearchDirection::Forward).ok());
    EXPECT_FALSE(graph->check_model(rcspp::SearchDirection::Backward).ok());
    EXPECT_FALSE(graph->check_model(rcspp::SearchDirection::Bidirectional).ok());

    // A minimum with nowhere to apply.
    rcspp::ResourceGraph<pt::RealResource, pt::PenalizedIntResource> range;
    EXPECT_THROW(rcspp::add_penalized_range_resource<pt::PenalizedIntResource>(
                     range,
                     {.min = 3, .below = rcspp::LinearPenalty<int>::make(1.0), .max = 10}),
                 std::invalid_argument);
}

/// @brief A rule that charges on a graph whose cost would ignore its penalties is refused,
///        naming the fix; a hard rule, and a soft one on a total-cost graph, are accepted.
TEST(PenalizedShortcuts, RefuseAGraphWhoseCostIgnoresThePenalties) {
    namespace pt = penalty_test;
    auto expect_refused = [](auto&& add) {
        try {
            add();
            ADD_FAILURE() << "not refused";
        } catch (const std::invalid_argument& error) {
            EXPECT_NE(std::string(error.what()).find("make_total_cost_graph"), std::string::npos)
                << error.what();
        }
    };
    rcspp::ResourceGraph<pt::RealResource, pt::PenalizedRealResource, pt::PenalizedIntResource>
        plain;
    rcspp::presets::add_cost_resource<pt::RealResource>(plain);
    const std::map<size_t, std::pair<double, double>> windows{{1, {0.0, 5.0}}};
    expect_refused([&] {
        rcspp::add_penalized_window_resource<pt::PenalizedRealResource>(
            plain,
            windows,
            rcspp::LinearPenalty<double>::make(1.0),
            100.0);
    });
    expect_refused([&] {
        rcspp::add_penalized_range_resource<pt::PenalizedIntResource>(
            plain,
            {.max = 10, .above = rcspp::LinearPenalty<int>::make(2.0)});
    });
    // The test's own component-wise graph, whose cost is the total, is refused too: the shortcuts
    // know a total cost by the graph's type.
    auto component_wise = pt::make_component_wise_graph();
    expect_refused([&] {
        rcspp::add_penalized_range_resource<pt::PenalizedIntResource>(
            *component_wise,
            {.max = 10, .above = rcspp::LinearPenalty<int>::make(2.0)});
    });
    EXPECT_NO_THROW(rcspp::add_penalized_window_resource<pt::PenalizedRealResource>(
        plain,
        windows,
        rcspp::Penalty<double>::hard(),
        100.0));
    EXPECT_NO_THROW(
        rcspp::add_penalized_range_resource<pt::PenalizedIntResource>(plain, {.max = 10}));
    auto total = rcspp::make_total_cost_graph<pt::RealResource,
                                              pt::PenalizedRealResource,
                                              pt::PenalizedIntResource>();
    EXPECT_NO_THROW(rcspp::add_penalized_window_resource<pt::PenalizedRealResource>(
        *total,
        windows,
        rcspp::LinearPenalty<double>::make(1.0),
        100.0));
    // The same graph held as a ResourceGraph: the shortcuts read the type, and refuse it, saying
    // how to pass it.
    rcspp::ResourceGraph<pt::RealResource, pt::PenalizedRealResource, pt::PenalizedIntResource>&
        as_base = *total;
    try {
        rcspp::add_penalized_range_resource<pt::PenalizedIntResource>(
            as_base,
            {.max = 10, .above = rcspp::LinearPenalty<int>::make(2.0)});
        ADD_FAILURE() << "not refused";
    } catch (const std::invalid_argument& error) {
        EXPECT_NE(std::string(error.what()).find("TotalCostResourceGraph"), std::string::npos)
            << error.what();
    }
}

/// @brief The total-cost dominance on a graph that counts the objective only would ignore the
///        penalties: it throws, naming the fix. (The shortcuts refuse such a graph before; the
///        functions are registered by hand, @c add_rule.)
TEST(TotalCostDominanceFunction, RefusesACostThatIsNotTheTotal) {
    namespace pt = penalty_test;
    using pt::PenalizedIntResource;
    using pt::PenalizedRealResource;
    using pt::RealResource;
    using Graph = rcspp::ResourceGraph<RealResource, PenalizedRealResource, PenalizedIntResource>;
    pt::Model soft;
    soft.late = rcspp::LinearPenalty<double>::make(100.0);
    bool refused = false;
    // Until two labels with a penalty meet at a node.
    for (unsigned seed = 0; seed < 20 && !refused; ++seed) {
        auto graph = std::make_unique<Graph>(
            std::make_unique<rcspp::CompositionExtensionFunction<RealResource,
                                                                 PenalizedRealResource,
                                                                 PenalizedIntResource>>(),
            std::make_unique<rcspp::CompositionFeasibilityFunction<RealResource,
                                                                   PenalizedRealResource,
                                                                   PenalizedIntResource>>(),
            std::make_unique<rcspp::ComponentCostFunction<0,
                                                          RealResource,
                                                          PenalizedRealResource,
                                                          PenalizedIntResource>>(0),
            std::make_unique<rcspp::TotalCostDominanceFunction<RealResource,
                                                               PenalizedRealResource,
                                                               PenalizedIntResource>>());
        pt::build(*graph, pt::random_instance(seed, 5, 4), soft);
        try {
            static_cast<void>(graph->solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                                                    pt::kInfinity,
                                                                    false));
        } catch (const std::logic_error& error) {
            refused = std::string(error.what()).find("make_total_cost_graph") != std::string::npos;
        }
    }
    EXPECT_TRUE(refused);
}

// ============================================================================
// Targeted cases: what each dominance must keep
// ============================================================================

namespace penalty_test {

/// @brief Two routes to node 2, then on to sink 3. Via node 1, whose window closes at 1, the route
///        arrives at 1 three units late (30 of penalty at 10 per unit) but reaches node 2 earlier
///        (time 4) and cheaper (cost 0); direct, it reaches node 2 at time 5 for a cost of 1 and
///        no penalty. The direct route is best (1 against 30). A dominance that compares cost and
///        time but not the penalty paid would keep the route via node 1 alone.
template <typename GraphType>
double best_of_penalty_paid_early(GraphType& graph) {
    rcspp::presets::add_cost_resource<RealResource>(graph);
    add_windows<PenalizedRealResource>(
        graph,
        std::map<size_t, std::pair<double, double>>{{1, {0.0, 0.0}},
                                                    {2, {0.0, 100.0}},
                                                    {3, {0.0, 100.0}}},
        rcspp::LinearPenalty<double>::make(10.0),
        100.0);
    rcspp::add_penalized_range_resource<PenalizedIntResource>(graph, {.max = 10});
    graph.add_node(0, true, false);
    graph.add_node(1);
    graph.add_node(2);
    graph.add_node(3, false, true);
    auto arc = [&](size_t origin, size_t destination, double cost, double time) {
        graph.template add_arc<RealResource, PenalizedRealResource, PenalizedIntResource>(
            std::make_tuple(std::make_tuple(cost), std::make_tuple(time), std::make_tuple(0)),
            origin,
            destination,
            cost);
    };
    arc(0, 1, 0.0, 3.0);
    arc(1, 2, 0.0, 1.0);
    arc(0, 2, 1.0, 5.0);
    arc(2, 3, 0.0, 1.0);
    return best_of(graph.template solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                                                 kInfinity,
                                                                 false));
}

/// @brief A total that must reach 3 at sink 3 (a shortfall at 50 per unit), load 1 per arc:
///        0-1-2-3 loads 3 for a cost of 3; 0-2-3 loads 2 for a cost of 1 + 50. At node 2, the
///        shortcut's label has the smaller total and costs no more, but only the other can still
///        meet the minimum.
template <typename GraphType>
double best_of_soft_minimum(GraphType& graph) {
    rcspp::presets::add_cost_resource<RealResource>(graph);
    rcspp::add_penalized_window_resource<PenalizedRealResource>(graph,
                                                                {},
                                                                Penalty<double>::hard(),
                                                                100.0);
    add_range<PenalizedIntResource>(
        graph,
        rcspp::PenaltyRange<int>{.min = 3,
                                 .below = rcspp::LinearPenalty<int>::make(50.0),
                                 .max = 10},
        {3});
    graph.add_node(0, true, false);
    graph.add_node(1);
    graph.add_node(2);
    graph.add_node(3, false, true);
    auto arc = [&](size_t origin, size_t destination, double cost) {
        graph.template add_arc<RealResource, PenalizedRealResource, PenalizedIntResource>(
            std::make_tuple(std::make_tuple(cost), std::make_tuple(1.0), std::make_tuple(1)),
            origin,
            destination,
            cost);
    };
    arc(0, 1, 1.0);
    arc(1, 2, 1.0);
    arc(2, 3, 1.0);
    arc(0, 2, 0.0);
    return best_of(graph.template solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                                                 kInfinity,
                                                                 false));
}

}  // namespace penalty_test

TEST(PenalizedShortcuts, AComponentWiseDominanceComparesThePenaltyPaid) {
    namespace pt = penalty_test;
    auto component_wise = pt::make_component_wise_graph();
    EXPECT_DOUBLE_EQ(pt::best_of_penalty_paid_early(*component_wise), 1.0);
    auto total_cost = rcspp::make_total_cost_graph<pt::RealResource,
                                                   pt::PenalizedRealResource,
                                                   pt::PenalizedIntResource>();
    EXPECT_DOUBLE_EQ(pt::best_of_penalty_paid_early(*total_cost), 1.0);
}

TEST(PenalizedShortcuts, ADominanceKeepsTheLabelThatCanStillMeetASoftMinimum) {
    namespace pt = penalty_test;
    auto component_wise = pt::make_component_wise_graph();
    EXPECT_DOUBLE_EQ(pt::best_of_soft_minimum(*component_wise), 3.0);
    auto total_cost = rcspp::make_total_cost_graph<pt::RealResource,
                                                   pt::PenalizedRealResource,
                                                   pt::PenalizedIntResource>();
    EXPECT_DOUBLE_EQ(pt::best_of_soft_minimum(*total_cost), 3.0);
}

/// @brief The soft models on larger graphs (6 layers of 4 nodes), where more labels meet.
TEST(PenalizedShortcuts, SoftModelsMatchBruteForceOnLargerGraphs) {
    namespace pt = penalty_test;
    using pt::Penalty;
    pt::Model model;
    model.late =
        rcspp::PiecewiseLinearPenalty<double>::make({{.slope = 1.5, .up_to = 3.0}, {.slope = 6.0}});
    model.max_load = 7;
    model.over = rcspp::LinearPenalty<int>::make(2.0);
    model.min_load = 6;
    model.under = rcspp::LinearPenalty<int>::make(3.0);
    size_t feasible = 0;
    for (unsigned seed = 100; seed < 110; ++seed) {
        const auto instance = pt::random_instance(seed, 6, 4);
        const double expected = pt::brute_force(instance, model);
        feasible += std::isinf(expected) ? 0 : 1;
        pt::expect_all_solves_find(instance, model, expected, "seed " + std::to_string(seed));
    }
    EXPECT_GE(feasible, 5U);
}

// ============================================================================
// Stress: several sinks, parallel arcs, real totals
// ============================================================================

namespace penalty_test {

/// @brief One arc of a stress graph: cost and a real load.
struct LoadArc {
        size_t origin;
        size_t destination;
        double cost;
        double load;
};

/// @brief A random DAG on @p n_nodes nodes (arcs go to higher ids), with parallel arcs; node 0 is
///        the source, and the nodes of @p sinks end paths (no arc leaves them).
inline std::vector<LoadArc> random_dag(unsigned seed, size_t n_nodes,
                                       const std::set<size_t>& sinks) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> cost(-8.0, 8.0);
    std::uniform_real_distribution<double> load(0.0, 3.0);
    std::bernoulli_distribution keep(0.35);
    std::bernoulli_distribution parallel(0.2);
    std::vector<LoadArc> arcs;
    for (size_t origin = 0; origin < n_nodes; ++origin) {
        if (sinks.contains(origin)) {
            continue;
        }
        bool linked = false;
        for (size_t destination = origin + 1; destination < n_nodes; ++destination) {
            if (keep(rng)) {
                arcs.push_back({origin, destination, cost(rng), load(rng)});
                linked = true;
                if (parallel(rng)) {
                    arcs.push_back({origin, destination, cost(rng), load(rng)});
                }
            }
        }
        if (!linked && origin + 1 < n_nodes) {
            arcs.push_back({origin, origin + 1, cost(rng), load(rng)});
        }
    }
    return arcs;
}

/// @brief The cheapest path from 0 to any sink: a real total in `[min, max]`, its excess charged
///        once (the final one) by @p over, its shortfall at the sink by @p under.
inline double brute_force_total(const std::vector<LoadArc>& arcs, const std::set<size_t>& sinks,
                                double min, const SharedPenalty<double>& under, double max,
                                const SharedPenalty<double>& over) {
    double best = kInfinity;
    auto visit = [&](auto&& self, size_t node, double cost, double total) -> void {
        if (sinks.contains(node)) {
            if (under->allows(min - total) && over->allows(total - max)) {
                best = std::min(best, cost + under->cost(min - total) + over->cost(total - max));
            }
            return;
        }
        for (const auto& arc : arcs) {
            if (arc.origin == node && over->allows(total + arc.load - max)) {
                self(self, arc.destination, cost + arc.cost, total + arc.load);
            }
        }
    };
    visit(visit, 0, 0.0, 0.0);
    return best;
}

}  // namespace penalty_test

/// @brief A real total with soft sides on random DAGs with several sinks (some in the middle of
///        the graph) and parallel arcs, against every path: both dominances, Simple and Pulling,
///        preprocessing on and off.
TEST(PenalizedShortcuts, SoftTotalsWithSeveralSinksMatchBruteForce) {
    namespace pt = penalty_test;
    using pt::PenalizedRealResource;
    using pt::Penalty;
    using pt::RealResource;
    const auto under = rcspp::LinearPenalty<double>::make(4.0);
    const auto over = rcspp::PiecewiseLinearPenalty<double>::make(
        {{.slope = 1.0, .up_to = 2.0}, {.slope = 5.0, .up_to = 4.0}});
    constexpr double kMin = 5.0;
    constexpr double kMax = 6.0;
    constexpr size_t kNodes = 14;
    for (unsigned seed = 0; seed < 25; ++seed) {
        const std::set<size_t> sinks{6, 10, kNodes - 1};
        const auto arcs = pt::random_dag(seed, kNodes, sinks);
        const double expected = pt::brute_force_total(arcs, sinks, kMin, under, kMax, over);
        auto build_and_solve = [&]<typename Strategy>(auto& graph, bool preprocess) {
            rcspp::presets::add_cost_resource<RealResource>(graph);
            pt::add_range<PenalizedRealResource>(graph,
                                                 rcspp::PenaltyRange<double>{.min = kMin,
                                                                             .below = under,
                                                                             .max = kMax,
                                                                             .above = over},
                                                 sinks);
            for (size_t node = 0; node < kNodes; ++node) {
                graph.add_node(node, node == 0, sinks.contains(node));
            }
            for (const auto& arc : arcs) {
                graph.template add_arc<RealResource, PenalizedRealResource>(
                    std::make_tuple(std::make_tuple(arc.cost), std::make_tuple(arc.load)),
                    arc.origin,
                    arc.destination,
                    arc.cost);
            }
            return pt::best_of(graph.template solve<Strategy>(rcspp::AlgorithmBaseParams{},
                                                              pt::kInfinity,
                                                              preprocess));
        };
        for (const bool preprocess : {false, true}) {
            const std::string where = "seed " + std::to_string(seed) + (preprocess ? ", pre" : "");
            {
                auto graph = rcspp::make_total_cost_graph<RealResource, PenalizedRealResource>();
                EXPECT_NEAR(
                    build_and_solve.template operator()<rcspp::strategy::Simple>(*graph,
                                                                                 preprocess),
                    expected,
                    1e-6)
                    << "total cost, Simple, " << where;
            }
            {
                auto graph = rcspp::make_total_cost_graph<RealResource, PenalizedRealResource>();
                EXPECT_NEAR(
                    build_and_solve.template operator()<rcspp::strategy::Pulling>(*graph,
                                                                                  preprocess),
                    expected,
                    1e-6)
                    << "total cost, Pulling, " << where;
            }
            {
                using Graph = rcspp::ResourceGraph<RealResource, PenalizedRealResource>;
                Graph graph(
                    std::make_unique<
                        rcspp::CompositionExtensionFunction<RealResource, PenalizedRealResource>>(),
                    std::make_unique<
                        rcspp::CompositionFeasibilityFunction<RealResource,
                                                              PenalizedRealResource>>(),
                    std::make_unique<
                        rcspp::CompositionCostFunction<RealResource, PenalizedRealResource>>(),
                    std::make_unique<rcspp::CompositionDominanceFunction<RealResource,
                                                                         PenalizedRealResource>>());
                EXPECT_NEAR(
                    build_and_solve.template operator()<rcspp::strategy::Simple>(graph, preprocess),
                    expected,
                    1e-6)
                    << "component-wise, Simple, " << where;
            }
        }
    }
}

// ============================================================================
// After the independent review: per-node sides and bounds, and two refusals
// ============================================================================

/// @brief The review's counterexample, refused: with Charge::Worst, a node's hard upper bound
///        beyond the default upper bound plus the default limit would let the value pass where the
///        default penalty no longer grows, and the charges would not be convex.
TEST(PenaltyBounds, RefusesAWorstHardUpperBeyondTheDefaultLimit) {
    using rcspp::Penalty;
    EXPECT_THROW(
        static_cast<void>(rcspp::make_penalty_bounds<int>(
            {{2, {0, 100}}, {3, {0, 100}}},
            {.above = rcspp::LinearPenalty<int>::make(1.0, 5),
             .charge = rcspp::Charge::Worst,
             .by_node = {{2, rcspp::PenaltySides<int>{}}, {3, rcspp::PenaltySides<int>{}}}},
            0,
            10)),
        std::invalid_argument);
    // Within the default limit (10 + 5) it is accepted.
    EXPECT_NO_THROW(static_cast<void>(
        rcspp::make_penalty_bounds<int>({{2, {0, 15}}},
                                        {.above = rcspp::LinearPenalty<int>::make(1.0, 5),
                                         .charge = rcspp::Charge::Worst,
                                         .by_node = {{2, rcspp::PenaltySides<int>{}}}},
                                        0,
                                        10)));
}

/// @brief The total-cost dominance compares the objective through the total cost only, so the
///        first component of the first type must be the objective: a time window registered
///        before the cost is refused, naming the fix.
TEST(TotalCostDominanceFunction, RefusesAFirstComponentThatIsNotTheObjective) {
    namespace pt = penalty_test;
    using pt::RealResource;
    auto graph = rcspp::make_total_cost_graph<RealResource>();
    rcspp::presets::add_window_resource<RealResource>(
        *graph,
        {{1, {0.0, 10.0}}, {2, {0.0, 10.0}}, {3, {0.0, 10.0}}},
        100.0);
    rcspp::presets::add_cost_resource<RealResource>(*graph);
    for (size_t node = 0; node < 4; ++node) {
        graph->add_node(node, node == 0, node == 3);
    }
    graph->add_arc<RealResource, RealResource>({1.0, 1.0}, 0, 1, 1.0);
    graph->add_arc<RealResource, RealResource>({2.0, 2.0}, 0, 2, 1.0);
    graph->add_arc<RealResource, RealResource>({1.0, 1.0}, 1, 2, 1.0);
    graph->add_arc<RealResource, RealResource>({1.0, 1.0}, 2, 3, 1.0);
    try {
        static_cast<void>(graph->solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                                                pt::kInfinity,
                                                                false));
        ADD_FAILURE() << "not refused";
    } catch (const std::logic_error& error) {
        EXPECT_NE(std::string(error.what()).find("add_cost_resource"), std::string::npos)
            << error.what();
    }
}

namespace penalty_test {

/// @brief Per-node sides and bounds: each customer's own lateness cost (EachVisit), and a load
/// whose
///        default maximum is soft (charged once for the worst) with some nodes capped hard below
///        it.
struct PerNodeModel {
        std::map<size_t, SharedPenalty<double>> late_by_node;  ///< nodes absent: the default
        SharedPenalty<double> late = rcspp::LinearPenalty<double>::make(1.0);
        int max_load = 6;
        SharedPenalty<int> over = rcspp::LinearPenalty<int>::make(2.0, 3);
        std::map<size_t, int> hard_cap_by_node;  ///< at most the default's hard limit (9)
};

inline double brute_force_per_node(const Instance& instance, const PerNodeModel& model) {
    double best = kInfinity;
    auto late_at = [&](size_t node) -> const Penalty<double>& {
        const auto it = model.late_by_node.find(node);
        return it != model.late_by_node.end() ? *it->second : *model.late;
    };
    auto visit =
        [&](auto&& self, size_t node, double cost, double time, int load, double penalty) -> void {
        if (node == instance.sink()) {
            best = std::min(
                best,
                cost + penalty + model.over->cost(static_cast<double>(load - model.max_load)));
            return;
        }
        for (const auto& arc : instance.arcs) {
            if (arc.origin != node) {
                continue;
            }
            const auto [open, close] = instance.windows.at(arc.destination);
            const double next_time = std::max(open, time + arc.time);
            const auto& late = late_at(arc.destination);
            const int next_load = load + arc.load;
            const auto cap = model.hard_cap_by_node.find(arc.destination);
            if (!late.allows(next_time - close) ||
                !model.over->allows(static_cast<double>(next_load - model.max_load)) ||
                (cap != model.hard_cap_by_node.end() && next_load > cap->second)) {
                continue;
            }
            self(self,
                 arc.destination,
                 cost + arc.cost,
                 next_time,
                 next_load,
                 penalty + late.cost(next_time - close));
        }
    };
    visit(visit, 0, 0.0, 0.0, 0, 0.0);
    return best;
}

template <typename GraphType>
double solve_per_node(GraphType& graph, const Instance& instance, const PerNodeModel& model) {
    rcspp::presets::add_cost_resource<RealResource>(graph);
    std::map<size_t, rcspp::PenaltySides<double>> window_sides;
    for (const auto& [node, late] : model.late_by_node) {
        window_sides.emplace(node, rcspp::PenaltySides<double>{rcspp::Below::wait(), late});
    }
    add_rule<PenalizedRealResource>(
        graph,
        rcspp::make_penalty_bounds<double>(instance.windows,
                                           {.below = rcspp::Below::wait(),
                                            .above = model.late,
                                            .charge = Charge::EachVisit,
                                            .by_node = window_sides},
                                           0.0,
                                           instance.horizon));
    std::map<size_t, std::pair<int, int>> caps;
    std::map<size_t, rcspp::PenaltySides<int>> cap_sides;
    for (const auto& [node, cap] : model.hard_cap_by_node) {
        caps.emplace(node, std::pair<int, int>{0, cap});
        cap_sides.emplace(node, rcspp::PenaltySides<int>{});
    }
    add_rule<PenalizedIntResource>(graph,
                                   rcspp::make_penalty_bounds<int>(caps,
                                                                   {.below = Penalty<int>::hard(),
                                                                    .above = model.over,
                                                                    .charge = Charge::Worst,
                                                                    .by_node = cap_sides},
                                                                   0,
                                                                   model.max_load));
    add_nodes_and_arcs(graph, instance);
    return best_of(graph.template solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                                                 kInfinity,
                                                                 true));
}

}  // namespace penalty_test

/// @brief Per-node sides and bounds against every path, under both dominances.
TEST(PenalizedShortcuts, PerNodeSidesAndBoundsMatchBruteForce) {
    namespace pt = penalty_test;
    using pt::Penalty;
    pt::PerNodeModel model;
    model.late_by_node = {{1, rcspp::LinearPenalty<double>::make(5.0)},
                          {4, rcspp::LinearPenalty<double>::make(0.5, 4.0)},
                          {7, Penalty<double>::hard()}};
    model.hard_cap_by_node = {{2, 4}, {5, 9}, {9, 5}};
    size_t feasible = 0;
    for (unsigned seed = 0; seed < 20; ++seed) {
        const auto instance = pt::random_instance(seed, 5, 3);
        const double expected = pt::brute_force_per_node(instance, model);
        feasible += std::isinf(expected) ? 0 : 1;
        auto total_cost = rcspp::make_total_cost_graph<pt::RealResource,
                                                       pt::PenalizedRealResource,
                                                       pt::PenalizedIntResource>();
        auto component_wise = pt::make_component_wise_graph();
        for (const double found : {pt::solve_per_node(*total_cost, instance, model),
                                   pt::solve_per_node(*component_wise, instance, model)}) {
            if (std::isinf(expected)) {
                EXPECT_TRUE(std::isinf(found)) << "seed " << seed;
            } else {
                EXPECT_NEAR(found, expected, 1e-6) << "seed " << seed;
            }
        }
    }
    EXPECT_GE(feasible, 10U);
}
