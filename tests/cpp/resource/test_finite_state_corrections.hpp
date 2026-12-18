// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// L4: what a label in one state of a machine may still pay more than one in another
// (FiniteStateCorrections), the dominance between different states it gives
// (CorrectedFiniteStateDominanceFunction), and a joint model of a range, a bounded run and a
// forbidden sequence. Needs test_finite_state.hpp and test_finite_state_builders.hpp.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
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
#include "test_penalty.hpp"  // penalty_test::add_range

namespace finite_state_corrections_test {

using rcspp::FiniteStateCorrections;
using rcspp::FiniteStateMachine;
using rcspp::FiniteStateResource;

inline constexpr double kInfinity = std::numeric_limits<double>::infinity();
inline constexpr int kDead = FiniteStateMachine::kDead;

/// @brief The largest `cost_w(s1) − cost_w(s2)` over the words of at most @p length letters
///        allowed from @p rhs_state (+∞ when one is forbidden from @p lhs_state), by trying them
///        all.
inline auto brute_correction(const FiniteStateMachine& machine, int lhs_state, int rhs_state,
                             int length) -> double {
    double best = 0.0;
    auto visit = [&](auto&& self, int lhs, int rhs, double difference, int left) -> void {
        if (left == 0) {
            return;
        }
        for (int letter = 0; letter < machine.n_letters(); ++letter) {
            const auto rhs_move = machine.step(letter, rhs);
            if (rhs_move.next == kDead) {
                continue;
            }
            const auto lhs_move = machine.step(letter, lhs);
            if (lhs_move.next == kDead) {
                best = kInfinity;
                continue;
            }
            const double next = difference + lhs_move.penalty - rhs_move.penalty;
            best = std::max(best, next);
            self(self, lhs_move.next, rhs_move.next, next, left - 1);
        }
    };
    visit(visit, lhs_state, rhs_state, 0.0, length);
    return best;
}

/// @brief The state after @p letters from state 0.
inline auto state_after(const FiniteStateMachine& machine, const std::vector<int>& letters) -> int {
    int state = 0;
    for (const int letter : letters) {
        state = machine.step(letter, state).next;
    }
    return state;
}

/// @brief The most letters a path from each node of @p instance reads to the sink.
inline auto letters_left_of(const finite_state_test::Instance& instance) -> std::map<size_t, int> {
    std::vector<int> most(instance.nodes, -1);
    most[instance.nodes - 1] = 0;
    for (size_t node = instance.nodes - 1; node-- > 0;) {
        for (const auto& arc : instance.arcs) {
            if (arc.origin == node && most[arc.destination] >= 0) {
                most[node] = std::max(most[node],
                                      most[arc.destination] + static_cast<int>(arc.letters.size()));
            }
        }
    }
    std::map<size_t, int> letters_left;
    for (size_t node = 0; node < instance.nodes; ++node) {
        if (most[node] >= 0) {
            letters_left.emplace(node, most[node]);
        }
    }
    return letters_left;
}

}  // namespace finite_state_corrections_test

/// @brief Random machines, hard and soft: the corrections over words of at most 0 to 5 letters
///        against trying every word; the correction over every word no smaller than over words of
///        7 letters; growing with the length; 0 or +∞ for a hard machine; 0 from a state to
///        itself.
TEST(FiniteStateCorrections, MatchEveryWordUpToALength) {
    namespace fsc = finite_state_corrections_test;
    std::mt19937 rng(67);
    size_t finite = 0;
    size_t never = 0;
    for (int trial = 0; trial < 30; ++trial) {
        const bool soft = trial % 2 == 0;
        const auto machine = finite_state_test::random_machine(rng, 4, 3, 20, soft);
        const FiniteStateCorrections corrections(machine, 5);
        for (int lhs = 0; lhs < machine.n_states(); ++lhs) {
            for (int rhs = 0; rhs < machine.n_states(); ++rhs) {
                const std::string where = "trial " + std::to_string(trial) + ", states " +
                                          std::to_string(lhs) + ", " + std::to_string(rhs);
                double previous = 0.0;
                for (int length = 0; length <= 5; ++length) {
                    const double expected = fsc::brute_correction(machine, lhs, rhs, length);
                    const double found = corrections.correction(lhs, rhs, length);
                    if (std::isinf(expected)) {
                        EXPECT_TRUE(std::isinf(found)) << where << ", length " << length;
                    } else {
                        EXPECT_NEAR(found, expected, 1e-9) << where << ", length " << length;
                    }
                    EXPECT_GE(found, previous) << where;
                    previous = found;
                }
                const double any = corrections.correction(lhs, rhs);
                EXPECT_EQ(any,
                          corrections.correction(lhs, rhs, FiniteStateCorrections::kAnyLength));
                EXPECT_GE(any + 1e-9, fsc::brute_correction(machine, lhs, rhs, 7)) << where;
                if (lhs == rhs) {
                    EXPECT_EQ(any, 0.0) << where;
                }
                if (!soft) {
                    EXPECT_TRUE(any == 0.0 || std::isinf(any)) << where;
                }
                (std::isinf(any) ? never : finite) += 1;
            }
        }
    }
    EXPECT_GE(finite, 100U);
    EXPECT_GE(never, 50U);
}

/// @brief A word that pays state 0 more each time round has no largest difference: +∞, and so for
///        a state that leads to it; over a bounded length it is finite.
TEST(FiniteStateCorrections, ACycleThatPaysMoreIsNever) {
    FiniteStateMachine table(3);
    // a: 0 pays 1 and stays, 1 and 2 stay free; b: 2 moves to 0, the others stay.
    static_cast<void>(table.add_letter({{0, 1.0}, {1, 0.0}, {2, 0.0}}));
    static_cast<void>(table.add_letter({{0, 0.0}, {1, 0.0}, {0, 0.0}}));
    const FiniteStateCorrections corrections(table, 4);
    EXPECT_TRUE(std::isinf(corrections.correction(0, 1)));
    EXPECT_TRUE(std::isinf(corrections.correction(2, 1)));  // b leads to (0, 1)
    EXPECT_DOUBLE_EQ(corrections.correction(0, 1, 3), 3.0);
    EXPECT_DOUBLE_EQ(corrections.correction(2, 1, 3), 2.0);  // b, then a twice
    EXPECT_DOUBLE_EQ(corrections.correction(1, 0), 0.0);
    EXPECT_DOUBLE_EQ(corrections.correction(1, 2), 0.0);
    EXPECT_DOUBLE_EQ(corrections.correction(2, 2), 0.0);
    // A length past the tables gets the correction over every word.
    EXPECT_TRUE(std::isinf(corrections.correction(0, 1, 9)));
    EXPECT_THROW(static_cast<void>(corrections.correction(0, 3)), std::out_of_range);
    EXPECT_THROW(static_cast<void>(corrections.correction(-1, 0)), std::out_of_range);
    EXPECT_THROW(static_cast<void>(corrections.correction(0, 1, -2)), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(FiniteStateCorrections(table, -1)), std::invalid_argument);
}

/// @brief Runs of 2 to 3, each missing day costing 5 and each day past 3 costing 10: a run of 2
///        may still pay 20 more than none (three more days: 5 against 3), and none 5 more than a
///        run of 2 (one more day, then a rest).
TEST(FiniteStateCorrections, RunsByHand) {
    namespace fsc = finite_state_corrections_test;
    const auto built = rcspp::make_bounded_runs({.lower = 2,
                                                 .below = rcspp::LinearPenalty<int>::make(5.0),
                                                 .upper = 3,
                                                 .above = rcspp::LinearPenalty<int>::make(10.0)});
    const int none = 0;
    const int two = fsc::state_after(built.machine, {built.letters.count, built.letters.count});
    const FiniteStateCorrections corrections(built.machine, 3);
    EXPECT_DOUBLE_EQ(corrections.correction(two, none), 20.0);
    EXPECT_DOUBLE_EQ(corrections.correction(two, none, 1), 0.0);
    EXPECT_DOUBLE_EQ(corrections.correction(two, none, 2), 10.0);
    EXPECT_DOUBLE_EQ(corrections.correction(two, none, 3), 20.0);
    EXPECT_DOUBLE_EQ(corrections.correction(none, two), 5.0);
    EXPECT_DOUBLE_EQ(corrections.correction(none, two, 1), 0.0);
}

/// @brief The dominance between different states: penalty plus correction when the penalty is
///        compared, a zero correction when it is left to the total cost, and per node over the
///        letters left.
TEST(CorrectedFiniteStateDominance, ComparesAcrossStates) {
    namespace fsc = finite_state_corrections_test;
    using rcspp::CorrectedFiniteStateDominanceFunction;
    using rcspp::FiniteStateResource;
    const auto built = rcspp::make_bounded_runs({.lower = 2,
                                                 .below = rcspp::LinearPenalty<int>::make(5.0),
                                                 .upper = 3,
                                                 .above = rcspp::LinearPenalty<int>::make(10.0)});
    const int none = 0;
    const int two = fsc::state_after(built.machine, {built.letters.count, built.letters.count});
    const auto corrections = rcspp::make_finite_state_corrections(built.machine, 2);

    CorrectedFiniteStateDominanceFunction compared(corrections);
    EXPECT_TRUE(
        compared.check_dominance(FiniteStateResource(two, 0.0), FiniteStateResource(none, 20.0)));
    EXPECT_FALSE(
        compared.check_dominance(FiniteStateResource(two, 0.0), FiniteStateResource(none, 19.0)));
    EXPECT_TRUE(
        compared.check_dominance(FiniteStateResource(none, 1.0), FiniteStateResource(two, 6.0)));
    EXPECT_FALSE(
        compared.check_dominance(FiniteStateResource(none, 1.0), FiniteStateResource(two, 5.5)));
    EXPECT_TRUE(
        compared.check_dominance(FiniteStateResource(two, 3.0), FiniteStateResource(two, 3.0)));
    EXPECT_TRUE(compared.fast_check_dominance(FiniteStateResource(two, 9.0),
                                              FiniteStateResource(none, 0.0),
                                              0.0));

    // Per node: one letter left at node 7, where a run of 2 pays no more than none.
    const auto letters_left =
        std::make_shared<const std::map<size_t, int>>(std::map<size_t, int>{{7, 1}});
    CorrectedFiniteStateDominanceFunction per_node(corrections,
                                                   rcspp::PenaltyComparison::Compared,
                                                   letters_left);
    const auto at_7 = per_node.create(7);
    const auto at_8 = per_node.create(8);
    EXPECT_TRUE(
        at_7->check_dominance(FiniteStateResource(two, 0.0), FiniteStateResource(none, 0.0)));
    EXPECT_FALSE(
        at_8->check_dominance(FiniteStateResource(two, 0.0), FiniteStateResource(none, 0.0)));

    // Through the total cost: only a zero correction. In this table, 1 never pays more than 0.
    FiniteStateMachine table(2);
    static_cast<void>(table.add_letter({{0, 1.0}, {0, 0.0}}));
    CorrectedFiniteStateDominanceFunction through(rcspp::make_finite_state_corrections(table),
                                                  rcspp::PenaltyComparison::ThroughTotalCost);
    EXPECT_TRUE(through.check_dominance(FiniteStateResource(1, 5.0), FiniteStateResource(0, 0.0)));
    EXPECT_FALSE(through.check_dominance(FiniteStateResource(0, 0.0), FiniteStateResource(1, 5.0)));
    EXPECT_FALSE(through.compares_penalty());

    EXPECT_THROW(static_cast<void>(CorrectedFiniteStateDominanceFunction(nullptr)),
                 std::invalid_argument);
    EXPECT_THROW(
        static_cast<void>(CorrectedFiniteStateDominanceFunction(
            corrections,
            rcspp::PenaltyComparison::Compared,
            std::make_shared<const std::map<size_t, int>>(std::map<size_t, int>{{3, -1}}))),
        std::invalid_argument);
}

namespace finite_state_corrections_test {

/// @brief Registers the cost and @p machine with @p options on @p graph, then @p instance's nodes
///        and arcs (each arc's value the letter of its word).
template <typename GraphType>
void build(GraphType& graph, const finite_state_test::Instance& instance,
           FiniteStateMachine machine, const rcspp::FiniteStateOptions& options) {
    std::vector<int> letter_of;
    for (const auto& arc : instance.arcs) {
        letter_of.push_back(machine.word(arc.letters));
    }
    rcspp::presets::add_cost_resource<rcspp::RealResource>(graph);
    finite_state_test::add_machine(graph,
                                   rcspp::share_finite_state_machine(std::move(machine)),
                                   options);
    for (size_t node = 0; node < instance.nodes; ++node) {
        graph.add_node(node, node == 0, node + 1 == instance.nodes);
    }
    for (size_t index = 0; index < instance.arcs.size(); ++index) {
        const auto& arc = instance.arcs[index];
        graph.template add_arc<rcspp::RealResource, FiniteStateResource>(
            std::make_tuple(std::make_tuple(arc.cost), std::make_tuple(letter_of[index])),
            arc.origin,
            arc.destination,
            arc.cost);
    }
}

}  // namespace finite_state_corrections_test

/// @brief The corrected dominance on random machines, hard and soft, and random graphs (some
///        arcs standing for two letters), against every path: over every word, over the exact
///        letters left, and over more letters than are left; both label dominances, Simple and
///        Pulling, preprocessing on and off, solved twice.
TEST(CorrectedFiniteStateShortcut, SolvesMatchBruteForce) {
    namespace fsc = finite_state_corrections_test;
    namespace fst = finite_state_test;
    std::mt19937 rng(71);
    size_t feasible = 0;
    size_t compared = 0;
    for (int trial = 0; trial < 40; ++trial) {
        const bool soft = trial % 2 == 0;
        const auto machine = fst::random_machine(rng, 4, 3, 25, soft);
        const auto instance = fst::random_instance(rng, machine.n_letters());
        const double expected = fst::brute_force(instance, machine);
        feasible += std::isinf(expected) ? 0 : 1;
        const auto exact = fsc::letters_left_of(instance);
        auto loose = exact;
        for (auto& [node, letters] : loose) {
            letters += 3;
        }
        const std::vector<std::pair<std::string, rcspp::FiniteStateOptions>> variants{
            {"every word", {.corrected_dominance = true}},
            {"letters left", {.corrected_dominance = true, .letters_left = exact}},
            {"more letters", {.corrected_dominance = true, .letters_left = loose}}};
        for (const auto& [name, options] : variants) {
            for (const bool total_cost : {false, true}) {
                for (const bool preprocess : {false, true}) {
                    auto check = [&](auto& graph) {
                        fsc::build(graph, instance, machine, options);
                        for (int round = 0; round < 2; ++round) {
                            for (const double found :
                                 {fst::best_of(graph.template solve<rcspp::strategy::Simple>(
                                      rcspp::AlgorithmBaseParams{},
                                      fst::kInfinity,
                                      preprocess)),
                                  fst::best_of(graph.template solve<rcspp::strategy::Pulling>(
                                      rcspp::AlgorithmBaseParams{},
                                      fst::kInfinity,
                                      preprocess))}) {
                                const std::string where =
                                    "trial " + std::to_string(trial) + ", " + name +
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
                        auto graph = rcspp::make_total_cost_graph<fst::RealResource,
                                                                  fst::FiniteStateResource>();
                        check(*graph);
                    } else {
                        auto graph = fst::make_component_wise_graph();
                        check(*graph);
                    }
                }
            }
        }
    }
    EXPECT_GE(feasible, 20U);
    EXPECT_GT(compared, 0U);
}

TEST(CorrectedFiniteStateShortcut, RefusesLettersLeftItCannotUse) {
    FiniteStateMachine table(1);
    static_cast<void>(table.add_letter({{0, 1.0}}));
    const auto machine = rcspp::share_finite_state_machine(std::move(table));
    auto graph = rcspp::make_total_cost_graph<rcspp::RealResource, FiniteStateResource>();
    EXPECT_THROW(rcspp::add_finite_state_resource(*graph, machine, {.letters_left = {{0, 2}}}),
                 std::invalid_argument);
    EXPECT_THROW(
        rcspp::add_finite_state_resource(*graph,
                                         machine,
                                         {.corrected_dominance = true, .letters_left = {{0, -1}}}),
        std::invalid_argument);
}

// ============================================================================
// The joint model: a soft range, a bounded run and a forbidden sequence on a small roster
// ============================================================================

namespace finite_state_corrections_test {

/// @brief A roster of @c kDays days, each early (E), night (N) or off (O): a cost per day and
///        shift; worked days 3 to 4 (each missing costs 4, each extra 6); runs of worked days 2
///        to 3 (each missing day 5, each extra 10); no early shift right after a night (hard).
struct Roster {
        static constexpr int kDays = 5;
        static constexpr int kShifts = 3;
        enum : int { kEarly, kNight, kOff };
        std::vector<std::vector<double>> cost;  ///< cost[day][shift]

        [[nodiscard]] static auto node_of(int day, int shift) -> size_t {
            return 1 + static_cast<size_t>((day * kShifts) + shift);
        }
        [[nodiscard]] static auto sink() -> size_t { return node_of(kDays, 0); }
};

inline auto run_bounds() -> rcspp::CountBounds {
    return {.lower = 2,
            .below = rcspp::LinearPenalty<int>::make(5.0),
            .upper = 3,
            .above = rcspp::LinearPenalty<int>::make(10.0)};
}

inline auto turn_sequence() -> std::vector<std::set<int>> {
    return {{Roster::kNight}, {Roster::kEarly}};
}

/// @brief The best roster's cost, by trying every roster, each rule simulated on its own.
inline auto brute_force(const Roster& roster) -> double {
    namespace fsb = finite_state_builders_test;
    double best = kInfinity;
    std::vector<int> shifts(Roster::kDays, 0);
    const int n_rosters = static_cast<int>(std::pow(Roster::kShifts, Roster::kDays));
    for (int code = 0; code < n_rosters; ++code) {
        int rest = code;
        double cost = 0.0;
        int worked = 0;
        fsb::Word runs;
        fsb::Word turns;
        for (int day = 0; day < Roster::kDays; ++day) {
            shifts[day] = rest % Roster::kShifts;
            rest /= Roster::kShifts;
            cost += roster.cost[day][shifts[day]];
            const bool works = shifts[day] != Roster::kOff;
            worked += works ? 1 : 0;
            runs.push_back(works ? fsb::kCount : fsb::kReset);
            turns.push_back(shifts[day]);
        }
        runs.push_back(fsb::kReset);  // the arc into the sink ends the last run
        cost += (6.0 * std::max(0, worked - 4)) + (4.0 * std::max(0, 3 - worked));
        const auto run_cost = fsb::simulate_runs(run_bounds(), {}, runs);
        const auto turn_cost = fsb::simulate_sequence(turn_sequence(),
                                                      Roster::kShifts,
                                                      rcspp::Penalty<int>::hard(),
                                                      turns);
        if (run_cost.has_value() && turn_cost.has_value()) {
            best = std::min(best, cost + *run_cost + *turn_cost);
        }
    }
    return best;
}

/// @brief Registers the cost, the range, the run and the sequence on @p graph, then the roster's
///        nodes and arcs; with @p corrected, both machines compare labels across states, over the
///        days left.
template <typename GraphType>
void build_roster(GraphType& graph, const Roster& roster, bool corrected) {
    using rcspp::FiniteStateResource;
    using rcspp::PenalizedIntResource;
    using rcspp::RealResource;
    rcspp::presets::add_cost_resource<RealResource>(graph);
    penalty_test::add_range<PenalizedIntResource>(
        graph,
        rcspp::PenaltyRange<int>{.min = 3,
                                 .below = rcspp::LinearPenalty<int>::make(4.0),
                                 .max = 4,
                                 .above = rcspp::LinearPenalty<int>::make(6.0)},
        {Roster::sink()});
    rcspp::FiniteStateOptions compare;
    if (corrected) {
        compare.corrected_dominance = true;
        compare.letters_left.emplace(0, Roster::kDays + 1);
        for (int day = 0; day < Roster::kDays; ++day) {
            for (int shift = 0; shift < Roster::kShifts; ++shift) {
                compare.letters_left.emplace(Roster::node_of(day, shift), Roster::kDays - day);
            }
        }
    }
    auto built_runs = rcspp::make_bounded_runs(run_bounds());
    const auto runs = built_runs.letters;
    finite_state_test::add_machine(graph,
                                   rcspp::share_finite_state_machine(std::move(built_runs.machine)),
                                   compare);
    const auto turns = rcspp::add_forbidden_sequence_resource(graph,
                                                              turn_sequence(),
                                                              Roster::kShifts,
                                                              rcspp::Penalty<int>::hard(),
                                                              compare);
    graph.add_node(0, true, false);
    for (int day = 0; day < Roster::kDays; ++day) {
        for (int shift = 0; shift < Roster::kShifts; ++shift) {
            graph.add_node(Roster::node_of(day, shift), false, false);
        }
    }
    graph.add_node(Roster::sink(), false, true);
    auto add = [&](size_t origin,
                   size_t destination,
                   double cost,
                   int load,
                   int run_letter,
                   int turn_letter) {
        graph.template add_arc<RealResource,
                               PenalizedIntResource,
                               FiniteStateResource,
                               FiniteStateResource>({cost, load, run_letter, turn_letter},
                                                    origin,
                                                    destination,
                                                    cost);
    };
    for (int day = 0; day < Roster::kDays; ++day) {
        for (int shift = 0; shift < Roster::kShifts; ++shift) {
            const bool works = shift != Roster::kOff;
            const double cost = roster.cost[day][shift];
            const int run_letter = works ? runs.count : runs.reset;
            const int turn_letter = turns.symbols[static_cast<size_t>(shift)];
            const size_t to = Roster::node_of(day, shift);
            if (day == 0) {
                add(0, to, cost, works ? 1 : 0, run_letter, turn_letter);
            } else {
                for (int before = 0; before < Roster::kShifts; ++before) {
                    add(Roster::node_of(day - 1, before),
                        to,
                        cost,
                        works ? 1 : 0,
                        run_letter,
                        turn_letter);
                }
            }
        }
    }
    for (int shift = 0; shift < Roster::kShifts; ++shift) {
        add(Roster::node_of(Roster::kDays - 1, shift),
            Roster::sink(),
            0.0,
            0,
            runs.reset,
            turns.keep);
    }
}

using ComponentWiseRoster = rcspp::ResourceGraph<rcspp::RealResource, rcspp::PenalizedIntResource,
                                                 rcspp::FiniteStateResource>;

inline auto make_component_wise_roster() -> std::unique_ptr<ComponentWiseRoster> {
    using rcspp::FiniteStateResource;
    using rcspp::PenalizedIntResource;
    using rcspp::RealResource;
    return std::make_unique<ComponentWiseRoster>(
        std::make_unique<rcspp::CompositionExtensionFunction<RealResource,
                                                             PenalizedIntResource,
                                                             FiniteStateResource>>(),
        std::make_unique<rcspp::CompositionFeasibilityFunction<RealResource,
                                                               PenalizedIntResource,
                                                               FiniteStateResource>>(),
        std::make_unique<rcspp::CompositionCostFunction<RealResource,
                                                        PenalizedIntResource,
                                                        FiniteStateResource>>(),
        std::make_unique<rcspp::CompositionDominanceFunction<RealResource,
                                                             PenalizedIntResource,
                                                             FiniteStateResource>>());
}

}  // namespace finite_state_corrections_test

/// @brief The features together (plan §3.7): a soft range, a bounded run and a forbidden sequence
///        on random rosters, against every roster; both label dominances, the machines comparing
///        labels in the same state or across states, Simple and Pulling, preprocessing on and off.
TEST(FiniteStateJointModel, MatchesBruteForce) {
    namespace fsc = finite_state_corrections_test;
    std::mt19937 rng(73);
    std::uniform_int_distribution<int> cost(-6, 3);
    size_t compared = 0;
    for (int trial = 0; trial < 12; ++trial) {
        fsc::Roster roster;
        roster.cost.assign(fsc::Roster::kDays, std::vector<double>(fsc::Roster::kShifts, 0.0));
        for (auto& day : roster.cost) {
            for (double& shift : day) {
                shift = cost(rng);
            }
            day[fsc::Roster::kOff] = 0.0;
        }
        const double expected = fsc::brute_force(roster);
        ASSERT_FALSE(std::isinf(expected));
        for (const bool corrected : {false, true}) {
            for (const bool total_cost : {false, true}) {
                for (const bool preprocess : {false, true}) {
                    auto check = [&](auto& graph) {
                        fsc::build_roster(graph, roster, corrected);
                        for (const double found :
                             {finite_state_test::best_of(
                                  graph.template solve<rcspp::strategy::Simple>(
                                      rcspp::AlgorithmBaseParams{},
                                      fsc::kInfinity,
                                      preprocess)),
                              finite_state_test::best_of(
                                  graph.template solve<rcspp::strategy::Pulling>(
                                      rcspp::AlgorithmBaseParams{},
                                      fsc::kInfinity,
                                      preprocess))}) {
                            EXPECT_NEAR(found, expected, 1e-9)
                                << "trial " << trial << (corrected ? ", corrected" : ", same state")
                                << (total_cost ? ", total cost" : ", component-wise")
                                << ", preprocess " << preprocess;
                            ++compared;
                        }
                    };
                    if (total_cost) {
                        auto graph = rcspp::make_total_cost_graph<rcspp::RealResource,
                                                                  rcspp::PenalizedIntResource,
                                                                  rcspp::FiniteStateResource>();
                        check(*graph);
                    } else {
                        auto graph = fsc::make_component_wise_roster();
                        check(*graph);
                    }
                }
            }
        }
    }
    EXPECT_GT(compared, 0U);
}
