// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// L2: a state moved by a table (FiniteStateMachine), its value type (FiniteStateResource), its
// functions and its shortcut (add_finite_state_resource).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

namespace finite_state_test {

using rcspp::FiniteStateMachine;
using rcspp::FiniteStateResource;
using rcspp::RealResource;
using Transition = FiniteStateMachine::Transition;

inline constexpr double kInfinity = std::numeric_limits<double>::infinity();
inline constexpr int kDead = FiniteStateMachine::kDead;

/// @brief A random machine: each move is forbidden with probability @p dead_percent / 100, and
///        charges a penalty in {0, 1, 2, 3} when @p soft (0 otherwise).
inline FiniteStateMachine random_machine(std::mt19937& rng, int n_states, int n_letters,
                                         int dead_percent, bool soft) {
    std::uniform_int_distribution<int> state(0, n_states - 1);
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<int> penalty(0, 3);
    FiniteStateMachine machine(n_states);
    for (int letter = 0; letter < n_letters; ++letter) {
        std::vector<Transition> moves;
        for (int from = 0; from < n_states; ++from) {
            if (percent(rng) < dead_percent) {
                moves.push_back(Transition{});
            } else {
                moves.push_back(Transition{state(rng), soft ? double(penalty(rng)) : 0.0});
            }
        }
        machine.add_letter(std::move(moves));
    }
    return machine;
}

/// @brief @p base with every state copied @p copies times (state `s` of copy `c` is
///        `c * n + s`), each copy moving into a random copy of the next state: a machine with the
///        same outputs on every word, and `copies` times the states.
inline FiniteStateMachine blown_up(std::mt19937& rng, const FiniteStateMachine& base, int copies) {
    const int n = base.n_states();
    std::uniform_int_distribution<int> copy(0, copies - 1);
    FiniteStateMachine machine(n * copies);
    for (int letter = 0; letter < base.n_letters(); ++letter) {
        std::vector<Transition> moves;
        for (int c = 0; c < copies; ++c) {
            for (int from = 0; from < n; ++from) {
                const Transition move = base.step(letter, from);
                moves.push_back(move.next == kDead
                                    ? Transition{}
                                    : Transition{copy(rng) * n + move.next, move.penalty});
            }
        }
        machine.add_letter(std::move(moves));
    }
    return machine;
}

/// @brief Whether @p lhs from @p lhs_state and @p rhs from @p rhs_state charge the same and die
///        alike at every step of every word of up to @p length letters (both have the same
///        letters).
inline bool same_outputs(const FiniteStateMachine& lhs, int lhs_state,
                         const FiniteStateMachine& rhs, int rhs_state, int length) {
    if (length == 0) {
        return true;
    }
    for (int letter = 0; letter < lhs.n_letters(); ++letter) {
        const Transition a = lhs.step(letter, lhs_state);
        const Transition b = rhs.step(letter, rhs_state);
        if ((a.next == kDead) != (b.next == kDead) || a.penalty != b.penalty) {
            return false;
        }
        if (a.next != kDead && !same_outputs(lhs, a.next, rhs, b.next, length - 1)) {
            return false;
        }
    }
    return true;
}

}  // namespace finite_state_test

// ============================================================================
// The machine
// ============================================================================

/// @brief A letter moves each state as its table says; the dead state stays dead, at no charge;
///        a forbidden move, or an infinite penalty, goes to the dead state at no charge.
TEST(FiniteStateMachine, StepsByTheTable) {
    namespace fst = finite_state_test;
    using fst::Transition;
    fst::FiniteStateMachine machine(3);
    const int a = machine.add_letter({{1, 0.0}, {2, 1.5}, {fst::kDead, 0.0}});
    const int b = machine.add_letter({{0, 2.0}, {0, fst::kInfinity}, {2, 0.0}});
    EXPECT_EQ(machine.n_states(), 3);
    EXPECT_EQ(machine.n_letters(), 2);
    EXPECT_EQ(machine.step(a, 0), (Transition{1, 0.0}));
    EXPECT_EQ(machine.step(a, 1), (Transition{2, 1.5}));
    EXPECT_EQ(machine.step(a, 2), (Transition{fst::kDead, 0.0}));
    EXPECT_EQ(machine.step(b, 0), (Transition{0, 2.0}));
    EXPECT_EQ(machine.step(b, 1), (Transition{fst::kDead, 0.0})) << "an infinite penalty forbids";
    EXPECT_EQ(machine.step(b, fst::kDead), (Transition{fst::kDead, 0.0}));
    EXPECT_TRUE(machine.has_penalties());
    EXPECT_THROW(static_cast<void>(machine.step(2, 0)), std::out_of_range);
    EXPECT_THROW(static_cast<void>(machine.step(-1, 0)), std::out_of_range);
    EXPECT_THROW(static_cast<void>(machine.step(a, 3)), std::out_of_range);
}

/// @brief What is not a machine or a letter is refused.
TEST(FiniteStateMachine, RefusesWhatIsNotALetter) {
    namespace fst = finite_state_test;
    EXPECT_THROW(static_cast<void>(fst::FiniteStateMachine(0)), std::invalid_argument);
    fst::FiniteStateMachine machine(2);
    EXPECT_THROW(machine.add_letter({{0, 0.0}}), std::invalid_argument) << "one move per state";
    EXPECT_THROW(machine.add_letter({{0, 0.0}, {2, 0.0}}), std::invalid_argument) << "state 2";
    EXPECT_THROW(machine.add_letter({{0, 0.0}, {-2, 0.0}}), std::invalid_argument);
    EXPECT_THROW(machine.add_letter({{0, -1.0}, {1, 0.0}}), std::invalid_argument);
    EXPECT_THROW(machine.add_letter({{0, std::nan("")}, {1, 0.0}}), std::invalid_argument);
    EXPECT_EQ(machine.n_letters(), 0);
    EXPECT_THROW(static_cast<void>(machine.word({})), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(machine.word({0})), std::out_of_range);
    EXPECT_FALSE(machine.has_penalties());
}

/// @brief Two letters that move every state alike are one letter; a forbidden move is the same
///        however it is written.
TEST(FiniteStateMachine, LettersThatMoveAlikeAreOneLetter) {
    namespace fst = finite_state_test;
    fst::FiniteStateMachine machine(2);
    const int a = machine.add_letter({{1, 1.0}, {fst::kDead, 0.0}});
    const int b = machine.add_letter({{0, 0.0}, {1, 0.0}});
    EXPECT_NE(a, b);
    EXPECT_EQ(machine.add_letter({{1, 1.0}, {fst::kDead, 0.0}}), a);
    EXPECT_EQ(machine.add_letter({{1, 1.0}, {0, fst::kInfinity}}), a);
    EXPECT_EQ(machine.add_letter({{1, 1.0}, {fst::kDead, 5.0}}), a);
    EXPECT_EQ(machine.n_letters(), 2);
}

/// @brief A word moves each state as its letters do one after the other, charging their sum, and
///        dies with the first forbidden move; the same word gives the same id, a one-letter word
///        its letter.
TEST(FiniteStateMachine, AWordMovesAsItsLettersInARow) {
    namespace fst = finite_state_test;
    std::mt19937 rng(7);
    for (int trial = 0; trial < 40; ++trial) {
        auto machine = fst::random_machine(rng, 5, 3, 15, true);
        std::uniform_int_distribution<int> letter(0, machine.n_letters() - 1);
        std::uniform_int_distribution<int> length(1, 6);
        for (int w = 0; w < 10; ++w) {
            std::vector<int> letters(static_cast<size_t>(length(rng)));
            for (auto& l : letters) {
                l = letter(rng);
            }
            const int id = machine.word(letters);
            EXPECT_EQ(machine.word(letters), id);
            for (int state = 0; state < machine.n_states(); ++state) {
                int current = state;
                double penalty = 0.0;
                for (const int l : letters) {
                    const auto move = machine.step(l, current);
                    current = move.next;
                    penalty += move.penalty;
                }
                const auto composed = machine.step(id, state);
                EXPECT_EQ(composed.next, current) << "trial " << trial << ", state " << state;
                EXPECT_DOUBLE_EQ(composed.penalty, current == fst::kDead ? 0.0 : penalty);
            }
        }
        EXPECT_EQ(machine.word({0}), 0);
    }
}

/// @brief The minimal machine charges the same and dies alike on every word of up to 8 letters, has
///        as many states as the machine a blown-up copy came from, and is its own minimum; letters
///        keep their ids.
TEST(FiniteStateMachine, MinimizedChargesTheSameOnEveryWord) {
    namespace fst = finite_state_test;
    std::mt19937 rng(11);
    for (int trial = 0; trial < 30; ++trial) {
        const bool soft = trial % 2 == 0;
        // The base's letters are distinct, so the blown-up copy's are too (its own minimum may
        // make two of them alike, which is why the copy is blown up from the base itself).
        const auto base = fst::random_machine(rng, 4, 2, 20, soft);
        const auto big = fst::blown_up(rng, base, 3);
        ASSERT_EQ(big.n_letters(), base.n_letters());
        const auto minimal = big.minimized();
        EXPECT_TRUE(fst::same_outputs(big, 0, minimal, 0, 8)) << "trial " << trial;
        EXPECT_TRUE(fst::same_outputs(base, 0, minimal, 0, 8)) << "trial " << trial;
        EXPECT_EQ(minimal.n_states(), base.minimized().n_states()) << "trial " << trial;
        EXPECT_LE(minimal.n_states(), base.n_states());
        EXPECT_EQ(minimal.minimized().n_states(), minimal.n_states());
        EXPECT_EQ(minimal.n_letters(), big.n_letters());
        // Penalties on states no path reaches go with them.
        EXPECT_EQ(minimal.has_penalties(), base.minimized().has_penalties());
    }
}

/// @brief By hand: states 1 and 2 cannot be told apart and merge, state 3 cannot be reached and
///        goes; letters and words keep their ids.
TEST(FiniteStateMachine, MinimizedMergesAndDropsStates) {
    namespace fst = finite_state_test;
    using fst::Transition;
    fst::FiniteStateMachine machine(4);
    const int a = machine.add_letter({{1, 0.0}, {2, 1.0}, {1, 1.0}, {0, 0.0}});
    const int b = machine.add_letter({{2, 0.0}, {fst::kDead, 0.0}, {fst::kDead, 0.0}, {3, 0.0}});
    const int ab = machine.word({a, b});
    const auto minimal = machine.minimized();
    EXPECT_EQ(minimal.n_states(), 2);
    EXPECT_EQ(minimal.step(a, 0), (Transition{1, 0.0}));
    EXPECT_EQ(minimal.step(a, 1), (Transition{1, 1.0}));
    EXPECT_EQ(minimal.step(b, 0), (Transition{1, 0.0}));
    EXPECT_EQ(minimal.step(b, 1), (Transition{fst::kDead, 0.0}));
    EXPECT_EQ(minimal.step(ab, 0), (Transition{fst::kDead, 0.0}));
    auto copy = minimal;
    EXPECT_EQ(copy.word({a, b}), ab) << "a word keeps its id";
}

// ============================================================================
// The functions
// ============================================================================

/// @brief The extension moves the state and adds the move's penalty; the feasibility rejects the
///        dead state only, and gives the graph preprocessing no test; the dominance needs the
///        same state and, unless left to the total cost, no more penalty.
TEST(FiniteStateResource, FunctionsMoveCheckAndCompare) {
    namespace fst = finite_state_test;
    using fst::FiniteStateResource;
    fst::FiniteStateMachine table(2);
    const int a = table.add_letter({{1, 2.0}, {fst::kDead, 0.0}});
    const auto machine = rcspp::share_finite_state_machine(std::move(table));

    rcspp::FiniteStateExtensionFunction extension(machine);
    FiniteStateResource next;
    extension.extend(FiniteStateResource(0, 1.0), FiniteStateResource(a), &next);
    EXPECT_EQ(next.get_value(), 1);
    EXPECT_DOUBLE_EQ(next.penalty(), 3.0);
    extension.extend(next, FiniteStateResource(a), &next);
    EXPECT_EQ(next.get_value(), fst::kDead);
    EXPECT_THROW(extension.extend(next, FiniteStateResource(5), &next), std::out_of_range);
    EXPECT_THROW(static_cast<void>(rcspp::FiniteStateExtensionFunction(nullptr)),
                 std::invalid_argument);
    EXPECT_EQ(extension.directional_resource_kind(), rcspp::DirectionalResourceKind::Unspecified);

    rcspp::LiveStateFeasibilityFunction feasibility;
    EXPECT_TRUE(feasibility.is_feasible(FiniteStateResource(0)));
    EXPECT_TRUE(feasibility.is_feasible(FiniteStateResource(1, 4.0)));
    EXPECT_FALSE(feasibility.is_feasible(FiniteStateResource(fst::kDead)));
    EXPECT_TRUE(feasibility.is_feasible_for_reduction(FiniteStateResource(fst::kDead)));
    EXPECT_EQ(feasibility.join_rule(), rcspp::JoinRule::Unspecified);

    rcspp::FiniteStateDominanceFunction compared;
    EXPECT_TRUE(compared.check_dominance(FiniteStateResource(1, 2.0), FiniteStateResource(1, 3.0)));
    EXPECT_FALSE(
        compared.check_dominance(FiniteStateResource(1, 3.0), FiniteStateResource(1, 2.0)));
    EXPECT_FALSE(
        compared.check_dominance(FiniteStateResource(0, 0.0), FiniteStateResource(1, 9.0)));
    rcspp::FiniteStateDominanceFunction through(rcspp::PenaltyComparison::ThroughTotalCost);
    EXPECT_TRUE(through.check_dominance(FiniteStateResource(1, 3.0), FiniteStateResource(1, 2.0)));
    EXPECT_FALSE(through.check_dominance(FiniteStateResource(0, 0.0), FiniteStateResource(1, 0.0)));
}

// ============================================================================
// The shortcut, on graphs
// ============================================================================

namespace finite_state_test {

/// @brief A random graph: arcs from lower to higher node ids (node 0 the source, the last node the
///        sink), a cost per arc, and the letters each arc stands for (one, or two in a row).
struct Instance {
        size_t nodes = 0;
        struct Arc {
                size_t origin;
                size_t destination;
                double cost;
                std::vector<int> letters;
        };
        std::vector<Arc> arcs;
};

inline Instance random_instance(std::mt19937& rng, int n_letters) {
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<int> cost(-5, 9);
    std::uniform_int_distribution<int> letter(0, n_letters - 1);
    Instance instance;
    instance.nodes = 7;
    for (size_t origin = 0; origin + 1 < instance.nodes; ++origin) {
        for (size_t destination = origin + 1; destination < instance.nodes; ++destination) {
            if (destination == origin + 1 || percent(rng) < 40) {
                std::vector<int> letters{letter(rng)};
                if (percent(rng) < 25) {
                    letters.push_back(letter(rng));
                }
                instance.arcs.push_back({origin, destination, double(cost(rng)), letters});
            }
        }
    }
    return instance;
}

/// @brief The cheapest path's cost plus its penalties, stepping @p machine through each arc's
///        letters, written independently of the functions under test.
inline double brute_force(const Instance& instance, const FiniteStateMachine& machine) {
    double best = kInfinity;
    auto visit = [&](auto&& self, size_t node, double cost, int state, double penalty) -> void {
        if (node + 1 == instance.nodes) {
            best = std::min(best, cost + penalty);
            return;
        }
        for (const auto& arc : instance.arcs) {
            if (arc.origin != node) {
                continue;
            }
            int next = state;
            double paid = penalty;
            for (const int letter : arc.letters) {
                const auto move = machine.step(letter, next);
                next = move.next;
                paid += move.penalty;
            }
            if (next != kDead) {
                self(self, arc.destination, cost + arc.cost, next, paid);
            }
        }
    };
    visit(visit, 0, 0.0, 0, 0.0);
    return best;
}

using ComponentWiseGraph = rcspp::ResourceGraph<RealResource, FiniteStateResource>;

/// @brief Registers @p machine on @p graph, comparing labels as @p options says: with the shortcut
///        on a graph from @c make_total_cost_graph, or when the machine has no penalty; otherwise
///        (a component-wise graph of the test's own, which the shortcut refuses) by hand, the
///        shortcut's functions with a dominance that compares the penalties.
template <typename GraphType>
void add_machine(GraphType& graph, const rcspp::SharedFiniteStateMachine& machine,
                 const rcspp::FiniteStateOptions& options = {}) {
    if (rcspp::is_total_cost_graph_v<GraphType> || !machine->has_penalties()) {
        rcspp::add_finite_state_resource(graph, machine, options);
        return;
    }
    rcspp::SharedFiniteStateReversal reversal;
    if (!options.sources.empty()) {
        reversal = rcspp::make_finite_state_reversal(*machine);
    }
    std::unique_ptr<rcspp::CostFunction<FiniteStateResource>> cost;
    if (reversal != nullptr) {
        cost = std::make_unique<rcspp::FiniteStateCostFunction>(reversal);
    } else {
        cost = std::make_unique<rcspp::PenaltyCostFunction<FiniteStateResource>>();
    }
    std::unique_ptr<rcspp::DominanceFunction<FiniteStateResource>> dominance;
    if (options.corrected_dominance) {
        int longest = 0;
        for (const auto& [node_id, letters] : options.letters_left) {
            longest = std::max(longest, letters);
        }
        dominance = std::make_unique<rcspp::CorrectedFiniteStateDominanceFunction>(
            rcspp::make_finite_state_corrections(*machine, longest),
            rcspp::PenaltyComparison::Compared,
            options.letters_left.empty()
                ? nullptr
                : std::make_shared<const std::map<size_t, int>>(options.letters_left),
            reversal);
    } else {
        dominance = std::make_unique<rcspp::FiniteStateDominanceFunction>(
            rcspp::PenaltyComparison::Compared,
            reversal);
    }
    std::unique_ptr<rcspp::FeasibilityFunction<FiniteStateResource>> feasibility;
    if (reversal != nullptr) {
        feasibility =
            std::make_unique<rcspp::LiveStateFeasibilityFunction>(reversal, options.sources);
    } else {
        feasibility = std::make_unique<rcspp::LiveStateFeasibilityFunction>();
    }
    graph.template add_resource<FiniteStateResource>(
        std::make_unique<rcspp::FiniteStateExtensionFunction>(machine, reversal),
        std::move(feasibility),
        std::move(cost),
        std::move(dominance));
}

inline std::unique_ptr<ComponentWiseGraph> make_component_wise_graph() {
    return std::make_unique<ComponentWiseGraph>(
        std::make_unique<rcspp::CompositionExtensionFunction<RealResource, FiniteStateResource>>(),
        std::make_unique<
            rcspp::CompositionFeasibilityFunction<RealResource, FiniteStateResource>>(),
        std::make_unique<rcspp::CompositionCostFunction<RealResource, FiniteStateResource>>(),
        std::make_unique<rcspp::CompositionDominanceFunction<RealResource, FiniteStateResource>>());
}

/// @brief Registers the cost and @p machine on @p graph, then @p instance's nodes and arcs, each
///        arc's value the letter of its word.
template <typename GraphType>
void build(GraphType& graph, const Instance& instance, FiniteStateMachine machine) {
    std::vector<int> letter_of;
    for (const auto& arc : instance.arcs) {
        letter_of.push_back(machine.word(arc.letters));
    }
    rcspp::presets::add_cost_resource<RealResource>(graph);
    add_machine(graph, rcspp::share_finite_state_machine(std::move(machine)));
    for (size_t node = 0; node < instance.nodes; ++node) {
        graph.add_node(node, node == 0, node + 1 == instance.nodes);
    }
    for (size_t index = 0; index < instance.arcs.size(); ++index) {
        const auto& arc = instance.arcs[index];
        graph.template add_arc<RealResource, FiniteStateResource>(
            std::make_tuple(std::make_tuple(arc.cost), std::make_tuple(letter_of[index])),
            arc.origin,
            arc.destination,
            arc.cost);
    }
}

inline double best_of(const rcspp::SolveResult& result) {
    double best = kInfinity;
    for (const auto& solution : result.solutions) {
        best = std::min(best, solution.cost);
    }
    return best;
}

}  // namespace finite_state_test

/// @brief Hard and soft random machines on random graphs (some arcs standing for two letters),
///        against every path: both label dominances, Simple and Pulling, preprocessing on and off,
///        a second solve of the same graph.
TEST(FiniteStateShortcut, SolvesMatchBruteForce) {
    namespace fst = finite_state_test;
    std::mt19937 rng(23);
    size_t feasible = 0;
    size_t compared = 0;
    for (int trial = 0; trial < 40; ++trial) {
        const bool soft = trial % 2 == 0;
        const auto machine = fst::random_machine(rng, 4, 3, 25, soft);
        const auto instance = fst::random_instance(rng, machine.n_letters());
        const double expected = fst::brute_force(instance, machine);
        feasible += std::isinf(expected) ? 0 : 1;
        for (const bool total_cost : {false, true}) {
            for (const bool preprocess : {false, true}) {
                auto check = [&](auto& graph, const std::string& how) {
                    fst::build(graph, instance, machine);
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
                            const std::string where = "trial " + std::to_string(trial) + ", " +
                                                      how + ", preprocess " +
                                                      std::to_string(preprocess);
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
                        rcspp::make_total_cost_graph<fst::RealResource, fst::FiniteStateResource>();
                    check(*graph, "total cost");
                } else {
                    auto graph = fst::make_component_wise_graph();
                    check(*graph, "component-wise");
                }
            }
        }
    }
    EXPECT_GE(feasible, 20U);
    EXPECT_GT(compared, 0U);
}

/// @brief The graph preprocessing keeps an arc whose letter kills the state one arc from the node
///        before it, but not the state the path brings: 0 -a-> 1 -c-> 2 -b-> 3, where `c` keeps
///        the state and `b` is forbidden in state 0 only.
TEST(FiniteStateShortcut, PreprocessingKeepsAPathWhoseStateDiffers) {
    namespace fst = finite_state_test;
    fst::FiniteStateMachine machine(2);
    const int a = machine.add_letter({{1, 0.0}, {1, 0.0}});
    const int c = machine.add_letter({{0, 0.0}, {1, 0.0}});
    const int b = machine.add_letter({{fst::kDead, 0.0}, {1, 0.0}});
    rcspp::ResourceGraph<fst::RealResource, fst::FiniteStateResource> graph;
    rcspp::presets::add_cost_resource<fst::RealResource>(graph);
    rcspp::add_finite_state_resource(graph, rcspp::share_finite_state_machine(std::move(machine)));
    for (size_t node = 0; node < 4; ++node) {
        graph.add_node(node, node == 0, node == 3);
    }
    graph.add_arc<fst::RealResource, fst::FiniteStateResource>({1.0, a}, 0, 1, 1.0);
    graph.add_arc<fst::RealResource, fst::FiniteStateResource>({1.0, c}, 1, 2, 1.0);
    graph.add_arc<fst::RealResource, fst::FiniteStateResource>({1.0, b}, 2, 3, 1.0);
    for (int round = 0; round < 2; ++round) {
        const auto result = graph.solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                                                 fst::kInfinity,
                                                                 true);
        ASSERT_EQ(result.solutions.size(), 1U) << "solve " << round;
        EXPECT_DOUBLE_EQ(result.solutions.front().cost, 3.0);
    }
    EXPECT_TRUE(graph.get_removed_arc_ids().empty());
}

/// @brief A hard machine's cost is known to be 0, so the solve can bound completions
///        (@c prune_by_threshold); a soft machine's penalty is not additive, so it cannot.
TEST(FiniteStateShortcut, AHardMachineCostsNothingASoftOneCharges) {
    namespace fst = finite_state_test;
    std::mt19937 rng(5);
    const auto hard = fst::random_machine(rng, 3, 2, 20, false);
    const auto soft = fst::random_machine(rng, 3, 2, 20, true);
    ASSERT_FALSE(hard.has_penalties());
    ASSERT_TRUE(soft.has_penalties());
    const auto instance = fst::random_instance(rng, std::min(hard.n_letters(), soft.n_letters()));
    rcspp::AlgorithmBaseParams params;
    params.prune_by_threshold = true;
    {
        auto graph = fst::make_component_wise_graph();
        fst::build(*graph, instance, hard);
        EXPECT_NO_THROW(
            static_cast<void>(graph->solve<rcspp::strategy::Simple>(params, 100.0, true)));
    }
    {
        auto graph = fst::make_component_wise_graph();
        fst::build(*graph, instance, soft);
        EXPECT_THROW(static_cast<void>(graph->solve<rcspp::strategy::Simple>(params, 100.0, true)),
                     std::invalid_argument);
    }
}

/// @brief Forward only: the model checks refuse backward and bidirectional searches, and the
///        shortcut a null machine.
TEST(FiniteStateShortcut, IsForwardOnly) {
    namespace fst = finite_state_test;
    std::mt19937 rng(3);
    const auto machine = fst::random_machine(rng, 3, 2, 10, false);
    const auto instance = fst::random_instance(rng, machine.n_letters());
    rcspp::ResourceGraph<fst::RealResource, fst::FiniteStateResource> graph;
    fst::build(graph, instance, machine);
    EXPECT_TRUE(graph.check_model(rcspp::SearchDirection::Forward).ok());
    EXPECT_FALSE(graph.check_model(rcspp::SearchDirection::Backward).ok());
    EXPECT_FALSE(graph.check_model(rcspp::SearchDirection::Bidirectional).ok());
    rcspp::ResourceGraph<fst::RealResource, fst::FiniteStateResource> empty;
    EXPECT_THROW(rcspp::add_finite_state_resource(empty, nullptr), std::invalid_argument);
}

/// @brief A soft machine on a graph whose cost would ignore its penalties is refused, naming the
///        fix; a hard one is accepted on any graph.
TEST(FiniteStateShortcut, RefusesASoftMachineOnAGraphWhoseCostIgnoresIt) {
    namespace fst = finite_state_test;
    std::mt19937 rng(11);
    const auto soft = rcspp::share_finite_state_machine(fst::random_machine(rng, 3, 2, 20, true));
    const auto hard = rcspp::share_finite_state_machine(fst::random_machine(rng, 3, 2, 20, false));
    ASSERT_TRUE(soft->has_penalties());
    ASSERT_FALSE(hard->has_penalties());
    rcspp::ResourceGraph<fst::RealResource, fst::FiniteStateResource> plain;
    try {
        rcspp::add_finite_state_resource(plain, soft);
        ADD_FAILURE() << "not refused";
    } catch (const std::invalid_argument& error) {
        EXPECT_NE(std::string(error.what()).find("make_total_cost_graph"), std::string::npos)
            << error.what();
    }
    EXPECT_THROW(rcspp::add_finite_state_resource(*fst::make_component_wise_graph(), soft),
                 std::invalid_argument);
    EXPECT_NO_THROW(rcspp::add_finite_state_resource(plain, hard));
    auto total = rcspp::make_total_cost_graph<fst::RealResource, fst::FiniteStateResource>();
    EXPECT_NO_THROW(rcspp::add_finite_state_resource(*total, soft));
    // Held as a ResourceGraph, the same kind of graph is refused: the check reads the type.
    auto other = rcspp::make_total_cost_graph<fst::RealResource, fst::FiniteStateResource>();
    rcspp::ResourceGraph<fst::RealResource, fst::FiniteStateResource>& as_base = *other;
    try {
        rcspp::add_finite_state_resource(as_base, soft);
        ADD_FAILURE() << "not refused";
    } catch (const std::invalid_argument& error) {
        EXPECT_NE(std::string(error.what()).find("TotalCostResourceGraph"), std::string::npos)
            << error.what();
    }
}
