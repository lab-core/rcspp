// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment.
// All rights reserved.

// Penalties as cost contributions of the extension: a component's extension may return a penalty
// that the label's cost adds (ExtensionFunction::adds_penalty, extend_with_penalty), instead of
// keeping it in a value of its own for the cost function to read. The searches find what the same
// penalty kept in a value finds; the model is forward only, and its cost is not additive for the
// completion bound.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

using namespace rcspp;  // NOLINT(google-build-using-namespace)

namespace penalty_test {

/// @brief How many working arcs a path took, and (in the model that keeps it in the value) the
///        penalties it was charged. On an arc, @c count is 1 for a working arc and @c penalty is
///        the arc's fee.
struct Tally {
        Tally() = default;
        Tally(int arc_count, double fee) : count(arc_count), penalty(fee) {}

        int count = 0;
        double penalty = 0.0;

        void reset() { *this = Tally{}; }
        [[nodiscard]] const Tally& get_value() const { return *this; }
        void set_value(const Tally& value) { *this = value; }
        [[nodiscard]] std::string to_string() const {
            return std::to_string(count) + "/" + std::to_string(penalty);
        }
};

constexpr int kFree = 1;  ///< working arcs a path takes without a penalty

/// @brief The count after an arc, and the penalty the arc charges: a working arc beyond the free
///        ones costs its fee times the excess. It grows with the count, so a smaller count is
///        never charged more later; the fees differ by arc, so a smaller count may have been
///        charged more already, and the dominance must compare the penalties.
inline std::pair<int, double> step(const Tally& current, const Tally& arc) {
    const int count = current.count + arc.count;
    const double penalty =
        arc.count > 0 ? arc.penalty * static_cast<double>(std::max(0, count - kFree)) : 0.0;
    return {count, penalty};
}

/// @brief Keeps the penalty in the value, for the cost function to read (the way without this
///        PR).
class PenaltyInValue : public Clonable<PenaltyInValue, ExtensionFunction<Tally>> {
    public:
        void extend(const Tally& current, const Tally& arc, Tally* extended) override {
            const auto [count, penalty] = step(current, arc);
            extended->count = count;
            extended->penalty = current.penalty + penalty;
        }
};

/// @brief Returns the penalty instead (@c adds_penalty); the value keeps the count only.
class PenalisingExtension : public Clonable<PenalisingExtension, ExtensionFunction<Tally>> {
    public:
        explicit PenalisingExtension(bool overwrites = true) : overwrites_(overwrites) {}

        [[nodiscard]] bool adds_penalty() const override { return true; }
        [[nodiscard]] bool overwrites_value() const override { return overwrites_; }

        double extend_with_penalty(const Tally& current, const Tally& arc,
                                   Tally* extended) override {
            const auto [count, penalty] = step(current, arc);
            extended->count = count;
            extended->penalty = 0.0;
            return penalty;
        }
        void extend(const Tally& current, const Tally& arc, Tally* extended) override {
            static_cast<void>(extend_with_penalty(current, arc, extended));
        }

    private:
        bool overwrites_;
};

/// @brief Returns @p penalty on every arc: a negative one, or a NaN, is refused.
class FixedPenalty : public Clonable<FixedPenalty, ExtensionFunction<Tally>> {
    public:
        explicit FixedPenalty(double penalty) : penalty_(penalty) {}

        [[nodiscard]] bool adds_penalty() const override { return true; }
        double extend_with_penalty(const Tally& current, const Tally& arc,
                                   Tally* extended) override {
            extend(current, arc, extended);
            return penalty_;
        }
        void extend(const Tally& current, const Tally& arc, Tally* extended) override {
            extended->count = current.count + arc.count;
        }

    private:
        double penalty_;
};

/// @brief The value's penalty, the cost of the model that keeps it there.
class PenaltyCost : public Clonable<PenaltyCost, CostFunction<Tally>> {
    public:
        [[nodiscard]] double get_cost(const Tally& value) const override { return value.penalty; }
};

/// @brief A smaller count and penalty dominate (the penalty is 0 in the penalising model, whose
///        penalties the composition's dominance compares).
class TallyDominance : public Clonable<TallyDominance, DominanceFunction<Tally>> {
    public:
        [[nodiscard]] bool check_dominance(const Tally& lhs, const Tally& rhs) override {
            return lhs.count <= rhs.count && lhs.penalty <= rhs.penalty;
        }
        [[nodiscard]] bool fast_check_dominance(const Tally& lhs, const Tally& rhs,
                                                double /*delta*/) override {
            return check_dominance(lhs, rhs);
        }
};

using Graph = ResourceGraph<RealResource, Tally>;

/// @brief An arc's values: its cost, 1 for a working arc, and its fee.
inline auto arc_values(double cost, int works, double fee) {
    return std::make_tuple(std::vector<std::tuple<double>>{std::tuple<double>(cost)},
                           std::vector<std::tuple<Tally>>{std::tuple<Tally>(Tally(works, fee))});
}
using Composed = ResourceTypeComposition<RealResource, Tally>;
using Labels = LabelList<Composed>;

/// @brief The arcs of a small layered graph: a source (0), two layers of three nodes and a sink
///        (7); a working arc every other one.
template <typename GraphType>
void add_layers(GraphType& graph) {
    graph.add_node(0, /*source=*/true, /*sink=*/false);
    for (size_t node = 1; node <= 6; ++node) {
        graph.add_node(node);
    }
    graph.add_node(7, /*source=*/false, /*sink=*/true);
    const auto arc = [&](size_t origin, size_t destination) {
        const double cost = static_cast<double>(((origin * 7) + (destination * 3)) % 11) - 4.0;
        const int works = static_cast<int>((origin + destination) % 2 == 0 || destination == 7);
        const double fee = 1.0 + (static_cast<double>(((origin * 5) + destination) % 4) * 2.0);
        graph.add_arc(arc_values(cost, works, fee), origin, destination);
    };
    for (size_t to = 1; to <= 3; ++to) {
        arc(0, to);
    }
    for (size_t from = 1; from <= 3; ++from) {
        for (size_t to = 4; to <= 6; ++to) {
            arc(from, to);
        }
    }
    for (size_t from = 4; from <= 6; ++from) {
        arc(from, 7);
    }
}

/// @brief A diamond whose two paths reach node 3 with the same count: through 2 (whose arcs come
///        first, so its label is stored first), cheaper on the arcs but charged a fee of 5; through
///        1, charged 1. Then a free arc to the sink (4). A dominance that leaves the penalties out
///        lets the label through 2 dominate the one through 1, which completes cheaper (1 against
///        -1 + 5).
template <typename GraphType>
void add_diamond(GraphType& graph) {
    graph.add_node(0, /*source=*/true, /*sink=*/false);
    for (size_t node = 1; node <= 3; ++node) {
        graph.add_node(node);
    }
    graph.add_node(4, /*source=*/false, /*sink=*/true);
    graph.add_arc(arc_values(0.0, 1, 1.0), 0, 2);
    graph.add_arc(arc_values(-1.0, 1, 5.0), 2, 3);
    graph.add_arc(arc_values(0.0, 1, 1.0), 0, 1);
    graph.add_arc(arc_values(0.0, 1, 1.0), 1, 3);
    graph.add_arc(arc_values(0.0, 0, 0.0), 3, 4);
}

using AddArcs = void (*)(Graph&);

/// @brief The model that keeps the penalty in the value: the cost sums the components'.
inline std::unique_ptr<Graph> in_value_model(AddArcs add_arcs = &add_layers<Graph>) {
    auto graph = std::make_unique<Graph>(
        std::make_unique<CompositionExtensionFunction<RealResource, Tally>>(),
        std::make_unique<CompositionFeasibilityFunction<RealResource, Tally>>(),
        std::make_unique<CompositionCostFunction<RealResource, Tally>>(),
        std::make_unique<CompositionDominanceFunction<RealResource, Tally>>());
    presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<Tally>(std::make_unique<PenaltyInValue>(),
                               std::make_unique<TrivialFeasibilityFunction<Tally>>(),
                               std::make_unique<PenaltyCost>(),
                               std::make_unique<TallyDominance>());
    add_arcs(*graph);
    return graph;
}

/// @brief The model whose extension returns the penalty: the graph's defaults (the cost is slot 0,
///        component-wise dominance), and a zero cost on the tally.
inline std::unique_ptr<Graph> penalising_model(
    std::unique_ptr<ExtensionFunction<Tally>> extension = std::make_unique<PenalisingExtension>(),
    AddArcs add_arcs = &add_layers<Graph>) {
    auto graph = std::make_unique<Graph>();
    presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<Tally>(std::move(extension),
                               std::make_unique<TrivialFeasibilityFunction<Tally>>(),
                               std::make_unique<TrivialCostFunction<Tally>>(),
                               std::make_unique<TallyDominance>());
    add_arcs(*graph);
    return graph;
}

/// @brief The solutions of @p result as (cost, path) pairs, in order.
inline std::vector<std::pair<double, std::vector<size_t>>> solutions(const SolveResult& result) {
    std::vector<std::pair<double, std::vector<size_t>>> all;
    for (const auto& solution : result.solutions) {
        all.emplace_back(solution.cost, solution.path_arc_ids);
    }
    return all;
}

/// @brief Solves @p graph with a fresh @p Strategy algorithm, and counts its extended labels.
template <typename Strategy>
std::pair<SolveResult, size_t> solve_counting(
    Graph* graph, AlgorithmParams<Labels> params = AlgorithmParams<Labels>()) {
    auto algorithm = graph->create_algorithm<Strategy, Labels>(std::move(params));
    auto result = graph->solve(algorithm.get(),
                               std::numeric_limits<double>::infinity(),
                               /*preprocess=*/false);
    return {std::move(result), algorithm->get_number_of_extended_labels()};
}

}  // namespace penalty_test

/// @brief Nothing built in adds a penalty; CompositionExtensionFunction passes them on, a class
///        derived from it (which may extend otherwise) does not say so.
TEST(PenaltyContributions, TheBuiltInFunctionsDeclareWhatTheyDo) {
    EXPECT_FALSE(AdditionExtensionFunction<RealResource>().adds_penalty());
    EXPECT_FALSE(TrivialExtensionFunction<RealResource>().adds_penalty());
    EXPECT_TRUE(penalty_test::PenalisingExtension().adds_penalty());

    EXPECT_TRUE(CompositionExtensionFunction<RealResource>().handles_penalties());
    class DerivedComposition
        : public Clonable<DerivedComposition,
                          CompositionExtensionFunction<RealResource>,
                          ExtensionFunction<ResourceTypeComposition<RealResource>>> {};
    EXPECT_FALSE(DerivedComposition().handles_penalties());
}

/// @brief A path's cost is its arcs' plus the penalties its extension returned: on a chain of
///        three working arcs with a fee of 3, the second and third are charged 3 and 6. Its
///        column's cost (the arcs' original costs) includes them too.
TEST(PenaltyContributions, ThePathCostAddsThePenalties) {
    auto graph = std::make_unique<penalty_test::Graph>();
    presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<penalty_test::Tally>(
        std::make_unique<penalty_test::PenalisingExtension>(),
        std::make_unique<TrivialFeasibilityFunction<penalty_test::Tally>>(),
        std::make_unique<TrivialCostFunction<penalty_test::Tally>>(),
        std::make_unique<penalty_test::TallyDominance>());
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    graph->add_node(1);
    graph->add_node(2);
    graph->add_node(3, /*source=*/false, /*sink=*/true);
    for (size_t origin = 0; origin < 3; ++origin) {
        graph->add_arc(penalty_test::arc_values(1.0, 1, 3.0), origin, origin + 1, /*cost=*/1.0);
    }
    const auto result = graph->solve(AlgorithmBaseParams{},
                                     std::numeric_limits<double>::infinity(),
                                     /*preprocess=*/false);
    ASSERT_EQ(result.solutions.size(), 1U);
    EXPECT_DOUBLE_EQ(result.solutions.front().cost, 3.0 + 0.0 + 3.0 + 6.0);
    EXPECT_DOUBLE_EQ(result.solutions.front().column.cost, 3.0 + 0.0 + 3.0 + 6.0);
}

/// @brief A penalising component finds the paths, the costs and the extended labels that the same
///        penalty kept in its value and summed by CompositionCostFunction finds, with Simple and
///        Pulling.
TEST(PenaltyContributions, APenalisingComponentFindsWhatAPenaltyInTheValueFinds) {
    namespace pt = penalty_test;
    const auto compare = [](auto strategy) {
        using Strategy = decltype(strategy);
        auto in_value = pt::in_value_model();
        auto penalising = pt::penalising_model();
        const auto [expected, expected_labels] = pt::solve_counting<Strategy>(in_value.get());
        const auto [actual, actual_labels] = pt::solve_counting<Strategy>(penalising.get());
        ASSERT_FALSE(expected.solutions.empty());
        EXPECT_EQ(pt::solutions(actual), pt::solutions(expected));
        EXPECT_EQ(actual_labels, expected_labels);
    };
    {
        SCOPED_TRACE("Simple");
        compare(strategy::Simple{});
    }
    {
        SCOPED_TRACE("Pulling");
        compare(strategy::Pulling{});
    }
    // The penalties matter: without them the cheapest path costs less.
    auto free = std::make_unique<pt::Graph>();
    presets::add_cost_resource<RealResource>(*free);
    free->add_resource<pt::Tally>(std::make_unique<pt::FixedPenalty>(0.0),
                                  std::make_unique<TrivialFeasibilityFunction<pt::Tally>>(),
                                  std::make_unique<TrivialCostFunction<pt::Tally>>(),
                                  std::make_unique<pt::TallyDominance>());
    pt::add_layers(*free);
    auto penalising = pt::penalising_model();
    const auto without = pt::solve_counting<strategy::Simple>(free.get()).first;
    const auto with = pt::solve_counting<strategy::Simple>(penalising.get()).first;
    ASSERT_FALSE(without.solutions.empty());
    EXPECT_LT(without.solutions.front().cost, with.solutions.front().cost);
}

/// @brief The composition's dominance compares the penalties: on the diamond, the label charged
///        more does not dominate the one charged less, and the cheapest path is the one charged
///        less, as with the penalty kept in the value.
TEST(PenaltyContributions, TheDominanceComparesThePenalties) {
    namespace pt = penalty_test;
    auto in_value = pt::in_value_model(&pt::add_diamond<pt::Graph>);
    auto penalising = pt::penalising_model(std::make_unique<pt::PenalisingExtension>(),
                                           &pt::add_diamond<pt::Graph>);
    const auto expected = pt::solve_counting<strategy::Simple>(in_value.get()).first;
    const auto actual = pt::solve_counting<strategy::Simple>(penalising.get()).first;
    ASSERT_FALSE(actual.solutions.empty());
    EXPECT_DOUBLE_EQ(actual.solutions.front().cost, 1.0);
    EXPECT_EQ(pt::solutions(actual), pt::solutions(expected));

    // The relaxed rule leaving the cost out: the masked test compares the penalties too, so the
    // label charged less dominates the other.
    AlgorithmParams<pt::Labels> relaxed;
    relaxed.admission_rule = parts::AdmissionRule::Relaxed;
    relaxed.dominance_ignored_components = {0};
    const auto relaxed_actual =
        pt::solve_counting<strategy::Simple>(penalising.get(), relaxed).first;
    ASSERT_FALSE(relaxed_actual.solutions.empty());
    EXPECT_DOUBLE_EQ(relaxed_actual.solutions.front().cost, 1.0);
}

/// @brief Under the relaxed rule, leaving the cost component out of dominance, the masked test
///        compares the penalties as the composition's dominance does: the penalising model keeps
///        the labels the model with the penalty in its value keeps.
TEST(PenaltyContributions, TheRelaxedRuleComparesThePenalties) {
    namespace pt = penalty_test;
    AlgorithmParams<pt::Labels> relaxed;
    relaxed.admission_rule = parts::AdmissionRule::Relaxed;
    relaxed.dominance_ignored_components = {0};
    auto in_value = pt::in_value_model();
    auto penalising = pt::penalising_model();
    const auto [expected, expected_labels] =
        pt::solve_counting<strategy::Simple>(in_value.get(), relaxed);
    const auto [actual, actual_labels] =
        pt::solve_counting<strategy::Simple>(penalising.get(), relaxed);
    ASSERT_FALSE(expected.solutions.empty());
    EXPECT_EQ(pt::solutions(actual), pt::solutions(expected));
    EXPECT_EQ(actual_labels, expected_labels);
}

/// @brief A kept algorithm's repeat solves find what a fresh one finds: a reused label starts
///        without the penalties of the path it held, whether its value is reset or kept
///        (@c ExtensionFunction::overwrites_value).
TEST(PenaltyContributions, AReusedLabelStartsWithoutPenalties) {
    namespace pt = penalty_test;
    for (const bool overwrites : {true, false}) {
        SCOPED_TRACE(overwrites ? "value kept" : "value reset");
        auto graph = pt::penalising_model(std::make_unique<pt::PenalisingExtension>(overwrites));
        const auto fresh = pt::solve_counting<strategy::Simple>(graph.get()).first;
        ASSERT_FALSE(fresh.solutions.empty());
        AlgorithmParams<pt::Labels> keep;
        keep.release_after_solve = false;
        auto kept = graph->create_algorithm<strategy::Simple, pt::Labels>(keep);
        for (int solve = 0; solve < 3; ++solve) {
            const auto again = graph->solve(kept.get(),
                                            std::numeric_limits<double>::infinity(),
                                            /*preprocess=*/false);
            EXPECT_EQ(pt::solutions(again), pt::solutions(fresh)) << "solve " << solve;
        }
    }
}

/// @brief The composition's dominance compares the penalties: of two labels with the same
///        components, the one charged less dominates. The cost adds them; a copy carries them.
TEST(PenaltyContributions, TheDominanceAndTheCostReadThePenalties) {
    auto graph = penalty_test::penalising_model();
    const auto& node_resource = *graph->get_node(1)->resource;
    const auto cheaper = node_resource.copy();
    const auto charged = node_resource.copy();
    charged->add_penalty(2.0);
    EXPECT_EQ(cheaper->get_penalty(), 0.0);
    EXPECT_EQ(charged->get_penalty(), 2.0);
    EXPECT_EQ(charged->get_cost(), cheaper->get_cost() + 2.0);
    EXPECT_TRUE(*cheaper <= *charged);
    EXPECT_FALSE(*charged <= *cheaper);
    EXPECT_EQ(charged->copy()->get_penalty(), 2.0);
    EXPECT_THROW(charged->add_penalty(-1.0), std::logic_error);
    charged->reset(*cheaper);
    EXPECT_EQ(charged->get_penalty(), 0.0);
}

/// @brief A negative penalty, or a NaN, is refused in every build: a penalty is a cost to pay.
TEST(PenaltyContributions, ANegativePenaltyThrows) {
    for (const double penalty : {-1.0, std::numeric_limits<double>::quiet_NaN()}) {
        SCOPED_TRACE(penalty);
        auto graph =
            penalty_test::penalising_model(std::make_unique<penalty_test::FixedPenalty>(penalty));
        try {
            static_cast<void>(graph->solve(AlgorithmBaseParams{},
                                           std::numeric_limits<double>::infinity(),
                                           /*preprocess=*/false));
            ADD_FAILURE() << "not refused";
        } catch (const std::logic_error& error) {
            const std::string message = error.what();
            EXPECT_NE(message.find("FixedPenalty"), std::string::npos) << message;
            EXPECT_NE(message.find("a penalty is a cost to pay"), std::string::npos) << message;
        }
    }
}

/// @brief A whole-label extension that does not declare that it passes penalties on is refused
///        when a penalising component is added; one that declares it is accepted.
TEST(PenaltyContributions, AWholeLabelExtensionThatDropsPenaltiesIsRefused) {
    namespace pt = penalty_test;
    class Derived : public Clonable<Derived,
                                    CompositionExtensionFunction<RealResource, pt::Tally>,
                                    ExtensionFunction<pt::Composed>> {};
    class Declared : public Clonable<Declared,
                                     CompositionExtensionFunction<RealResource, pt::Tally>,
                                     ExtensionFunction<pt::Composed>> {
        public:
            [[nodiscard]] bool handles_penalties() const override { return true; }
    };
    const auto make = [](std::unique_ptr<ExtensionFunction<pt::Composed>> whole_label) {
        auto graph = std::make_unique<pt::Graph>(
            std::move(whole_label),
            std::make_unique<CompositionFeasibilityFunction<RealResource, pt::Tally>>(),
            std::make_unique<ComponentCostFunction<0, RealResource, pt::Tally>>(0),
            std::make_unique<CompositionDominanceFunction<RealResource, pt::Tally>>());
        presets::add_cost_resource<RealResource>(*graph);
        graph->add_resource<pt::Tally>(std::make_unique<pt::PenalisingExtension>(),
                                       std::make_unique<TrivialFeasibilityFunction<pt::Tally>>(),
                                       std::make_unique<TrivialCostFunction<pt::Tally>>(),
                                       std::make_unique<pt::TallyDominance>());
        return graph;
    };
    try {
        static_cast<void>(make(std::make_unique<Derived>()));
        ADD_FAILURE() << "not refused";
    } catch (const std::invalid_argument& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("PenalisingExtension"), std::string::npos) << message;
        EXPECT_NE(message.find("handles_penalties"), std::string::npos) << message;
    }
    auto declared = make(std::make_unique<Declared>());
    pt::add_layers(*declared);
    auto reference = pt::penalising_model();
    EXPECT_EQ(pt::solutions(pt::solve_counting<strategy::Simple>(declared.get()).first),
              pt::solutions(pt::solve_counting<strategy::Simple>(reference.get()).first));
}

/// @brief A penalising model is forward only: the model checks refuse it backward and
///        bidirectionally, saying why.
TEST(PenaltyContributions, BackwardAndBidirectionalAreRefused) {
    auto graph = penalty_test::penalising_model();
    for (const auto direction : {SearchDirection::Backward, SearchDirection::Bidirectional}) {
        SCOPED_TRACE(to_string(direction));
        const auto report = graph->check_model(direction);
        const bool names_penalties =
            std::any_of(report.problems.begin(), report.problems.end(), [](const auto& problem) {
                return problem.find("adds a penalty to the cost") != std::string::npos;
            });
        EXPECT_TRUE(names_penalties);
        AlgorithmParams<penalty_test::Labels> params;
        params.direction = direction;
        EXPECT_THROW(static_cast<void>(graph->solve(params, /*preprocess=*/false)), ModelRefused);
    }
    EXPECT_TRUE(penalty_test::in_value_model()->check_model(SearchDirection::Forward).ok());
    EXPECT_TRUE(graph->check_model(SearchDirection::Forward).ok());
}

/// @brief The completion bound does not count penalties: the incumbent prune compares the cost
///        alone and records its proof loss, and the threshold prune refuses the model.
TEST(PenaltyContributions, TheCostIsNotAdditiveForTheCompletionBound) {
    namespace pt = penalty_test;
    auto graph = pt::penalising_model();
    EXPECT_TRUE(graph->get_node(0)->resource->adds_penalties());
    EXPECT_FALSE(graph->get_node(0)->resource->is_cost_additive());
    EXPECT_FALSE(pt::in_value_model()->get_node(0)->resource->adds_penalties());

    AlgorithmParams<pt::Labels> incumbent;
    incumbent.prune_by_incumbent = true;
    const auto pruned = pt::solve_counting<strategy::Simple>(graph.get(), incumbent).first;
    EXPECT_FALSE(pruned.proven);
    EXPECT_NE(pruned.proof_lost_by.find("incumbent_prune"), std::string::npos)
        << pruned.proof_lost_by;

    AlgorithmParams<pt::Labels> threshold;
    threshold.prune_by_threshold = true;
    try {
        static_cast<void>(pt::solve_counting<strategy::Simple>(graph.get(), threshold));
        ADD_FAILURE() << "not refused";
    } catch (const std::invalid_argument& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("adds a penalty to the cost"), std::string::npos) << message;
    }
}

namespace penalty_test {

/// @brief Component-wise dominance with a declared cost order: a dominance compares the
///        penalties and every component, and the costs here are small, so 1e-9 is a true promise.
class DeclaredOrder
    : public Clonable<DeclaredOrder, CompositionDominanceFunction<RealResource, Tally>,
                      DominanceFunction<Composed>> {
    public:
        [[nodiscard]] std::optional<double> cost_order_tolerance() const override { return 1e-9; }
};

/// @brief The penalising model of @ref penalising_model, with @p dominance.
inline std::unique_ptr<Graph> penalising_model_with(
    std::unique_ptr<DominanceFunction<Composed>> dominance, AddArcs add_arcs) {
    auto graph = std::make_unique<Graph>(
        std::make_unique<CompositionExtensionFunction<RealResource, Tally>>(),
        std::make_unique<CompositionFeasibilityFunction<RealResource, Tally>>(),
        std::make_unique<ComponentCostFunction<0, RealResource, Tally>>(0),
        std::move(dominance));
    presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<Tally>(std::make_unique<PenalisingExtension>(),
                               std::make_unique<TrivialFeasibilityFunction<Tally>>(),
                               std::make_unique<TrivialCostFunction<Tally>>(),
                               std::make_unique<TallyDominance>());
    add_arcs(*graph);
    return graph;
}

/// @brief Solves @p graph with a fresh Simple algorithm on @p Container.
template <typename Container>
std::pair<SolveResult, size_t> solve_on(Graph* graph, AlgorithmParams<Container> params) {
    auto algorithm = graph->create_algorithm<strategy::Simple, Container>(std::move(params));
    auto result = graph->solve(algorithm.get(),
                               std::numeric_limits<double>::infinity(),
                               /*preprocess=*/false);
    return {std::move(result), algorithm->get_number_of_extended_labels()};
}

}  // namespace penalty_test

/// @brief In cost order (a model chooses it; the storing order stays the default), a penalising
///        model finds what it finds in storing order: the masked test of the relaxed rule compares
///        the penalties in both orders (rcspp/label/label_dominance.hpp). The default dominance
///        infers no cost order for a penalising model, whose cost adds the penalties to the cost
///        function's value (a sum, whose rounding the one ulp of the list need not cover); a
///        declared one is kept, and holds under RCSPP_VERIFY_COST_ORDER.
TEST(PenaltyContributions, TheCostOrderComparesThePenalties) {
    namespace pt = penalty_test;
    for (const pt::AddArcs add_arcs : {&pt::add_layers<pt::Graph>, &pt::add_diamond<pt::Graph>}) {
        auto inferred = pt::penalising_model(std::make_unique<pt::PenalisingExtension>(), add_arcs);
        const auto resource = inferred->get_resource_factory().create_resource(/*node_id=*/0);
        EXPECT_FALSE(resource->cost_order_tolerance().has_value());

        auto declared = pt::penalising_model_with(std::make_unique<pt::DeclaredOrder>(), add_arcs);
        const auto declared_resource =
            declared->get_resource_factory().create_resource(/*node_id=*/0);
        EXPECT_EQ(declared_resource->cost_order_tolerance(), std::optional<double>(1e-9));

        for (const bool relax : {false, true}) {
            AlgorithmParams<pt::Labels> in_storing_order;
            AlgorithmParams<pt::Labels> in_cost_order{pt::Labels(LabelOrder::Cost)};
            if (relax) {
                in_storing_order.admission_rule = parts::AdmissionRule::Relaxed;
                in_storing_order.dominance_ignored_components = {0};
                in_cost_order.admission_rule = parts::AdmissionRule::Relaxed;
                in_cost_order.dominance_ignored_components = {0};
            }
            const auto expected = pt::solve_on(inferred.get(), in_storing_order);
            for (auto* graph : {inferred.get(), declared.get()}) {
                const auto actual = pt::solve_on(graph, in_cost_order);
                ASSERT_FALSE(actual.first.solutions.empty());
                EXPECT_EQ(actual.first.solutions.front().cost,
                          expected.first.solutions.front().cost)
                    << "relaxed " << relax;
                EXPECT_EQ(actual.second, expected.second) << "relaxed " << relax;
            }
        }
    }
}
