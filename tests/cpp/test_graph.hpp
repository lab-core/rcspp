// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <gtest/gtest.h>

#include <memory>
#include <stdexcept>

#include "rcspp/rcspp.hpp"

using namespace rcspp;

namespace {

// Build a simple graph:   0 --a0--> 1 --a2--> 2
//                         0 --a1--> 2
// Arc ids: a0=0, a1=1, a2=2
std::unique_ptr<Graph<RealResource>> make_diamond() {
    auto g = std::make_unique<Graph<RealResource>>();
    g->add_node(0, /*source=*/true);
    g->add_node(1);
    g->add_node(2, /*source=*/false, /*sink=*/true);
    g->add_arc(0, 1);  // id=0
    g->add_arc(0, 2);  // id=1
    g->add_arc(1, 2);  // id=2
    return g;
}

bool contains(const std::vector<size_t>& v, size_t val) {
    return std::ranges::find(v, val) != v.end();
}

}  // namespace

// Forcing arc 2 (1→2) removes arc 1 (0→2, the other in-arc of node 2) and
// nothing from node 1's out-arcs (arc 2 is its only outgoing arc).
TEST(Graph, ForceArcRemovesCompetingInArc) {
    auto g = make_diamond();
    auto removed = g->force_arc(2);
    ASSERT_EQ(removed.size(), 1u);
    EXPECT_TRUE(contains(removed, 1u));
    EXPECT_NE(g->get_arc(2), nullptr);
    EXPECT_EQ(g->get_arc(1), nullptr);
    EXPECT_NE(g->get_arc(0), nullptr);
    auto* n2 = g->get_node(2);
    ASSERT_EQ(n2->in_arcs.size(), 1u);
    EXPECT_EQ(n2->in_arcs[0]->id, 2u);
}

// Forcing arc 0 (0→1) removes arc 1 (0→2, other out-arc of node 0) and
// nothing from node 1's in-arcs (arc 0 is its only incoming arc).
TEST(Graph, ForceArcRemovesCompetingOutArc) {
    auto g = make_diamond();
    auto removed = g->force_arc(0);
    ASSERT_EQ(removed.size(), 1u);
    EXPECT_TRUE(contains(removed, 1u));
    auto* n0 = g->get_node(0);
    ASSERT_EQ(n0->out_arcs.size(), 1u);
    EXPECT_EQ(n0->out_arcs[0]->id, 0u);
}

// Forcing arc 1 (0→2) removes arc 0 (0→1, other out-arc of node 0) AND
// arc 2 (1→2, other in-arc of node 2) — two arcs total.
TEST(Graph, ForceArcRemovesBothSides) {
    auto g = make_diamond();
    auto removed = g->force_arc(1);
    ASSERT_EQ(removed.size(), 2u);
    EXPECT_TRUE(contains(removed, 0u));
    EXPECT_TRUE(contains(removed, 2u));
    EXPECT_EQ(g->get_arc(0), nullptr);
    EXPECT_EQ(g->get_arc(2), nullptr);
    EXPECT_NE(g->get_arc(1), nullptr);
}

// force_arc via Arc& overload produces the same result as via arc_id.
TEST(Graph, ForceArcByArcRef) {
    auto g = make_diamond();
    auto* arc = g->get_arc(1);
    ASSERT_NE(arc, nullptr);
    auto removed = g->force_arc(*arc);
    ASSERT_EQ(removed.size(), 2u);
    EXPECT_TRUE(contains(removed, 0u));
    EXPECT_TRUE(contains(removed, 2u));
}

// Forcing a non-existent arc_id returns an empty vector without modifying the graph.
TEST(Graph, ForceArcNonexistent) {
    auto g = make_diamond();
    auto removed = g->force_arc(99);
    EXPECT_TRUE(removed.empty());
    EXPECT_EQ(g->get_number_of_arcs(), 3u);
}

// Forcing the only arc on both sides returns an empty vector (nothing to remove).
TEST(Graph, ForceArcAlreadyUnique) {
    auto g = std::make_unique<Graph<RealResource>>();
    g->add_node(0, /*source=*/true);
    g->add_node(1, /*source=*/false, /*sink=*/true);
    g->add_arc(0, 1);
    auto removed = g->force_arc(0);
    EXPECT_TRUE(removed.empty());
    EXPECT_NE(g->get_arc(0), nullptr);
}

// Parallel arcs (same origin→destination): forcing one deduplicates the other
// so it only appears once in the removed list.
TEST(Graph, ForceArcParallelDedup) {
    auto g = std::make_unique<Graph<RealResource>>();
    g->add_node(0, /*source=*/true);
    g->add_node(1, /*source=*/false, /*sink=*/true);
    g->add_arc(0, 1);  // id=0
    g->add_arc(0, 1);  // id=1 (parallel)
    auto removed = g->force_arc(0);
    ASSERT_EQ(removed.size(), 1u);
    EXPECT_TRUE(contains(removed, 1u));
}

// sort_nodes() with a comparator that is not a strict weak ordering (ShortestPathConnectivitySort's
// heuristic is not one) gives the same order whatever order the nodes were added in: the order
// must not come from the node map's iteration order, which differs between standard libraries.
TEST(Graph, SortNodesDoesNotDependOnTheInsertionOrder) {
    // a before b when b's id is one step after a's around 0 -> 1 -> 2 -> 0 (mod 3): a cycle, so
    // not a strict weak ordering.
    const auto cyclic = [](const Node<RealResource>* a, const Node<RealResource>* b) {
        return b->id % 3 == (a->id + 1) % 3;
    };
    constexpr size_t kNodes = 12;
    const auto sorted_ids = [&](bool ascending) {
        Graph<RealResource> g;
        for (size_t k = 0; k < kNodes; ++k) {
            g.add_node(ascending ? k : kNodes - 1 - k);
        }
        g.sort_nodes(cyclic);
        std::vector<size_t> ids;
        for (const auto* node : g.get_sorted_nodes()) {
            ids.push_back(node->id);
        }
        return ids;
    };
    EXPECT_EQ(sorted_ids(true), sorted_ids(false));
}

// A clone lists the sources and sinks in the original's order, not in the node map's, which
// differs between standard libraries: a search starts from the sources in that order, so a search
// on the clone would otherwise differ from one on the original.
TEST(Graph, CloneKeepsTheOrderOfTheSourcesAndSinks) {
    Graph<RealResource> g;
    for (const size_t id : {7, 2, 9, 4, 0}) {
        g.add_node(id, /*source=*/true);
    }
    for (const size_t id : {1, 5, 3}) {
        g.add_node(id);
    }
    for (const size_t id : {8, 11, 6, 10}) {
        g.add_node(id, /*source=*/false, /*sink=*/true);
    }
    const auto clone = g.clone();
    EXPECT_EQ(clone->get_source_node_ids(), g.get_source_node_ids());
    EXPECT_EQ(clone->get_sink_node_ids(), g.get_sink_node_ids());
}

// ============================================================================
// A throwing solve leaves the caller's graph whole
// ============================================================================

namespace restore_arcs_test {

/// @brief An addition that throws mid-path once armed, standing in for any user exception.
class ThrowingAddition : public Clonable<ThrowingAddition, ExtensionFunction<RealResource>> {
    public:
        static inline bool armed = false;
        void extend(const RealResource& resource, const RealResource& extender_value,
                    RealResource* extended_resource) override {
            if (armed && resource.get_value() > 0.5) {
                throw std::runtime_error("user extension failed");
            }
            extended_resource->set_value(resource.get_value() + extender_value.get_value());
        }
};

/// @brief Two routes, 0-1-3 (cost 2) and 0-2-3 (cost 10), so an upper bound of 5 makes the
///        shortest-path preprocessor remove two arcs.
inline std::unique_ptr<ResourceGraph<RealResource>> two_routes() {
    auto graph = std::make_unique<ResourceGraph<RealResource>>();
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<ValueCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    graph->add_resource<RealResource>(
        std::make_unique<ThrowingAddition>(),
        std::make_unique<MinMaxFeasibilityFunction<RealResource>>(0.0, 100.0),
        std::make_unique<TrivialCostFunction<RealResource>>(),
        std::make_unique<ValueDominanceFunction<RealResource>>());
    for (size_t node_id = 0; node_id < 4; ++node_id) {
        graph->add_node(node_id, node_id == 0, node_id == 3);
    }
    graph->add_arc<RealResource, RealResource>({1.0, 1.0}, 0, 1, 1.0);
    graph->add_arc<RealResource, RealResource>({1.0, 1.0}, 1, 3, 1.0);
    // Lighter, so 0-2-3 is not dominated by 0-1-3.
    graph->add_arc<RealResource, RealResource>({5.0, 0.0}, 0, 2, 5.0);
    graph->add_arc<RealResource, RealResource>({5.0, 1.0}, 2, 3, 5.0);
    return graph;
}

}  // namespace restore_arcs_test

/// @brief A solve that throws restores the arcs preprocessing removed, so the next solve prices on
///        the whole graph.
///
/// Otherwise an exception out of a user function would delete them from the caller's graph for
/// good.
TEST(ResourceGraph, ArcsSurviveAnExceptionDuringASolve) {
    namespace rat = restore_arcs_test;
    auto graph = rat::two_routes();
    // A healthy first solve runs the one-off feasibility preprocessing, so the throw below comes
    // from the labelling, after the shortest-path preprocessor removed arcs.
    static_cast<void>(graph->solve<strategy::Simple>(AlgorithmBaseParams{}));
    ASSERT_EQ(graph->get_number_of_arcs(), 4U);

    rat::ThrowingAddition::armed = true;
    EXPECT_THROW(static_cast<void>(graph->solve<strategy::Simple>(AlgorithmBaseParams{}, 5.0)),
                 std::runtime_error);
    rat::ThrowingAddition::armed = false;
    EXPECT_EQ(graph->get_number_of_arcs(), 4U)
        << "the exception deleted arcs from the caller's graph";

    const auto fallback = graph->solve<strategy::Simple>(AlgorithmBaseParams{});
    EXPECT_EQ(fallback.solutions.size(), 2U);
}
