// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "rcspp/resource/concrete/finite_state_builders.hpp"
#include "rcspp/resource/concrete/finite_state_corrections.hpp"
#include "rcspp/resource/concrete/finite_state_machine.hpp"
#include "rcspp/resource/concrete/finite_state_resource.hpp"
#include "rcspp/resource/concrete/finite_state_reversal.hpp"
#include "rcspp/resource/concrete/functions/cost/finite_state_cost_function.hpp"
#include "rcspp/resource/concrete/functions/cost/penalty_cost_function.hpp"
#include "rcspp/resource/concrete/functions/dominance/corrected_finite_state_dominance_function.hpp"
#include "rcspp/resource/concrete/functions/dominance/finite_state_dominance_function.hpp"
#include "rcspp/resource/concrete/functions/dominance/min_max_dominance_function.hpp"
#include "rcspp/resource/concrete/functions/extension/finite_state_extension_function.hpp"
#include "rcspp/resource/concrete/functions/feasibility/live_state_feasibility_function.hpp"
#include "rcspp/resource/functions/cost/cost_function.hpp"
#include "rcspp/resource/functions/cost/trivial_cost_function.hpp"
#include "rcspp/resource/total_cost_resource_graph.hpp"

/// @file finite_state_resource_shortcuts.hpp
/// @brief One call to register a state moved by a @c FiniteStateMachine, or by one of the common
///        machines of @c finite_state_builders.hpp. Forward only unless the machine is given the
///        graph's sources (@c FiniteStateOptions::sources), so they live here, not in
///        @c presets.hpp, whose presets all have a backward reading.

namespace rcspp {

/// @brief How @ref add_finite_state_resource (and the builders' shortcuts) compare labels, and
///        whether the machine is read backward.
struct FiniteStateOptions {
        /// Compare labels in different states, by the machine's corrections
        /// (@c CorrectedFiniteStateDominanceFunction), rather than labels in the same state only
        /// (@c FiniteStateDominanceFunction). Computing the corrections costs
        /// `states² × letters` per round, at registration.
        bool corrected_dominance = false;
        /// For the corrected dominance: the most letters a path from each node may still read (a
        /// word counting as its length), for tighter corrections near the end of a horizon;
        /// nodes not listed may read any number.
        std::map<size_t, int> letters_left;
        /// The graph's sources, to read the machine backward: a backward or bidirectional search
        /// (@c DirectionalResourceKind::Automaton, by the machine's @c FiniteStateReversal).
        /// Empty, the default, for forward only. They must be the graph's sources: a backward
        /// label at a source is a finished path, accepted when the machine reads it from state 0.
        std::set<size_t> sources;
};

/// @brief Registers a @c FiniteStateResource moved by @p machine: each arc's value is its letter.
///
/// Registers @c FiniteStateExtensionFunction, @c LiveStateFeasibilityFunction,
/// @c FiniteStateDominanceFunction (@c CorrectedFiniteStateDominanceFunction with
/// @c FiniteStateOptions::corrected_dominance), and as the cost @c PenaltyCostFunction when some
/// move charges a penalty, @c TrivialCostFunction when none does (a hard machine, which only
/// forbids: its cost is then known to be 0, and the model keeps its completion bound and inferred
/// cost order).
///
/// **Backward**, given the graph's sources (@c FiniteStateOptions::sources): the functions also
/// read the machine backward by its @c FiniteStateReversal (built here, with at most
/// @c FiniteStateReversal::kDefaultMaxBackStates backward states), so a backward or bidirectional
/// solve accepts the resource. A machine with penalties then takes @c FiniteStateCostFunction as
/// its cost: a backward label pays the least the rest of its path costs from any state, and the
/// join (or a source) what the forward state owes beyond it. Otherwise **forward only**.
///
/// **A soft machine needs a graph from @c make_total_cost_graph**, whose cost includes the
/// penalties: on any other, this throws (rcspp's default graph counts the first component only, and
/// would ignore them without a word). The check reads the graph's type, when compiling: pass the
/// graph as a @c TotalCostResourceGraph; one held as a @c ResourceGraph (a reference or pointer to
/// the base, or a @c clone) is refused. The dominance then leaves the penalties to the total cost
/// (@c PenaltyComparison::ThroughTotalCost). To compare them one by one on a graph of one's own,
/// register the functions by hand (@c PenaltyComparison::Compared).
///
/// @tparam GraphType The graph type, deduced.
/// @param graph   The graph to register the resource on.
/// @param machine The machine; must not be null.
/// @param options How labels are compared.
/// @throws std::invalid_argument when @p machine is null, has penalties on a graph not made by
///         @c make_total_cost_graph, letters left are given without the corrected dominance, or a
///         number of letters left is negative.
/// @throws std::length_error when sources are given for a machine with too many backward states
///         (a machine with penalties whose states' costs drift apart has infinitely many).
template <typename GraphType>
void add_finite_state_resource(GraphType& graph, const SharedFiniteStateMachine& machine,
                               const FiniteStateOptions& options = {}) {
    if (machine == nullptr) {
        throw std::invalid_argument("add_finite_state_resource: the machine must not be null");
    }
    if constexpr (!is_total_cost_graph_v<GraphType>) {
        if (machine->has_penalties()) {
            throw std::invalid_argument(
                "add_finite_state_resource: the machine charges penalties, which this graph's cost "
                "would ignore; make the graph with make_total_cost_graph, and pass it as a "
                "TotalCostResourceGraph (the check reads the type: held as a ResourceGraph, it is "
                "refused)");
        }
    }
    if (!options.corrected_dominance && !options.letters_left.empty()) {
        throw std::invalid_argument(
            "add_finite_state_resource: letters left are for the corrected dominance; set "
            "corrected_dominance");
    }
    SharedFiniteStateReversal reversal;
    if (!options.sources.empty()) {
        reversal = make_finite_state_reversal(*machine);
    }
    constexpr PenaltyComparison kComparison = is_total_cost_graph_v<GraphType>
                                                  ? PenaltyComparison::ThroughTotalCost
                                                  : PenaltyComparison::Compared;
    std::unique_ptr<CostFunction<FiniteStateResource>> cost;
    if (machine->has_penalties() && reversal != nullptr) {
        cost = std::make_unique<FiniteStateCostFunction>(reversal);
    } else if (machine->has_penalties()) {
        cost = std::make_unique<PenaltyCostFunction<FiniteStateResource>>();
    } else {
        cost = std::make_unique<TrivialCostFunction<FiniteStateResource>>();
    }
    std::unique_ptr<DominanceFunction<FiniteStateResource>> dominance;
    if (options.corrected_dominance) {
        int longest = 0;
        for (const auto& [node_id, letters] : options.letters_left) {
            if (letters < 0) {
                throw std::invalid_argument("add_finite_state_resource: node " +
                                            std::to_string(node_id) +
                                            " has a negative number of letters left");
            }
            longest = std::max(longest, letters);
        }
        dominance = std::make_unique<CorrectedFiniteStateDominanceFunction>(
            make_finite_state_corrections(*machine, longest),
            kComparison,
            options.letters_left.empty()
                ? nullptr
                : std::make_shared<const std::map<size_t, int>>(options.letters_left),
            reversal);
    } else {
        dominance = std::make_unique<FiniteStateDominanceFunction>(kComparison, reversal);
    }
    std::unique_ptr<FeasibilityFunction<FiniteStateResource>> feasibility;
    if (reversal != nullptr) {
        feasibility = std::make_unique<LiveStateFeasibilityFunction>(reversal, options.sources);
    } else {
        feasibility = std::make_unique<LiveStateFeasibilityFunction>();
    }
    graph.template add_resource<FiniteStateResource>(
        std::make_unique<FiniteStateExtensionFunction>(machine, reversal),
        std::move(feasibility),
        std::move(cost),
        std::move(dominance));
}

/// @brief Registers bounds on each run of a counted letter (@c make_bounded_runs), for arcs of one
///        letter each.
///
/// An arc that stands for several letters takes the letter of their word: build the machine with
/// @c make_bounded_runs, add the words, then call @ref add_finite_state_resource. A soft rule needs
/// a graph from @c make_total_cost_graph, as @ref add_finite_state_resource does, and throws on any
/// other.
///
/// @tparam GraphType The graph type, deduced.
/// @param graph   The graph to register the resource on.
/// @param bounds  The bounds on a run's length.
/// @param options The first run's exemption and length.
/// @param compare How labels are compared (@ref FiniteStateOptions).
/// @return The letters, to give each arc its value.
template <typename GraphType>
auto add_bounded_runs_resource(GraphType& graph, const CountBounds& bounds, RunOptions options = {},
                               const FiniteStateOptions& compare = {}) -> RunLetters {
    auto built = make_bounded_runs(bounds, options);
    add_finite_state_resource(graph, share_finite_state_machine(std::move(built.machine)), compare);
    return built.letters;
}

/// @brief Registers bounds on the number of periods with a worked day (@c make_period_count), for
///        arcs of one letter each (as @ref add_bounded_runs_resource).
///
/// @tparam GraphType The graph type, deduced.
/// @param graph  The graph to register the resource on.
/// @param bounds  The bounds on the number of periods worked.
/// @param compare How labels are compared (@ref FiniteStateOptions).
/// @return The letters, to give each arc its value.
template <typename GraphType>
auto add_period_count_resource(GraphType& graph, const CountBounds& bounds,
                               const FiniteStateOptions& compare = {}) -> PeriodLetters {
    auto built = make_period_count(bounds);
    add_finite_state_resource(graph, share_finite_state_machine(std::move(built.machine)), compare);
    return built.letters;
}

/// @brief Registers bounds on each run of consecutive periods with a worked day
///        (@c make_period_runs), for arcs of one letter each (as @ref add_bounded_runs_resource).
///
/// @tparam GraphType The graph type, deduced.
/// @param graph   The graph to register the resource on.
/// @param bounds  The bounds on a run's length, in periods.
/// @param options The first run's exemption and length, in periods.
/// @param compare How labels are compared (@ref FiniteStateOptions).
/// @return The letters, to give each arc its value.
template <typename GraphType>
auto add_period_runs_resource(GraphType& graph, const CountBounds& bounds, RunOptions options = {},
                              const FiniteStateOptions& compare = {}) -> PeriodLetters {
    auto built = make_period_runs(bounds, options);
    add_finite_state_resource(graph, share_finite_state_machine(std::move(built.machine)), compare);
    return built.letters;
}

/// @brief Registers a sequence of letters to avoid (@c make_forbidden_sequence), for arcs of one
///        letter each (as @ref add_bounded_runs_resource).
///
/// @tparam GraphType The graph type, deduced.
/// @param graph         The graph to register the resource on.
/// @param elements      The sequence: each element a set of symbols.
/// @param alphabet_size The number of symbols.
/// @param penalty       The cost of the number of occurrences.
/// @param compare       How labels are compared (@ref FiniteStateOptions).
/// @return The letters, to give each arc its value.
template <typename GraphType>
auto add_forbidden_sequence_resource(GraphType& graph, const std::vector<std::set<int>>& elements,
                                     int alphabet_size, const SharedPenalty<int>& penalty,
                                     const FiniteStateOptions& compare = {}) -> SequenceLetters {
    auto built = make_forbidden_sequence(elements, alphabet_size, penalty);
    add_finite_state_resource(graph, share_finite_state_machine(std::move(built.machine)), compare);
    return built.letters;
}

}  // namespace rcspp
