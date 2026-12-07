// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "rcspp/resource/concrete/finite_state_machine.hpp"
#include "rcspp/resource/concrete/penalty.hpp"

/// @file finite_state_builders.hpp
/// @brief Builders of common @c FiniteStateMachine rules: bounded runs, counts of periods, runs of
///        periods, forbidden sequences.
///
/// Each builder returns the machine, minimised, and the ids of its letters (@ref BuiltMachine):
/// letters that move every state alike are one letter, so an id is known only once the machine is
/// built. Map each arc to a letter, or to the @c FiniteStateMachine::word of several; then share
/// the machine and register it with @c add_finite_state_resource. The shortcuts in
/// @c finite_state_resource_shortcuts.hpp do all of it in one call for arcs of one letter each.

namespace rcspp {

/// @brief The bounds of a count (the length of a run, a number of periods) and what a violation
///        costs: the shortfall below @c lower by @c below, the excess above @c upper by @c above.
///
/// A hard side is @c Penalty<int>::hard(), the default; `{.lower = 3, .upper = 5, .above =
/// LinearPenalty<int>::make(80.0)}` is a hard minimum of 3 and a maximum of 5 whose excess costs 80
/// per unit. Any shape works (@ref Penalty); one whose cost per unit keeps growing (a
/// @c QuadraticPenalty) needs a limit on the excess, or a machine would need a state per count.
struct CountBounds {
        int lower = 0;                                    ///< the minimum, at least 0
        SharedPenalty<int> below = Penalty<int>::hard();  ///< the cost of a shortfall below it
        int upper = std::numeric_limits<int>::max();      ///< the maximum; none by default
        SharedPenalty<int> above = Penalty<int>::hard();  ///< the cost of an excess above it
};

/// @brief Options of the run builders (@ref make_bounded_runs, @ref make_period_runs).
struct RunOptions {
        /// Whether the run under way when the path starts must meet the minimum when it ends. When
        /// off, that first run is exempt from @c CountBounds::lower (not from the maximum).
        bool enforce_lower_at_start = true;
        /// The length of the run under way when the path starts (a history), at least 0. What it
        /// has already exceeded is not charged; each unit it grows by is.
        int initial_length = 0;
};

/// @brief The letters of @ref make_bounded_runs.
struct RunLetters {
        int count = 0;  ///< the run grows by one (a day of the counted shift)
        int reset = 0;  ///< the run ends, and its minimum is checked (a day off it; the path's end)
        int keep = 0;   ///< no change (an arc the rule does not see)
};

/// @brief The letters of @ref make_period_count and @ref make_period_runs.
struct PeriodLetters {
        int work = 0;   ///< a worked day of the period under way: the period counts
        int close = 0;  ///< the period ends (after its last day)
        int end = 0;    ///< the path ends: the minimum is checked (on the arcs into the sink)
        int keep = 0;   ///< no change (a day off; a day outside every period)
};

/// @brief The letters of @ref make_forbidden_sequence.
struct SequenceLetters {
        std::vector<int> symbols;  ///< `symbols[s]`: the letter of symbol `s`
        int keep = 0;              ///< no change (an arc the rule does not see)
};

/// @brief A builder's result: the machine, minimised, and the ids of its letters.
///
/// @tparam Letters The builder's letters.
template <typename Letters>
struct BuiltMachine {
        FiniteStateMachine machine;  ///< the machine; add words before sharing it
        Letters letters;             ///< the ids of its letters
};

namespace detail {

/// @brief A builder's state, before numbering: up to three integers.
using BuilderState = std::array<int, 3>;

/// @brief Where a symbol moves a builder's state, and what the move charges; none when the move is
///        forbidden.
using BuilderMove = std::optional<std::pair<BuilderState, double>>;

/// @brief The machine of the states reachable from @p initial, by @p move on symbols
///        `0 .. n_symbols - 1`, minimised; and each symbol's letter.
///
/// @param initial   The initial state, numbered 0.
/// @param n_symbols The number of symbols.
/// @param move      `move(state, symbol)`: a @ref BuilderMove.
template <typename MoveFunction>
[[nodiscard]] auto tabulate(const BuilderState& initial, int n_symbols, MoveFunction move)
    -> std::pair<FiniteStateMachine, std::vector<int>> {
    std::map<BuilderState, int> id_of{{initial, 0}};
    std::vector<BuilderState> states{initial};
    std::vector<std::vector<FiniteStateMachine::Transition>> rows(static_cast<size_t>(n_symbols));
    for (size_t index = 0; index < states.size(); ++index) {
        const BuilderState state = states[index];  // a copy: `states` grows
        for (int symbol = 0; symbol < n_symbols; ++symbol) {
            FiniteStateMachine::Transition transition;
            if (const BuilderMove next = move(state, symbol); next.has_value()) {
                const auto [it, inserted] =
                    id_of.emplace(next->first, static_cast<int>(states.size()));
                if (inserted) {
                    states.push_back(next->first);
                }
                transition = {.next = it->second, .penalty = next->second};
            }
            rows[static_cast<size_t>(symbol)].push_back(transition);
        }
    }
    FiniteStateMachine machine(static_cast<int>(states.size()));
    std::vector<int> letters;
    letters.reserve(rows.size());
    for (auto& row : rows) {
        letters.push_back(machine.add_letter(std::move(row)));
    }
    return {machine.minimized(), std::move(letters)};  // minimized() keeps the letter ids
}

/// @brief Throws unless @p bounds has `0 <= lower <= upper` and penalties that keep the contract
///        (@ref check_penalty).
inline void check_bounds(const CountBounds& bounds, const std::string& who) {
    check_penalty(bounds.below, who);
    check_penalty(bounds.above, who);
    if (bounds.lower < 0 || bounds.lower > bounds.upper) {
        throw std::invalid_argument(who + ": the bounds need 0 <= lower <= upper, got [" +
                                    std::to_string(bounds.lower) + ", " +
                                    std::to_string(bounds.upper) + "]");
    }
}

/// @brief The count past which a count changes nothing a state must know: the excess's limit, or
///        where each further unit costs the same (@c Penalty::constant_rate_from); at least the
///        minimum. With no maximum, the minimum.
///
/// @throws std::invalid_argument when the excess has neither (its cost per unit keeps growing, and
///         without a limit a machine would need a state per count), or the count overflows.
inline auto count_cap(const CountBounds& bounds, const std::string& who) -> int {
    if (bounds.upper == std::numeric_limits<int>::max()) {
        return bounds.lower;
    }
    const Penalty<int>& above = *bounds.above;
    const auto past = above.limit().has_value() ? above.limit() : above.constant_rate_from();
    if (!past.has_value()) {
        throw std::invalid_argument(
            who +
            ": the excess's cost per unit keeps growing and has no limit, so a machine would "
            "need a state per count; give the penalty a limit (up_to)");
    }
    const std::int64_t cap =
        std::max<std::int64_t>(bounds.lower, static_cast<std::int64_t>(bounds.upper) + *past);
    if (cap >= std::numeric_limits<int>::max()) {
        throw std::invalid_argument(who + ": the counts a state must tell apart overflow an int");
    }
    return static_cast<int>(cap);
}

/// @brief A count of @p count grown by one: the next state's count (at most @p cap) and the
///        excess's cost increment, or none when the maximum refuses it.
inline auto count_up(const CountBounds& bounds, int count, int cap)
    -> std::optional<std::pair<int, double>> {
    const double excess = static_cast<double>(count) + 1.0 - static_cast<double>(bounds.upper);
    if (!bounds.above->allows(excess)) {
        return std::nullopt;
    }
    return std::pair{std::min(count + 1, cap),
                     bounds.above->cost(excess) - bounds.above->cost(excess - 1.0)};
}

/// @brief What a count of @p count pays for its shortfall, or none when the minimum refuses it.
inline auto shortfall(const CountBounds& bounds, int count) -> std::optional<double> {
    const double missing = static_cast<double>(bounds.lower) - static_cast<double>(count);
    if (!bounds.below->allows(missing)) {
        return std::nullopt;
    }
    return bounds.below->cost(missing);
}

/// @brief The end of a run of @p length: what the minimum charges (nothing for an empty or exempt
///        run), into a state of @p next; none when the minimum refuses it.
inline auto end_run(const CountBounds& bounds, int length, bool exempt, const BuilderState& next)
    -> BuilderMove {
    if (length == 0 || exempt) {
        return std::pair{next, 0.0};
    }
    const auto paid = shortfall(bounds, length);
    if (!paid.has_value()) {
        return std::nullopt;
    }
    return std::pair{next, *paid};
}

/// @brief Throws unless @p options has an initial length of at least 0.
inline void check_run_options(const RunOptions& options, const std::string& who) {
    if (options.initial_length < 0) {
        throw std::invalid_argument(who + ": the initial length must be at least 0");
    }
}

}  // namespace detail

/// @brief Bounds on the length of each run of a counted letter (at most 5 days in a row, at least
///        2), hard or soft.
///
/// Letters (@ref RunLetters): @c count grows the run, @c reset ends it, @c keep changes nothing.
/// - **Maximum:** each unit a run grows by beyond @c upper is charged as it grows, by @c above's
///   increment (so a soft maximum pays the excess at once); a hard maximum forbids it.
/// - **Minimum:** a run of at least one that a @c reset ends with fewer than @c lower pays
///   @c below for the shortfall, or is forbidden. Map the arcs into the sink to @c reset (or to a
///   word ending with it) for the last run to be checked too.
///
/// The states are the run lengths up to where a longer run changes nothing (@c upper plus the
/// start of @c above's last segment, or its limit; at least @c lower), times whether the first run
/// is still under way when it is exempt (@ref RunOptions).
///
/// @param bounds  The bounds on a run's length.
/// @param options The first run's exemption and length.
/// @return The machine and its letters.
/// @throws std::invalid_argument when the bounds are not `0 <= lower <= upper`, or the initial
///         length is negative.
[[nodiscard]] inline auto make_bounded_runs(const CountBounds& bounds, RunOptions options = {})
    -> BuiltMachine<RunLetters> {
    const std::string who = "make_bounded_runs";
    detail::check_bounds(bounds, who);
    detail::check_run_options(options, who);
    const int cap = detail::count_cap(bounds, who);
    enum : int { Count, Reset, Keep, Symbols };
    // A state: {the run's length, whether it is the exempt first run}.
    const detail::BuilderState initial{std::min(options.initial_length, cap),
                                       options.enforce_lower_at_start ? 0 : 1,
                                       0};
    auto [machine, letters] = detail::tabulate(
        initial,
        Symbols,
        [&](const detail::BuilderState& state, int symbol) -> detail::BuilderMove {
            const int length = state[0];
            if (symbol == Count) {
                const auto grown = detail::count_up(bounds, length, cap);
                if (!grown.has_value()) {
                    return std::nullopt;
                }
                return std::pair{detail::BuilderState{grown->first, state[1], 0}, grown->second};
            }
            if (symbol == Reset) {
                return detail::end_run(bounds, length, state[1] == 1, {0, 0, 0});
            }
            return std::pair{state, 0.0};
        });
    return {
        .machine = std::move(machine),
        .letters =
            RunLetters{.count = letters[Count], .reset = letters[Reset], .keep = letters[Keep]}};
}

/// @brief Bounds on the number of periods with a worked day (at most 2 weekends worked of 4),
///        hard or soft; a period counts once, at its first worked day, however long it is.
///
/// Letters (@ref PeriodLetters): @c work is a worked day of the period under way, @c close ends
/// the period, @c end checks the minimum, @c keep changes nothing (a day off, a day outside every
/// period).
/// - **Maximum:** each period counted beyond @c upper is charged when it is counted, by @c above's
///   increment; a hard maximum forbids it.
/// - **Minimum:** @c end pays @c below for the shortfall below @c lower (a count of 0 included),
///   or forbids it. Map the arcs into the sink to @c end, or to a word ending with it.
///
/// @c end also starts the count over, as the path ends there: a word read after it counts afresh,
/// and a second @c end pays the same from every state. A machine read backward
/// (@c FiniteStateReversal) needs that: were @c end to keep the count, the shortfall a repeated
/// @c end pays would grow without bound from some states and not others.
///
/// The states are the counts up to where a larger one changes nothing (as for
/// @ref make_bounded_runs), times whether the period under way is counted.
///
/// @param bounds The bounds on the number of periods worked.
/// @return The machine and its letters.
/// @throws std::invalid_argument when the bounds are not `0 <= lower <= upper`.
[[nodiscard]] inline auto make_period_count(const CountBounds& bounds)
    -> BuiltMachine<PeriodLetters> {
    const std::string who = "make_period_count";
    detail::check_bounds(bounds, who);
    const int cap = detail::count_cap(bounds, who);
    enum : int { Work, Close, End, Keep, Symbols };
    // A state: {the periods counted, whether the period under way is counted}.
    auto [machine, letters] = detail::tabulate(
        {0, 0, 0},
        Symbols,
        [&](const detail::BuilderState& state, int symbol) -> detail::BuilderMove {
            const int count = state[0];
            if (symbol == Work) {
                if (state[1] == 1) {
                    return std::pair{state, 0.0};
                }
                const auto grown = detail::count_up(bounds, count, cap);
                if (!grown.has_value()) {
                    return std::nullopt;
                }
                return std::pair{detail::BuilderState{grown->first, 1, 0}, grown->second};
            }
            if (symbol == Close) {
                return std::pair{detail::BuilderState{count, 0, 0}, 0.0};
            }
            if (symbol == End) {
                const auto paid = detail::shortfall(bounds, count);
                if (!paid.has_value()) {
                    return std::nullopt;
                }
                return std::pair{detail::BuilderState{0, 0, 0}, *paid};  // the count starts over
            }
            return std::pair{state, 0.0};
        });
    return {.machine = std::move(machine),
            .letters = PeriodLetters{.work = letters[Work],
                                     .close = letters[Close],
                                     .end = letters[End],
                                     .keep = letters[Keep]}};
}

/// @brief Bounds on each run of consecutive periods with a worked day (at most 2 weekends worked
///        in a row), hard or soft.
///
/// Letters (@ref PeriodLetters): @c work is a worked day of the period under way, @c close ends
/// the period (and the run, when the period was not worked), @c end ends the run, @c keep changes
/// nothing.
/// - **Maximum:** as @ref make_bounded_runs, each period the run grows by beyond @c upper is
///   charged when it is counted.
/// - **Minimum:** a run of at least one period that ends (a period not worked, or @c end) with
///   fewer than @c lower pays @c below for the shortfall, or is forbidden.
///
/// @param bounds  The bounds on a run's length, in periods.
/// @param options The first run's exemption and length, in periods.
/// @return The machine and its letters.
/// @throws std::invalid_argument when the bounds are not `0 <= lower <= upper`, or the initial
///         length is negative.
[[nodiscard]] inline auto make_period_runs(const CountBounds& bounds, RunOptions options = {})
    -> BuiltMachine<PeriodLetters> {
    const std::string who = "make_period_runs";
    detail::check_bounds(bounds, who);
    detail::check_run_options(options, who);
    const int cap = detail::count_cap(bounds, who);
    enum : int { Work, Close, End, Keep, Symbols };
    // A state: {the run's length, whether the period under way is counted, whether the run is the
    // exempt first one}.
    const detail::BuilderState initial{std::min(options.initial_length, cap),
                                       0,
                                       options.enforce_lower_at_start ? 0 : 1};
    auto [machine, letters] = detail::tabulate(
        initial,
        Symbols,
        [&](const detail::BuilderState& state, int symbol) -> detail::BuilderMove {
            const int length = state[0];
            const bool worked = state[1] == 1;
            const bool exempt = state[2] == 1;
            if (symbol == Work) {
                if (worked) {
                    return std::pair{state, 0.0};
                }
                const auto grown = detail::count_up(bounds, length, cap);
                if (!grown.has_value()) {
                    return std::nullopt;
                }
                return std::pair{detail::BuilderState{grown->first, 1, state[2]}, grown->second};
            }
            if (symbol == Close && worked) {
                return std::pair{detail::BuilderState{length, 0, state[2]}, 0.0};
            }
            if (symbol == Close || symbol == End) {
                return detail::end_run(bounds, length, exempt, {0, 0, 0});
            }
            return std::pair{state, 0.0};
        });
    return {.machine = std::move(machine),
            .letters = PeriodLetters{.work = letters[Work],
                                     .close = letters[Close],
                                     .end = letters[End],
                                     .keep = letters[Keep]}};
}

/// @brief A sequence of letters to avoid (no early shift right after a night; no single day off
///        between two worked days), hard or soft.
///
/// The sequence is a list of **elements**, each a set of symbols: it occurs wherever consecutive
/// symbols lie in its elements, in order. Every occurrence counts, overlapping ones too (with the
/// elements `{N}, {N}`, the word `N N N` holds two). The **number of occurrences** is charged by
/// @p penalty, as an excess over 0: @c LinearPenalty<int>::make(5.0) charges 5 for each,
/// @c Penalty<int>::hard() forbids the first, and a first piece of slope 0 lets some be free.
///
/// Letters (@ref SequenceLetters): one per symbol `0 .. alphabet_size - 1`, and @c keep, which
/// changes nothing (an arc the rule does not see: unlike a symbol in no element, it does not break
/// an occurrence under way).
///
/// The states are the sets of the sequence's prefixes the last symbols match (the prefix
/// automaton over sets, as Knuth, Morris and Pratt's over letters), times the occurrences counted
/// up to where more change nothing.
///
/// @param elements      The sequence: at least one element, at most 30; each a non-empty set of
///                      symbols.
/// @param alphabet_size The number of symbols, at least 1.
/// @param penalty       The cost of the number of occurrences.
/// @return The machine and its letters.
/// @throws std::invalid_argument when the sequence is empty or longer than 30, the alphabet is
///         empty, an element is empty or holds a symbol out of range, or the penalty is null,
///         breaks the contract, or grows per unit without a limit.
[[nodiscard]] inline auto make_forbidden_sequence(const std::vector<std::set<int>>& elements,
                                                  int alphabet_size,
                                                  const SharedPenalty<int>& penalty)
    -> BuiltMachine<SequenceLetters> {
    const std::string who = "make_forbidden_sequence";
    constexpr size_t kMaxLength = 30;  // the prefixes matched are bits of an int
    if (elements.empty() || elements.size() > kMaxLength) {
        throw std::invalid_argument(who + ": the sequence needs 1 to 30 elements");
    }
    if (alphabet_size < 1) {
        throw std::invalid_argument(who + ": the alphabet needs a symbol at least");
    }
    for (const auto& element : elements) {
        if (element.empty() || *element.begin() < 0 || *element.rbegin() >= alphabet_size) {
            throw std::invalid_argument(who + ": an element is empty or holds a symbol out of " +
                                        "0 .. " + std::to_string(alphabet_size - 1));
        }
    }
    const CountBounds occurrences{.upper = 0, .above = penalty};
    detail::check_bounds(occurrences, who);
    const int cap = detail::count_cap(occurrences, who);
    const int length = static_cast<int>(elements.size());
    // A state: {the prefixes the last symbols match, as bits 1 .. length - 1; the occurrences}.
    auto [machine, letters] = detail::tabulate(
        {0, 0, 0},
        alphabet_size + 1,
        [&](const detail::BuilderState& state, int symbol) -> detail::BuilderMove {
            if (symbol == alphabet_size) {  // keep
                return std::pair{state, 0.0};
            }
            int matched = 0;
            bool occurs = false;
            for (int prefix = 0; prefix < length; ++prefix) {
                const bool open = prefix == 0 || (state[0] >> prefix & 1) == 1;
                if (open && elements[static_cast<size_t>(prefix)].contains(symbol)) {
                    if (prefix + 1 == length) {
                        occurs = true;
                    } else {
                        matched |= 1 << (prefix + 1);
                    }
                }
            }
            if (!occurs) {
                return std::pair{detail::BuilderState{matched, state[1], 0}, 0.0};
            }
            const auto counted = detail::count_up(occurrences, state[1], cap);
            if (!counted.has_value()) {
                return std::nullopt;
            }
            return std::pair{detail::BuilderState{matched, counted->first, 0}, counted->second};
        });
    SequenceLetters sequence_letters{
        .symbols = std::vector<int>(letters.begin(), letters.end() - 1),
        .keep = letters.back()};
    return {.machine = std::move(machine), .letters = std::move(sequence_letters)};
}

}  // namespace rcspp
