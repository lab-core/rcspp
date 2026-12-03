// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// The search direction as a parameter: which algorithm searches in which direction, and what
// create_algorithm and solve build from it.

#include <gtest/gtest.h>

#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"
#include "util/bidirectional_test_util.hpp"
#include "util/labelling.hpp"
#include "util/reverse_graph_oracle.hpp"

using namespace rcspp;  // NOLINT(google-build-using-namespace)

namespace search_direction_test {

using Composed = ResourceTypeComposition<RealResource>;
using List = LabelList<Composed>;
using Buckets = LabelBuckets<RealResource, RealResource, Composed>;
/// The internal bidirectional search on these graphs, with a clock of type @p Clock.
template <typename Clock>
using Bidir = detail::BidirectionalLabellingAlgorithm<Composed, List, Clock>;

/// @brief A user's container derived from LabelList that declares no with_direction of its own.
class InheritsListOnly : public LabelList<Composed> {
    public:
        [[nodiscard]] InheritsListOnly copy() const { return {}; }
};

constexpr double kTolerance = 1e-9;

/// @brief Two routes to the sink, with a capacity that rules the cheaper one out: -4 wins.
inline std::unique_ptr<ResourceGraph<RealResource>> graph() {
    return test_util::build_additive_graph(
        {.num_nodes = 4,
         .sources = {0},
         .sinks = {3},
         .arcs = {{.origin = 0, .destination = 1, .cost = -2.0, .load = 4.0},
                  {.origin = 1, .destination = 3, .cost = -4.0, .load = 4.0},
                  {.origin = 0, .destination = 2, .cost = -1.0, .load = 1.0},
                  {.origin = 2, .destination = 3, .cost = -3.0, .load = 1.0}},
         .capacity = 5.0},
        /*reversed=*/false);
}

/// @brief Params searching in @p direction, everything else default.
inline AlgorithmParams<List> params(SearchDirection direction) {
    AlgorithmParams<List> result;
    result.direction = direction;
    return result;
}

/// @brief Expects @p Strategy to refuse a search in @p direction, both when it is created and
///        when a graph is asked to solve with it.
template <typename Strategy>
void expect_refused(const char* name, SearchDirection direction) {
    auto g = graph();
    EXPECT_THROW((void)g->template create_algorithm<Strategy>(params(direction)),
                 std::invalid_argument)
        << name;
    EXPECT_THROW((void)g->template solve<Strategy>(params(direction)), std::invalid_argument)
        << name;
}

/// @brief Expects @p Strategy to search backward when its params say so: the class it builds says
///        so, and finds the forward optimum along the same path.
template <typename Strategy>
void expect_runs_backward(const char* name) {
    auto g = graph();
    const auto forward = g->template solve<Strategy>(AlgorithmBaseParams{});
    AlgorithmBaseParams base;
    base.direction = SearchDirection::Backward;
    const auto backward = g->template solve<Strategy>(base);

    ASSERT_FALSE(forward.solutions.empty()) << name;
    ASSERT_FALSE(backward.solutions.empty()) << name;
    EXPECT_NEAR(backward.solutions.front().cost, -4.0, kTolerance) << name;
    EXPECT_EQ(backward.solutions.front().path_arc_ids, forward.solutions.front().path_arc_ids)
        << name;
    EXPECT_EQ(g->template create_algorithm<Strategy>(params(SearchDirection::Backward))
                  ->supported_directions(),
              std::vector<SearchDirection>{SearchDirection::Backward})
        << name;
}

/// @brief Expects @p Strategy, searching backward, to take buckets and to refuse a container that
///        declares no with_direction of its own.
template <typename Strategy>
void expect_backward_containers(const char* name) {
    auto g = graph();
    AlgorithmParams<Buckets> buckets(Buckets(1, 0, 0));
    buckets.direction = SearchDirection::Backward;
    EXPECT_NO_THROW((void)(g->template create_algorithm<Strategy, Buckets>(buckets))) << name;

    AlgorithmParams<InheritsListOnly> own;
    own.direction = SearchDirection::Backward;
    EXPECT_THROW((void)(g->template create_algorithm<Strategy, InheritsListOnly>(own)),
                 std::invalid_argument)
        << name;
}

/// @brief Expects @p Strategy asked for a bidirectional search to build @p BidirectionalType, not
///        Simple's, and to find the forward optimum along the same path.
template <typename Strategy, typename BidirectionalType>
void expect_builds_bidirectional(const char* name) {
    auto g = graph();
    auto algorithm = g->template create_algorithm<Strategy>(params(SearchDirection::Bidirectional));
    EXPECT_NO_THROW((void)test_util::bidirectional_impl<BidirectionalType>(algorithm.get()))
        << name;
    EXPECT_THROW((void)test_util::bidirectional_impl<Bidir<RealResource>>(algorithm.get()),
                 std::logic_error)
        << name << " must not build Simple's first-in, first-out search";

    const auto forward = g->template solve<Strategy>(AlgorithmBaseParams{});
    AlgorithmBaseParams base;
    base.direction = SearchDirection::Bidirectional;
    const auto bidirectional = g->template solve<Strategy>(base);
    ASSERT_FALSE(bidirectional.solutions.empty()) << name;
    EXPECT_NEAR(bidirectional.solutions.front().cost, -4.0, kTolerance) << name;
    EXPECT_EQ(bidirectional.solutions.front().path_arc_ids, forward.solutions.front().path_arc_ids)
        << name;
}

}  // namespace search_direction_test

/// @brief Params search forward unless told otherwise, and an algorithm says what it supports.
TEST(SearchDirection, DefaultIsForward) {
    namespace sdt = search_direction_test;
    EXPECT_EQ(AlgorithmBaseParams{}.direction, SearchDirection::Forward);

    auto g = sdt::graph();
    auto forward = g->create_algorithm<strategy::Simple>(AlgorithmParams<sdt::List>{});
    EXPECT_EQ(forward->direction(), SearchDirection::Forward);
    EXPECT_EQ(forward->supported_directions(),
              std::vector<SearchDirection>{SearchDirection::Forward});

    auto backward = g->create_algorithm<strategy::Simple>(sdt::params(SearchDirection::Backward));
    EXPECT_EQ(backward->direction(), SearchDirection::Backward);
    EXPECT_EQ(backward->supported_directions(),
              std::vector<SearchDirection>{SearchDirection::Backward});
}

/// @brief Simple searches backward when its params say so, and finds the forward optimum along
///        complete paths.
TEST(SearchDirection, SimpleRunsBackward) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    const auto forward = g->solve<strategy::Simple>(AlgorithmBaseParams{});

    AlgorithmBaseParams base;
    base.direction = SearchDirection::Backward;
    const auto backward = g->solve<strategy::Simple>(base);

    ASSERT_FALSE(forward.solutions.empty());
    ASSERT_FALSE(backward.solutions.empty());
    EXPECT_NEAR(forward.solutions.front().cost, -4.0, sdt::kTolerance);
    EXPECT_NEAR(backward.solutions.front().cost, forward.solutions.front().cost, sdt::kTolerance);
    EXPECT_EQ(backward.solutions.front().path_arc_ids, forward.solutions.front().path_arc_ids);
    for (const auto& solution : backward.solutions) {
        ASSERT_GE(solution.path_node_ids.size(), 2U);
        EXPECT_TRUE(g->get_node(solution.path_node_ids.front())->source);
        EXPECT_TRUE(g->get_node(solution.path_node_ids.back())->sink);
    }
}

/// @brief A*, Pushing and Pulling search backward when their params say so, as Simple does.
TEST(SearchDirection, EveryLabellingStrategyRunsBackward) {
    namespace sdt = search_direction_test;
    sdt::expect_runs_backward<strategy::AStar>("A*");
    sdt::expect_runs_backward<strategy::Pushing>("Pushing");
    sdt::expect_runs_backward<strategy::Pulling>("Pulling");
}

/// @brief Greedy searches backward when its params say so, as the labelling searches do; with no
///        budget it finds the forward optimum along the same path.
TEST(SearchDirection, GreedyRunsBackward) {
    namespace sdt = search_direction_test;
    sdt::expect_runs_backward<strategy::Greedy>("Greedy");
}

/// @brief Greedy and the tabu searches do not search bidirectionally, and say so when they are
///        created.
TEST(SearchDirection, TheHeuristicsRefuseBidirectional) {
    namespace sdt = search_direction_test;
    sdt::expect_refused<strategy::Greedy>("Greedy", SearchDirection::Bidirectional);
    sdt::expect_refused<strategy::Tabu>("Tabu", SearchDirection::Bidirectional);
    sdt::expect_refused<strategy::ImprovingTabu>("ImprovingTabu", SearchDirection::Bidirectional);
}

/// @brief Simple searches bidirectionally when its params say so, and finds the forward optimum
///        along complete paths.
TEST(SearchDirection, SimpleRunsBidirectionally) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    const auto forward = g->solve<strategy::Simple>(AlgorithmBaseParams{});

    AlgorithmBaseParams base;
    base.direction = SearchDirection::Bidirectional;
    const auto bidirectional = g->solve<strategy::Simple>(base);

    ASSERT_FALSE(forward.solutions.empty());
    ASSERT_FALSE(bidirectional.solutions.empty());
    EXPECT_NEAR(bidirectional.solutions.front().cost,
                forward.solutions.front().cost,
                sdt::kTolerance);
    EXPECT_EQ(bidirectional.solutions.front().path_arc_ids, forward.solutions.front().path_arc_ids);
    for (const auto& solution : bidirectional.solutions) {
        ASSERT_GE(solution.path_node_ids.size(), 2U);
        EXPECT_TRUE(g->get_node(solution.path_node_ids.front())->source);
        EXPECT_TRUE(g->get_node(solution.path_node_ids.back())->sink);
    }
}

/// @brief A backward search keeps the caller's container, turned backward: buckets can be, and a
///        container that declares no with_direction of its own is refused.
TEST(SearchDirection, BackwardNeedsAContainerThatTurnsBackward) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    AlgorithmParams<sdt::Buckets> params(sdt::Buckets(1, 0, 0));
    params.direction = SearchDirection::Backward;
    EXPECT_NO_THROW((void)(g->create_algorithm<strategy::Simple, sdt::Buckets>(params)));

    params.direction = SearchDirection::Forward;
    EXPECT_NO_THROW((void)(g->create_algorithm<strategy::Simple, sdt::Buckets>(params)));

    AlgorithmParams<sdt::InheritsListOnly> own;
    own.direction = SearchDirection::Backward;
    EXPECT_THROW((void)(g->create_algorithm<strategy::Simple, sdt::InheritsListOnly>(own)),
                 std::invalid_argument);
    own.direction = SearchDirection::Forward;
    EXPECT_NO_THROW((void)(g->create_algorithm<strategy::Simple, sdt::InheritsListOnly>(own)));

    sdt::expect_backward_containers<strategy::AStar>("A*");
    sdt::expect_backward_containers<strategy::Pushing>("Pushing");
    sdt::expect_backward_containers<strategy::Pulling>("Pulling");
}

/// @brief A refusal names the class refused: the algorithm that does not search in a direction, or
///        the container that cannot turn backward.
TEST(SearchDirection, RefusalsNameTheClass) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    const auto message = [](auto&& action) -> std::string {
        try {
            action();
        } catch (const std::invalid_argument& error) {
            return error.what();
        }
        return "";
    };

    const std::string greedy = message([&] {
        (void)g->create_algorithm<strategy::Greedy>(sdt::params(SearchDirection::Bidirectional));
    });
    EXPECT_NE(greedy.find("Greedy cannot search bidirectional"), std::string::npos) << greedy;

    test_util::Labelling<strategy::Pushing, sdt::Composed, sdt::List> pushing(
        &g->get_resource_factory(),
        sdt::params(SearchDirection::Backward));
    const std::string constructed =
        message([&] { (void)pushing.solve(g.get(), std::numeric_limits<double>::infinity()); });
    EXPECT_NE(constructed.find("does not support the backward direction"), std::string::npos)
        << constructed;

    for (const auto direction : {SearchDirection::Backward, SearchDirection::Bidirectional}) {
        AlgorithmParams<sdt::InheritsListOnly> own;
        own.direction = direction;
        const std::string container = message(
            [&] { (void)g->create_algorithm<strategy::Simple, sdt::InheritsListOnly>(own); });
        EXPECT_NE(container.find("InheritsListOnly cannot compare backward"), std::string::npos)
            << container;
    }
}

/// @brief An algorithm built without create_algorithm still refuses a direction it does not
///        support, when it solves.
TEST(SearchDirection, AConstructedAlgorithmChecksItsDirection) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    test_util::Labelling<strategy::Pushing, sdt::Composed, sdt::List> pushing(
        &g->get_resource_factory(),
        sdt::params(SearchDirection::Backward));
    EXPECT_THROW((void)g->solve(&pushing), std::invalid_argument);
    EXPECT_THROW((void)pushing.solve(g.get(), std::numeric_limits<double>::infinity()),
                 std::invalid_argument);
}

/// @brief create_algorithm returns the base class, for a labelling strategy and for a heuristic
///        alike; diversification builds its inner strategy from its own params.
TEST(SearchDirection, CreateAlgorithmReturnsTheBaseClass) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    auto greedy = g->create_algorithm<strategy::Greedy>(AlgorithmParams<sdt::List>{});
    static_assert(
        std::is_same_v<decltype(greedy), std::unique_ptr<Algorithm<sdt::Composed, sdt::List>>>);

    AlgorithmParams<sdt::List> params;
    params.max_iterations = 2;
    auto outer = g->create_algorithm<strategy::Diversification<strategy::Simple>>(params);
    static_assert(
        std::is_same_v<decltype(outer), std::unique_ptr<Algorithm<sdt::Composed, sdt::List>>>);
    EXPECT_EQ(outer->direction(), SearchDirection::Forward);
    EXPECT_FALSE(g->solve(outer.get()).solutions.empty());
}

// ============================================================================
// Which class a bidirectional search is
// ============================================================================

/// @brief Simple asked for a bidirectional search builds the internal bidirectional class, which
///        says so.
TEST(BidirectionalSelection, SimpleBuildsTheBidirectionalSearch) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    auto algorithm =
        g->create_algorithm<strategy::Simple>(sdt::params(SearchDirection::Bidirectional));
    EXPECT_NO_THROW((void)test_util::bidirectional_impl<sdt::Bidir<RealResource>>(algorithm.get()));
    EXPECT_EQ(algorithm->direction(), SearchDirection::Bidirectional);
    EXPECT_EQ(algorithm->supported_directions(),
              std::vector<SearchDirection>{SearchDirection::Bidirectional});
}

/// @brief A* asked for a bidirectional search builds the bidirectional class with a best-first
///        schedule on both sides, and finds the forward optimum along the same path.
TEST(BidirectionalSelection, AStarBuildsABestFirstBidirectionalSearch) {
    namespace sdt = search_direction_test;
    using BestFirst = detail::SearchParts<parts::BestFirstSchedule<sdt::Composed>>;
    using AStarBidir = detail::BidirectionalLabellingAlgorithm<sdt::Composed,
                                                               sdt::List,
                                                               RealResource,
                                                               BestFirst,
                                                               BestFirst>;
    sdt::expect_builds_bidirectional<strategy::AStar, AStarBidir>("A*");
}

/// @brief Pushing asked for a bidirectional search builds the bidirectional class with a sweep on
///        each side, ascending forward and descending backward, and finds the forward optimum
///        along the same path.
TEST(BidirectionalSelection, PushingBuildsASweepingBidirectionalSearch) {
    namespace sdt = search_direction_test;
    using PushingBidir = detail::BidirectionalLabellingAlgorithm<
        sdt::Composed,
        sdt::List,
        RealResource,
        detail::SearchParts<parts::SweepSchedule<sdt::Composed, ForwardDirection>>,
        detail::SearchParts<parts::SweepSchedule<sdt::Composed, BackwardDirection>>>;
    sdt::expect_builds_bidirectional<strategy::Pushing, PushingBidir>("Pushing");
}

/// @brief Pulling asked for a bidirectional search builds the bidirectional class that visits one
///        node at a time on each side, ascending forward and descending backward, and finds the
///        forward optimum along the same path.
TEST(BidirectionalSelection, PullingBuildsAPullingBidirectionalSearch) {
    namespace sdt = search_direction_test;
    using PullingBidir = detail::BidirectionalLabellingAlgorithm<
        sdt::Composed,
        sdt::List,
        RealResource,
        detail::SearchParts<parts::PullSchedule<sdt::Composed, ForwardDirection>>,
        detail::SearchParts<parts::PullSchedule<sdt::Composed, BackwardDirection>>>;
    sdt::expect_builds_bidirectional<strategy::Pulling, PullingBidir>("Pulling");
}

/// @brief The clock's type, named after the cost's, selects its own instantiation; left out, it
///        is the cost's.
TEST(BidirectionalSelection, AnIntClockSelectsTheIntInstantiation) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    auto algorithm = g->create_algorithm<strategy::Simple, sdt::List, RealResource, IntResource>(
        sdt::params(SearchDirection::Bidirectional));
    EXPECT_NO_THROW((void)test_util::bidirectional_impl<sdt::Bidir<IntResource>>(algorithm.get()));
    EXPECT_THROW((void)test_util::bidirectional_impl<sdt::Bidir<RealResource>>(algorithm.get()),
                 std::logic_error);
}

/// @brief Greedy and Tabu do not search bidirectionally.
TEST(BidirectionalSelection, GreedyAndTabuRefuseBidirectional) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    EXPECT_THROW(
        (void)g->create_algorithm<strategy::Greedy>(sdt::params(SearchDirection::Bidirectional)),
        std::invalid_argument);
    EXPECT_THROW(
        (void)g->create_algorithm<strategy::Tabu>(sdt::params(SearchDirection::Bidirectional)),
        std::invalid_argument);
}

/// @brief A bidirectional search runs one phase, and says so when asked for more.
TEST(BidirectionalSelection, MorePhasesAreWarnedAbout) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    auto params = sdt::params(SearchDirection::Bidirectional);
    params.max_phases = 2;
    ::testing::internal::CaptureStdout();
    auto algorithm = g->create_algorithm<strategy::Simple>(params);
    const std::string output = ::testing::internal::GetCapturedStdout();
    EXPECT_NE(output.find("max_phases > 1 has no effect on a bidirectional search"),
              std::string::npos)
        << output;
}

/// @brief More phases change nothing on a bidirectional search, even when @c max_iterations ends
///        the first with labels waiting: no second phase restarts the count or runs the join
///        again.
TEST(BidirectionalSelection, MorePhasesChangeNothing) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    auto one_phase = sdt::params(SearchDirection::Bidirectional);
    one_phase.max_iterations = 2;
    auto three_phases = one_phase;
    three_phases.max_phases = 3;

    ::testing::internal::CaptureStdout();  // the max_phases warning
    auto with_one = g->create_algorithm<strategy::Simple>(one_phase);
    auto with_three = g->create_algorithm<strategy::Simple>(three_phases);
    (void)::testing::internal::GetCapturedStdout();
    const auto one = g->solve(with_one.get());
    const auto three = g->solve(with_three.get());

    ASSERT_EQ(one.status, AlgorithmStatus::Truncated) << "the test needs labels left waiting";
    EXPECT_EQ(three.status, one.status);
    EXPECT_EQ(with_three->get_number_of_extended_labels(),
              with_one->get_number_of_extended_labels());
    EXPECT_EQ(three.solutions.size(), one.solutions.size());
}

/// @brief The backward half keeps its labels in the caller's container, turned backward: buckets
///        can be, and a container that declares no with_direction of its own is refused.
TEST(BidirectionalSelection, TheBackwardHalfNeedsAContainerThatTurnsBackward) {
    namespace sdt = search_direction_test;
    auto g = sdt::graph();
    AlgorithmParams<sdt::Buckets> buckets(sdt::Buckets(1, 0, 0));
    buckets.direction = SearchDirection::Bidirectional;
    EXPECT_NO_THROW((void)(g->create_algorithm<strategy::Simple, sdt::Buckets>(buckets)));

    AlgorithmParams<sdt::InheritsListOnly> own;
    own.direction = SearchDirection::Bidirectional;
    EXPECT_THROW((void)(g->create_algorithm<strategy::Simple, sdt::InheritsListOnly>(own)),
                 std::invalid_argument);
}
