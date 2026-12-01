// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// PenalizedResource (a numerical resource that carries its penalty) and PenaltyCostFunction (its
// cost is the penalty): the value type, its initializer, the cost of a component, solves whose cost
// adds the penalties, checked against every path of small graphs, and today's hard functions on it,
// which must solve exactly as on the plain numerical resource. The Debug builds of the suite define
// RCSPP_VERIFY_COST_CACHE, which checks every kept label cost in these solves.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

namespace penalized_resource_test {

using rcspp::PenalizedIntResource;
using rcspp::PenalizedResource;
using rcspp::RealResource;

/// @brief A tag: the same layout as PenalizedIntResource, another type.
struct OtherTag {};
using TaggedResource = PenalizedResource<rcspp::IntResource, OtherTag>;

/// @brief A soft capacity, as a user would write one on a PenalizedIntResource: adds the arc's
///        load, and above @c cap pays @c rate per unit over and clamps the value to @c cap.
///
/// @tparam kDeclaresAccumulate Whether it declares an accumulation (it declares nothing, as a
///         forward-only function, by default), so that the only reason left for a backward solve
///         to refuse it is its cost.
template <bool kDeclaresAccumulate = false>
class SoftCapExtensionT : public rcspp::Clonable<SoftCapExtensionT<kDeclaresAccumulate>,
                                                 rcspp::ExtensionFunction<PenalizedIntResource>> {
    public:
        SoftCapExtensionT(int cap, double rate) : cap_(cap), rate_(rate) {}

        [[nodiscard]] rcspp::DirectionalResourceKind directional_resource_kind() const override {
            return kDeclaresAccumulate ? rcspp::DirectionalResourceKind::Accumulate
                                       : rcspp::DirectionalResourceKind::Unspecified;
        }

        void extend(const PenalizedIntResource& resource, const PenalizedIntResource& arc_value,
                    PenalizedIntResource* extended) override {
            int value = resource.get_value() + arc_value.get_value();
            double penalty = resource.penalty();
            if (value > cap_) {
                penalty += rate_ * (value - cap_);
                value = cap_;
            }
            extended->set_value(value, penalty);
        }

    private:
        int cap_;
        double rate_;
};
using SoftCapExtension = SoftCapExtensionT<>;

/// @brief Sound for SoftCapExtension: what a label still pays only grows with its value, so a
///        smaller value with no more penalty paid is at least as good.
class ValueAndPenaltyDominance
    : public rcspp::Clonable<ValueAndPenaltyDominance,
                             rcspp::DominanceFunction<PenalizedIntResource>> {
    public:
        bool check_dominance(const PenalizedIntResource& lhs,
                             const PenalizedIntResource& rhs) override {
            return lhs.get_value() <= rhs.get_value() && lhs.penalty() <= rhs.penalty();
        }

        bool fast_check_dominance(const PenalizedIntResource& lhs, const PenalizedIntResource& rhs,
                                  double delta) override {
            return lhs.get_value() <= rhs.get_value() + delta &&
                   lhs.penalty() <= rhs.penalty() + delta;
        }
};

using Graph = rcspp::ResourceGraph<RealResource, PenalizedIntResource>;

/// @brief A graph whose label cost is the reduced cost (component 0) plus the soft capacity's
///        penalties (component 1), summed by CompositionCostFunction.
template <bool kDeclaresAccumulate = false>
inline std::unique_ptr<Graph> make_graph(int cap, double rate) {
    auto graph = std::make_unique<Graph>(
        std::make_unique<rcspp::CompositionExtensionFunction<RealResource, PenalizedIntResource>>(),
        std::make_unique<
            rcspp::CompositionFeasibilityFunction<RealResource, PenalizedIntResource>>(),
        std::make_unique<rcspp::CompositionCostFunction<RealResource, PenalizedIntResource>>(),
        std::make_unique<
            rcspp::CompositionDominanceFunction<RealResource, PenalizedIntResource>>());
    rcspp::presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<PenalizedIntResource>(
        std::make_unique<SoftCapExtensionT<kDeclaresAccumulate>>(cap, rate),
        std::make_unique<rcspp::TrivialFeasibilityFunction<PenalizedIntResource>>(),
        std::make_unique<rcspp::PenaltyCostFunction<PenalizedIntResource>>(),
        std::make_unique<ValueAndPenaltyDominance>());
    return graph;
}

/// @brief One arc of a test graph.
struct TestArc {
        size_t origin;
        size_t destination;
        double cost;
        int load;
};

/// @brief A random layered graph: source 0, @p layers layers of @p width nodes, sink last. Each
///        node links to some nodes of the next layer (at least one) and, sometimes, of the one
///        after; costs in [-10, 10], loads in [0, 3].
inline std::vector<TestArc> random_arcs(unsigned seed, size_t layers, size_t width,
                                        size_t* n_nodes) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> cost(-10.0, 10.0);
    std::uniform_int_distribution<int> load(0, 3);
    std::bernoulli_distribution keep(0.6);
    std::bernoulli_distribution skip(0.2);
    auto layer_nodes = [&](size_t layer) {  // node ids of a layer; layer 0 is the source
        std::vector<size_t> nodes;
        if (layer == 0) {
            nodes.push_back(0);
        } else if (layer == layers + 1) {
            nodes.push_back(1 + layers * width);
        } else {
            for (size_t i = 0; i < width; ++i) {
                nodes.push_back(1 + (layer - 1) * width + i);
            }
        }
        return nodes;
    };
    *n_nodes = 2 + layers * width;
    std::vector<TestArc> arcs;
    for (size_t layer = 0; layer <= layers; ++layer) {
        for (size_t origin : layer_nodes(layer)) {
            bool linked = false;
            for (size_t destination : layer_nodes(layer + 1)) {
                if (keep(rng)) {
                    arcs.push_back({origin, destination, cost(rng), load(rng)});
                    linked = true;
                }
            }
            if (!linked) {
                arcs.push_back({origin, layer_nodes(layer + 1).front(), cost(rng), load(rng)});
            }
            if (layer + 2 <= layers + 1 && skip(rng)) {
                arcs.push_back({origin, layer_nodes(layer + 2).back(), cost(rng), load(rng)});
            }
        }
    }
    return arcs;
}

/// @brief The cheapest path cost from 0 to @p sink, by enumerating every path: arc costs plus
///        the soft capacity's penalties, computed as SoftCapExtension does.
inline double brute_force(const std::vector<TestArc>& arcs, size_t sink, int cap, double rate) {
    double best = std::numeric_limits<double>::infinity();
    auto visit = [&](auto&& self, size_t node, double cost, int value, double penalty) -> void {
        if (node == sink) {
            best = std::min(best, cost + penalty);
            return;
        }
        for (const auto& arc : arcs) {
            if (arc.origin != node) {
                continue;
            }
            int next_value = value + arc.load;
            double next_penalty = penalty;
            if (next_value > cap) {
                next_penalty += rate * (next_value - cap);
                next_value = cap;
            }
            self(self, arc.destination, cost + arc.cost, next_value, next_penalty);
        }
    };
    visit(visit, 0, 0.0, 0, 0.0);
    return best;
}

}  // namespace penalized_resource_test

// ============================================================================
// The value type
// ============================================================================

TEST(PenalizedResource, IsANumericalResourceWithAPenalty) {
    namespace prt = penalized_resource_test;
    static_assert(rcspp::ResourceTypeConcept<rcspp::PenalizedIntResource>);
    static_assert(rcspp::ResourceTypeConcept<rcspp::PenalizedRealResource>);
    static_assert(rcspp::ResourceTypeConcept<rcspp::PenalizedUIntResource>);
    static_assert(rcspp::ResourceTypeConcept<prt::TaggedResource>);
    static_assert(std::is_base_of_v<rcspp::IntResource, rcspp::PenalizedIntResource>);
    static_assert(std::is_base_of_v<rcspp::RealResource, rcspp::PenalizedRealResource>);
    static_assert(rcspp::is_numerical_resource_v<rcspp::PenalizedIntResource>);
    static_assert(rcspp::is_numerical_resource_v<prt::TaggedResource>);
    static_assert(rcspp::CarriesPenalty<rcspp::PenalizedRealResource>);
    static_assert(!rcspp::CarriesPenalty<rcspp::RealResource>);
    static_assert(std::is_same_v<decltype(rcspp::PenalizedIntResource().get_value()), int>,
                  "the value is the scalar, as on the numerical resource");
    static_assert(!std::is_same_v<prt::TaggedResource, rcspp::PenalizedIntResource>,
                  "a tag makes a type of its own");
    static_assert(sizeof(prt::TaggedResource) == sizeof(rcspp::PenalizedIntResource));
    static_assert(std::is_same_v<rcspp::component_initializer_type_tuple_t<prt::TaggedResource>,
                                 std::tuple<int>>,
                  "arcs and nodes give the value only");
    static_assert(
        std::is_same_v<rcspp::component_initializer_type_tuple_t<rcspp::PenalizedRealResource>,
                       std::tuple<double>>);
}

TEST(PenalizedResource, ValuePenaltyResetAndCopy) {
    rcspp::PenalizedIntResource resource;
    EXPECT_EQ(resource.get_value(), 0);
    EXPECT_DOUBLE_EQ(resource.penalty(), 0.0);

    resource.set_value(3, 20.0);
    EXPECT_EQ(resource.get_value(), 3);
    EXPECT_DOUBLE_EQ(resource.penalty(), 20.0);

    rcspp::PenalizedIntResource copy(resource);
    EXPECT_EQ(copy.get_value(), 3);
    EXPECT_DOUBLE_EQ(copy.penalty(), 20.0);
    rcspp::PenalizedIntResource other;
    other.set_value(resource);
    EXPECT_EQ(other.get_value(), 3);
    EXPECT_DOUBLE_EQ(other.penalty(), 20.0);

    resource.set_value(5);  // a value alone, as a node or a hard function gives it: no penalty
    EXPECT_EQ(resource.get_value(), 5);
    EXPECT_DOUBLE_EQ(resource.penalty(), 0.0);

    copy.reset();
    EXPECT_EQ(copy.get_value(), 0);
    EXPECT_DOUBLE_EQ(copy.penalty(), 0.0);

    EXPECT_EQ(rcspp::PenalizedIntResource(4).get_value(), 4);
    EXPECT_DOUBLE_EQ(rcspp::PenalizedIntResource(4).penalty(), 0.0);

    // The numerical resource's comparisons and addition read the value alone.
    const rcspp::PenalizedIntResource low(2, 50.0);
    const rcspp::PenalizedIntResource high(3, 0.0);
    EXPECT_TRUE(low.leq(high));
    EXPECT_FALSE(high.leq(low));
    EXPECT_TRUE(high.geq(low));
    rcspp::PenalizedIntResource grown(2, 1.5);
    grown.add(4);
    EXPECT_EQ(grown.get_value(), 6);
    EXPECT_DOUBLE_EQ(grown.penalty(), 1.5);
}

TEST(PenalizedResource, ToStringShowsThePenaltyWhenThereIsOne) {
    EXPECT_EQ(rcspp::PenalizedIntResource(3).to_string(), "3");
    const rcspp::PenalizedIntResource penalized(3, 2.5);
    EXPECT_EQ(penalized.to_string(), "3 [penalty 2.500000]");
}

// ============================================================================
// The cost function
// ============================================================================

TEST(PenaltyCostFunction, ReturnsThePenaltyAndIsNotAdditive) {
    rcspp::PenaltyCostFunction<rcspp::PenalizedRealResource> cost;
    EXPECT_DOUBLE_EQ(cost.get_cost(rcspp::PenalizedRealResource(7.5, 12.25)), 12.25);
    EXPECT_DOUBLE_EQ(cost.get_cost(rcspp::PenalizedRealResource(7.5)), 0.0);
    EXPECT_EQ(cost.cost_kind(), rcspp::CostKind::Unspecified);
    // The clone behaves alike.
    auto clone = cost.clone();
    EXPECT_DOUBLE_EQ(clone->get_cost(rcspp::PenalizedRealResource(0.0, 1.0)), 1.0);
}

// ============================================================================
// Through a composition: the label cost adds the penalties
// ============================================================================

/// @brief Two routes to the sink: 0-1-2 costs 2 but loads 6 against a capacity of 4 (2 over, at
///        5 each: 10 of penalty, so 12); 0-2 costs 9 and loads 1. The penalties decide.
TEST(PenalizedResource, PenaltiesDecideThePath) {
    namespace prt = penalized_resource_test;
    auto graph = prt::make_graph(/*cap=*/4, /*rate=*/5.0);
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    graph->add_node(1);
    graph->add_node(2, /*source=*/false, /*sink=*/true);
    auto add_arc = [&](size_t origin, size_t destination, double cost, int load) {
        graph->add_arc<rcspp::RealResource, rcspp::PenalizedIntResource>(
            std::make_tuple(std::make_tuple(cost), std::make_tuple(load)),
            origin,
            destination,
            cost);
    };
    add_arc(0, 1, 1.0, 3);
    add_arc(1, 2, 1.0, 3);
    add_arc(0, 2, 9.0, 1);

    const auto result = graph->solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{});
    ASSERT_FALSE(result.solutions.empty());
    EXPECT_DOUBLE_EQ(result.solutions.front().cost, 9.0);
    EXPECT_EQ(result.solutions.front().path_arc_ids, (std::vector<size_t>{2}));

    // With a capacity of 6 nothing is paid, and the short path wins at 2.
    auto loose = prt::make_graph(/*cap=*/6, /*rate=*/5.0);
    loose->add_node(0, true, false);
    loose->add_node(1);
    loose->add_node(2, false, true);
    for (const auto& [origin, destination, cost, load] :
         std::vector<prt::TestArc>{{0, 1, 1.0, 3}, {1, 2, 1.0, 3}, {0, 2, 9.0, 1}}) {
        loose->add_arc<rcspp::RealResource, rcspp::PenalizedIntResource>(
            std::make_tuple(std::make_tuple(cost), std::make_tuple(load)),
            origin,
            destination,
            cost);
    }
    const auto loose_result = loose->solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{});
    ASSERT_FALSE(loose_result.solutions.empty());
    EXPECT_DOUBLE_EQ(loose_result.solutions.front().cost, 2.0);
}

/// @brief On random layered graphs, Simple and Pulling find the cheapest path, penalties
///        included, that enumerating every path finds.
TEST(PenalizedResource, SolvesMatchBruteForce) {
    namespace prt = penalized_resource_test;
    constexpr int kCap = 5;
    constexpr double kRate = 4.0;
    for (unsigned seed = 0; seed < 25; ++seed) {
        size_t n_nodes = 0;
        const auto arcs = prt::random_arcs(seed, /*layers=*/5, /*width=*/3, &n_nodes);
        const size_t sink = n_nodes - 1;
        const double expected = prt::brute_force(arcs, sink, kCap, kRate);

        auto solve_with = [&]<typename Strategy>() {
            auto graph = prt::make_graph(kCap, kRate);
            for (size_t node = 0; node < n_nodes; ++node) {
                graph->add_node(node, node == 0, node == sink);
            }
            for (const auto& arc : arcs) {
                graph->add_arc<rcspp::RealResource, rcspp::PenalizedIntResource>(
                    std::make_tuple(std::make_tuple(arc.cost), std::make_tuple(arc.load)),
                    arc.origin,
                    arc.destination,
                    arc.cost);
            }
            const auto result = graph->template solve<Strategy>(rcspp::AlgorithmBaseParams{});
            EXPECT_FALSE(result.solutions.empty()) << "seed " << seed;
            return result.solutions.empty() ? std::numeric_limits<double>::infinity()
                                            : result.solutions.front().cost;
        };
        EXPECT_NEAR(solve_with.template operator()<rcspp::strategy::Simple>(), expected, 1e-9)
            << "Simple, seed " << seed;
        EXPECT_NEAR(solve_with.template operator()<rcspp::strategy::Pulling>(), expected, 1e-9)
            << "Pulling, seed " << seed;
    }
}

/// @brief A penalised cost is not additive, so a backward or bidirectional solve refuses the
///        model, and for that reason: its extension declares an accumulation here, so that the
///        cost is the only thing left to refuse. A forward solve accepts it.
TEST(PenalizedResource, BackwardAndBidirectionalSolvesRefuseThePenalties) {
    namespace prt = penalized_resource_test;
    auto graph = prt::make_graph</*kDeclaresAccumulate=*/true>(/*cap=*/4, /*rate=*/5.0);
    graph->add_node(0, true, false);
    graph->add_node(1, false, true);
    graph->add_arc<rcspp::RealResource, rcspp::PenalizedIntResource>(
        std::make_tuple(std::make_tuple(1.0), std::make_tuple(2)),
        0,
        1,
        1.0);
    EXPECT_TRUE(graph->check_model(rcspp::SearchDirection::Forward).ok());
    for (const auto direction :
         {rcspp::SearchDirection::Backward, rcspp::SearchDirection::Bidirectional}) {
        const auto report = graph->check_model(direction);
        EXPECT_FALSE(report.ok());
        std::string problems;
        for (const auto& problem : report.problems) {
            problems += problem + "\n";
        }
        EXPECT_NE(problems.find("not additive"), std::string::npos) << problems;
        EXPECT_EQ(problems.find("directional_resource_kind"), std::string::npos) << problems;
    }
}

/// @brief With a finite upper bound, the graph preprocessing (which bounds the cost by the cost
///        component alone) keeps the best path, since penalties are never negative: on random
///        layered graphs, with preprocessing on and off, every solve below the bound finds the
///        cheapest path that enumerating every path finds, and none finds one when there is none.
TEST(PenalizedResource, PreprocessingWithAnUpperBoundKeepsTheBestPath) {
    namespace prt = penalized_resource_test;
    constexpr int kCap = 5;
    constexpr double kRate = 4.0;
    for (unsigned seed = 0; seed < 25; ++seed) {
        size_t n_nodes = 0;
        const auto arcs = prt::random_arcs(seed, /*layers=*/5, /*width=*/3, &n_nodes);
        const size_t sink = n_nodes - 1;
        const double best = prt::brute_force(arcs, sink, kCap, kRate);
        // The bound of column generation, and one just above the optimum, which prunes most.
        for (const double upper_bound : {-1e-9, best + 1e-6}) {
            for (const bool preprocess : {true, false}) {
                auto graph = prt::make_graph(kCap, kRate);
                for (size_t node = 0; node < n_nodes; ++node) {
                    graph->add_node(node, node == 0, node == sink);
                }
                for (const auto& arc : arcs) {
                    graph->add_arc<rcspp::RealResource, rcspp::PenalizedIntResource>(
                        std::make_tuple(std::make_tuple(arc.cost), std::make_tuple(arc.load)),
                        arc.origin,
                        arc.destination,
                        arc.cost);
                }
                const auto result =
                    graph->solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                                          upper_bound,
                                                          preprocess);
                if (best < upper_bound) {
                    ASSERT_FALSE(result.solutions.empty())
                        << "seed " << seed << ", bound " << upper_bound << ", preprocess "
                        << preprocess;
                    EXPECT_NEAR(result.solutions.front().cost, best, 1e-9)
                        << "seed " << seed << ", bound " << upper_bound << ", preprocess "
                        << preprocess;
                } else {
                    EXPECT_TRUE(result.solutions.empty())
                        << "seed " << seed << ", bound " << upper_bound;
                }
            }
        }
    }
}

/// @brief A solution's cost includes the penalties; its column's (Column::cost, the sum of the
///        path's arc costs) does not. In column generation, where the cost component holds each
///        arc's cost minus the duals of its rows, the column's true cost is the solution's cost
///        plus the duals of its rows, as the docs say.
///
/// Two rows with duals 2 and 3. 0-1-2 costs 1 + 1 and covers both rows; its loads, 3 + 3 against
/// a capacity of 4, pay 10 of penalty. 0-2 costs 30 and covers both rows too. Reduced costs:
/// 0-1-2 is (1 - 2) + (1 - 3) + 10 = 7, 0-2 is 30 - 5 = 25, so 0-1-2 is the best path, whose true
/// cost is 2 + 10 = 12.
TEST(PenalizedResource, ColumnCostIsTheSolutionsCostPlusTheDuals) {
    namespace prt = penalized_resource_test;
    const std::vector<double> duals{2.0, 3.0};
    auto graph = prt::make_graph(/*cap=*/4, /*rate=*/5.0);
    graph->add_node(0, true, false);
    graph->add_node(1);
    graph->add_node(2, false, true);
    auto add_arc = [&](size_t origin,
                       size_t destination,
                       double cost,
                       int load,
                       const std::vector<rcspp::Row>& rows) {
        double reduced = cost;
        for (const auto& row : rows) {
            reduced -= duals[row.index] * static_cast<double>(row.coefficient);
        }
        graph->add_arc<rcspp::RealResource, rcspp::PenalizedIntResource>(
            std::make_tuple(std::make_tuple(reduced), std::make_tuple(load)),
            origin,
            destination,
            cost,
            rows);
    };
    add_arc(0, 1, 1.0, 3, {{.index = 0, .coefficient = 1.0}});
    add_arc(1, 2, 1.0, 3, {{.index = 1, .coefficient = 1.0}});
    add_arc(0, 2, 30.0, 1, {{.index = 0, .coefficient = 1.0}, {.index = 1, .coefficient = 1.0}});

    const auto result = graph->solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{});
    ASSERT_FALSE(result.solutions.empty());
    const auto& solution = result.solutions.front();
    EXPECT_EQ(solution.path_arc_ids, (std::vector<size_t>{0, 1}));
    EXPECT_DOUBLE_EQ(solution.cost, 7.0);         // reduced cost and penalties
    EXPECT_DOUBLE_EQ(solution.column.cost, 2.0);  // the arc costs only
    double true_cost = solution.cost;
    for (const auto& row : solution.column.rows) {
        true_cost += duals[row.index] * static_cast<double>(row.coefficient);
    }
    EXPECT_DOUBLE_EQ(true_cost, 12.0);  // the arc costs and the penalties
}

// ============================================================================
// Hard constraints: today's functions on the penalised types solve as on the numerical ones
// ============================================================================

namespace penalized_resource_test {

/// @brief One arc of a routing test graph: cost, travel time, load.
struct RoutingArc {
        size_t origin;
        size_t destination;
        double cost;
        double time;
        int load;
};

/// @brief A random routing instance: the arcs of random_arcs with a travel time each, a time window
///        per node and a capacity.
struct RoutingInstance {
        size_t n_nodes = 0;
        std::vector<RoutingArc> arcs;
        std::map<size_t, std::pair<double, double>> windows;
        int capacity = 0;
        double horizon = 0.0;
};

inline RoutingInstance random_routing(unsigned seed) {
    RoutingInstance instance;
    const auto arcs = random_arcs(seed, /*layers=*/4, /*width=*/3, &instance.n_nodes);
    std::mt19937 rng(seed + 1000);
    std::uniform_real_distribution<double> travel(1.0, 4.0);
    std::uniform_real_distribution<double> opening(0.0, 12.0);
    std::uniform_real_distribution<double> width(2.0, 10.0);
    for (const auto& arc : arcs) {
        instance.arcs.push_back({arc.origin, arc.destination, arc.cost, travel(rng), arc.load});
    }
    instance.horizon = 30.0;
    for (size_t node = 1; node + 1 < instance.n_nodes; ++node) {
        const double open = opening(rng);
        instance.windows.emplace(node, std::pair<double, double>{open, open + width(rng)});
    }
    instance.windows.emplace(0, std::pair<double, double>{0.0, instance.horizon});
    instance.windows.emplace(instance.n_nodes - 1,
                             std::pair<double, double>{0.0, instance.horizon});
    instance.capacity = 6;
    return instance;
}

/// @brief The best cost and path of a solve, or none.
struct Outcome {
        bool found = false;
        double cost = 0.0;
        std::vector<size_t> path;
};

/// @brief Solves @p instance with a hard window and a hard capacity (today's presets) in
///        @p direction: on RealResource (the cost and the time share its slot) and IntResource
///        when @p kPenalized is false, on PenalizedRealResource and PenalizedIntResource otherwise.
template <bool kPenalized>
Outcome solve_routing(const RoutingInstance& instance, rcspp::SearchDirection direction) {
    using TimeType = std::conditional_t<kPenalized, rcspp::PenalizedRealResource, RealResource>;
    using LoadType = std::conditional_t<kPenalized, PenalizedIntResource, rcspp::IntResource>;
    using Graph = std::conditional_t<kPenalized,
                                     rcspp::ResourceGraph<RealResource, TimeType, LoadType>,
                                     rcspp::ResourceGraph<RealResource, LoadType>>;
    using Composition =
        std::conditional_t<kPenalized,
                           rcspp::ResourceTypeComposition<RealResource, TimeType, LoadType>,
                           rcspp::ResourceTypeComposition<RealResource, LoadType>>;
    Graph graph;
    rcspp::presets::add_cost_resource<RealResource>(graph);
    rcspp::presets::add_window_resource<TimeType>(graph, instance.windows, instance.horizon);
    rcspp::presets::add_capacity_resource<LoadType>(graph, instance.capacity);
    for (size_t node = 0; node < instance.n_nodes; ++node) {
        graph.add_node(node, node == 0, node + 1 == instance.n_nodes);
    }
    for (const auto& arc : instance.arcs) {
        if constexpr (kPenalized) {
            graph.template add_arc<RealResource, TimeType, LoadType>(
                std::make_tuple(std::make_tuple(arc.cost),
                                std::make_tuple(arc.time),
                                std::make_tuple(arc.load)),
                arc.origin,
                arc.destination,
                arc.cost);
        } else {
            graph.template add_arc<RealResource, RealResource, LoadType>(
                std::make_tuple(std::make_tuple(arc.cost),
                                std::make_tuple(arc.time),
                                std::make_tuple(arc.load)),
                arc.origin,
                arc.destination,
                arc.cost);
        }
    }
    rcspp::AlgorithmParams<rcspp::LabelList<Composition>> params;
    params.direction = direction;
    if (direction == rcspp::SearchDirection::Bidirectional) {
        // The time: alone in its slot, or second in RealResource's, after the cost.
        params.critical_resource_index = kPenalized ? 0 : 1;
        params.half_way_point = instance.horizon / 2.0;
    }
    const auto result =
        graph.template solve<rcspp::strategy::Simple,
                             rcspp::LabelList<Composition>,
                             RealResource,
                             TimeType>(std::numeric_limits<double>::infinity(), params);
    Outcome outcome;
    if (!result.solutions.empty()) {
        outcome.found = true;
        outcome.cost = result.solutions.front().cost;
        outcome.path = result.solutions.front().path_arc_ids;
    }
    return outcome;
}

}  // namespace penalized_resource_test

/// @brief The guarantee of the hard mode: a hard time window and a hard capacity, registered with
///        today's presets on PenalizedRealResource and PenalizedIntResource, give the same best
///        cost and path as on RealResource and IntResource, forward, backward and bidirectionally,
///        on random routing graphs. The penalties stay 0.
TEST(PenalizedResource, TodaysHardFunctionsSolveAsOnTheNumericalResource) {
    namespace prt = penalized_resource_test;
    size_t compared = 0;
    for (unsigned seed = 0; seed < 30; ++seed) {
        const auto instance = prt::random_routing(seed);
        for (const auto direction : {rcspp::SearchDirection::Forward,
                                     rcspp::SearchDirection::Backward,
                                     rcspp::SearchDirection::Bidirectional}) {
            const auto plain = prt::solve_routing</*kPenalized=*/false>(instance, direction);
            const auto penalized = prt::solve_routing</*kPenalized=*/true>(instance, direction);
            ASSERT_EQ(plain.found, penalized.found)
                << "seed " << seed << ", direction " << static_cast<int>(direction);
            if (plain.found) {
                EXPECT_NEAR(plain.cost, penalized.cost, 1e-9)
                    << "seed " << seed << ", direction " << static_cast<int>(direction);
                EXPECT_EQ(plain.path, penalized.path)
                    << "seed " << seed << ", direction " << static_cast<int>(direction);
                ++compared;
            }
        }
    }
    EXPECT_GT(compared, 30U) << "too few feasible instances to compare";
}
