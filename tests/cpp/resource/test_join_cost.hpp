// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// L9: a cost the join completes (CostKind::Joined, CostFunction::join_cost): a toy total priced by
// its square, and machines with penalties read backward. Needs test_finite_state.hpp and
// test_finite_state_reversal.hpp.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

namespace join_cost_test {

using rcspp::FiniteStateMachine;
using rcspp::FiniteStateResource;
using rcspp::IntResource;
using rcspp::RealResource;
inline constexpr double kInfinity = std::numeric_limits<double>::infinity();

/// @brief A total priced by its square: each half pays its own square, and the join `2 a b`, so
///        that a path pays `(a + b)^2`. A convex price of a total, as a soft maximum's.
class SquareCostFunction
    : public rcspp::Clonable<SquareCostFunction, rcspp::CostFunction<IntResource>> {
    public:
        [[nodiscard]] auto get_cost(const IntResource& resource) const -> double override {
            const auto value = static_cast<double>(resource.get_value());
            return value * value;
        }
        [[nodiscard]] auto cost_kind() const -> rcspp::CostKind override {
            return rcspp::CostKind::Joined;
        }
        [[nodiscard]] auto join_cost(const IntResource& forward, const IntResource& backward) const
            -> double override {
            return 2.0 * static_cast<double>(forward.get_value()) *
                   static_cast<double>(backward.get_value());
        }
};

/// @brief A random graph: arcs from lower to higher node ids (node 0 the source, the last node the
///        sink), a cost and a load in [0, 3] per arc.
struct LoadInstance {
        size_t nodes = 7;
        struct Arc {
                size_t origin;
                size_t destination;
                double cost;
                int load;
        };
        std::vector<Arc> arcs;
};

inline LoadInstance random_load_instance(std::mt19937& rng) {
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<int> cost(-12, 6);
    std::uniform_int_distribution<int> load(0, 3);
    LoadInstance instance;
    for (size_t origin = 0; origin + 1 < instance.nodes; ++origin) {
        for (size_t destination = origin + 1; destination < instance.nodes; ++destination) {
            if (destination == origin + 1 || percent(rng) < 45) {
                instance.arcs.push_back({origin, destination, double(cost(rng)), load(rng)});
            }
        }
    }
    return instance;
}

/// @brief The cheapest path's cost, plus the square of its total load when @p squared.
inline double brute_force_load(const LoadInstance& instance, bool squared) {
    double best = kInfinity;
    auto visit = [&](auto&& self, size_t node, double cost, int load) -> void {
        if (node + 1 == instance.nodes) {
            best = std::min(best, cost + (squared ? double(load) * double(load) : 0.0));
            return;
        }
        for (const auto& arc : instance.arcs) {
            if (arc.origin == node) {
                self(self, arc.destination, cost + arc.cost, load + arc.load);
            }
        }
    };
    visit(visit, 0, 0.0, 0);
    return best;
}

using LoadGraph = rcspp::ResourceGraph<RealResource, IntResource>;

inline std::unique_ptr<LoadGraph> make_component_wise_load_graph() {
    return std::make_unique<LoadGraph>(
        std::make_unique<rcspp::CompositionExtensionFunction<RealResource, IntResource>>(),
        std::make_unique<rcspp::CompositionFeasibilityFunction<RealResource, IntResource>>(),
        std::make_unique<rcspp::CompositionCostFunction<RealResource, IntResource>>(),
        std::make_unique<rcspp::CompositionDominanceFunction<RealResource, IntResource>>());
}

/// @brief Registers the cost, a clock (the node index, the half-way clock) and the squared total,
///        then @p instance's nodes and arcs.
template <typename GraphType>
void build_load(GraphType& graph, const LoadInstance& instance) {
    std::map<size_t, std::pair<double, double>> windows;
    for (size_t node = 0; node < instance.nodes; ++node) {
        windows[node] = {0.0, double(instance.nodes)};
    }
    rcspp::presets::add_cost_resource<RealResource>(graph);
    rcspp::presets::add_window_resource<RealResource>(graph, windows);
    graph.template add_resource<IntResource>(
        std::make_unique<rcspp::AdditionExtensionFunction<IntResource>>(),
        std::make_unique<rcspp::TrivialFeasibilityFunction<IntResource>>(),
        std::make_unique<SquareCostFunction>(),
        std::make_unique<rcspp::ValueDominanceFunction<IntResource>>());
    for (size_t node = 0; node < instance.nodes; ++node) {
        graph.add_node(node, node == 0, node + 1 == instance.nodes);
    }
    for (const auto& arc : instance.arcs) {
        graph.template add_arc<RealResource, RealResource, IntResource>(
            std::make_tuple(std::make_tuple(arc.cost),
                            std::make_tuple(double(arc.destination - arc.origin)),
                            std::make_tuple(arc.load)),
            arc.origin,
            arc.destination,
            arc.cost);
    }
}

/// @brief The search runs the solve tests compare: forward, backward, and bidirectional with the
///        clock (component 1) halved early, midway and late.
inline auto runs() -> std::vector<std::pair<std::string, rcspp::AlgorithmBaseParams>> {
    namespace fsr = finite_state_reversal_test;
    return {{"forward", fsr::params(rcspp::SearchDirection::Forward, 0.0)},
            {"backward", fsr::params(rcspp::SearchDirection::Backward, 0.0)},
            {"bidirectional 0.5", fsr::params(rcspp::SearchDirection::Bidirectional, 0.5)},
            {"bidirectional 3", fsr::params(rcspp::SearchDirection::Bidirectional, 3.0)},
            {"bidirectional 5.5", fsr::params(rcspp::SearchDirection::Bidirectional, 5.5)}};
}

/// @brief Solves @p graph by every run of @ref runs, with Simple and Pulling, and expects
///        @p expected.
template <typename GraphType>
void expect_every_run(GraphType& graph, double expected, bool preprocess,
                      const std::string& where) {
    namespace fst = finite_state_test;
    for (const auto& [name, run] : runs()) {
        const double simple =
            fst::best_of(graph.template solve<rcspp::strategy::Simple>(run, kInfinity, preprocess));
        const double pulling = fst::best_of(
            graph.template solve<rcspp::strategy::Pulling>(run, kInfinity, preprocess));
        for (const double found : {simple, pulling}) {
            if (std::isinf(expected)) {
                EXPECT_TRUE(std::isinf(found)) << where << ", " << name;
            } else {
                EXPECT_NEAR(found, expected, 1e-9) << where << ", " << name;
            }
        }
    }
}

/// @brief What @p word costs from @p state, stepping @p machine by hand; infinity if it dies.
inline auto cost_from(const FiniteStateMachine& machine, int state, const std::vector<int>& word)
    -> double {
    double cost = 0.0;
    for (const int letter : word) {
        const auto move = machine.step(letter, state);
        if (move.next == FiniteStateMachine::kDead) {
            return kInfinity;
        }
        cost += move.penalty;
        state = move.next;
    }
    return cost;
}

/// @brief Soft machines from the builders: runs, period counts and a forbidden sequence, each with
///        a soft side.
inline auto builder_machines() -> std::vector<FiniteStateMachine> {
    using rcspp::Penalty;
    std::vector<FiniteStateMachine> machines;
    machines.push_back(rcspp::make_bounded_runs({.lower = 2,
                                                 .below = rcspp::LinearPenalty<int>::make(3.0),
                                                 .upper = 3,
                                                 .above = rcspp::LinearPenalty<int>::make(2.0)})
                           .machine);
    machines.push_back(rcspp::make_period_count({.lower = 1,
                                                 .below = rcspp::LinearPenalty<int>::make(4.0),
                                                 .upper = 2,
                                                 .above = rcspp::LinearPenalty<int>::make(1.0)})
                           .machine);
    machines.push_back(rcspp::make_period_runs({.lower = 2,
                                                .below = rcspp::LinearPenalty<int>::make(2.0),
                                                .upper = 2,
                                                .above = rcspp::LinearPenalty<int>::make(5.0)})
                           .machine);
    machines.push_back(
        rcspp::make_forbidden_sequence({{0}, {1, 2}, {0}}, 3, rcspp::LinearPenalty<int>::make(3.0))
            .machine);
    return machines;
}

/// @brief A random machine with penalties whose backward states are few enough, drawn until one
///        is; @c std::nullopt after 20 draws.
inline auto random_readable_soft_machine(std::mt19937& rng, int n_states, int n_letters)
    -> std::optional<FiniteStateMachine> {
    namespace fst = finite_state_test;
    for (int draw = 0; draw < 20; ++draw) {
        auto machine = fst::random_machine(rng, n_states, n_letters, 25, true);
        try {
            static_cast<void>(rcspp::FiniteStateReversal(machine, 4096));
            return machine;
        } catch (const std::length_error&) {
        }
    }
    return std::nullopt;
}

/// @brief Two states that both read letter 0 forever, one at 1 per letter, the other at 0: what
///        they owe drifts apart, so the machine has infinitely many backward states.
inline auto drifting_machine() -> FiniteStateMachine {
    FiniteStateMachine machine(2);
    machine.add_letter({{0, 1.0}, {1, 0.0}});
    return machine;
}

}  // namespace join_cost_test

/// @brief A total priced by its square, through the join: on random graphs, against every path,
///        forward, backward and bidirectional; component-wise and through the total cost, where the
///        join adds `2 a b`; and on rcspp's default graph, whose cost reads the objective only, so
///        the join adds nothing and the square is ignored, as the labels ignore it.
TEST(JoinCost, TheJoinAddsWhatAPairOwes) {
    namespace jct = join_cost_test;
    std::mt19937 rng(41);
    size_t differs = 0;
    for (int trial = 0; trial < 30; ++trial) {
        const auto instance = jct::random_load_instance(rng);
        const double squared = jct::brute_force_load(instance, true);
        const double objective_only = jct::brute_force_load(instance, false);
        differs += squared != objective_only ? 1 : 0;
        for (const bool preprocess : {false, true}) {
            const std::string where =
                "trial " + std::to_string(trial) + ", preprocess " + std::to_string(preprocess);
            {
                auto graph = jct::make_component_wise_load_graph();
                jct::build_load(*graph, instance);
                ASSERT_TRUE(graph->check_model(rcspp::SearchDirection::Bidirectional).ok());
                jct::expect_every_run(*graph, squared, preprocess, where + ", component-wise");
            }
            {
                auto graph = rcspp::make_total_cost_graph<jct::RealResource, jct::IntResource>();
                jct::build_load(*graph, instance);
                jct::expect_every_run(*graph, squared, preprocess, where + ", total cost");
            }
            {
                jct::LoadGraph graph;
                jct::build_load(graph, instance);
                jct::expect_every_run(graph, objective_only, preprocess, where + ", objective");
            }
        }
    }
    EXPECT_GE(differs, 20U);
}

/// @brief A cost the join completes passes the backward and bidirectional checks, but gives no
///        completion bound; the defaults add nothing.
TEST(JoinCost, AJoinedCostIsJoinableNotAdditive) {
    namespace jct = join_cost_test;
    std::mt19937 rng(7);
    const auto instance = jct::random_load_instance(rng);
    auto graph = jct::make_component_wise_load_graph();
    jct::build_load(*graph, instance);
    EXPECT_TRUE(graph->check_model(rcspp::SearchDirection::Backward).ok());
    EXPECT_TRUE(graph->check_model(rcspp::SearchDirection::Bidirectional).ok());
    const auto& resource = *graph->get_node(0)->resource;
    EXPECT_FALSE(resource.is_cost_additive());
    EXPECT_TRUE(resource.is_cost_joinable());
    rcspp::AlgorithmBaseParams params;
    params.prune_by_threshold = true;
    EXPECT_THROW(static_cast<void>(graph->solve<rcspp::strategy::Simple>(params, 100.0, true)),
                 std::invalid_argument);

    // A value cost and a zero cost join at no cost, whatever their values.
    rcspp::ValueCostFunction<jct::RealResource> value_cost;
    EXPECT_DOUBLE_EQ(value_cost.join_cost(jct::RealResource(3.0), jct::RealResource(4.0)), 0.0);
    jct::SquareCostFunction square;
    EXPECT_DOUBLE_EQ(square.join_cost(jct::IntResource(3), jct::IntResource(4)), 24.0);
}

/// @brief On random machines with penalties (those whose backward states are few enough) and the
///        builders' soft machines, over every word of at most 5 letters (4 over 4 letters or more):
///        what the word costs from a
///        state is what its backward label paid plus what the state owes; a state owes infinity
///        iff the machine dies; the backward state is dead iff every state dies; and one backward
///        state includes another iff it owes no more from any state.
TEST(FiniteStateReversal, OwesWhatEveryWordCosts) {
    namespace fsr = finite_state_reversal_test;
    namespace jct = join_cost_test;
    std::mt19937 rng(43);
    std::vector<FiniteStateMachine> machines = jct::builder_machines();
    size_t random = 0;
    for (int trial = 0; trial < 20; ++trial) {
        if (auto machine = jct::random_readable_soft_machine(rng, 2 + (trial % 3), 2)) {
            machines.push_back(std::move(*machine));
            ++random;
        }
    }
    EXPECT_GE(random, 10U);
    size_t owing = 0;
    size_t strict = 0;
    for (size_t index = 0; index < machines.size(); ++index) {
        const auto& machine = machines[index];
        const rcspp::FiniteStateReversal reversal(machine);
        const int n_states = machine.n_states();
        std::vector<std::pair<int, std::vector<double>>> seen;
        // Words of 4 letters at most over 4 letters or more, to keep the pairs below few enough.
        const int max_length = machine.n_letters() > 3 ? 4 : 5;
        for (const auto& word : fsr::every_word(machine.n_letters(), max_length)) {
            int back = rcspp::FiniteStateReversal::start_state();
            double paid = 0.0;
            for (auto letter = word.rbegin(); letter != word.rend(); ++letter) {
                const auto move = reversal.move_back(*letter, back);
                EXPECT_GE(move.penalty, 0.0);
                back = move.next;
                paid += move.penalty;
            }
            std::vector<double> owes;
            double least = jct::kInfinity;
            for (int state = 0; state < n_states; ++state) {
                const double cost = jct::cost_from(machine, state, word);
                least = std::min(least, cost);
                owes.push_back(cost);
                if (std::isinf(cost)) {
                    EXPECT_FALSE(reversal.contains(back, state)) << "machine " << index;
                } else {
                    EXPECT_NEAR(paid + reversal.owed(back, state), cost, 1e-9)
                        << "machine " << index;
                    owing += reversal.owed(back, state) > 0.0 ? 1 : 0;
                }
            }
            EXPECT_EQ(back == FiniteStateMachine::kDead, std::isinf(least)) << "machine " << index;
            if (!std::isinf(least)) {
                EXPECT_NEAR(paid, least, 1e-9) << "machine " << index;
                for (double& amount : owes) {
                    amount -= least;
                }
            }
            seen.emplace_back(back, std::move(owes));
        }
        for (const auto& [lhs, lhs_owes] : seen) {
            for (const auto& [rhs, rhs_owes] : seen) {
                bool expected = true;
                for (int state = 0; state < n_states; ++state) {
                    expected = expected && lhs_owes[state] <= rhs_owes[state];
                }
                EXPECT_EQ(reversal.includes(lhs, rhs), expected) << "machine " << index;
                strict += expected && lhs_owes != rhs_owes ? 1 : 0;
            }
        }
    }
    EXPECT_GT(owing, 0U);
    EXPECT_GT(strict, 0U);
}

/// @brief A machine whose states' costs drift apart has infinitely many backward states: refused
///        past the cap, by the reversal and by the shortcut given sources.
TEST(FiniteStateReversal, RefusesCostsThatDriftApart) {
    namespace jct = join_cost_test;
    EXPECT_THROW((rcspp::FiniteStateReversal{jct::drifting_machine(), 100}), std::length_error);
    auto total = rcspp::make_total_cost_graph<jct::RealResource, jct::FiniteStateResource>();
    auto& graph = *total;
    EXPECT_THROW(
        rcspp::add_finite_state_resource(graph,
                                         rcspp::share_finite_state_machine(jct::drifting_machine()),
                                         {.sources = {0}}),
        std::length_error);
    EXPECT_NO_THROW(rcspp::add_finite_state_resource(
        graph,
        rcspp::share_finite_state_machine(jct::drifting_machine())));  // forward only
}

/// @brief The functions of a machine with penalties read backward: the backward step pays the
///        least the rest costs, the cost function declares the join and charges what the forward
///        state owes.
TEST(FiniteStateCost, TheJoinChargesWhatTheForwardStateOwes) {
    // Letter 0 moves both states to 0, at 5 from state 0 and 0 from state 1.
    FiniteStateMachine machine(2);
    machine.add_letter({{0, 5.0}, {0, 0.0}});
    const auto shared = rcspp::share_finite_state_machine(machine);
    const auto reversal = rcspp::make_finite_state_reversal(machine);
    EXPECT_THROW(rcspp::FiniteStateCostFunction(nullptr), std::invalid_argument);
    rcspp::FiniteStateCostFunction cost(reversal);
    EXPECT_EQ(cost.cost_kind(), rcspp::CostKind::Joined);
    EXPECT_DOUBLE_EQ(cost.get_cost(FiniteStateResource(1, 7.0)), 7.0);

    rcspp::FiniteStateExtensionFunction extension(shared, reversal);
    FiniteStateResource start(3, 2.0);
    extension.start_back(&start);
    EXPECT_DOUBLE_EQ(start.penalty(), 0.0);
    FiniteStateResource once(0);
    extension.extend_back(start, FiniteStateResource(0), &once);  // owes {5, 0}: pays 0
    EXPECT_DOUBLE_EQ(once.penalty(), 0.0);
    EXPECT_DOUBLE_EQ(cost.join_cost(FiniteStateResource(0), once), 5.0);
    EXPECT_DOUBLE_EQ(cost.join_cost(FiniteStateResource(1), once), 0.0);
    FiniteStateResource twice(0);
    extension.extend_back(once, FiniteStateResource(0), &twice);  // owes {10, 5}: pays 5
    EXPECT_DOUBLE_EQ(twice.penalty(), 5.0);
    EXPECT_DOUBLE_EQ(cost.join_cost(FiniteStateResource(0), twice), 5.0);
    EXPECT_TRUE(std::isinf(cost.join_cost(FiniteStateResource(FiniteStateMachine::kDead), twice)));
}

/// @brief Machines with penalties read backward with the graph's source, on random graphs, against
///        every path: the builders' soft machines and random ones; forward, backward and
///        bidirectional; the same-state and the corrected dominance; Simple and Pulling;
///        preprocessing on and off; component-wise and through the total cost.
TEST(FiniteStateBackward, SoftSolvesMatchBruteForce) {
    namespace fsr = finite_state_reversal_test;
    namespace fst = finite_state_test;
    namespace jct = join_cost_test;
    std::mt19937 rng(47);
    std::vector<FiniteStateMachine> machines = jct::builder_machines();
    while (machines.size() < 24) {
        if (auto machine = jct::random_readable_soft_machine(rng, 3, 3)) {
            machines.push_back(std::move(*machine));
        }
    }
    size_t feasible = 0;
    for (size_t index = 0; index < machines.size(); ++index) {
        const auto& machine = machines[index];
        const auto instance = fst::random_instance(rng, machine.n_letters());
        const double expected = fst::brute_force(instance, machine);
        feasible += std::isinf(expected) ? 0 : 1;
        for (const bool corrected : {false, true}) {
            const rcspp::FiniteStateOptions options{.corrected_dominance = corrected,
                                                    .sources = {0}};
            for (const bool preprocess : {false, true}) {
                const std::string where = "machine " + std::to_string(index) +
                                          (corrected ? ", corrected" : ", same state") +
                                          ", preprocess " + std::to_string(preprocess);
                {
                    auto graph = fsr::make_component_wise_graph();
                    fsr::build(*graph, instance, machine, options);
                    const auto report = graph->check_model(rcspp::SearchDirection::Bidirectional);
                    ASSERT_TRUE(report.ok())
                        << where << ": " << (report.ok() ? "" : report.problems.front());
                    jct::expect_every_run(*graph, expected, preprocess, where + ", component-wise");
                }
                {
                    auto graph =
                        rcspp::make_total_cost_graph<jct::RealResource, jct::FiniteStateResource>();
                    fsr::build(*graph, instance, machine, options);
                    jct::expect_every_run(*graph, expected, preprocess, where + ", total cost");
                }
            }
        }
    }
    EXPECT_GE(feasible, 16U);
}

/// @brief A backward label at the source pays what state 0 owes, there and in the incumbent.
///
/// Letter 1 costs 20 from state 0 and nothing from state 1 (which no path reaches), so a backward
/// label that reads it pays 0 and owes 20 from state 0. The direct arc 0 -> 3 costs -10 with
/// letter 1: 10 in all. The path 0 -> 1 -> 2 -> 3 costs 0 with letter 0, which costs nothing. A
/// backward search takes the direct arc's label at the source first: priced at -10 without the
/// source's join, it would lower the incumbent below the best path's 0 and prune it.
TEST(FiniteStateBackward, ABackwardPathAtTheSourcePaysWhatState0Owes) {
    namespace fsr = finite_state_reversal_test;
    namespace fst = finite_state_test;
    FiniteStateMachine machine(2);
    machine.add_letter({{0, 0.0}, {0, 0.0}});
    machine.add_letter({{0, 20.0}, {0, 0.0}});
    for (const bool with_long_path : {false, true}) {
        fst::Instance instance;
        instance.nodes = 4;
        instance.arcs = {{0, 3, -10.0, {1}}};
        if (with_long_path) {
            instance.arcs.push_back({0, 1, 0.0, {0}});
            instance.arcs.push_back({1, 2, 0.0, {0}});
            instance.arcs.push_back({2, 3, 0.0, {0}});
        }
        for (const auto direction :
             {rcspp::SearchDirection::Backward, rcspp::SearchDirection::Bidirectional}) {
            for (const double half : {0.5, 1.5, 2.5}) {
                auto graph = fsr::make_component_wise_graph();
                fsr::build(*graph, instance, machine, {.sources = {0}});
                auto params = fsr::params(direction, half);
                params.prune_by_incumbent = true;
                params.max_solutions = 10;
                const auto result =
                    graph->template solve<rcspp::strategy::Simple>(params, fst::kInfinity, false);
                EXPECT_NEAR(fst::best_of(result), with_long_path ? 0.0 : 10.0, 1e-9)
                    << "half " << half;
                for (const auto& solution : result.solutions) {
                    // The direct arc is priced with what state 0 owes.
                    if (solution.path_arc_ids.size() == 1) {
                        EXPECT_NEAR(solution.cost, 10.0, 1e-9) << "half " << half;
                    }
                }
            }
        }
    }
}
