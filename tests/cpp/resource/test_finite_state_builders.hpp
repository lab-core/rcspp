// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// L3: builders of common finite-state machines (bounded runs, period counts, period runs,
// forbidden sequences) and their shortcuts. Needs test_finite_state.hpp (its random graphs).

#include <gtest/gtest.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstddef>
#include <functional>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

namespace finite_state_builders_test {

using rcspp::CountBounds;
using rcspp::FiniteStateMachine;
using rcspp::RunOptions;
using IntPenalty = rcspp::SharedPenalty<int>;
using Word = std::vector<int>;  // a builder's symbols
/// What a word costs, or none when it is infeasible.
using Simulator = std::function<std::optional<double>(const Word&)>;

inline constexpr int kDead = FiniteStateMachine::kDead;

// The builders' symbols, in their letters' order.
enum RunSymbol : int { kCount, kReset, kRunKeep, kRunSymbols };
enum PeriodSymbol : int { kWork, kClose, kEnd, kPeriodKeep, kPeriodSymbols };

inline auto letters_of(const rcspp::RunLetters& letters) -> std::vector<int> {
    return {letters.count, letters.reset, letters.keep};
}
inline auto letters_of(const rcspp::PeriodLetters& letters) -> std::vector<int> {
    return {letters.work, letters.close, letters.end, letters.keep};
}
inline auto letters_of(const rcspp::SequenceLetters& letters) -> std::vector<int> {
    auto all = letters.symbols;
    all.push_back(letters.keep);
    return all;
}

/// @brief What @p machine charges on @p word, each symbol its letter; none when it dies.
inline auto run(const FiniteStateMachine& machine, const std::vector<int>& letter_of,
                const Word& word) -> std::optional<double> {
    int state = 0;
    double paid = 0.0;
    for (const int symbol : word) {
        const auto move = machine.step(letter_of[static_cast<size_t>(symbol)], state);
        if (move.next == kDead) {
            return std::nullopt;
        }
        state = move.next;
        paid += move.penalty;
    }
    return paid;
}

inline auto random_penalty(std::mt19937& rng) -> IntPenalty {
    std::uniform_int_distribution<int> kind(0, 6);
    std::uniform_int_distribution<int> cost(1, 9);
    std::uniform_int_distribution<int> limit(1, 2);
    switch (kind(rng)) {
        case 0:
        case 1:
            return rcspp::Penalty<int>::hard();
        case 2:
            return rcspp::LinearPenalty<int>::make(cost(rng));
        case 3:
            return rcspp::LinearPenalty<int>::make(cost(rng), limit(rng));
        case 4: {
            const double first = cost(rng);
            return rcspp::PiecewiseLinearPenalty<int>::make(
                {{.slope = first, .up_to = 1}, {.slope = first + cost(rng)}});
        }
        case 5:  // a cost per unit that keeps growing, so a limit
            return rcspp::QuadraticPenalty<int>::make(cost(rng), 0.0, limit(rng) + 1);
        default:  // the first unit free
            return rcspp::PiecewiseLinearPenalty<int>::make(
                {{.slope = 0.0, .up_to = 1}, {.slope = double(cost(rng))}});
    }
}

inline auto random_bounds(std::mt19937& rng) -> CountBounds {
    std::uniform_int_distribution<int> lower(0, 3);
    std::uniform_int_distribution<int> width(0, 3);
    std::uniform_int_distribution<int> percent(0, 99);
    CountBounds bounds;
    bounds.lower = lower(rng);
    bounds.upper = percent(rng) < 15 ? INT_MAX : bounds.lower + width(rng);
    bounds.below = random_penalty(rng);
    bounds.above = random_penalty(rng);
    return bounds;
}

inline auto random_options(std::mt19937& rng) -> RunOptions {
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<int> length(0, 6);
    return {.enforce_lower_at_start = percent(rng) < 50,
            .initial_length = percent(rng) < 50 ? 0 : length(rng)};
}

inline auto random_word(std::mt19937& rng, int n_symbols, int max_length) -> Word {
    std::uniform_int_distribution<int> length(0, max_length);
    std::uniform_int_distribution<int> symbol(0, n_symbols - 1);
    Word word(static_cast<size_t>(length(rng)));
    for (int& letter : word) {
        letter = symbol(rng);
    }
    return word;
}

// ---- Simulations, written from the builders' documented rules on whole runs and counts.

/// @brief The cost of an excess of @p excess, as a real number.
inline auto f(const IntPenalty& penalty, double excess) -> double {
    return penalty->cost(excess);
}

inline auto simulate_runs(const CountBounds& bounds, const RunOptions& options, const Word& word)
    -> std::optional<double> {
    long long length = options.initial_length;
    long long start = options.initial_length;  // what the run's maximum has already charged
    bool first = true;
    double paid = 0.0;
    auto upper_part = [&] {
        return f(bounds.above, double(length - bounds.upper)) -
               f(bounds.above, double(start - bounds.upper));
    };
    for (const int symbol : word) {
        if (symbol == kCount) {
            ++length;
            if (!bounds.above->allows(double(length - bounds.upper))) {
                return std::nullopt;
            }
        } else if (symbol == kReset) {
            paid += upper_part();
            const bool exempt = first && !options.enforce_lower_at_start;
            if (length >= 1 && !exempt) {
                if (!bounds.below->allows(double(bounds.lower - length))) {
                    return std::nullopt;
                }
                paid += f(bounds.below, double(bounds.lower - length));
            }
            length = 0;
            start = 0;
            first = false;
        }
    }
    return paid + upper_part();
}

inline auto simulate_period_count(const CountBounds& bounds, const Word& word)
    -> std::optional<double> {
    long long count = 0;
    bool counted = false;
    double paid = 0.0;
    for (const int symbol : word) {
        if (symbol == kWork && !counted) {
            counted = true;
            ++count;
            if (!bounds.above->allows(double(count - bounds.upper))) {
                return std::nullopt;
            }
        } else if (symbol == kClose) {
            counted = false;
        } else if (symbol == kEnd) {
            if (!bounds.below->allows(double(bounds.lower - count))) {
                return std::nullopt;
            }
            // The minimum is checked, and the count starts over.
            paid += f(bounds.below, double(bounds.lower - count)) +
                    f(bounds.above, double(count - bounds.upper));
            count = 0;
            counted = false;
        }
    }
    return paid + f(bounds.above, double(count - bounds.upper));
}

inline auto simulate_period_runs(const CountBounds& bounds, const RunOptions& options,
                                 const Word& word) -> std::optional<double> {
    long long length = options.initial_length;
    long long start = options.initial_length;
    bool counted = false;
    bool first = true;
    double paid = 0.0;
    auto upper_part = [&] {
        return f(bounds.above, double(length - bounds.upper)) -
               f(bounds.above, double(start - bounds.upper));
    };
    auto end_run = [&]() -> bool {
        paid += upper_part();
        const bool exempt = first && !options.enforce_lower_at_start;
        if (length >= 1 && !exempt) {
            if (!bounds.below->allows(double(bounds.lower - length))) {
                return false;
            }
            paid += f(bounds.below, double(bounds.lower - length));
        }
        length = 0;
        start = 0;
        counted = false;
        first = false;
        return true;
    };
    for (const int symbol : word) {
        if (symbol == kWork && !counted) {
            counted = true;
            ++length;
            if (!bounds.above->allows(double(length - bounds.upper))) {
                return std::nullopt;
            }
        } else if (symbol == kClose && counted) {
            counted = false;
        } else if (symbol == kClose || symbol == kEnd) {
            if (!end_run()) {
                return std::nullopt;
            }
        }
    }
    return paid + upper_part();
}

/// @brief Counts the occurrences by looking at the last symbols after each one (keep skipped).
inline auto simulate_sequence(const std::vector<std::set<int>>& elements, int alphabet_size,
                              const IntPenalty& penalty, const Word& word)
    -> std::optional<double> {
    Word seen;
    long long occurrences = 0;
    for (const int symbol : word) {
        if (symbol == alphabet_size) {
            continue;
        }
        seen.push_back(symbol);
        if (seen.size() < elements.size()) {
            continue;
        }
        const size_t from = seen.size() - elements.size();
        bool occurs = true;
        for (size_t i = 0; i < elements.size(); ++i) {
            occurs = occurs && elements[i].contains(seen[from + i]);
        }
        if (occurs) {
            ++occurrences;
            if (!penalty->allows(double(occurrences))) {
                return std::nullopt;
            }
        }
    }
    return f(penalty, double(occurrences));
}

inline auto random_sequence(std::mt19937& rng, int alphabet_size) -> std::vector<std::set<int>> {
    std::uniform_int_distribution<int> length(1, 4);
    std::uniform_int_distribution<int> symbol(0, alphabet_size - 1);
    std::uniform_int_distribution<int> extra(0, 2);
    std::vector<std::set<int>> elements(static_cast<size_t>(length(rng)));
    for (auto& element : elements) {
        element.insert(symbol(rng));
        for (int more = extra(rng); more > 0; --more) {
            element.insert(symbol(rng));
        }
    }
    return elements;
}

/// @brief Expects @p machine and @p simulate to agree on @p n_words random words.
inline void expect_agree(std::mt19937& rng, const FiniteStateMachine& machine,
                         const std::vector<int>& letter_of, const Simulator& simulate,
                         const std::string& where, size_t* feasible, int n_words = 300) {
    for (int trial = 0; trial < n_words; ++trial) {
        const Word word = random_word(rng, static_cast<int>(letter_of.size()), 12);
        const auto expected = simulate(word);
        const auto found = run(machine, letter_of, word);
        ASSERT_EQ(found.has_value(), expected.has_value()) << where << ", word " << trial;
        if (expected.has_value()) {
            EXPECT_NEAR(*found, *expected, 1e-9) << where << ", word " << trial;
            ++*feasible;
        }
    }
}

}  // namespace finite_state_builders_test

/// @brief Random bounds (hard, soft, limited, piecewise, no maximum) and options (the first run
///        exempt or not, a history): the machine against a simulation on whole runs.
TEST(FiniteStateBuilders, BoundedRunsMatchASimulation) {
    namespace fsb = finite_state_builders_test;
    std::mt19937 rng(31);
    size_t feasible = 0;
    for (int trial = 0; trial < 80; ++trial) {
        const auto bounds = fsb::random_bounds(rng);
        const auto options = fsb::random_options(rng);
        const auto built = rcspp::make_bounded_runs(bounds, options);
        fsb::expect_agree(
            rng,
            built.machine,
            fsb::letters_of(built.letters),
            [&](const fsb::Word& word) { return fsb::simulate_runs(bounds, options, word); },
            "trial " + std::to_string(trial),
            &feasible);
    }
    EXPECT_GE(feasible, 8000U);
}

TEST(FiniteStateBuilders, PeriodCountMatchesASimulation) {
    namespace fsb = finite_state_builders_test;
    std::mt19937 rng(37);
    size_t feasible = 0;
    for (int trial = 0; trial < 80; ++trial) {
        const auto bounds = fsb::random_bounds(rng);
        const auto built = rcspp::make_period_count(bounds);
        fsb::expect_agree(
            rng,
            built.machine,
            fsb::letters_of(built.letters),
            [&](const fsb::Word& word) { return fsb::simulate_period_count(bounds, word); },
            "trial " + std::to_string(trial),
            &feasible);
    }
    EXPECT_GE(feasible, 8000U);
}

TEST(FiniteStateBuilders, PeriodRunsMatchASimulation) {
    namespace fsb = finite_state_builders_test;
    std::mt19937 rng(41);
    size_t feasible = 0;
    for (int trial = 0; trial < 80; ++trial) {
        const auto bounds = fsb::random_bounds(rng);
        const auto options = fsb::random_options(rng);
        const auto built = rcspp::make_period_runs(bounds, options);
        fsb::expect_agree(
            rng,
            built.machine,
            fsb::letters_of(built.letters),
            [&](const fsb::Word& word) { return fsb::simulate_period_runs(bounds, options, word); },
            "trial " + std::to_string(trial),
            &feasible);
    }
    EXPECT_GE(feasible, 8000U);
}

/// @brief Random sequences of 1 to 4 elements over 2 to 4 symbols, elements of one to three
///        symbols: the prefix automaton against counting the occurrences at each symbol.
TEST(FiniteStateBuilders, ForbiddenSequenceMatchesASimulation) {
    namespace fsb = finite_state_builders_test;
    std::mt19937 rng(43);
    std::uniform_int_distribution<int> alphabet(2, 4);
    size_t feasible = 0;
    for (int trial = 0; trial < 120; ++trial) {
        const int alphabet_size = alphabet(rng);
        const auto elements = fsb::random_sequence(rng, alphabet_size);
        const auto penalty = fsb::random_penalty(rng);
        const auto built = rcspp::make_forbidden_sequence(elements, alphabet_size, penalty);
        fsb::expect_agree(
            rng,
            built.machine,
            fsb::letters_of(built.letters),
            [&](const fsb::Word& word) {
                return fsb::simulate_sequence(elements, alphabet_size, penalty, word);
            },
            "trial " + std::to_string(trial),
            &feasible);
    }
    EXPECT_GE(feasible, 12000U);
}

/// @brief UI's `3,hard,5,80`: a run of 3 to 5 days, the minimum hard, each day past 5 costs 80.
TEST(FiniteStateBuilders, ARunByHand) {
    namespace fsb = finite_state_builders_test;
    const CountBounds bounds{.lower = 3,
                             .upper = 5,
                             .above = rcspp::LinearPenalty<int>::make(80.0)};
    const auto built = rcspp::make_bounded_runs(bounds);
    const auto letter_of = fsb::letters_of(built.letters);
    EXPECT_EQ(built.machine.n_states(), 6);  // lengths 0 .. 5
    EXPECT_TRUE(built.machine.has_penalties());
    using fsb::kCount;
    using fsb::kReset;
    using fsb::kRunKeep;
    EXPECT_EQ(fsb::run(built.machine, letter_of, {kCount, kCount, kCount, kReset}), 0.0);
    EXPECT_EQ(fsb::run(built.machine, letter_of, {kCount, kCount, kReset}), std::nullopt);
    EXPECT_EQ(fsb::run(built.machine, letter_of, {kCount, kRunKeep, kCount, kCount, kReset}), 0.0);
    EXPECT_EQ(fsb::run(built.machine, letter_of, {kReset, kReset}), 0.0);  // no run, no minimum
    const fsb::Word seven(7, kCount);
    EXPECT_EQ(fsb::run(built.machine, letter_of, seven), 160.0);  // paid as the run grows
    // The first run exempt from the minimum, and a history of 4 days.
    const auto exempt =
        rcspp::make_bounded_runs(bounds, {.enforce_lower_at_start = false, .initial_length = 4});
    const auto exempt_letters = fsb::letters_of(exempt.letters);
    EXPECT_EQ(fsb::run(exempt.machine, exempt_letters, {kCount, kCount, kReset}), 80.0);
    EXPECT_EQ(fsb::run(exempt.machine, exempt_letters, {kReset, kCount, kReset}), std::nullopt);
    // A hard maximum: a hard machine, no penalty anywhere.
    const auto hard = rcspp::make_bounded_runs({.lower = 3, .upper = 5});
    EXPECT_FALSE(hard.machine.has_penalties());
    EXPECT_EQ(fsb::run(hard.machine, fsb::letters_of(hard.letters), fsb::Word(6, kCount)),
              std::nullopt);
}

/// @brief Weekends of three days (Friday to Sunday): a count and runs of them, by hand.
TEST(FiniteStateBuilders, PeriodsByHand) {
    namespace fsb = finite_state_builders_test;
    using fsb::kClose;
    using fsb::kEnd;
    using fsb::kPeriodKeep;
    using fsb::kWork;
    // At most 1 weekend worked, each more costs 10; at least 1, each missing costs 7.
    const auto count = rcspp::make_period_count({.lower = 1,
                                                 .below = rcspp::LinearPenalty<int>::make(7.0),
                                                 .upper = 1,
                                                 .above = rcspp::LinearPenalty<int>::make(10.0)});
    const auto count_letters = fsb::letters_of(count.letters);
    // Two days of one weekend count once; a second weekend costs 10.
    EXPECT_EQ(fsb::run(count.machine, count_letters, {kWork, kWork, kClose, kEnd}), 0.0);
    EXPECT_EQ(fsb::run(count.machine, count_letters, {kWork, kClose, kPeriodKeep, kWork, kEnd}),
              10.0);
    EXPECT_EQ(fsb::run(count.machine, count_letters, {kPeriodKeep, kClose, kEnd}), 7.0);
    // Runs of 2 weekends in a row at most (hard), at least 2 (each missing costs 4).
    const auto runs = rcspp::make_period_runs(
        {.lower = 2, .below = rcspp::LinearPenalty<int>::make(4.0), .upper = 2});
    const auto run_letters = fsb::letters_of(runs.letters);
    EXPECT_EQ(fsb::run(runs.machine, run_letters, {kWork, kClose, kWork, kClose, kClose}), 0.0);
    EXPECT_EQ(fsb::run(runs.machine, run_letters, {kWork, kClose, kClose}), 4.0);
    EXPECT_EQ(fsb::run(runs.machine, run_letters, {kWork, kClose, kWork, kClose, kWork}),
              std::nullopt);
    EXPECT_EQ(fsb::run(runs.machine, run_letters, {kClose, kWork, kEnd}), 4.0);
}

/// @brief No early shift after a night, by hand; overlapping occurrences; sets of symbols.
TEST(FiniteStateBuilders, ASequenceByHand) {
    namespace fsb = finite_state_builders_test;
    enum : int { kEarly, kLate, kNight, kOff, kKeep };
    const auto hard =
        rcspp::make_forbidden_sequence({{kNight}, {kEarly}}, 4, rcspp::Penalty<int>::hard());
    const auto hard_letters = fsb::letters_of(hard.letters);
    EXPECT_FALSE(hard.machine.has_penalties());
    EXPECT_EQ(fsb::run(hard.machine, hard_letters, {kEarly, kNight, kOff, kEarly}), 0.0);
    EXPECT_EQ(fsb::run(hard.machine, hard_letters, {kNight, kNight, kEarly}), std::nullopt);
    EXPECT_EQ(fsb::run(hard.machine, hard_letters, {kNight, kKeep, kEarly}), std::nullopt);
    // Symbols in no element move alike: one letter.
    EXPECT_EQ(hard.letters.symbols[kLate], hard.letters.symbols[kOff]);
    // Two nights in a row cost 2 each time: three nights hold two.
    const auto nights = rcspp::make_forbidden_sequence({{kNight}, {kNight}},
                                                       4,
                                                       rcspp::LinearPenalty<int>::make(2.0));
    EXPECT_EQ(fsb::run(nights.machine, fsb::letters_of(nights.letters), {kNight, kNight, kNight}),
              4.0);
    // A single day off between worked days, at most once (the second is forbidden).
    const std::set<int> worked{kEarly, kLate, kNight};
    const auto single_off = rcspp::make_forbidden_sequence({worked, {kOff}, worked},
                                                           4,
                                                           rcspp::LinearPenalty<int>::make(3.0, 1));
    const auto off_letters = fsb::letters_of(single_off.letters);
    EXPECT_EQ(fsb::run(single_off.machine, off_letters, {kLate, kOff, kEarly, kOff, kOff}), 3.0);
    EXPECT_EQ(fsb::run(single_off.machine, off_letters, {kLate, kOff, kEarly, kOff, kNight}),
              std::nullopt);
}

/// @brief A machine counts an excess up to where a further unit changes nothing: the penalty's
///        limit, or where its cost per unit stops changing (@c Penalty::constant_rate_from). A
///        penalty whose cost per unit keeps growing needs a limit, or the builders refuse it.
TEST(FiniteStateBuilders, ACostPerUnitThatKeepsGrowingNeedsALimit) {
    namespace fsb = finite_state_builders_test;
    using fsb::kCount;
    const fsb::Word five(5, kCount);
    // 1 per unit for the first 2 units of excess, 3 per unit beyond: counted up to an excess of 2.
    const auto steeper =
        rcspp::make_bounded_runs({.upper = 1,
                                  .above = rcspp::PiecewiseLinearPenalty<int>::make(
                                      {{.slope = 1.0, .up_to = 2}, {.slope = 3.0}})});
    EXPECT_EQ(fsb::run(steeper.machine, fsb::letters_of(steeper.letters), five), 8.0);
    // A quadratic excess up to 3: units cost 1, 3, 5, and a fourth is refused.
    const auto quadratic = rcspp::make_bounded_runs(
        {.upper = 2, .above = rcspp::QuadraticPenalty<int>::make(1.0, 0.0, 3)});
    const auto quadratic_letters = fsb::letters_of(quadratic.letters);
    EXPECT_EQ(fsb::run(quadratic.machine, quadratic_letters, five), 9.0);
    EXPECT_EQ(fsb::run(quadratic.machine, quadratic_letters, fsb::Word(6, kCount)), std::nullopt);
    // Without a limit, refused, naming the fix.
    try {
        static_cast<void>(rcspp::make_bounded_runs(
            {.upper = 2, .above = rcspp::QuadraticPenalty<int>::make(1.0)}));
        ADD_FAILURE() << "not refused";
    } catch (const std::invalid_argument& error) {
        EXPECT_NE(std::string(error.what()).find("up_to"), std::string::npos) << error.what();
    }
    EXPECT_THROW(
        static_cast<void>(
            rcspp::make_forbidden_sequence({{0}}, 1, rcspp::QuadraticPenalty<int>::make(1.0))),
        std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rcspp::make_forbidden_sequence({{0}}, 1, nullptr)),
                 std::invalid_argument);
}

TEST(FiniteStateBuilders, RefuseWhatIsNotARule) {
    namespace fsb = finite_state_builders_test;
    EXPECT_THROW(static_cast<void>(rcspp::make_bounded_runs({.lower = 4, .upper = 3})),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rcspp::make_period_count({.lower = -1, .upper = 3})),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rcspp::make_period_runs({.upper = 3}, {.initial_length = -1})),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rcspp::make_bounded_runs(
                     {.upper = INT_MAX - 1, .above = rcspp::LinearPenalty<int>::make(1.0, 5)})),
                 std::invalid_argument);
    const auto hard = rcspp::Penalty<int>::hard();
    EXPECT_THROW(static_cast<void>(rcspp::make_forbidden_sequence({}, 2, hard)),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rcspp::make_forbidden_sequence({{0}, {}}, 2, hard)),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rcspp::make_forbidden_sequence({{0}, {2}}, 2, hard)),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rcspp::make_forbidden_sequence({{-1}}, 2, hard)),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rcspp::make_forbidden_sequence({{0}}, 0, hard)),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(rcspp::make_forbidden_sequence(
                     std::vector<std::set<int>>(31, std::set<int>{0}),
                     1,
                     hard)),
                 std::invalid_argument);
}

namespace finite_state_builders_test {

/// @brief A rule as a test registers it: on a graph, returning each symbol's letter (single
///        symbol arcs), or, with words, building the machine, adding each arc's word and
///        registering it (then `letter_of_arc` is filled).
struct Rule {
        std::string name;
        int n_symbols = 0;
        Simulator simulate;
        /// The shortcut, on a graph from @c make_total_cost_graph (on a component-wise graph, the
        /// shortcut refuses a soft rule): registers the rule, returns each symbol's letter.
        std::function<std::vector<int>(
            rcspp::TotalCostResourceGraph<rcspp::RealResource, rcspp::FiniteStateResource>&)>
            total_cost;
        /// The builder: the machine and each symbol's letter.
        std::function<std::pair<FiniteStateMachine, std::vector<int>>()> build;
};

/// @brief The cheapest path's cost plus what the simulation charges its symbols.
inline auto brute_force(const finite_state_test::Instance& instance, const Simulator& simulate)
    -> double {
    double best = finite_state_test::kInfinity;
    Word word;
    auto visit = [&](auto&& self, size_t node, double cost) -> void {
        if (node + 1 == instance.nodes) {
            if (const auto paid = simulate(word); paid.has_value()) {
                best = std::min(best, cost + *paid);
            }
            return;
        }
        for (const auto& arc : instance.arcs) {
            if (arc.origin == node) {
                word.insert(word.end(), arc.letters.begin(), arc.letters.end());
                self(self, arc.destination, cost + arc.cost);
                word.resize(word.size() - arc.letters.size());
            }
        }
    };
    visit(visit, 0, 0.0);
    return best;
}

/// @brief Adds the cost resource, @p register_rule's rule, then @p instance's nodes and arcs, each
///        arc's value from @p letter_of_arc.
template <typename GraphType, typename Register>
void build_graph(GraphType& graph, const finite_state_test::Instance& instance,
                 Register&& register_rule) {
    rcspp::presets::add_cost_resource<rcspp::RealResource>(graph);
    const std::vector<int> letter_of_arc = register_rule(graph);
    for (size_t node = 0; node < instance.nodes; ++node) {
        graph.add_node(node, node == 0, node + 1 == instance.nodes);
    }
    for (size_t index = 0; index < instance.arcs.size(); ++index) {
        const auto& arc = instance.arcs[index];
        graph.template add_arc<rcspp::RealResource, rcspp::FiniteStateResource>(
            std::make_tuple(std::make_tuple(arc.cost), std::make_tuple(letter_of_arc[index])),
            arc.origin,
            arc.destination,
            arc.cost);
    }
}

/// @brief Solves @p graph with Simple and Pulling, twice, and expects @p expected each time.
template <typename GraphType>
void expect_solves(GraphType& graph, double expected, bool preprocess, const std::string& where,
                   size_t* compared) {
    for (int round = 0; round < 2; ++round) {
        for (const double found :
             {finite_state_test::best_of(
                  graph.template solve<rcspp::strategy::Simple>(rcspp::AlgorithmBaseParams{},
                                                                finite_state_test::kInfinity,
                                                                preprocess)),
              finite_state_test::best_of(
                  graph.template solve<rcspp::strategy::Pulling>(rcspp::AlgorithmBaseParams{},
                                                                 finite_state_test::kInfinity,
                                                                 preprocess))}) {
            if (std::isinf(expected)) {
                EXPECT_TRUE(std::isinf(found)) << where;
            } else {
                EXPECT_NEAR(found, expected, 1e-9) << where;
            }
            ++*compared;
        }
    }
}

/// @brief @p make_rule's random rules on random graphs, against every path: on arcs of one symbol,
///        the shortcut (total-cost dominance) and the builder registered by hand (component-wise);
///        the builder with words on arcs of one or two; preprocessing on and off.
template <typename MakeRule>
void expect_rules_solve(std::mt19937& rng, MakeRule make_rule, int n_trials) {
    size_t feasible = 0;
    size_t compared = 0;
    for (int trial = 0; trial < n_trials; ++trial) {
        const Rule rule = make_rule(rng);
        for (const bool words : {false, true}) {
            auto instance = finite_state_test::random_instance(rng, rule.n_symbols);
            if (!words) {
                for (auto& arc : instance.arcs) {
                    arc.letters.resize(1);
                }
            }
            const double expected = brute_force(instance, rule.simulate);
            feasible += std::isinf(expected) ? 0 : 1;
            auto letters_of_arcs = [&](const std::vector<int>& letter_of) {
                std::vector<int> letter_of_arc;
                for (const auto& arc : instance.arcs) {
                    letter_of_arc.push_back(letter_of[static_cast<size_t>(arc.letters[0])]);
                }
                return letter_of_arc;
            };
            auto with_words = [&](auto& graph) {
                auto [machine, letter_of] = rule.build();
                std::vector<int> letter_of_arc;
                for (const auto& arc : instance.arcs) {
                    std::vector<int> letters;
                    for (const int symbol : arc.letters) {
                        letters.push_back(letter_of[static_cast<size_t>(symbol)]);
                    }
                    letter_of_arc.push_back(machine.word(letters));
                }
                finite_state_test::add_machine(
                    graph,
                    rcspp::share_finite_state_machine(std::move(machine)));
                return letter_of_arc;
            };
            for (const bool preprocess : {false, true}) {
                const std::string where = rule.name + ", trial " + std::to_string(trial) +
                                          (words ? ", words" : ", shortcut") + ", preprocess " +
                                          std::to_string(preprocess);
                auto component_wise = finite_state_test::make_component_wise_graph();
                auto total_cost =
                    rcspp::make_total_cost_graph<rcspp::RealResource, rcspp::FiniteStateResource>();
                if (words) {
                    build_graph(*component_wise, instance, with_words);
                    build_graph(*total_cost, instance, with_words);
                } else {
                    build_graph(*component_wise, instance, [&](auto& graph) {
                        auto [machine, letter_of] = rule.build();
                        finite_state_test::add_machine(
                            graph,
                            rcspp::share_finite_state_machine(std::move(machine)));
                        return letters_of_arcs(letter_of);
                    });
                    build_graph(*total_cost, instance, [&](auto& graph) {
                        return letters_of_arcs(rule.total_cost(graph));
                    });
                }
                expect_solves(*component_wise,
                              expected,
                              preprocess,
                              where + ", component-wise",
                              &compared);
                expect_solves(*total_cost, expected, preprocess, where + ", total cost", &compared);
            }
        }
    }
    EXPECT_GE(feasible, static_cast<size_t>(n_trials));  // about half of the instances
    EXPECT_GT(compared, 0U);
}

}  // namespace finite_state_builders_test

TEST(FiniteStateBuilderShortcuts, BoundedRunsSolveAsBruteForce) {
    namespace fsb = finite_state_builders_test;
    std::mt19937 rng(47);
    fsb::expect_rules_solve(
        rng,
        [](std::mt19937& generator) {
            const auto bounds = fsb::random_bounds(generator);
            const auto options = fsb::random_options(generator);
            auto shortcut = [=](auto& graph) {
                return fsb::letters_of(rcspp::add_bounded_runs_resource(graph, bounds, options));
            };
            return fsb::Rule{.name = "bounded runs",
                             .n_symbols = fsb::kRunSymbols,
                             .simulate =
                                 [=](const fsb::Word& word) {
                                     return fsb::simulate_runs(bounds, options, word);
                                 },
                             .total_cost = shortcut,
                             .build =
                                 [=] {
                                     auto built = rcspp::make_bounded_runs(bounds, options);
                                     return std::pair{std::move(built.machine),
                                                      fsb::letters_of(built.letters)};
                                 }};
        },
        16);
}

TEST(FiniteStateBuilderShortcuts, PeriodCountSolvesAsBruteForce) {
    namespace fsb = finite_state_builders_test;
    std::mt19937 rng(53);
    fsb::expect_rules_solve(
        rng,
        [](std::mt19937& generator) {
            const auto bounds = fsb::random_bounds(generator);
            auto shortcut = [=](auto& graph) {
                return fsb::letters_of(rcspp::add_period_count_resource(graph, bounds));
            };
            return fsb::Rule{
                .name = "period count",
                .n_symbols = fsb::kPeriodSymbols,
                .simulate =
                    [=](const fsb::Word& word) { return fsb::simulate_period_count(bounds, word); },
                .total_cost = shortcut,
                .build =
                    [=] {
                        auto built = rcspp::make_period_count(bounds);
                        return std::pair{std::move(built.machine), fsb::letters_of(built.letters)};
                    }};
        },
        16);
}

TEST(FiniteStateBuilderShortcuts, PeriodRunsSolveAsBruteForce) {
    namespace fsb = finite_state_builders_test;
    std::mt19937 rng(59);
    fsb::expect_rules_solve(
        rng,
        [](std::mt19937& generator) {
            const auto bounds = fsb::random_bounds(generator);
            const auto options = fsb::random_options(generator);
            auto shortcut = [=](auto& graph) {
                return fsb::letters_of(rcspp::add_period_runs_resource(graph, bounds, options));
            };
            return fsb::Rule{.name = "period runs",
                             .n_symbols = fsb::kPeriodSymbols,
                             .simulate =
                                 [=](const fsb::Word& word) {
                                     return fsb::simulate_period_runs(bounds, options, word);
                                 },
                             .total_cost = shortcut,
                             .build =
                                 [=] {
                                     auto built = rcspp::make_period_runs(bounds, options);
                                     return std::pair{std::move(built.machine),
                                                      fsb::letters_of(built.letters)};
                                 }};
        },
        16);
}

TEST(FiniteStateBuilderShortcuts, ForbiddenSequenceSolvesAsBruteForce) {
    namespace fsb = finite_state_builders_test;
    std::mt19937 rng(61);
    fsb::expect_rules_solve(
        rng,
        [](std::mt19937& generator) {
            const int alphabet_size = 3;
            const auto elements = fsb::random_sequence(generator, alphabet_size);
            const auto penalty = fsb::random_penalty(generator);
            auto shortcut = [=](auto& graph) {
                return fsb::letters_of(rcspp::add_forbidden_sequence_resource(graph,
                                                                              elements,
                                                                              alphabet_size,
                                                                              penalty));
            };
            return fsb::Rule{
                .name = "forbidden sequence",
                .n_symbols = alphabet_size + 1,
                .simulate =
                    [=](const fsb::Word& word) {
                        return fsb::simulate_sequence(elements, alphabet_size, penalty, word);
                    },
                .total_cost = shortcut,
                .build =
                    [=] {
                        auto built =
                            rcspp::make_forbidden_sequence(elements, alphabet_size, penalty);
                        return std::pair{std::move(built.machine), fsb::letters_of(built.letters)};
                    }};
        },
        16);
}

/// @brief A hard rule's machine charges nothing, so its shortcut registers a zero cost: the
///        completion bound (prune_by_threshold) accepts it; a soft rule's is refused.
TEST(FiniteStateBuilderShortcuts, AHardRuleCostsNothing) {
    namespace fsb = finite_state_builders_test;
    auto build = [](bool soft) {
        auto graph =
            rcspp::make_total_cost_graph<rcspp::RealResource, rcspp::FiniteStateResource>();
        rcspp::presets::add_cost_resource<rcspp::RealResource>(*graph);
        const auto letters = rcspp::add_bounded_runs_resource(
            *graph,
            {.lower = 1,
             .upper = 2,
             .above = soft ? rcspp::LinearPenalty<int>::make(1.0) : rcspp::Penalty<int>::hard()});
        for (size_t node = 0; node < 3; ++node) {
            graph->add_node(node, node == 0, node == 2);
        }
        graph->add_arc<rcspp::RealResource, rcspp::FiniteStateResource>({1.0, letters.count},
                                                                        0,
                                                                        1,
                                                                        1.0);
        graph->add_arc<rcspp::RealResource, rcspp::FiniteStateResource>({1.0, letters.reset},
                                                                        1,
                                                                        2,
                                                                        1.0);
        return graph;
    };
    rcspp::AlgorithmBaseParams params;
    params.prune_by_threshold = true;
    auto hard = build(false);
    EXPECT_NO_THROW(static_cast<void>(hard->solve<rcspp::strategy::Simple>(params, 100.0, true)));
    auto soft = build(true);
    EXPECT_THROW(static_cast<void>(soft->solve<rcspp::strategy::Simple>(params, 100.0, true)),
                 std::invalid_argument);
}
