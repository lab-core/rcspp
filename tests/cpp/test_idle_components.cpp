// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment.
// All rights reserved.

// No call for a component that does nothing: a resource bound to a function that declares every
// value feasible, or a zero cost, answers without calling it; a label taken from the pool for an
// extension keeps the values its extension writes whole instead of resetting them first. Each
// declaration is the built-in class's own (a derived class may do otherwise), and the searches
// find what they found.

#include <gtest/gtest.h>

#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"

using namespace rcspp;  // NOLINT(google-build-using-namespace)

namespace idle_test {

/// @brief A real value that counts its resets: how many a search makes.
class CountedValue {
    public:
        CountedValue() = default;
        explicit CountedValue(double value) : value_(value) {}

        void reset() {
            ++resets;
            value_ = 0.0;
        }
        [[nodiscard]] double get_value() const { return value_; }
        void set_value(double value) { value_ = value; }
        [[nodiscard]] std::string to_string() const { return std::to_string(value_); }

        static inline size_t resets = 0;  ///< every reset of every CountedValue

    private:
        double value_ = 0.0;
};

/// @brief Adds the arc's value, declaring that it writes the whole value when @p declares.
class CountedAddition : public Clonable<CountedAddition, ExtensionFunction<CountedValue>> {
    public:
        explicit CountedAddition(bool declares) : declares_(declares) {}
        void extend(const CountedValue& resource, const CountedValue& arc_value,
                    CountedValue* extended) override {
            extended->set_value(resource.get_value() + arc_value.get_value());
        }
        [[nodiscard]] bool overwrites_value() const override { return declares_; }

    private:
        bool declares_;
};

/// @brief Adds the arc's value to the value the extended label holds, not to the current one:
///        it reads its output, so it needs the reset, and declares nothing. A reused label that
///        kept its old value would change the result.
class ReadsItsOutput : public Clonable<ReadsItsOutput, ExtensionFunction<RealResource>> {
    public:
        void extend(const RealResource& resource, const RealResource& arc_value,
                    RealResource* extended) override {
            extended->set_value(resource.get_value() + extended->get_value() +
                                arc_value.get_value());
        }
};

/// @brief Every value feasible, counting its calls; declares it when @p declares.
class CountingFeasibility
    : public Clonable<CountingFeasibility, FeasibilityFunction<RealResource>> {
    public:
        CountingFeasibility(bool declares, std::shared_ptr<size_t> calls)
            : declares_(declares), calls_(std::move(calls)) {}
        [[nodiscard]] bool is_feasible(const RealResource& /*resource*/) override {
            ++*calls_;
            return true;
        }
        [[nodiscard]] JoinRule join_rule() const override { return JoinRule::AlwaysTrue; }
        [[nodiscard]] bool always_feasible() const override { return declares_; }

    private:
        bool declares_;
        std::shared_ptr<size_t> calls_;
};

/// @brief A counting subclass of TrivialFeasibilityFunction: it may test otherwise, so it is
///        called.
class CountingTrivialFeasibility
    : public Clonable<CountingTrivialFeasibility, TrivialFeasibilityFunction<RealResource>,
                      FeasibilityFunction<RealResource>> {
    public:
        explicit CountingTrivialFeasibility(std::shared_ptr<size_t> calls)
            : calls_(std::move(calls)) {}
        [[nodiscard]] bool is_feasible(const RealResource& /*resource*/) override {
            ++*calls_;
            return true;
        }

    private:
        std::shared_ptr<size_t> calls_;
};

/// @brief A zero cost, counting its calls; declares @c CostKind::Zero when @p declares.
class CountingZeroCost : public Clonable<CountingZeroCost, CostFunction<RealResource>> {
    public:
        CountingZeroCost(bool declares, std::shared_ptr<size_t> calls)
            : declares_(declares), calls_(std::move(calls)) {}
        [[nodiscard]] double get_cost(const RealResource& /*resource*/) const override {
            ++*calls_;
            return 0.0;
        }
        [[nodiscard]] CostKind cost_kind() const override {
            return declares_ ? CostKind::Zero : CostKind::Unspecified;
        }

    private:
        bool declares_;
        std::shared_ptr<size_t> calls_;
};

/// @brief A small layered graph of @p Graph: a source (0), two layers of three nodes and a sink
///        (7), every arc between consecutive layers, arc values from @p value(origin, destination)
///        in every component.
template <typename Graph, typename ValueCallable>
void add_layers(Graph& graph, const ValueCallable& value) {
    graph.add_node(0, /*source=*/true, /*sink=*/false);
    for (size_t node = 1; node <= 6; ++node) {
        graph.add_node(node);
    }
    graph.add_node(7, /*source=*/false, /*sink=*/true);
    const auto arc = [&](size_t origin, size_t destination) {
        graph.add_arc(value(origin, destination), origin, destination);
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

/// @brief An arc cost that makes the paths' costs differ.
inline double arc_cost(size_t origin, size_t destination) {
    return static_cast<double>(((origin * 7) + (destination * 3)) % 11) + 1.0;
}

/// @brief A graph of a real cost and a real time (limited to 4), the time's feasibility and cost
///        given.
inline std::unique_ptr<ResourceGraph<RealResource>> real_graph(
    std::unique_ptr<FeasibilityFunction<RealResource>> time_feasibility,
    std::unique_ptr<CostFunction<RealResource>> time_cost) {
    auto graph = std::make_unique<ResourceGraph<RealResource>>();
    presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                      std::move(time_feasibility),
                                      std::move(time_cost),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    add_layers(*graph, [](size_t origin, size_t destination) {
        return std::tuple<std::vector<std::tuple<double>>>(
            {std::tuple<double>(arc_cost(origin, destination)),
             std::tuple<double>(static_cast<double>((origin + destination) % 2) + 1.0)});
    });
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

}  // namespace idle_test

/// @brief The declarations: TrivialFeasibilityFunction declares every value feasible; the
///        built-in extensions that write the whole value declare it, TrivialExtensionFunction
///        (which leaves it) does not; CompositionExtensionFunction extends each component through
///        its own extender; a class derived from one of them, which may do otherwise, declares
///        nothing (except below the final steps of the threshold and arc-endpoint forms).
TEST(IdleComponents, TheBuiltInFunctionsDeclareWhatTheyDo) {
    EXPECT_TRUE(TrivialFeasibilityFunction<RealResource>().always_feasible());
    EXPECT_FALSE(MinMaxFeasibilityFunction<RealResource>(0.0, 1.0).always_feasible());
    EXPECT_FALSE(
        idle_test::CountingTrivialFeasibility(std::make_shared<size_t>(0)).always_feasible());

    EXPECT_TRUE(AdditionExtensionFunction<RealResource>().overwrites_value());
    EXPECT_TRUE(DifferenceExtensionFunction<SizeTSetResource>().overwrites_value());
    EXPECT_TRUE(IntersectionExtensionFunction<SizeTSetResource>().overwrites_value());
    EXPECT_TRUE(UnionExtensionFunction<SizeTSetResource>().overwrites_value());
    EXPECT_TRUE(TimeWindowExtensionFunction<RealResource>(
                    std::map<size_t, std::pair<double, double>>{{0, {0.0, 1.0}}})
                    .overwrites_value());
    EXPECT_TRUE(CapacityExtensionFunction<RealResource>(10.0).overwrites_value());
    EXPECT_TRUE(
        NgPathExtensionFunction<SizeTBitsetResource>(std::map<size_t, std::set<size_t>>{{0, {0}}})
            .overwrites_value());
    EXPECT_FALSE(TrivialExtensionFunction<RealResource>().overwrites_value());
    // On a value type of the user's, the built-ins do not know what set_value leaves.
    EXPECT_FALSE(AdditionExtensionFunction<idle_test::CountedValue>().overwrites_value());
    class DerivedAddition : public Clonable<DerivedAddition,
                                            AdditionExtensionFunction<RealResource>,
                                            ExtensionFunction<RealResource>> {};
    EXPECT_FALSE(DerivedAddition().overwrites_value());

    EXPECT_TRUE(CompositionExtensionFunction<RealResource>().extends_each_component());
    class DerivedComposition
        : public Clonable<DerivedComposition,
                          CompositionExtensionFunction<RealResource>,
                          ExtensionFunction<ResourceTypeComposition<RealResource>>> {};
    EXPECT_FALSE(DerivedComposition().extends_each_component());
}

/// @brief A feasibility function that declares every value feasible is never called; one that
///        does not (a counting subclass of TrivialFeasibilityFunction included) is; the searches
///        find the same paths, forward and backward.
TEST(IdleComponents, AnAlwaysFeasibleFunctionIsNeverCalled) {
    namespace it = idle_test;
    for (const auto direction : {SearchDirection::Forward, SearchDirection::Backward}) {
        SCOPED_TRACE(to_string(direction));
        AlgorithmParams<LabelList<ResourceTypeComposition<RealResource>>> params;
        params.direction = direction;
        auto declared_calls = std::make_shared<size_t>(0);
        auto declared =
            it::real_graph(std::make_unique<it::CountingFeasibility>(true, declared_calls),
                           std::make_unique<TrivialCostFunction<RealResource>>());
        auto undeclared_calls = std::make_shared<size_t>(0);
        auto undeclared =
            it::real_graph(std::make_unique<it::CountingFeasibility>(false, undeclared_calls),
                           std::make_unique<TrivialCostFunction<RealResource>>());
        auto derived_calls = std::make_shared<size_t>(0);
        auto derived =
            it::real_graph(std::make_unique<it::CountingTrivialFeasibility>(derived_calls),
                           std::make_unique<TrivialCostFunction<RealResource>>());

        const auto expected = undeclared->solve(params, /*preprocess=*/false);
        EXPECT_GT(*undeclared_calls, 0U);
        const auto actual = declared->solve(params, /*preprocess=*/false);
        EXPECT_EQ(*declared_calls, 0U);
        EXPECT_EQ(it::solutions(actual), it::solutions(expected));
        (void)derived->solve(params, /*preprocess=*/false);
        EXPECT_GT(*derived_calls, 0U);
    }
}

/// @brief A cost function that declares a zero cost is never called, and the costs are the same.
TEST(IdleComponents, AZeroCostIsNeverEvaluated) {
    namespace it = idle_test;
    // CompositionCostFunction sums every component's cost, so the second component's is read.
    auto declared_calls = std::make_shared<size_t>(0);
    auto undeclared_calls = std::make_shared<size_t>(0);
    const auto summing = [](std::unique_ptr<CostFunction<RealResource>> time_cost) {
        auto graph = std::make_unique<ResourceGraph<RealResource>>(
            std::make_unique<CompositionExtensionFunction<RealResource>>(),
            std::make_unique<CompositionFeasibilityFunction<RealResource>>(),
            std::make_unique<CompositionCostFunction<RealResource>>(),
            std::make_unique<CompositionDominanceFunction<RealResource>>());
        presets::add_cost_resource<RealResource>(*graph);
        graph->add_resource<RealResource>(
            std::make_unique<AdditionExtensionFunction<RealResource>>(),
            std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
            std::move(time_cost),
            std::make_unique<ValueDominanceFunction<RealResource>>());
        it::add_layers(*graph, [](size_t origin, size_t destination) {
            return std::tuple<std::vector<std::tuple<double>>>(
                {std::tuple<double>(it::arc_cost(origin, destination)), std::tuple<double>(1.0)});
        });
        return graph;
    };
    auto with_zero = summing(std::make_unique<it::CountingZeroCost>(true, declared_calls));
    auto without = summing(std::make_unique<it::CountingZeroCost>(false, undeclared_calls));
    const auto expected = without->solve(AlgorithmBaseParams{});
    EXPECT_GT(*undeclared_calls, 0U);
    const auto actual = with_zero->solve(AlgorithmBaseParams{});
    EXPECT_EQ(*declared_calls, 0U);
    EXPECT_EQ(it::solutions(actual), it::solutions(expected));
}

/// @brief A label taken from the pool for an extension keeps the values of the components whose
///        extension declares it writes them whole: none of them is reset. Without the
///        declaration they are; with a composition extension of another class, every component is.
///        The repeat solves of a kept algorithm find what a fresh algorithm finds, either way.
TEST(IdleComponents, AReusedLabelResetsOnlyTheValuesItsExtensionDoesNotWrite) {
    namespace it = idle_test;
    using Composed = ResourceTypeComposition<RealResource, it::CountedValue>;
    using Labels = LabelList<Composed>;
    class OtherComposition
        : public Clonable<OtherComposition,
                          CompositionExtensionFunction<RealResource, it::CountedValue>,
                          ExtensionFunction<Composed>> {};
    const auto make = [](bool declares, bool own_composition) {
        auto graph = std::make_unique<ResourceGraph<RealResource, it::CountedValue>>(
            own_composition
                ? std::unique_ptr<ExtensionFunction<Composed>>(std::make_unique<OtherComposition>())
                : std::unique_ptr<ExtensionFunction<Composed>>(
                      std::make_unique<
                          CompositionExtensionFunction<RealResource, it::CountedValue>>()),
            std::make_unique<CompositionFeasibilityFunction<RealResource, it::CountedValue>>(),
            std::make_unique<ComponentCostFunction<0, RealResource, it::CountedValue>>(0),
            std::make_unique<CompositionDominanceFunction<RealResource, it::CountedValue>>());
        presets::add_cost_resource<RealResource>(*graph);
        graph->add_resource<it::CountedValue>(
            std::make_unique<it::CountedAddition>(declares),
            std::make_unique<TrivialFeasibilityFunction<it::CountedValue>>(),
            std::make_unique<TrivialCostFunction<it::CountedValue>>(),
            std::make_unique<TrivialDominanceFunction<it::CountedValue>>());
        it::add_layers(*graph, [](size_t origin, size_t destination) {
            return std::tuple<std::vector<std::tuple<double>>, std::vector<std::tuple<double>>>(
                {std::tuple<double>(it::arc_cost(origin, destination))},
                {std::tuple<double>(1.0)});
        });
        return graph;
    };
    constexpr double kInfinity = std::numeric_limits<double>::infinity();
    std::map<std::pair<bool, bool>, size_t> resets;
    for (const bool declares : {true, false}) {
        for (const bool own_composition : {false, true}) {
            SCOPED_TRACE(std::string(declares ? "declared" : "not declared") +
                         (own_composition ? ", a composition extension of another class" : ""));
            auto graph = make(declares, own_composition);
            AlgorithmParams<Labels> keep;
            keep.release_after_solve = false;
            auto kept = graph->create_algorithm<strategy::Simple>(keep);
            const auto first = graph->solve(kept.get(), kInfinity, /*preprocess=*/false);
            it::CountedValue::resets = 0;
            const auto second = graph->solve(kept.get(), kInfinity, /*preprocess=*/false);
            resets[std::make_pair(declares, own_composition)] = it::CountedValue::resets;
            const auto fresh = graph->solve<strategy::Simple, Labels>(AlgorithmParams<Labels>(),
                                                                      /*preprocess=*/false);
            EXPECT_EQ(it::solutions(second), it::solutions(first));
            EXPECT_EQ(it::solutions(second), it::solutions(fresh));
            ASSERT_FALSE(second.solutions.empty());
        }
    }
    // Declared, only the start label's value is reset; otherwise every reused label's is.
    const size_t declared = resets[std::make_pair(true, false)];
    const size_t undeclared = resets[std::make_pair(false, false)];
    EXPECT_LE(declared, 1U);
    EXPECT_GT(undeclared, declared);
    EXPECT_EQ(resets[std::make_pair(true, true)], undeclared);
    EXPECT_EQ(resets[std::make_pair(false, true)], undeclared);
}

/// @brief Some components overwrite and some do not (an extension that reads its output): a kept
///        algorithm's repeat solves, and those on a copy of the graph (whose extenders are clones),
///        find what a fresh algorithm finds. A reused label that kept the reading component's old
///        value would not. (Forward: an extension that declares no direction kind is refused
///        backward.)
TEST(IdleComponents, AComponentThatReadsItsOutputIsStillReset) {
    namespace it = idle_test;
    using Labels = LabelList<ResourceTypeComposition<RealResource>>;
    auto graph = std::make_unique<ResourceGraph<RealResource>>();
    presets::add_cost_resource<RealResource>(*graph);
    graph->add_resource<RealResource>(std::make_unique<it::ReadsItsOutput>(),
                                      std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                      std::make_unique<TrivialCostFunction<RealResource>>(),
                                      std::make_unique<ValueDominanceFunction<RealResource>>());
    it::add_layers(*graph, [](size_t origin, size_t destination) {
        return std::tuple<std::vector<std::tuple<double>>>(
            {std::tuple<double>(it::arc_cost(origin, destination)),
             std::tuple<double>(static_cast<double>((origin * destination) % 3))});
    });
    const auto copy = graph->clone();
    for (auto* solved : {graph.get(), copy.get()}) {
        SCOPED_TRACE(solved == graph.get() ? "the graph" : "its copy");
        AlgorithmParams<Labels> keep;
        keep.release_after_solve = false;
        auto kept = solved->create_algorithm<strategy::Simple>(keep);
        const auto fresh = solved->solve<strategy::Simple, Labels>(AlgorithmParams<Labels>(),
                                                                   /*preprocess=*/false);
        ASSERT_FALSE(fresh.solutions.empty());
        for (int solve = 0; solve < 3; ++solve) {
            const auto again = solved->solve(kept.get(),
                                             std::numeric_limits<double>::infinity(),
                                             /*preprocess=*/false);
            EXPECT_EQ(it::solutions(again), it::solutions(fresh)) << "solve " << solve;
        }
    }
}
