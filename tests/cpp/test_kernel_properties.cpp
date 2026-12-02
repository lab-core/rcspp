// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// What every exact labelling search must agree on, whatever its order of work: the optimum of
// forward Simple, paths that replay through the model, and, within one direction, the labels it
// ends with; and what the relaxed and k-best admission rules keep of it. Also the parity
// harness's own tests (util/parity.hpp). Its own translation unit, as each row instantiates a
// search.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "util/equivalence_helpers.hpp"
#include "util/labelling.hpp"
#include "util/parity.hpp"

namespace kernel_properties {

using parity::Composed;
using parity::List;
using rcspp::SearchDirection;

/// @brief What one row did: its solutions, the label sets it ended with, and whether its result
///        is a proof.
struct Outcome {
        std::vector<rcspp::Solution> solutions;
        std::multiset<std::string> labels;
        std::multiset<std::string> backward_labels;
        std::map<size_t, size_t> labels_at;           ///< per node position, the labels stored
        std::map<size_t, size_t> backward_labels_at;  ///< per node position, the labels stored
        /// The label sets without the end-node labels at or above the upper bound, which no
        /// returned path can be.
        std::multiset<std::string> labels_in_reach;
        std::multiset<std::string> backward_labels_in_reach;
        bool proven = false;
        std::string proof_lost_by;
};

/// @brief What a row sets in its params before it solves: the admission rule, say.
using Adjust = std::function<void(rcspp::AlgorithmBaseParams&)>;

/// @brief Solves @p c with an @p AlgorithmType in @p direction, under @p upper_bound (none by
///        default) and with the labels kept, with @p mask when one is given, and the params
///        @p adjust sets; expects every returned path to replay, and returns what it found.
///
/// The label sets hold `"<node position> | <resource>"` for every stored label of finite cost.
template <typename AlgorithmType>
Outcome solve_row(const parity::Case& c, SearchDirection direction,
                  const rcspp::ArcMask* mask = nullptr, const Adjust& adjust = {},
                  double upper_bound = parity::kInf) {
    auto graph = c.build();
    rcspp::AlgorithmParams<List> params;
    params.direction = direction;
    params.release_after_solve = false;
    if (direction == SearchDirection::Bidirectional) {
        params.critical_resource_index = c.clock_index;
        params.half_way_point = c.half_way_point;
    }
    if (adjust) {
        adjust(params);
    }
    parity::Observed<AlgorithmType> algorithm(&graph->get_resource_factory(), params);
    algorithm.set_arc_mask(mask);
    const auto result = graph->solve(&algorithm, upper_bound, /*preprocess=*/false);
    Outcome out;
    out.solutions = result.solutions;
    out.proven = result.proven;
    out.proof_lost_by = result.proof_lost_by;
    algorithm.visit_labels([&out, upper_bound, direction](bool backward,
                                                          size_t pos,
                                                          const rcspp::Label<Composed>& label) {
        ++(backward ? out.backward_labels_at : out.labels_at)[pos];
        if (std::isinf(label.get_cost())) {
            return;
        }
        const std::string entry = std::to_string(pos) + " | " + label.get_resource().to_string();
        (backward ? out.backward_labels : out.labels).insert(entry);
        const auto* node = label.get_end_node();
        // A backward label, of either kind of search, ends at a source.
        const bool to_sources = backward || direction == SearchDirection::Backward;
        if (!((to_sources ? node->source : node->sink) && label.get_cost() >= upper_bound)) {
            (backward ? out.backward_labels_in_reach : out.labels_in_reach).insert(entry);
        }
    });
    for (const auto& solution : result.solutions) {
        EXPECT_EQ(equivalence_test::path_problem(*graph, solution), "") << c.name;
    }
    return out;
}

/// @brief One exact search: a strategy in a direction.
struct Row {
        std::string name;
        SearchDirection direction;
        std::function<Outcome(const parity::Case&, const rcspp::ArcMask*, const Adjust&, double)>
            run;

        /// @brief Solves @p c, with @p mask when one is given, the params @p adjust sets, and
        ///        @p upper_bound.
        [[nodiscard]] Outcome solve(const parity::Case& c, const rcspp::ArcMask* mask = nullptr,
                                    const Adjust& adjust = {},
                                    double upper_bound = parity::kInf) const {
            return run(c, mask, adjust, upper_bound);
        }
};

/// @brief @p Strategy's search in @p direction, as a row named @p name.
template <typename Strategy>
Row row(const std::string& name, SearchDirection direction) {
    return {
        name + " " + std::string(rcspp::to_string(direction)),
        direction,
        [direction](const parity::Case& c,
                    const rcspp::ArcMask* mask,
                    const Adjust& adjust,
                    double upper_bound) {
            switch (direction) {
                case SearchDirection::Forward:
                    return solve_row<test_util::Labelling<Strategy, Composed, List>>(c,
                                                                                     direction,
                                                                                     mask,
                                                                                     adjust,
                                                                                     upper_bound);
                case SearchDirection::Backward:
                    return solve_row<
                        test_util::Labelling<Strategy, Composed, List, rcspp::BackwardDirection>>(
                        c,
                        direction,
                        mask,
                        adjust,
                        upper_bound);
                case SearchDirection::Bidirectional:
                    break;
            }
            return solve_row<test_util::BidirectionalLabelling<Strategy, Composed, List>>(
                c,
                direction,
                mask,
                adjust,
                upper_bound);
        }};
}

/// @brief The exact searches: forward Simple (first, the reference), A*, Pushing and Pulling;
///        backward Simple (first in its direction), A*, Pushing and Pulling; bidirectional
///        Simple (first in its direction), A*, Pushing and Pulling.
inline std::vector<Row> rows() {
    namespace strategy = rcspp::strategy;
    std::vector<Row> all;
    for (const auto direction :
         {SearchDirection::Forward, SearchDirection::Backward, SearchDirection::Bidirectional}) {
        all.push_back(row<strategy::Simple>("simple", direction));
        all.push_back(row<strategy::AStar>("astar", direction));
        all.push_back(row<strategy::Pushing>("pushing", direction));
        all.push_back(row<strategy::Pulling>("pulling", direction));
    }
    return all;
}

/// @brief The cases: golden seeds 1–8 at 8 and 11 nodes, and random instances of 12 nodes, seeds
///        1–4, with one and two sinks.
inline std::vector<parity::Case> property_cases() {
    namespace gl = golden_labelling;
    std::vector<parity::Case> all;
    for (const gl::Spec& spec : gl::specs()) {
        if (spec.seed > 8) {
            continue;
        }
        all.push_back({"golden s" + std::to_string(spec.seed) + " n" + std::to_string(spec.n),
                       [spec] { return gl::build(gl::generate(spec)); },
                       1,
                       25.0});
    }
    for (uint32_t seed = 1; seed <= 4; ++seed) {
        for (const size_t sinks : {size_t{1}, size_t{2}}) {
            test_util::InstanceConfig config;
            config.num_nodes = 12;
            config.with_time_window = true;
            config.with_capacity = true;
            config.capacity_binds = true;
            config.mixed_sign_costs = true;
            config.num_sinks = sinks;
            config.seed = seed;
            const auto probe = test_util::build_instance(config);
            const double h = probe.clock_is_usable ? probe.clock_upper_bound / 2.0 : 0.0;
            all.push_back({"random " + test_util::describe(config),
                           [config] { return test_util::build_instance(config).graph; },
                           probe.clock_index,
                           h});
        }
    }
    return all;
}

/// @brief The random cases with a capacity, built with the capacity's dominance as
///        @p capacity_in_dominance says; and the capacity's component index.
struct CapacityCases {
        std::vector<parity::Case> cases;
        std::vector<size_t> capacity_components;
};

/// @brief The random property cases (12 nodes, a time window and a binding capacity, seeds 1–4,
///        one and two sinks), with the capacity in dominance or left out of it.
inline CapacityCases capacity_cases(bool capacity_in_dominance) {
    CapacityCases all;
    for (uint32_t seed = 1; seed <= 4; ++seed) {
        for (const size_t sinks : {size_t{1}, size_t{2}}) {
            test_util::InstanceConfig config;
            config.num_nodes = 12;
            config.with_time_window = true;
            config.with_capacity = true;
            config.capacity_binds = true;
            config.mixed_sign_costs = true;
            config.num_sinks = sinks;
            config.seed = seed;
            config.capacity_in_dominance = capacity_in_dominance;
            const auto probe = test_util::build_instance(config);
            const double h = probe.clock_is_usable ? probe.clock_upper_bound / 2.0 : 0.0;
            all.cases.push_back({"random " + test_util::describe(config),
                                 [config] { return test_util::build_instance(config).graph; },
                                 probe.clock_index,
                                 h});
            all.capacity_components.push_back(2);  // the cost, the time window, the capacity
        }
    }
    return all;
}

/// @brief How many components @p c's model has: all are reals.
inline size_t number_of_components(const parity::Case& c) {
    auto graph = c.build();
    const auto* node = graph->get_node(graph->get_node_ids().front());
    return node->resource->get_components<rcspp::RealResource>().size();
}

/// @brief Sets the relaxed rule, leaving @p components out of dominance.
inline Adjust relaxed(std::set<size_t> components) {
    return [components = std::move(components)](rcspp::AlgorithmBaseParams& params) {
        params.admission_rule = rcspp::parts::AdmissionRule::Relaxed;
        params.dominance_ignored_components = components;
    };
}

/// @brief Sets the k-best rule, with @p k.
inline Adjust k_best(size_t k) {
    return [k](rcspp::AlgorithmBaseParams& params) {
        params.admission_rule = rcspp::parts::AdmissionRule::KBest;
        params.max_admitted_labels_per_node = k;
    };
}

}  // namespace kernel_properties

/// @brief Every exact search returns forward Simple's optimum (or, like it, nothing), along paths
///        that replay through the model to their reported cost.
TEST(KernelProperties, EveryExactSearchReachesTheForwardOptimumAlongPathsThatReplay) {
    namespace kp = kernel_properties;
    const auto rows = kp::rows();
    for (const auto& c : kp::property_cases()) {
        const auto reference = rows.front().solve(c);
        for (const auto& row : rows) {
            const auto out = row.solve(c);
            ASSERT_EQ(out.solutions.empty(), reference.solutions.empty())
                << c.name << ", " << row.name;
            if (!out.solutions.empty()) {
                EXPECT_NEAR(out.solutions.front().cost, reference.solutions.front().cost, 1e-6)
                    << c.name << ", " << row.name;
            }
        }
    }
}

/// @brief Greedy with no budget tries every path: it returns forward Simple's optimum (or, like
///        it, nothing), along paths that replay through the model.
TEST(KernelProperties, GreedyWithNoBudgetReachesTheForwardOptimum) {
    namespace kp = kernel_properties;
    const auto reference = kp::rows().front();
    for (const auto& c : kp::property_cases()) {
        const auto expected = reference.solve(c);
        auto graph = c.build();
        const auto result =
            graph->solve<rcspp::strategy::Greedy>(rcspp::AlgorithmParams<kp::List>{}, false);
        ASSERT_EQ(result.solutions.empty(), expected.solutions.empty()) << c.name;
        EXPECT_EQ(result.status, rcspp::AlgorithmStatus::Complete) << c.name;
        if (!result.solutions.empty()) {
            EXPECT_NEAR(result.solutions.front().cost, expected.solutions.front().cost, 1e-6)
                << c.name;
        }
        for (const auto& solution : result.solutions) {
            EXPECT_EQ(equivalence_test::path_problem(*graph, solution), "") << c.name;
        }
    }
}

/// @brief Backward Greedy with no budget tries every path from the sinks: it returns forward
///        Simple's optimum (or, like it, nothing), along paths that replay through the model;
///        backward Tabu and Improving Tabu return paths that replay, none cheaper than the optimum.
TEST(KernelProperties, TheHeuristicsSearchBackward) {
    namespace kp = kernel_properties;
    const auto reference = kp::rows().front();
    for (const auto& c : kp::property_cases()) {
        const auto expected = reference.solve(c);
        auto graph = c.build();
        rcspp::AlgorithmParams<kp::List> params;
        params.direction = rcspp::SearchDirection::Backward;
        const auto check = [&](const rcspp::SolveResult& result,
                               const std::string& name,
                               bool reaches_optimum) {
            if (reaches_optimum) {
                ASSERT_EQ(result.solutions.empty(), expected.solutions.empty())
                    << c.name << ", " << name;
                EXPECT_EQ(result.status, rcspp::AlgorithmStatus::Complete)
                    << c.name << ", " << name;
            }
            if (!result.solutions.empty()) {
                ASSERT_FALSE(expected.solutions.empty()) << c.name << ", " << name;
                if (reaches_optimum) {
                    EXPECT_NEAR(result.solutions.front().cost,
                                expected.solutions.front().cost,
                                1e-6)
                        << c.name << ", " << name;
                } else {
                    EXPECT_GE(result.solutions.front().cost, expected.solutions.front().cost - 1e-6)
                        << c.name << ", " << name;
                }
            }
            for (const auto& solution : result.solutions) {
                EXPECT_EQ(equivalence_test::path_problem(*graph, solution), "")
                    << c.name << ", " << name;
            }
        };
        check(graph->solve<rcspp::strategy::Greedy>(params, /*preprocess=*/false), "greedy", true);
        params.max_iterations = 20;
        check(graph->solve<rcspp::strategy::Tabu>(params, /*preprocess=*/false), "tabu", false);
        check(graph->solve<rcspp::strategy::ImprovingTabu>(params, /*preprocess=*/false),
              "improving tabu",
              false);
    }
}

namespace kernel_properties {

/// @brief Three solves of @p c on one @p Strategy object with @p params, each under the previous
///        best cost + 5 (none for the first); expects every returned path to replay.
template <typename Strategy>
std::vector<rcspp::SolveResult> three_solves(const parity::Case& c,
                                             const rcspp::AlgorithmParams<List>& params) {
    auto graph = c.build();
    auto algorithm = graph->template create_algorithm<Strategy>(params);
    std::vector<rcspp::SolveResult> runs;
    double upper_bound = parity::kInf;
    for (size_t k = 0; k < 3; ++k) {
        runs.push_back(graph->solve(algorithm.get(), upper_bound, /*preprocess=*/false));
        for (const auto& solution : runs.back().solutions) {
            EXPECT_EQ(equivalence_test::path_problem(*graph, solution), "")
                << c.name << ", solve " << k;
        }
        if (!runs.back().solutions.empty()) {
            upper_bound = runs.back().solutions.front().cost + 5.0;
        }
    }
    return runs;
}

/// @brief Whether two solves ended alike: the same status, and the same solutions in the same
///        order, to the bit.
inline bool same_result(const rcspp::SolveResult& a, const rcspp::SolveResult& b) {
    if (a.status != b.status || a.solutions.size() != b.solutions.size()) {
        return false;
    }
    for (size_t i = 0; i < a.solutions.size(); ++i) {
        if (a.solutions[i].path_arc_ids != b.solutions[i].path_arc_ids ||
            parity::bits(a.solutions[i].cost) != parity::bits(b.solutions[i].cost)) {
            return false;
        }
    }
    return true;
}

/// @brief Runs @ref three_solves of @p c with @p Strategy and @p params (the noise on), twice on
///        new objects and once with the noise off. Expects no path cheaper than @p optimum's and
///        the second run to repeat the first; counts in @p noise_changed the solves the noise
///        changed.
template <typename Strategy>
void check_with_noise(const parity::Case& c, rcspp::AlgorithmParams<List> params,
                      const Outcome& optimum, const std::string& where, size_t& noise_changed) {
    const auto runs = three_solves<Strategy>(c, params);
    const auto again = three_solves<Strategy>(c, params);
    params.tabu_random_noise = false;
    const auto quiet = three_solves<Strategy>(c, params);
    for (size_t k = 0; k < runs.size(); ++k) {
        const auto& result = runs[k];
        const std::string at = where + ", solve " + std::to_string(k);
        if (!result.solutions.empty()) {
            ASSERT_FALSE(optimum.solutions.empty()) << at;
            EXPECT_GE(result.solutions.front().cost, optimum.solutions.front().cost - 1e-6) << at;
        }
        EXPECT_TRUE(same_result(result, again[k])) << at << ": the same seed gave another result";
        if (!same_result(result, quiet[k])) {
            ++noise_changed;
        }
    }
}

}  // namespace kernel_properties

/// @brief With the tabu tenure's noise on (seed 3), Tabu and Improving Tabu, forward and backward,
///        and Diversification, each solving three times on one object, labels kept and released:
///        every path replays, none is cheaper than the optimum, a second object with the same
///        seed returns the same, and the noise changes some result.
///
/// The golden rows turn the noise off, since each standard library draws differently, so they
/// cannot record what it does; this test checks what holds whatever is drawn.
TEST(KernelProperties, TheTabuSearchesWithTheTenuresNoiseOn) {
    namespace kp = kernel_properties;
    namespace strategy = rcspp::strategy;
    const auto reference = kp::rows().front();
    size_t noise_changed = 0;
    for (const auto& c : kp::property_cases()) {
        const auto optimum = reference.solve(c);
        for (const bool release : {false, true}) {
            rcspp::AlgorithmParams<kp::List> params;
            params.max_iterations = 20;
            params.tabu_random_noise = true;
            params.seed = 3;
            params.release_after_solve = release;
            const std::string where = c.name + (release ? ", released" : ", kept");
            kp::check_with_noise<strategy::Diversification<>>(c,
                                                              params,
                                                              optimum,
                                                              where + ", diversification",
                                                              noise_changed);
            for (const auto direction : {SearchDirection::Forward, SearchDirection::Backward}) {
                params.direction = direction;
                const std::string at = where + ", " + std::string(rcspp::to_string(direction));
                kp::check_with_noise<strategy::Tabu>(c,
                                                     params,
                                                     optimum,
                                                     at + " tabu",
                                                     noise_changed);
                kp::check_with_noise<strategy::ImprovingTabu>(c,
                                                              params,
                                                              optimum,
                                                              at + " improving tabu",
                                                              noise_changed);
            }
        }
    }
    EXPECT_GT(noise_changed, 0U) << "the noise never changed a result";
}

/// @brief A hard mask leaves its arcs out of every search, as if they were removed from the
///        graph: every exact search, and Greedy with no budget, returns the optimum of the graph
///        without them, along paths that use none of them and replay on the whole graph.
///
/// The arcs masked are those of forward Simple's optimal path, so each search must find another.
/// The bounds the searches compute on the whole graph stay lower bounds on the masked one.
TEST(KernelProperties, AHardMaskLeavesItsArcsOutOfEverySearch) {
    namespace kp = kernel_properties;
    const auto rows = kp::rows();
    size_t masked_cases = 0;
    for (const auto& c : kp::property_cases()) {
        const auto unmasked = rows.front().solve(c);
        if (unmasked.solutions.empty()) {
            continue;
        }
        // A path may use an arc more than once: each is masked, and removed, once.
        const auto& path = unmasked.solutions.front().path_arc_ids;
        const std::set<size_t> arcs(path.begin(), path.end());
        auto graph = c.build();
        rcspp::ArcMask mask(graph->get_arc_id_bound());
        auto removed = c.build();
        for (const size_t arc_id : arcs) {
            mask.set(arc_id, rcspp::ArcMask::State::Hard);
            ASSERT_TRUE(removed->remove_arc(arc_id));
        }
        const auto expected =
            removed->solve<rcspp::strategy::Simple>(rcspp::AlgorithmParams<kp::List>{},
                                                    /*preprocess=*/false);
        ++masked_cases;

        const auto check = [&](const std::vector<rcspp::Solution>& solutions,
                               const std::string& name) {
            ASSERT_EQ(solutions.empty(), expected.solutions.empty()) << c.name << ", " << name;
            if (!solutions.empty()) {
                EXPECT_NEAR(solutions.front().cost, expected.solutions.front().cost, 1e-6)
                    << c.name << ", " << name;
            }
            for (const auto& solution : solutions) {
                for (const size_t arc_id : solution.path_arc_ids) {
                    EXPECT_FALSE(mask.is_hard(arc_id)) << c.name << ", " << name;
                }
                EXPECT_EQ(equivalence_test::path_problem(*graph, solution), "")
                    << c.name << ", " << name;
            }
        };
        for (const auto& row : rows) {
            check(row.solve(c, &mask).solutions, row.name);
        }
        auto greedy =
            graph->create_algorithm<rcspp::strategy::Greedy>(rcspp::AlgorithmParams<kp::List>{});
        greedy->set_arc_mask(&mask);
        check(graph->solve(greedy.get(), parity::kInf, /*preprocess=*/false).solutions, "greedy");
    }
    EXPECT_GT(masked_cases, 0U);
}

/// @brief Within one direction, every exact search ends with the same labels of finite cost.
TEST(KernelProperties, WithinADirectionEveryExactSearchEndsWithTheSameLabels) {
    namespace kp = kernel_properties;
    const auto rows = kp::rows();
    for (const auto& c : kp::property_cases()) {
        for (const auto direction : {SearchDirection::Forward,
                                     SearchDirection::Backward,
                                     SearchDirection::Bidirectional}) {
            const kp::Row* first = nullptr;
            kp::Outcome expected;
            for (const auto& row : rows) {
                if (row.direction != direction) {
                    continue;
                }
                auto out = row.solve(c);
                if (first == nullptr) {
                    first = &row;
                    expected = std::move(out);
                    EXPECT_FALSE(expected.labels.empty()) << c.name << ", " << row.name;
                    continue;
                }
                EXPECT_EQ(out.labels, expected.labels)
                    << c.name << ", " << row.name << " against " << first->name;
                EXPECT_EQ(out.backward_labels, expected.backward_labels)
                    << c.name << ", " << row.name << " against " << first->name;
            }
        }
    }
}

/// @brief Each admission rule at its limit (a relaxed rule that leaves nothing out, a k-best rule
///        with no limit, or with a limit no node reaches) ends every exact search with the exact
///        rule's labels and solutions; only a rule that is not exact loses the proof.
TEST(KernelProperties, EachAdmissionRuleAtItsLimitEndsWithTheExactLabels) {
    namespace kp = kernel_properties;
    const auto rows = kp::rows();
    for (const auto& c : kp::property_cases()) {
        for (const auto& row : rows) {
            const auto expected = row.solve(c);
            EXPECT_TRUE(expected.proven) << c.name << ", " << row.name;
            for (const auto& [name, adjust, proven] :
                 {std::tuple{"relaxed over nothing", kp::relaxed({}), true},
                  std::tuple{"k-best with no limit", kp::k_best(rcspp::kNoLimit), true},
                  std::tuple{"k-best with a large k", kp::k_best(100'000), false}}) {
                const auto out = row.solve(c, nullptr, adjust);
                EXPECT_EQ(out.labels, expected.labels)
                    << c.name << ", " << row.name << ", " << name;
                EXPECT_EQ(out.backward_labels, expected.backward_labels)
                    << c.name << ", " << row.name << ", " << name;
                ASSERT_EQ(out.solutions.size(), expected.solutions.size())
                    << c.name << ", " << row.name << ", " << name;
                for (size_t i = 0; i < out.solutions.size(); ++i) {
                    EXPECT_EQ(out.solutions[i].path_arc_ids, expected.solutions[i].path_arc_ids)
                        << c.name << ", " << row.name << ", " << name;
                }
                EXPECT_EQ(out.proven, proven) << c.name << ", " << row.name << ", " << name;
                if (!proven) {
                    EXPECT_EQ(out.proof_lost_by, "relaxed_admission")
                        << c.name << ", " << row.name << ", " << name;
                }
            }
        }
    }
}

/// @brief A relaxed or k-best solve returns paths that replay, none cheaper than the optimum, and
///        no proof; under k-best, no node ends with more than k labels.
TEST(KernelProperties, ARelaxedOrKBestSolveReturnsPathsThatReplayAndNoneBelowTheOptimum) {
    namespace kp = kernel_properties;
    const auto rows = kp::rows();
    size_t fewer_labels = 0;
    for (const auto& c : kp::property_cases()) {
        const auto optimum = rows.front().solve(c);
        struct Rule {
                std::string name;
                kp::Adjust adjust;
                size_t k = 0;  ///< k-best's; 0 for a relaxed rule
        };
        std::vector<Rule> rules;
        for (size_t component = 1; component < kp::number_of_components(c); ++component) {
            rules.push_back(
                {"relaxed over " + std::to_string(component), kp::relaxed({component})});
        }
        for (const size_t k : {1, 2, 3}) {
            rules.push_back({"k-best with k " + std::to_string(k), kp::k_best(k), k});
        }
        for (const auto& row : rows) {
            const auto exact = row.solve(c);
            for (const auto& [name, adjust, k] : rules) {
                const auto out = row.solve(c, nullptr, adjust);  // its paths replay
                const std::string where = c.name + ", " + row.name + ", " + name;
                EXPECT_FALSE(out.proven) << where;
                if (!out.solutions.empty()) {
                    ASSERT_FALSE(optimum.solutions.empty()) << where;
                    EXPECT_GE(out.solutions.front().cost, optimum.solutions.front().cost - 1e-6)
                        << where;
                }
                if (k > 0) {
                    for (const auto& per_node : {out.labels_at, out.backward_labels_at}) {
                        for (const auto& [pos, count] : per_node) {
                            EXPECT_LE(count, k) << where << ", node position " << pos;
                        }
                    }
                }
                if (out.labels.size() + out.backward_labels.size() <
                    exact.labels.size() + exact.backward_labels.size()) {
                    ++fewer_labels;
                }
            }
        }
    }
    EXPECT_GT(fewer_labels, 0U) << "no rule ever dropped a label";
}

namespace kernel_properties {

/// @brief What a solve kept: its result, how many labels each node ended with, and whether one
///        of them is marked dominated, as an evicted label is.
struct Kept {
        rcspp::SolveResult result;
        std::map<size_t, size_t> labels_at;
        bool holds_a_dominated_label = false;
        bool ref_counts_consistent = true;
};

/// @brief Simple's search in @p Direction solves @p c on containers like @p container, with the
///        params @p adjust sets and the labels kept; expects every returned path to replay.
template <typename Direction, typename LabelContainerType>
Kept solve_simple_on(const parity::Case& c, const LabelContainerType& container,
                     const Adjust& adjust) {
    auto graph = c.build();
    rcspp::AlgorithmParams<LabelContainerType> params(container);
    params.direction = std::is_same_v<Direction, rcspp::BackwardDirection>
                           ? SearchDirection::Backward
                           : SearchDirection::Forward;
    params.release_after_solve = false;
    adjust(params);
    parity::Observed<
        test_util::Labelling<rcspp::strategy::Simple, Composed, LabelContainerType, Direction>>
        algorithm(&graph->get_resource_factory(), params);
    Kept kept{graph->solve(&algorithm, parity::kInf, /*preprocess=*/false)};
    algorithm.visit_labels(
        [&kept](bool /*backward*/, size_t pos, const rcspp::Label<Composed>& label) {
            ++kept.labels_at[pos];
            kept.holds_a_dominated_label = kept.holds_a_dominated_label || label.dominated;
        });
    kept.ref_counts_consistent = algorithm.get_label_pool().check_ref_count_consistency();
    for (const auto& solution : kept.result.solutions) {
        EXPECT_EQ(equivalence_test::path_problem(*graph, solution), "") << c.name;
    }
    return kept;
}

}  // namespace kernel_properties

/// @brief A relaxed or k-best solve on label buckets, forward and backward, returns paths that
///        replay, none cheaper than the optimum, and no proof; it ends with no label marked
///        dominated at a node and consistent reference counts; under k-best, no node ends with
///        more than k labels.
///
/// k-best evicts a node's costliest label through the container's erase, which buckets override
/// to keep each bucket's first label; the buckets are on the time, 5 wide, so a node holds several.
TEST(KernelProperties, ARelaxedOrKBestSolveOnLabelBucketsKeepsItsBucketsConsistent) {
    namespace kp = kernel_properties;
    const parity::Buckets buckets(/*bucket_width=*/5,
                                  /*bucket_resource_index=*/1,
                                  /*sort_resource_index=*/0);
    size_t fewer_labels = 0;  // k-best solves that kept fewer labels than an exact one
    for (const auto& c : kp::property_cases()) {
        const auto optimum = kp::rows().front().solve(c);
        std::vector<std::tuple<std::string, kp::Adjust, size_t>> rules;
        for (size_t component = 1; component < kp::number_of_components(c); ++component) {
            rules.emplace_back("relaxed over " + std::to_string(component),
                               kp::relaxed({component}),
                               0);
        }
        for (const size_t k : {1, 2, 3}) {
            rules.emplace_back("k-best with k " + std::to_string(k), kp::k_best(k), k);
        }
        const auto check = [&](const kp::Kept& exact,
                               const kp::Kept& out,
                               const std::string& where,
                               size_t k) {
            EXPECT_FALSE(out.result.proven) << where;
            EXPECT_FALSE(out.holds_a_dominated_label) << where;
            EXPECT_TRUE(out.ref_counts_consistent) << where;
            if (!out.result.solutions.empty()) {
                ASSERT_FALSE(optimum.solutions.empty()) << where;
                EXPECT_GE(out.result.solutions.front().cost, optimum.solutions.front().cost - 1e-6)
                    << where;
            }
            if (k > 0) {
                size_t kept = 0;
                size_t kept_exact = 0;
                for (const auto& [pos, count] : out.labels_at) {
                    EXPECT_LE(count, k) << where << ", node position " << pos;
                    kept += count;
                }
                for (const auto& [pos, count] : exact.labels_at) {
                    kept_exact += count;
                }
                if (kept < kept_exact) {
                    ++fewer_labels;
                }
            }
        };
        const auto exact_forward =
            kp::solve_simple_on<rcspp::ForwardDirection>(c, buckets, [](auto& /*params*/) {});
        const auto exact_backward =
            kp::solve_simple_on<rcspp::BackwardDirection>(c, buckets, [](auto& /*params*/) {});
        EXPECT_TRUE(exact_forward.result.proven) << c.name;
        for (const auto& [name, adjust, k] : rules) {
            check(exact_forward,
                  kp::solve_simple_on<rcspp::ForwardDirection>(c, buckets, adjust),
                  c.name + ", forward, " + name,
                  k);
            check(exact_backward,
                  kp::solve_simple_on<rcspp::BackwardDirection>(c, buckets, adjust),
                  c.name + ", backward, " + name,
                  k);
        }
    }
    EXPECT_GT(fewer_labels, 0U) << "k-best never kept fewer labels than an exact solve";
}

/// @brief Leaving the capacity out of dominance with the relaxed rule ends every exact search with
///        the labels and solutions of an exact solve on the model whose capacity dominance is
///        trivial.
TEST(KernelProperties, RelaxedDominanceIsDominanceWithTheComponentLeftOut) {
    namespace kp = kernel_properties;
    const auto rows = kp::rows();
    const auto with = kp::capacity_cases(/*capacity_in_dominance=*/true);
    const auto without = kp::capacity_cases(/*capacity_in_dominance=*/false);
    size_t differs = 0;
    for (size_t i = 0; i < with.cases.size(); ++i) {
        const auto& c = with.cases[i];
        for (const auto& row : rows) {
            const auto expected = row.solve(without.cases[i]);
            const auto exact = row.solve(c);
            const auto out = row.solve(c, nullptr, kp::relaxed({with.capacity_components[i]}));
            EXPECT_EQ(out.labels, expected.labels) << c.name << ", " << row.name;
            EXPECT_EQ(out.backward_labels, expected.backward_labels) << c.name << ", " << row.name;
            ASSERT_EQ(out.solutions.size(), expected.solutions.size())
                << c.name << ", " << row.name;
            for (size_t s = 0; s < out.solutions.size(); ++s) {
                EXPECT_EQ(out.solutions[s].path_arc_ids, expected.solutions[s].path_arc_ids)
                    << c.name << ", " << row.name;
            }
            if (out.labels != exact.labels || out.backward_labels != exact.backward_labels) {
                ++differs;
            }
        }
    }
    EXPECT_GT(differs, 0U) << "leaving the capacity out never changed a label";
}

/// @brief In a bidirectional solve, leaving the clock out of dominance turns the half-way point
///        off, and says why; leaving another component out keeps it on.
TEST(KernelProperties, LeavingTheClockOutOfDominanceTurnsTheHalfWayPointOff) {
    namespace kp = kernel_properties;
    const auto cases = kp::capacity_cases(/*capacity_in_dominance=*/true);
    const auto& c = cases.cases.front();
    const auto solve = [&c](const std::set<size_t>& ignored) {
        auto graph = c.build();
        rcspp::AlgorithmParams<kp::List> params;
        params.direction = SearchDirection::Bidirectional;
        params.critical_resource_index = c.clock_index;
        params.half_way_point = c.half_way_point;
        params.admission_rule = rcspp::parts::AdmissionRule::Relaxed;
        params.dominance_ignored_components = ignored;
        return graph->solve<rcspp::strategy::Simple>(params, /*preprocess=*/false);
    };
    ASSERT_EQ(c.clock_index, 1U) << "the time window, the first real component after the cost";
    const auto clock_left_out = solve({1});
    ASSERT_TRUE(clock_left_out.bidirectional.has_value());
    EXPECT_FALSE(clock_left_out.bidirectional->half_way_used);
    EXPECT_NE(clock_left_out.bidirectional->half_way_off_reason.find("left out of dominance"),
              std::string::npos)
        << clock_left_out.bidirectional->half_way_off_reason;
    const auto capacity_left_out = solve({2});
    ASSERT_TRUE(capacity_left_out.bidirectional.has_value());
    EXPECT_TRUE(capacity_left_out.bidirectional->half_way_used)
        << capacity_left_out.bidirectional->half_way_off_reason;
}

/// @brief A relaxed rule that names a component the model does not have, and a k-best rule that
///        would keep no label, are refused when the solve starts.
TEST(KernelProperties, AnAdmissionRuleTheModelCannotHonourIsRefused) {
    namespace kp = kernel_properties;
    const auto c = kp::property_cases().front();
    auto graph = c.build();
    rcspp::AlgorithmParams<kp::List> params;
    params.admission_rule = rcspp::parts::AdmissionRule::Relaxed;
    params.dominance_ignored_components = {99};
    EXPECT_THROW((void)graph->solve<rcspp::strategy::Simple>(params, /*preprocess=*/false),
                 std::invalid_argument);
    params.admission_rule = rcspp::parts::AdmissionRule::KBest;
    params.max_admitted_labels_per_node = 0;
    EXPECT_THROW((void)graph->solve<rcspp::strategy::Simple>(params, /*preprocess=*/false),
                 std::invalid_argument);
}

namespace kernel_properties {

/// @brief Turns the threshold prune on.
inline void threshold(rcspp::AlgorithmBaseParams& params) {
    params.prune_by_threshold = true;
}

/// @brief The solutions' paths, in a set: the same set, whatever order they were found in.
inline std::multiset<std::vector<size_t>> paths_of(const Outcome& out) {
    std::multiset<std::vector<size_t>> paths;
    for (const auto& solution : out.solutions) {
        paths.insert(solution.path_arc_ids);
    }
    return paths;
}

/// @brief Upper bounds to solve @p c under: none; and, when the unbounded solve returns paths,
///        the median of their costs, so that some are returned and some are not.
inline std::vector<double> upper_bounds(const Outcome& unbounded) {
    std::vector<double> bounds{parity::kInf};
    std::vector<double> costs;
    for (const auto& solution : unbounded.solutions) {
        costs.push_back(solution.cost);
    }
    if (!costs.empty()) {
        std::ranges::sort(costs);
        bounds.push_back(costs[costs.size() / 2]);
    }
    return bounds;
}

}  // namespace kernel_properties

/// @brief The threshold prune changes no returned path, and keeps no label the search without it
///        does not keep, on every exact search, with no upper bound and with one; with one, it
///        keeps fewer labels somewhere.
///
/// End-node labels at or above the upper bound are left out of the comparison: the prune can
/// leave one there that the search without it saw dominated by a label it never draws. No path
/// returned is either.
TEST(KernelProperties, ThresholdPruningReturnsTheSamePathsAndKeepsNoOtherLabel) {
    namespace kp = kernel_properties;
    const auto rows = kp::rows();
    size_t fewer = 0;
    for (const auto& c : kp::property_cases()) {
        for (const double upper_bound : kp::upper_bounds(rows.front().solve(c))) {
            for (const auto& row : rows) {
                const std::string where =
                    c.name + ", " + row.name + ", upper bound " + std::to_string(upper_bound);
                const auto expected = row.solve(c, nullptr, {}, upper_bound);
                const auto out = row.solve(c, nullptr, kp::threshold, upper_bound);
                EXPECT_EQ(kp::paths_of(out), kp::paths_of(expected)) << where;
                EXPECT_TRUE(std::ranges::includes(expected.labels_in_reach, out.labels_in_reach))
                    << where;
                EXPECT_TRUE(std::ranges::includes(expected.backward_labels_in_reach,
                                                  out.backward_labels_in_reach))
                    << where;
                EXPECT_EQ(out.proven, expected.proven) << where;
                if (out.labels.size() + out.backward_labels.size() <
                    expected.labels.size() + expected.backward_labels.size()) {
                    ++fewer;
                }
            }
        }
    }
    EXPECT_GT(fewer, 0U) << "the prune never dropped a label";
}

/// @brief Greedy with no budget, and the threshold prune, returns the paths it returns without
///        it, under the median upper bound.
TEST(KernelProperties, ThresholdPruningKeepsGreedysPaths) {
    namespace kp = kernel_properties;
    for (const auto& c : kp::property_cases()) {
        for (const double upper_bound : kp::upper_bounds(kp::rows().front().solve(c))) {
            const auto solve = [&c, upper_bound](bool pruning) {
                auto graph = c.build();
                rcspp::AlgorithmParams<kp::List> params;
                params.prune_by_threshold = pruning;
                auto greedy = graph->create_algorithm<rcspp::strategy::Greedy>(params);
                kp::Outcome out;
                out.solutions =
                    graph->solve(greedy.get(), upper_bound, /*preprocess=*/false).solutions;
                return out;
            };
            EXPECT_EQ(kp::paths_of(solve(true)), kp::paths_of(solve(false)))
                << c.name << ", upper bound " << upper_bound;
        }
    }
}

/// @brief On a graph with a negative-cost cycle, the completion bound is -infinity everywhere,
///        and the threshold prune drops nothing: every exact search ends with the labels it ends
///        with without it.
TEST(KernelProperties, ANegativeCycleLeavesThresholdPruningNothingToDrop) {
    namespace kp = kernel_properties;
    std::optional<parity::Case> cyclic;
    for (uint32_t seed = 1; seed <= 40 && !cyclic; ++seed) {
        test_util::InstanceConfig config;
        config.num_nodes = 10;
        config.with_time_window = true;
        config.mixed_sign_costs = true;
        config.back_arc_density = 0.3;
        config.seed = seed;
        const auto probe = test_util::build_instance(config);
        const auto bound =
            rcspp::detail::compute_completion_bound<rcspp::ForwardDirection>(*probe.graph);
        if (!bound.by_position.empty() && std::isinf(bound.by_position.front()) &&
            bound.by_position.front() < 0) {
            cyclic = parity::Case{"cyclic " + test_util::describe(config),
                                  [config] { return test_util::build_instance(config).graph; },
                                  probe.clock_index,
                                  probe.clock_upper_bound / 2.0};
        }
    }
    ASSERT_TRUE(cyclic.has_value()) << "no seed drew a negative-cost cycle";
    for (const auto& row : kp::rows()) {
        const auto expected = row.solve(*cyclic, nullptr, {}, 0.0);
        const auto out = row.solve(*cyclic, nullptr, kp::threshold, 0.0);
        EXPECT_EQ(out.labels, expected.labels) << cyclic->name << ", " << row.name;
        EXPECT_EQ(out.backward_labels, expected.backward_labels)
            << cyclic->name << ", " << row.name;
        EXPECT_EQ(kp::paths_of(out), kp::paths_of(expected)) << cyclic->name << ", " << row.name;
    }
}

/// @brief The threshold prune on a model whose cost is not additive (a value cost under a
///        threshold extension) is refused when the solve starts.
TEST(KernelProperties, ThresholdPruningRefusesACostThatIsNotAdditive) {
    using rcspp::RealResource;
    auto graph = std::make_unique<rcspp::ResourceGraph<RealResource>>();
    graph->add_resource<RealResource>(
        std::make_unique<rcspp::CapacityExtensionFunction<RealResource>>(10.0),
        std::make_unique<rcspp::MinMaxFeasibilityFunction<RealResource>>(0.0, 10.0),
        std::make_unique<rcspp::ValueCostFunction<RealResource>>(),
        std::make_unique<rcspp::ValueDominanceFunction<RealResource>>());
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    graph->add_node(1, /*source=*/false, /*sink=*/true);
    graph->add_arc<RealResource>({1.0}, 0, 1, 1.0);
    rcspp::AlgorithmParams<kernel_properties::List> params;
    EXPECT_NO_THROW((void)graph->solve<rcspp::strategy::Simple>(params, /*preprocess=*/false));
    params.prune_by_threshold = true;
    EXPECT_THROW((void)graph->solve<rcspp::strategy::Simple>(params, /*preprocess=*/false),
                 std::invalid_argument);
    // Diversification leaves the checks to its inner algorithm, which still refuses the prune.
    params.max_iterations = 5;
    EXPECT_THROW(
        (void)graph->solve<rcspp::strategy::Diversification<>>(params, /*preprocess=*/false),
        std::invalid_argument);
}

/// @brief BoundGuidedGreedy with no budget tries every path, forward and backward, with and without
///        the threshold prune: it returns forward Simple's optimum (or, like it, nothing), along
///        paths that replay; under the median upper bound, with the prune, it returns the paths
///        plain Greedy returns.
TEST(KernelProperties, BoundGuidedGreedyReachesTheOptimum) {
    namespace kp = kernel_properties;
    const auto reference = kp::rows().front();
    for (const auto& c : kp::property_cases()) {
        const auto expected = reference.solve(c);
        auto graph = c.build();
        for (const auto direction :
             {rcspp::SearchDirection::Forward, rcspp::SearchDirection::Backward}) {
            for (const bool pruning : {false, true}) {
                rcspp::AlgorithmParams<kp::List> params;
                params.direction = direction;
                params.prune_by_threshold = pruning;
                const std::string where = c.name + ", " + std::string(rcspp::to_string(direction)) +
                                          (pruning ? ", pruned" : "");
                const auto result =
                    graph->solve<rcspp::strategy::BoundGuidedGreedy>(params, /*preprocess=*/false);
                ASSERT_EQ(result.solutions.empty(), expected.solutions.empty()) << where;
                EXPECT_EQ(result.status, rcspp::AlgorithmStatus::Complete) << where;
                if (!result.solutions.empty()) {
                    EXPECT_NEAR(result.solutions.front().cost,
                                expected.solutions.front().cost,
                                1e-6)
                        << where;
                }
                for (const auto& solution : result.solutions) {
                    EXPECT_EQ(equivalence_test::path_problem(*graph, solution), "") << where;
                }
            }
        }
        for (const double upper_bound : kp::upper_bounds(expected)) {
            rcspp::AlgorithmParams<kp::List> params;
            auto plain = graph->create_algorithm<rcspp::strategy::Greedy>(params);
            params.prune_by_threshold = true;
            auto bounded = graph->create_algorithm<rcspp::strategy::BoundGuidedGreedy>(params);
            kp::Outcome plain_out;
            plain_out.solutions =
                graph->solve(plain.get(), upper_bound, /*preprocess=*/false).solutions;
            kp::Outcome bounded_out;
            bounded_out.solutions =
                graph->solve(bounded.get(), upper_bound, /*preprocess=*/false).solutions;
            EXPECT_EQ(kp::paths_of(bounded_out), kp::paths_of(plain_out))
                << c.name << ", upper bound " << upper_bound;
        }
    }
}

// ── The parity harness, on itself ────────────────────────────────────────────────────────────

namespace parity_harness {

using parity::Composed;
using parity::List;
using rcspp::RealResource;

/// @brief The setting named @p name, forward, on label lists.
inline parity::Setting<List> setting(const std::string& name) {
    for (const auto& s : parity::settings<List>(rcspp::SearchDirection::Forward, List{})) {
        if (s.name == name) {
            return s;
        }
    }
    ADD_FAILURE() << "no setting " << name;
    return {name, rcspp::AlgorithmParams<List>()};
}

/// @brief A cost feasibility that rules one node out as unreachable, as an ng memory can.
class BlocksNode : public rcspp::Clonable<BlocksNode, rcspp::FeasibilityFunction<RealResource>> {
    public:
        explicit BlocksNode(size_t blocked) : blocked_(blocked) {}

        auto is_feasible(const RealResource& /*resource*/) -> bool override { return true; }

        auto is_reachable(const rcspp::Resource<RealResource>& /*resource*/,
                          size_t destination_node_id) -> bool override {
            return destination_node_id != blocked_;
        }

    private:
        size_t blocked_;
};

/// @brief Source 0, sink 3, arcs 0 -> 1, 0 -> 2, 1 -> 3, 2 -> 3 (ids 0 to 3), each costing 1, and
///        node 2 unreachable: the composition's look-ahead asks the cost's feasibility.
inline std::unique_ptr<parity::GraphType> blocked_diamond() {
    auto graph = std::make_unique<parity::GraphType>(
        std::make_unique<rcspp::CompositionExtensionFunction<RealResource>>(),
        std::make_unique<
            rcspp::ReachableCompositionFeasibilityFunction<RealResource, RealResource>>(0),
        std::make_unique<rcspp::ComponentCostFunction<0, RealResource>>(0),
        std::make_unique<rcspp::CompositionDominanceFunction<RealResource>>());
    graph->add_resource<RealResource>(
        std::make_unique<rcspp::AdditionExtensionFunction<RealResource>>(),
        std::make_unique<BlocksNode>(2),
        std::make_unique<rcspp::ValueCostFunction<RealResource>>(),
        std::make_unique<rcspp::ValueDominanceFunction<RealResource>>());
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    graph->add_node(1);
    graph->add_node(2);
    graph->add_node(3, /*source=*/false, /*sink=*/true);
    for (const auto& [origin, destination] :
         std::vector<std::pair<size_t, size_t>>{{0, 1}, {0, 2}, {1, 3}, {2, 3}}) {
        graph->add_arc<RealResource>({1.0}, origin, destination, 1.0);
    }
    return graph;
}

/// @brief The golden 11-node instance of seed 1, the second case.
inline parity::Case golden_s1_n11() {
    const auto c = parity::cases().at(1);
    EXPECT_EQ(c.name, "golden s1 n11 t1");
    return c;
}

/// @brief The library's Simple, traced.
using SimpleType = parity::TracedLabellingAlgorithm<rcspp::parts::FifoSchedule, List>;

}  // namespace parity_harness

/// @brief The library's Simple (traced) against itself: the harness sees no difference, in either
///        release mode.
TEST(Parity, HarnessSeesNoDifference) {
    namespace ph = parity_harness;
    const auto c = ph::golden_s1_n11();
    for (const bool release : {false, true}) {
        const auto first = parity::observe<ph::SimpleType>(c, ph::setting("exact"), release);
        ASSERT_FALSE(first.front().trace.empty());
        EXPECT_TRUE(
            parity::same(first, parity::observe<ph::SimpleType>(c, ph::setting("exact"), release)));
    }
}

/// @brief Simple's search with an admission that keeps every label, against the library's Simple:
///        the harness sees the difference, first in the extension trace.
///
/// Thirty iterations: without dominance the label count grows fast.
TEST(Parity, HarnessSeesADifference) {
    namespace ph = parity_harness;
    const auto c = ph::golden_s1_n11();
    using KeepsEveryLabel = parity::TracedLabellingAlgorithm<rcspp::parts::FifoSchedule,
                                                             ph::List,
                                                             rcspp::ForwardDirection,
                                                             rcspp::parts::AdmitAll>;
    const auto changed = parity::observe<KeepsEveryLabel>(c, ph::setting("early"), false);
    const auto library = parity::observe<ph::SimpleType>(c, ph::setting("early"), false);
    const auto result = parity::same(changed, library);
    ASSERT_FALSE(result);
    EXPECT_NE(std::string(result.message()).find("traces"), std::string::npos) << result.message();
}

/// @brief Pressure forced on the first memory check reaches the result through a real solve, and
///        the trim it makes leaves fewer labels extended.
TEST(Parity, ForcedPressureTrims) {
    namespace ph = parity_harness;
    const auto c = ph::golden_s1_n11();
    const auto exact = parity::observe<ph::SimpleType>(c, ph::setting("exact"), true);
    auto pressed = ph::setting("exact");
    pressed.params.memory_check_interval = 1;
    pressed.params.memory_pressure_max_labels_per_node = 1;
    pressed.forced_pressure_checks = {1};
    const auto runs = parity::observe<ph::SimpleType>(c, pressed, true);
    EXPECT_FALSE(exact.front().memory_pressure);
    EXPECT_TRUE(runs.front().memory_pressure);
    EXPECT_LT(runs.front().extended, exact.front().extended);
}

/// @brief The trace holds an extension whose head is unreachable: the kernel tells its observer
///        of the unreachable outcome, though no label is drawn.
TEST(Parity, TheTraceHoldsUnreachableArcs) {
    namespace ph = parity_harness;
    const parity::Case c{"diamond with node 2 unreachable", ph::blocked_diamond, 1, 0.0};
    for (const bool release : {false, true}) {
        const auto observed = parity::observe<ph::SimpleType>(c, ph::setting("exact"), release);
        // Arc 1 (0 -> 2) was tried and traced, but drew no label: two extensions, three entries.
        const auto& trace = observed.front().trace;
        EXPECT_EQ(trace.size(), 3U) << (release ? "released" : "kept");
        EXPECT_EQ(std::ranges::count(trace, size_t{1}, &parity::TraceEntry::arc_id), 1);
        EXPECT_EQ(observed.front().extended, 2U);
    }
}
