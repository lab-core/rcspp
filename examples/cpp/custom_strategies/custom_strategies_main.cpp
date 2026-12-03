// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// Strategies of one's own, built from the labelling kernel's parts: the program the guide's
// tutorial "Building a strategy from the kernel's parts" (docs/advanced/custom-strategies.md)
// runs. It builds a small pricing graph in code, then solves it with one strategy after another,
// each changing one part of the one before, and prints what each found and what it cost.
//
// Self-contained: it needs no data file, and no solver.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

namespace tutorial {

using Composition = rcspp::ResourceTypeComposition<rcspp::RealResource, rcspp::IntResource>;
using PricingGraph = rcspp::ResourceGraph<rcspp::RealResource, rcspp::IntResource>;
using Params = rcspp::AlgorithmParams<rcspp::LabelList<Composition>>;

// ── The strategies ──────────────────────────────────────────────────────────────────────────────

/// Step 1. strategy::Simple, every part written out: labels taken first in, first out; a new
/// label kept only if no label at its node dominates it; the labels kept at their nodes.
struct SimpleWrittenOut {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::FifoSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::DominanceAdmission;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepAtNodes>;
};

/// Step 2. The schedule swapped: the cheapest label first (uniform-cost search).
struct UniformCost {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::BestFirstSchedule<ResourceType, rcspp::parts::CostKey>;
};

/// Step 3. Its key swapped: cost plus the completion bound first, which is strategy::AStar.
struct AStarWrittenOut {
        template <typename ResourceType, typename Direction>
        using schedule =
            rcspp::parts::BestFirstSchedule<ResourceType, rcspp::parts::CostPlusBoundKey>;
};

/// Step 4. Simple's order with the heuristics' admission and retention: every feasible label is
/// kept, none is stored at the nodes, so every path is tried.
struct EveryPath {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::FifoSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        static constexpr bool bidirectional = false;  // nothing stored, so nothing to join
};

/// Step 5. The same with A*'s order: the end-node labels come out cheapest first, so with
/// max_solutions = k it returns the k cheapest paths.
struct KCheapest {
        template <typename ResourceType, typename Direction>
        using schedule =
            rcspp::parts::BestFirstSchedule<ResourceType, rcspp::parts::CostPlusBoundKey>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        static constexpr bool bidirectional = false;
};

/// Step 6. Depth first, cheapest child first, keeping every label until it is extended: a greedy
/// dive, which is strategy::Greedy.
struct Dive {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::DepthFirstSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        static constexpr bool bidirectional = false;
};

/// Step 7. The dive's order with the exact searches' admission and retention: a dive with
/// dominance, which is strategy::DominanceDive.
struct DiveWithDominance {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::DepthFirstSchedule<ResourceType>;
};

/// Step 8. The dive, run again and again by a driver that makes the arcs of each path found tabu
/// for the next runs; the schedule's child filter skips the tabu arcs. This is strategy::Tabu.
struct TabuWrittenOut {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::DepthFirstSchedule<ResourceType, rcspp::parts::CostKey,
                                                          rcspp::parts::TabuChildFilter>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        using driver = rcspp::parts::TabuEpisodes;
};

/// Step 9. A part of one's own: a key that weights the completion bound twice (weighted A*).
struct CostPlusTwiceBound {
        static constexpr bool reads_completion_bound = true;
        static constexpr double kBoundWeight = 2.0;

        template <typename ResourceType>
        double operator()(const rcspp::Label<ResourceType>& label,
                          const rcspp::parts::SearchContext<ResourceType>& context) const {
            return label.get_cost() + (kBoundWeight * context.completion_bound->order_term(label));
        }
};

struct WeightedAStar {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::BestFirstSchedule<ResourceType, CostPlusTwiceBound>;
};

// ── The pricing graph ───────────────────────────────────────────────────────────────────────────

/// A small linear congruential generator: the same numbers on every platform, which the standard
/// distributions do not promise.
class Lcg {
    public:
        explicit Lcg(uint32_t seed) : state_(seed) {}

        /// A number in [0, bound).
        uint32_t next(uint32_t bound) {
            state_ = (state_ * 1103515245U) + 12345U;  // NOLINT(readability-magic-numbers)
            return (state_ >> 16U) % bound;            // NOLINT(readability-magic-numbers)
        }

    private:
        uint32_t state_;
};

constexpr size_t kCustomers = 14;
constexpr double kHorizon = 400.0;
constexpr double kServiceTime = 10.0;
constexpr int kCapacity = 30;
constexpr uint32_t kGridSize = 100;       // customers on a 100 x 100 grid
constexpr uint32_t kLatestOpening = 300;  // a window opens in [0, 300)
constexpr double kWindowWidth = 60.0;
constexpr uint32_t kMaxDemand = 9;        // a demand in [1, 9]
constexpr double kDualPerDistance = 2.0;  // a dual is twice the distance from the depot
constexpr uint32_t kSeed = 7;

/// A vehicle-routing pricing graph: a route leaves the depot (node 0), visits customers 1 to
/// kCustomers, and returns to a copy of the depot (the last node). Each customer has a time
/// window, a demand and a dual value; an arc costs its distance minus the dual of the customer it
/// leaves (its reduced cost), so a negative path is a route worth adding to a column generation.
/// To keep every enumeration small, an arc only goes to a customer whose window opens later.
/// Filled in place: a graph is neither copied nor moved.
void build_pricing_graph(PricingGraph* graph) {
    struct Customer {
            double x;
            double y;
            double open;
            double close;
            int demand;
    };
    Lcg random(kSeed);
    const Customer depot{.x = 50.0, .y = 50.0, .open = 0.0, .close = kHorizon, .demand = 0};
    std::vector<Customer> customers;
    for (size_t i = 0; i < kCustomers; ++i) {
        const double open = random.next(kLatestOpening);
        customers.push_back({.x = static_cast<double>(random.next(kGridSize)),
                             .y = static_cast<double>(random.next(kGridSize)),
                             .open = open,
                             .close = open + kWindowWidth,
                             .demand = 1 + static_cast<int>(random.next(kMaxDemand))});
    }
    const size_t sink = kCustomers + 1;
    const auto at = [&](size_t node) -> const Customer& {
        return node == 0 || node == sink ? depot : customers[node - 1];
    };
    const auto distance = [&](size_t from, size_t to) {
        return std::hypot(at(from).x - at(to).x, at(from).y - at(to).y);
    };

    rcspp::presets::add_cost_resource<rcspp::RealResource>(*graph);
    std::map<size_t, std::pair<double, double>> windows;
    for (size_t node = 0; node <= sink; ++node) {
        windows[node] = {at(node).open, at(node).close};
    }
    rcspp::presets::add_window_resource<rcspp::RealResource>(*graph, windows);
    rcspp::presets::add_capacity_resource<rcspp::IntResource>(*graph, kCapacity);

    graph->add_node(0, /*source=*/true, /*sink=*/false);
    for (size_t node = 1; node <= kCustomers; ++node) {
        graph->add_node(node);
    }
    graph->add_node(sink, /*source=*/false, /*sink=*/true);

    // A customer's dual: twice its distance from the depot, so a lone out-and-back trip breaks
    // even and a route through several customers can pay.
    const auto dual = [&](size_t node) {
        return node == 0 ? 0.0 : kDualPerDistance * distance(0, node);
    };
    const auto add_arc = [&](size_t from, size_t to) {
        const double service = from == 0 ? 0.0 : kServiceTime;
        graph->add_arc<rcspp::RealResource, rcspp::RealResource, rcspp::IntResource>(
            {distance(from, to) - dual(from), service + distance(from, to), at(to).demand},
            from,
            to);
    };
    for (size_t to = 1; to <= kCustomers; ++to) {
        add_arc(0, to);
        add_arc(to, sink);
        for (size_t from = 1; from <= kCustomers; ++from) {
            const bool later = at(from).open < at(to).open;
            const bool in_time = at(from).open + kServiceTime + distance(from, to) <= at(to).close;
            if (from != to && later && in_time) {
                add_arc(from, to);
            }
        }
    }
}

// ── Solving and printing ────────────────────────────────────────────────────────────────────────

/// Solves @p graph with @p Strategy and prints one line: the cheapest path's cost, how many paths
/// were returned, how many labels were extended (the work), the status, and whether the result is
/// a proof of optimality.
template <typename Strategy>
void solve_and_print(const char* step, const char* name, PricingGraph& graph, Params params) {
    auto algorithm = graph.create_algorithm<Strategy>(std::move(params));
    const rcspp::SolveResult result = graph.solve(algorithm.get());
    const double best = result.solutions.empty() ? 0.0 : result.solutions.front().cost;
    std::printf("%-3s %-22s %10.2f %7zu %10zu  %-12s %s\n",
                step,
                name,
                best,
                result.solutions.size(),
                algorithm->get_number_of_extended_labels(),
                rcspp::to_string(result.status).c_str(),
                result.proven ? "yes" : "no");
}

}  // namespace tutorial

int main() {
    using namespace tutorial;  // NOLINT(google-build-using-namespace)
    rcspp::Logger::instance().set_level(rcspp::LogLevel::Error);
    PricingGraph graph;
    build_pricing_graph(&graph);

    std::printf("%-3s %-22s %10s %7s %10s  %-12s %s\n",
                "",
                "strategy",
                "best cost",
                "paths",
                "extended",
                "status",
                "proven");

    const Params exact;
    solve_and_print<rcspp::strategy::Simple>("0", "Simple", graph, exact);
    solve_and_print<SimpleWrittenOut>("1", "SimpleWrittenOut", graph, exact);
    solve_and_print<UniformCost>("2", "UniformCost", graph, exact);
    solve_and_print<AStarWrittenOut>("3", "AStarWrittenOut", graph, exact);
    solve_and_print<EveryPath>("4", "EveryPath", graph, exact);

    Params five_paths;
    five_paths.max_solutions = 5;  // NOLINT(readability-magic-numbers)
    solve_and_print<KCheapest>("5", "KCheapest (k = 5)", graph, five_paths);

    Params budget;
    budget.max_iterations = 40;  // NOLINT(readability-magic-numbers): labels taken
    solve_and_print<Dive>("6", "Dive (40 labels)", graph, budget);
    solve_and_print<DiveWithDominance>("7", "DiveWithDominance (40)", graph, budget);
    solve_and_print<DiveWithDominance>("7", "DiveWithDominance", graph, exact);

    Params episodes;
    episodes.max_iterations = 10;  // NOLINT(readability-magic-numbers): episodes
    episodes.tabu_random_noise = false;
    solve_and_print<TabuWrittenOut>("8", "Tabu (10 episodes)", graph, episodes);

    solve_and_print<WeightedAStar>("9", "WeightedAStar", graph, exact);
    return 0;
}
