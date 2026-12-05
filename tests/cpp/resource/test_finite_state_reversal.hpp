// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// L8: a hard machine read backward (FiniteStateReversal, DirectionalResourceKind::Automaton), and
// backward and bidirectional solves of it. Needs test_finite_state.hpp.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

namespace finite_state_reversal_test {

using rcspp::FiniteStateMachine;
using rcspp::FiniteStateResource;
using rcspp::RealResource;
inline constexpr int kDead = FiniteStateMachine::kDead;

/// @brief Whether @p machine reads @p word from @p state without dying, stepping it by hand.
inline auto reads(const FiniteStateMachine& machine, int state, const std::vector<int>& word)
    -> bool {
    for (const int letter : word) {
        state = machine.step(letter, state).next;
        if (state == kDead) {
            return false;
        }
    }
    return true;
}

/// @brief The backward state of @p word: from the start, its letters read from the last.
inline auto back_state_of(const rcspp::FiniteStateReversal& reversal, const std::vector<int>& word)
    -> int {
    int back = rcspp::FiniteStateReversal::start_state();
    for (auto letter = word.rbegin(); letter != word.rend(); ++letter) {
        back = reversal.step_back(*letter, back);
    }
    return back;
}

/// @brief Every word of at most @p max_length letters over @p n_letters letters.
inline auto every_word(int n_letters, int max_length) -> std::vector<std::vector<int>> {
    std::vector<std::vector<int>> words{{}};
    for (size_t begin = 0; begin < words.size(); ++begin) {
        if (std::cmp_less(words[begin].size(), max_length)) {
            for (int letter = 0; letter < n_letters; ++letter) {
                auto longer = words[begin];
                longer.push_back(letter);
                words.push_back(std::move(longer));
            }
        }
    }
    return words;
}

}  // namespace finite_state_reversal_test

/// @brief On random hard machines, over every word of at most 5 letters: a state is in a word's
///        backward state iff the machine reads the word from it; one backward state includes
///        another iff it holds every state the other does; the empty set is dead.
TEST(FiniteStateReversal, MatchEveryWord) {
    namespace fsr = finite_state_reversal_test;
    namespace fst = finite_state_test;
    std::mt19937 rng(17);
    size_t dead_words = 0;
    size_t strict = 0;
    for (int trial = 0; trial < 30; ++trial) {
        const int n_states = 2 + (trial % 4);
        const auto machine = fst::random_machine(rng, n_states, 3, 30, false);
        const rcspp::FiniteStateReversal reversal(machine);
        EXPECT_EQ(reversal.n_states(), machine.n_states());
        EXPECT_EQ(reversal.n_letters(), machine.n_letters());
        EXPECT_GE(reversal.n_back_states(), 1);
        for (int state = 0; state < n_states; ++state) {
            EXPECT_TRUE(reversal.contains(rcspp::FiniteStateReversal::start_state(), state));
        }
        const auto words = fsr::every_word(machine.n_letters(), 5);
        std::vector<std::pair<int, std::vector<bool>>> seen;
        for (const auto& word : words) {
            const int back = fsr::back_state_of(reversal, word);
            std::vector<bool> members;
            bool any = false;
            for (int state = 0; state < n_states; ++state) {
                const bool read = fsr::reads(machine, state, word);
                members.push_back(read);
                any = any || read;
                EXPECT_EQ(reversal.contains(back, state), read) << "trial " << trial;
            }
            EXPECT_EQ(back == fsr::kDead, !any) << "trial " << trial;
            dead_words += any ? 0 : 1;
            seen.emplace_back(back, std::move(members));
        }
        for (const auto& [lhs, lhs_members] : seen) {
            for (const auto& [rhs, rhs_members] : seen) {
                bool expected = true;
                for (int state = 0; state < n_states; ++state) {
                    expected = expected && (lhs_members[state] || !rhs_members[state]);
                }
                EXPECT_EQ(reversal.includes(lhs, rhs), expected) << "trial " << trial;
                strict += expected && lhs_members != rhs_members ? 1 : 0;
            }
        }
    }
    EXPECT_GT(dead_words, 0U);
    EXPECT_GT(strict, 0U);
}

TEST(FiniteStateReversal, RefusesWhatItCannotRead) {
    namespace fst = finite_state_test;
    std::mt19937 rng(5);
    const auto soft = fst::random_machine(rng, 3, 2, 10, true);
    ASSERT_TRUE(soft.has_penalties());
    EXPECT_THROW(rcspp::FiniteStateReversal{soft}, std::invalid_argument);
    const auto hard = fst::random_machine(rng, 8, 3, 30, false);
    EXPECT_THROW((rcspp::FiniteStateReversal{hard, 0}), std::invalid_argument);
    EXPECT_THROW((rcspp::FiniteStateReversal{hard, 1}), std::length_error);
    const rcspp::FiniteStateReversal reversal(hard);
    EXPECT_THROW(static_cast<void>(reversal.step_back(3, 0)), std::out_of_range);
    EXPECT_THROW(static_cast<void>(reversal.step_back(0, reversal.n_back_states())),
                 std::out_of_range);
    EXPECT_EQ(reversal.step_back(0, FiniteStateMachine::kDead), FiniteStateMachine::kDead);
    EXPECT_FALSE(reversal.contains(FiniteStateMachine::kDead, 0));
    EXPECT_FALSE(reversal.contains(0, 8));
    EXPECT_TRUE(reversal.includes(0, FiniteStateMachine::kDead));
    EXPECT_FALSE(reversal.includes(FiniteStateMachine::kDead, 0));
}

/// @brief The functions with and without a reversal: the kind, the join rule, the backward steps,
///        the source test, the join and the backward dominances.
TEST(FiniteStateReversal, FunctionsReadTheMachineBackward) {
    // Letter 0 moves 0 -> 1 and 1 -> 1; letter 1 is forbidden from 0 and moves 1 -> 0.
    FiniteStateMachine machine(2);
    machine.add_letter({{1, 0.0}, {1, 0.0}});
    machine.add_letter({{FiniteStateMachine::kDead, 0.0}, {0, 0.0}});
    const auto shared = rcspp::share_finite_state_machine(machine);
    const auto reversal = rcspp::make_finite_state_reversal(machine);

    rcspp::FiniteStateExtensionFunction forward_only(shared);
    EXPECT_EQ(forward_only.directional_resource_kind(),
              rcspp::DirectionalResourceKind::Unspecified);
    rcspp::FiniteStateExtensionFunction extension(shared, reversal);
    EXPECT_EQ(extension.directional_resource_kind(), rcspp::DirectionalResourceKind::Automaton);
    EXPECT_FALSE(rcspp::reverses_back_dominance(rcspp::DirectionalResourceKind::Automaton));
    EXPECT_THROW(rcspp::FiniteStateExtensionFunction(
                     shared,
                     rcspp::make_finite_state_reversal(FiniteStateMachine(3))),
                 std::invalid_argument);

    FiniteStateResource start(7);
    extension.start_back(&start);
    EXPECT_EQ(start.get_value(), rcspp::FiniteStateReversal::start_state());
    FiniteStateResource after_one(0);
    extension.extend_back(start, FiniteStateResource(1), &after_one);  // {1}: only 1 reads it
    EXPECT_TRUE(reversal->contains(after_one.get_value(), 1));
    EXPECT_FALSE(reversal->contains(after_one.get_value(), 0));

    rcspp::LiveStateFeasibilityFunction no_join;
    EXPECT_EQ(no_join.join_rule(), rcspp::JoinRule::Unspecified);
    rcspp::LiveStateFeasibilityFunction feasibility(reversal, {0});
    EXPECT_EQ(feasibility.join_rule(), rcspp::JoinRule::Custom);
    EXPECT_THROW(rcspp::LiveStateFeasibilityFunction(nullptr, {0}), std::invalid_argument);
    EXPECT_THROW(rcspp::LiveStateFeasibilityFunction(reversal, {}), std::invalid_argument);
    auto at_source = feasibility.create(0);
    auto inside = feasibility.create(1);
    EXPECT_FALSE(at_source->is_back_feasible(after_one));  // the path from the source dies
    EXPECT_TRUE(inside->is_back_feasible(after_one));      // a prefix in state 1 reads it
    EXPECT_TRUE(at_source->is_back_feasible(start));
    EXPECT_FALSE(inside->is_back_feasible(FiniteStateResource(FiniteStateMachine::kDead)));
    EXPECT_TRUE(feasibility.can_be_joined(FiniteStateResource(1), after_one));
    EXPECT_FALSE(feasibility.can_be_joined(FiniteStateResource(0), after_one));
    EXPECT_FALSE(feasibility.can_be_joined(FiniteStateResource(FiniteStateMachine::kDead), start));

    rcspp::FiniteStateDominanceFunction same_state(rcspp::PenaltyComparison::Compared, reversal);
    EXPECT_TRUE(same_state.check_back_dominance(start, after_one));
    EXPECT_FALSE(same_state.check_back_dominance(after_one, start));
    EXPECT_TRUE(same_state.fast_check_back_dominance(after_one, start, 0.0));
    rcspp::CorrectedFiniteStateDominanceFunction corrected(
        rcspp::make_finite_state_corrections(machine, 0),
        rcspp::PenaltyComparison::Compared,
        nullptr,
        reversal);
    EXPECT_TRUE(corrected.check_back_dominance(start, after_one));
    EXPECT_FALSE(corrected.check_back_dominance(after_one, start));
    rcspp::FiniteStateDominanceFunction forward_dominance;
    EXPECT_FALSE(forward_dominance.check_back_dominance(start, after_one));  // states differ
}

namespace finite_state_reversal_test {

using ClockedGraph = rcspp::ResourceGraph<RealResource, FiniteStateResource>;

inline std::unique_ptr<ClockedGraph> make_component_wise_graph() {
    return std::make_unique<ClockedGraph>(
        std::make_unique<rcspp::CompositionExtensionFunction<RealResource, FiniteStateResource>>(),
        std::make_unique<
            rcspp::CompositionFeasibilityFunction<RealResource, FiniteStateResource>>(),
        std::make_unique<rcspp::CompositionCostFunction<RealResource, FiniteStateResource>>(),
        std::make_unique<rcspp::CompositionDominanceFunction<RealResource, FiniteStateResource>>());
}

/// @brief Registers the cost, a clock (the node index: an arc's load is how many nodes it skips,
///        the half-way clock of a bidirectional search) and @p machine with @p options, then
///        @p instance's nodes and arcs, each arc's value the letter of its word.
template <typename GraphType>
void build(GraphType& graph, const finite_state_test::Instance& instance,
           FiniteStateMachine machine, const rcspp::FiniteStateOptions& options) {
    std::vector<int> letter_of;
    for (const auto& arc : instance.arcs) {
        letter_of.push_back(machine.word(arc.letters));
    }
    std::map<size_t, std::pair<double, double>> windows;
    for (size_t node = 0; node < instance.nodes; ++node) {
        windows[node] = {0.0, double(instance.nodes)};
    }
    rcspp::presets::add_cost_resource<RealResource>(graph);
    rcspp::presets::add_window_resource<RealResource>(graph, windows);
    rcspp::add_finite_state_resource(graph,
                                     rcspp::share_finite_state_machine(std::move(machine)),
                                     options);
    for (size_t node = 0; node < instance.nodes; ++node) {
        graph.add_node(node, node == 0, node + 1 == instance.nodes);
    }
    for (size_t index = 0; index < instance.arcs.size(); ++index) {
        const auto& arc = instance.arcs[index];
        graph.template add_arc<RealResource, RealResource, FiniteStateResource>(
            std::make_tuple(std::make_tuple(arc.cost),
                            std::make_tuple(double(arc.destination - arc.origin)),
                            std::make_tuple(letter_of[index])),
            arc.origin,
            arc.destination,
            arc.cost);
    }
}

/// @brief Params for a search in @p direction, with the clock (component 1) halved at @p half.
inline auto params(rcspp::SearchDirection direction, double half) -> rcspp::AlgorithmBaseParams {
    rcspp::AlgorithmBaseParams params;
    params.direction = direction;
    params.critical_resource_index = 1;
    params.half_way_point = half;
    return params;
}

}  // namespace finite_state_reversal_test

/// @brief Random hard machines on random graphs (some arcs two letters), read backward with the
///        graph's source, against every path: forward, backward, and bidirectional halved early,
///        midway and late (backward labels then reach the source, and finish paths, or not); the
///        same-state and the corrected dominance; Simple and Pulling; preprocessing on and off;
///        component-wise and through the total cost.
TEST(FiniteStateBackward, SolvesMatchBruteForce) {
    namespace fsr = finite_state_reversal_test;
    namespace fst = finite_state_test;
    std::mt19937 rng(29);
    size_t feasible = 0;
    size_t compared = 0;
    for (int trial = 0; trial < 30; ++trial) {
        const auto machine = fst::random_machine(rng, 3 + (trial % 3), 3, 30, false);
        const auto instance = fst::random_instance(rng, machine.n_letters());
        const double expected = fst::brute_force(instance, machine);
        feasible += std::isinf(expected) ? 0 : 1;
        for (const bool corrected : {false, true}) {
            const rcspp::FiniteStateOptions options{.corrected_dominance = corrected,
                                                    .sources = {0}};
            for (const bool total_cost : {false, true}) {
                for (const bool preprocess : {false, true}) {
                    auto check = [&](auto& graph) {
                        fsr::build(graph, instance, machine, options);
                        const std::vector<std::pair<std::string, rcspp::AlgorithmBaseParams>> runs{
                            {"forward", fsr::params(rcspp::SearchDirection::Forward, 0.0)},
                            {"backward", fsr::params(rcspp::SearchDirection::Backward, 0.0)},
                            {"bidirectional 0.5",
                             fsr::params(rcspp::SearchDirection::Bidirectional, 0.5)},
                            {"bidirectional 3",
                             fsr::params(rcspp::SearchDirection::Bidirectional, 3.0)},
                            {"bidirectional 5.5",
                             fsr::params(rcspp::SearchDirection::Bidirectional, 5.5)}};
                        for (const auto& [name, run] : runs) {
                            const double simple = fst::best_of(
                                graph.template solve<rcspp::strategy::Simple>(run,
                                                                              fst::kInfinity,
                                                                              preprocess));
                            const double pulling = fst::best_of(
                                graph.template solve<rcspp::strategy::Pulling>(run,
                                                                               fst::kInfinity,
                                                                               preprocess));
                            for (const double found : {simple, pulling}) {
                                const std::string where =
                                    "trial " + std::to_string(trial) + ", " + name +
                                    (corrected ? ", corrected" : ", same state") +
                                    (total_cost ? ", total cost" : ", component-wise") +
                                    ", preprocess " + std::to_string(preprocess);
                                if (std::isinf(expected)) {
                                    EXPECT_TRUE(std::isinf(found)) << where;
                                } else {
                                    EXPECT_NEAR(found, expected, 1e-9) << where;
                                }
                                ++compared;
                            }
                        }
                    };
                    if (total_cost) {
                        auto graph =
                            rcspp::make_total_cost_graph<RealResource, FiniteStateResource>();
                        check(*graph);
                    } else {
                        auto graph = fsr::make_component_wise_graph();
                        check(*graph);
                    }
                }
            }
        }
    }
    EXPECT_GE(feasible, 15U);
    EXPECT_GT(compared, 0U);
}

/// @brief The one path, 0 -> 1 -> 2 by letters 1 then 0, dies at its first letter (forbidden
///        from state 0), though states other than 0 read it: a backward label reaching the source
///        must be refused there, in a backward search and in a bidirectional one whose backward
///        half reaches the source; and a path the machine reads is found.
TEST(FiniteStateBackward, ABackwardPathEndsAtTheSourceInState0) {
    namespace fsr = finite_state_reversal_test;
    namespace fst = finite_state_test;
    FiniteStateMachine machine(2);
    machine.add_letter({{1, 0.0}, {1, 0.0}});
    machine.add_letter({{FiniteStateMachine::kDead, 0.0}, {0, 0.0}});
    for (const bool readable : {false, true}) {
        fst::Instance instance;
        instance.nodes = 3;
        instance.arcs = {{0, 1, -1.0, {readable ? 0 : 1}}, {1, 2, -1.0, {0}}};
        for (const auto direction :
             {rcspp::SearchDirection::Backward, rcspp::SearchDirection::Bidirectional}) {
            for (const bool preprocess : {false, true}) {
                auto graph = fsr::make_component_wise_graph();
                fsr::build(*graph, instance, machine, {.sources = {0}});
                const auto result =
                    graph->template solve<rcspp::strategy::Simple>(fsr::params(direction, 0.5),
                                                                   fst::kInfinity,
                                                                   preprocess);
                if (readable) {
                    EXPECT_NEAR(fst::best_of(result), -2.0, 1e-9);
                } else {
                    EXPECT_TRUE(result.solutions.empty());
                }
            }
        }
    }
}

/// @brief With the sources a hard machine passes the backward and bidirectional model checks;
///        without, it is refused; a soft machine is refused sources.
TEST(FiniteStateBackward, SourcesTurnTheBackwardReadingOn) {
    namespace fsr = finite_state_reversal_test;
    namespace fst = finite_state_test;
    std::mt19937 rng(3);
    const auto hard = fst::random_machine(rng, 3, 2, 10, false);
    const auto instance = fst::random_instance(rng, hard.n_letters());
    for (const bool with_sources : {false, true}) {
        auto graph = fsr::make_component_wise_graph();
        fsr::build(
            *graph,
            instance,
            hard,
            with_sources ? rcspp::FiniteStateOptions{.sources = {0}} : rcspp::FiniteStateOptions{});
        EXPECT_TRUE(graph->check_model(rcspp::SearchDirection::Forward).ok());
        EXPECT_EQ(graph->check_model(rcspp::SearchDirection::Backward).ok(), with_sources);
        EXPECT_EQ(graph->check_model(rcspp::SearchDirection::Bidirectional).ok(), with_sources);
    }
    const auto soft = fst::random_machine(rng, 3, 2, 10, true);
    ASSERT_TRUE(soft.has_penalties());
    auto total = rcspp::make_total_cost_graph<RealResource, FiniteStateResource>();
    try {
        fsr::build(*total, instance, soft, {.sources = {0}});
        ADD_FAILURE() << "not refused";
    } catch (const std::invalid_argument& error) {
        EXPECT_NE(std::string(error.what()).find("sources"), std::string::npos) << error.what();
    }
}
