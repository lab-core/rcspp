// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment.
// All rights reserved.

// LabelList in cost order (LabelOrder::Cost): the container itself (the order, the erasures, the
// list built when read, the scans the promise lets it skip), and the searches on it against the
// same searches in storing order, with and without a dominance function that declares a cost order:
// the same extensions, labels and solutions, fewer dominance tests, and a wrong promise caught by
// RCSPP_VERIFY_COST_ORDER (the Debug builds). Then the promise CompositionDominanceFunction infers
// from the components and the cost function, that storing order stays the default (the cost
// order is chosen through the params' container), and the dominance keys.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "rcspp/rcspp.hpp"
#include "util/golden_harness.hpp"
#include "util/parity.hpp"
#include "util/random_instance.hpp"

using namespace rcspp;  // NOLINT(google-build-using-namespace)

namespace cost_order_test {

using Composed = ResourceTypeComposition<RealResource>;
using List = LabelList<Composed>;
using Stored = parts::StoredLabel<Composed>;

/// @brief An empty list in cost order.
inline List by_cost() {
    return List(LabelOrder::Cost);
}
constexpr double kInf = std::numeric_limits<double>::infinity();

/// The tolerance the tests declare: the default model's cost component compares within the
/// machine epsilon (value_leq), so any larger tolerance is a true promise.
constexpr double kTolerance = 1e-9;

/// @brief What a counting dominance function saw: every test, and those whose first label costs
///        more than the second's cost + the declared tolerance (which a promise lets a list in
///        cost order skip).
struct Counts {
        size_t tests = 0;
        size_t outside = 0;
};

/// @brief Component-wise dominance (@c CompositionDominanceFunction), declaring a cost order
///        (the same forward and backward, or one each), and counting its tests into @p counts if
///        given, with those outside the declared tolerance of their direction. A derived class,
///        so it infers no promise unless told to (@ref infer_from_components).
template <typename... ResourceTypes>
class DeclaringDominance
    : public Clonable<DeclaringDominance<ResourceTypes...>,
                      CompositionDominanceFunction<ResourceTypes...>,
                      DominanceFunction<ResourceTypeComposition<ResourceTypes...>>> {
        using Base = CompositionDominanceFunction<ResourceTypes...>;
        using ResourceClass = Resource<ResourceTypeComposition<ResourceTypes...>>;

    public:
        explicit DeclaringDominance(std::optional<double> tolerance,
                                    std::shared_ptr<Counts> counts = nullptr)
            : tolerance_(tolerance), back_tolerance_(tolerance), counts_(std::move(counts)) {}

        DeclaringDominance(std::optional<double> tolerance, std::optional<double> back_tolerance,
                           std::shared_ptr<Counts> counts)
            : tolerance_(tolerance), back_tolerance_(back_tolerance), counts_(std::move(counts)) {}

        [[nodiscard]] bool check_dominance(const ResourceClass& lhs,
                                           const ResourceClass& rhs) override {
            count(lhs, rhs, tolerance_);
            return Base::check_dominance(lhs, rhs);
        }

        [[nodiscard]] bool check_back_dominance(const ResourceClass& lhs,
                                                const ResourceClass& rhs) override {
            count(lhs, rhs, back_tolerance_);
            return Base::check_back_dominance(lhs, rhs);
        }

        [[nodiscard]] std::optional<double> cost_order_tolerance() const override {
            return tolerance_;
        }
        [[nodiscard]] std::optional<double> back_cost_order_tolerance() const override {
            return back_tolerance_;
        }

        /// @brief Declares requires_component_dominance (it tests as the base does), so that,
        ///        declaring no tolerance, it has one inferred.
        void infer_from_components() { infers_ = true; }
        [[nodiscard]] bool requires_component_dominance() const override { return infers_; }

    private:
        void count(const ResourceClass& lhs, const ResourceClass& rhs,
                   std::optional<double> tolerance) const {
            if (counts_ == nullptr) {
                return;
            }
            ++counts_->tests;
            if (tolerance.has_value() && lhs.get_cost() > rhs.get_cost() + *tolerance) {
                ++counts_->outside;
            }
        }

        std::optional<double> tolerance_;
        std::optional<double> back_tolerance_;
        std::shared_ptr<Counts> counts_;
        bool infers_ = false;
};

/// @brief A dominance that lets a label dominate one costing up to @p slack less (the costs
///        within @p slack, the other components as usual), declaring the tolerance @p declared:
///        a wrong promise when it is below @p slack (by default 1 and 0), a true one otherwise.
template <typename... ResourceTypes>
class LooseDominance
    : public Clonable<LooseDominance<ResourceTypes...>,
                      CompositionDominanceFunction<ResourceTypes...>,
                      DominanceFunction<ResourceTypeComposition<ResourceTypes...>>> {
        using ResourceClass = Resource<ResourceTypeComposition<ResourceTypes...>>;

    public:
        explicit LooseDominance(double slack = 1.0, double declared = 0.0)
            : slack_(slack), declared_(declared) {}

        [[nodiscard]] bool check_dominance(const ResourceClass& lhs,
                                           const ResourceClass& rhs) override {
            size_t component = 0;
            return lhs.for_each_component_and(
                rhs,
                [&component, slack = slack_](const auto& lhs_res, const auto& rhs_res) {
                    if (component++ == 0) {
                        return lhs_res.get_value().get_value() <=
                               rhs_res.get_value().get_value() + slack;
                    }
                    return lhs_res <= rhs_res;
                });
        }
        [[nodiscard]] std::optional<double> cost_order_tolerance() const override {
            return declared_;
        }

    private:
        double slack_;
        double declared_;
};

/// @brief An empty graph of @p ResourceTypes with the default functions, but @p dominance as its
///        composition dominance function.
template <typename... ResourceTypes>
std::unique_ptr<ResourceGraph<ResourceTypes...>> graph_with(
    std::unique_ptr<DominanceFunction<ResourceTypeComposition<ResourceTypes...>>> dominance) {
    return std::make_unique<ResourceGraph<ResourceTypes...>>(
        std::make_unique<CompositionExtensionFunction<ResourceTypes...>>(),
        std::make_unique<CompositionFeasibilityFunction<ResourceTypes...>>(),
        std::make_unique<ComponentCostFunction<0, ResourceTypes...>>(0),
        std::move(dominance));
}

/// @brief An empty graph whose dominance declares @p tolerance (none: no promise), counting into
///        @p counts.
template <typename... ResourceTypes>
std::unique_ptr<ResourceGraph<ResourceTypes...>> declaring_graph(
    std::optional<double> tolerance, std::shared_ptr<Counts> counts = nullptr) {
    // Converted here: a pack is deduced from the exact type, without the derived-to-base step.
    std::unique_ptr<DominanceFunction<ResourceTypeComposition<ResourceTypes...>>> dominance =
        std::make_unique<DeclaringDominance<ResourceTypes...>>(tolerance, std::move(counts));
    return graph_with<ResourceTypes...>(std::move(dominance));
}

/// @brief The random instances of the parity cases: 12 nodes, a time window, a binding capacity,
///        costs of both signs, one or two sinks.
inline std::vector<test_util::InstanceConfig> random_configs() {
    std::vector<test_util::InstanceConfig> all;
    for (uint32_t seed = 1; seed <= 2; ++seed) {
        for (const size_t sinks : {size_t{1}, size_t{2}}) {
            test_util::InstanceConfig config;
            config.num_nodes = 12;
            config.with_time_window = true;
            config.with_capacity = true;
            config.capacity_binds = true;
            config.mixed_sign_costs = true;
            config.num_sinks = sinks;
            config.seed = seed;
            all.push_back(config);
        }
    }
    return all;
}

/// @brief The parity cases (golden and random instances), their graphs built by @p empty_graph.
template <typename EmptyGraphCallable>
std::vector<parity::Case> cases(const EmptyGraphCallable& empty_graph) {
    namespace gl = golden_labelling;
    std::vector<parity::Case> all;
    for (const gl::Spec& spec : gl::specs()) {
        if (spec.seed > 4 && spec.seed != 9 && spec.seed != 10 && spec.seed != 13) {
            continue;
        }
        all.push_back({"golden s" + std::to_string(spec.seed) + " n" + std::to_string(spec.n),
                       [spec, empty_graph] { return gl::build(gl::generate(spec), empty_graph()); },
                       1,
                       25.0});
    }
    for (const auto& config : random_configs()) {
        const auto probe = test_util::build_instance(config);
        all.push_back({"random " + test_util::describe(config),
                       [config, empty_graph] {
                           return test_util::build_instance(config, empty_graph()).graph;
                       },
                       probe.clock_index,
                       probe.clock_is_usable ? probe.clock_upper_bound / 2.0 : 0.0});
    }
    return all;
}

/// @brief @p observation with its solutions and labels sorted: the two orders keep and record them
///        differently.
inline parity::Observation canonical(parity::Observation observation) {
    std::ranges::sort(observation.solutions, [](const auto& a, const auto& b) {
        return std::tie(a.cost_bits, a.arcs) < std::tie(b.cost_bits, b.arcs);
    });
    const auto by_label = [](const auto& a, const auto& b) {
        return std::tie(a.node_pos, a.label_id) < std::tie(b.node_pos, b.label_id);
    };
    std::ranges::sort(observation.labels, by_label);
    std::ranges::sort(observation.backward_labels, by_label);
    return observation;
}

/// @brief Pulling's order backward, as a one-parameter schedule template.
template <typename ResourceType>
using BackwardPull = parts::PullSchedule<ResourceType, BackwardDirection>;

/// @brief The search on @p Schedule in @p Direction, under every parity setting, on @p c: the same
///        extensions, counts, labels and solutions (as sets) in both orders.
template <template <typename> class Schedule, typename Direction>
void expect_same_search(const parity::Case& c) {
    const SearchDirection direction =
        Direction::backward ? SearchDirection::Backward : SearchDirection::Forward;
    const auto with_list = parity::settings(direction, List{});
    const auto with_order = parity::settings(direction, by_cost());
    ASSERT_EQ(with_list.size(), with_order.size());
    for (size_t i = 0; i < with_list.size(); ++i) {
        SCOPED_TRACE(c.name + ", " + with_list[i].name);
        auto expected =
            parity::observe<parity::TracedLabellingAlgorithm<Schedule, List, Direction>>(
                c,
                with_list[i],
                /*release=*/false);
        auto actual = parity::observe<parity::TracedLabellingAlgorithm<Schedule, List, Direction>>(
            c,
            with_order[i],
            /*release=*/false);
        ASSERT_EQ(expected.size(), actual.size());
        for (size_t k = 0; k < expected.size(); ++k) {
            EXPECT_TRUE(parity::same(canonical(expected[k]), canonical(actual[k])))
                << "solve " << k;
        }
    }
}

/// @brief Every single-direction search on every case built by @p empty_graph.
template <typename EmptyGraphCallable>
void expect_same_searches(const EmptyGraphCallable& empty_graph) {
    for (const auto& c : cases(empty_graph)) {
        {
            SCOPED_TRACE("Simple forward");
            expect_same_search<parts::FifoSchedule, ForwardDirection>(c);
        }
        {
            SCOPED_TRACE("Simple backward");
            expect_same_search<parts::FifoSchedule, BackwardDirection>(c);
        }
        {
            SCOPED_TRACE("A*");
            expect_same_search<parity::CompletionOrder, ForwardDirection>(c);
        }
        {
            SCOPED_TRACE("Pushing");
            expect_same_search<parity::ForwardSweep, ForwardDirection>(c);
        }
        {
            SCOPED_TRACE("Pulling forward");
            expect_same_search<parity::ForwardPull, ForwardDirection>(c);
        }
        {
            SCOPED_TRACE("Pulling backward");
            expect_same_search<BackwardPull, BackwardDirection>(c);
        }
    }
}

/// @brief The solutions of @p result as a sorted list of (cost, path).
inline std::vector<std::pair<double, std::vector<size_t>>> solution_set(const SolveResult& result) {
    std::vector<std::pair<double, std::vector<size_t>>> all;
    for (const auto& solution : result.solutions) {
        all.emplace_back(solution.cost, solution.path_arc_ids);
    }
    std::ranges::sort(all);
    return all;
}

/// @brief @p graph solved by @p Strategy in both orders with @p params' settings: the same status
///        and the same solutions, as sets.
template <typename Strategy, typename ParamsCallable, typename... ResourceTypes>
void expect_same_solve(ResourceGraph<ResourceTypes...>& graph, const ParamsCallable& set) {
    using GraphComposed = ResourceTypeComposition<ResourceTypes...>;
    using GraphList = LabelList<GraphComposed>;
    AlgorithmParams<GraphList> list_params;
    AlgorithmParams<GraphList> order_params{GraphList(LabelOrder::Cost)};
    set(list_params);
    set(order_params);
    const auto expected =
        graph.template solve<Strategy, GraphList>(list_params, /*preprocess=*/false);
    const auto actual =
        graph.template solve<Strategy, GraphList>(order_params, /*preprocess=*/false);
    EXPECT_EQ(actual.status, expected.status);
    EXPECT_EQ(solution_set(actual), solution_set(expected));
}

/// @brief A label of a two-component composition (cost, time) whose dominance is
///        @p dominance, made by @p graph's factory so that it carries the graph's functions.
inline std::unique_ptr<Label<Composed>> make_label(ResourceGraph<RealResource>& graph, size_t id,
                                                   double cost, double time) {
    auto resource = graph.get_resource_factory().create_resource(/*node_id=*/0);
    resource->template get_component<0>(0).set_value(cost);
    resource->template get_component<0>(1).set_value(time);  // mutable accesses: the cost is read
    return std::make_unique<Label<Composed>>(id, std::move(resource));
}

/// @brief An empty graph of two real components, cost and time, both added and compared by
///        value, whose dominance declares @p tolerance and counts into @p counts.
inline std::unique_ptr<ResourceGraph<RealResource>> two_component_graph(
    std::unique_ptr<DominanceFunction<Composed>> dominance) {
    auto graph = graph_with<RealResource>(std::move(dominance));
    for (int component = 0; component < 2; ++component) {
        graph->add_resource<RealResource>(
            std::make_unique<AdditionExtensionFunction<RealResource>>(),
            std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
            component == 0 ? std::unique_ptr<CostFunction<RealResource>>(
                                 std::make_unique<ValueCostFunction<RealResource>>())
                           : std::unique_ptr<CostFunction<RealResource>>(
                                 std::make_unique<TrivialCostFunction<RealResource>>()),
            std::make_unique<ValueDominanceFunction<RealResource>>());
    }
    graph->add_node(0, /*source=*/true, /*sink=*/false);
    graph->add_node(1, /*source=*/false, /*sink=*/true);
    return graph;
}

/// @brief The same, with a dominance declaring @p tolerance (none: no promise), counting into
///        @p counts.
inline std::unique_ptr<ResourceGraph<RealResource>> two_component_graph(
    std::optional<double> tolerance, std::shared_ptr<Counts> counts = nullptr) {
    return two_component_graph(
        std::make_unique<DeclaringDominance<RealResource>>(tolerance, std::move(counts)));
}

/// @brief The labels' ids, in the container's order.
inline std::vector<size_t> ids(const List& container) {
    std::vector<size_t> all;
    for (const auto* label : container.get_labels()) {
        all.push_back(label->id);
    }
    return all;
}

/// @brief How many dominance tests @p container makes to tell whether a label of cost 2.5 and time
///        0 is dominated, after storing five labels of @p graph, costs 1 to 5 and times 5 to 1:
///        two (the labels of cost 1 and 2) with a promise in its direction, five without one.
template <typename ContainerType>
size_t tests_to_check(ContainerType& container, ResourceGraph<RealResource>& graph, Counts& counts,
                      std::vector<std::unique_ptr<Label<Composed>>>* labels) {
    for (size_t id = 0; id < 5; ++id) {
        labels->push_back(
            make_label(graph, id, static_cast<double>(id + 1), static_cast<double>(5 - id)));
        container.add_label(labels->back().get());
    }
    labels->push_back(make_label(graph, 9, 2.5, 0.0));
    counts.tests = 0;
    EXPECT_FALSE(container.is_dominated(*labels->back()));
    return counts.tests;
}

/// @brief A cost that is not the value (half of it): @c CostKind::Unspecified, so its component
///        tells nothing of the cost order.
class HalfCost : public Clonable<HalfCost, CostFunction<RealResource>> {
    public:
        [[nodiscard]] double get_cost(const RealResource& resource) const override {
            return resource.get_value() / 2.0;
        }
};

/// @brief Value dominance within @p slack (`a <= b + slack`), promising the value order
///        @p declared: a wrong promise when @p declared is below @p slack.
class SlackValueDominance : public Clonable<SlackValueDominance, DominanceFunction<RealResource>> {
    public:
        explicit SlackValueDominance(double slack = 0.0, std::optional<double> declared = 0.0)
            : slack_(slack), declared_(declared) {}
        [[nodiscard]] bool check_dominance(const RealResource& lhs,
                                           const RealResource& rhs) override {
            return lhs.get_value() <= rhs.get_value() + slack_;
        }
        bool fast_check_dominance(const RealResource& lhs, const RealResource& rhs,
                                  double delta) override {
            return lhs.get_value() <= rhs.get_value() + slack_ + delta;
        }
        [[nodiscard]] std::optional<double> value_order_tolerance() const override {
            return declared_;
        }

    private:
        double slack_;
        std::optional<double> declared_;
};

/// @brief Adds a real component to @p graph: added along arcs, with @p cost and @p dominance.
inline void add_component(ResourceGraph<RealResource>& graph,
                          std::unique_ptr<CostFunction<RealResource>> cost,
                          std::unique_ptr<DominanceFunction<RealResource>> dominance) {
    graph.add_resource<RealResource>(std::make_unique<AdditionExtensionFunction<RealResource>>(),
                                     std::make_unique<TrivialFeasibilityFunction<RealResource>>(),
                                     std::move(cost),
                                     std::move(dominance));
}

/// @brief A value cost under value dominance.
inline void add_value_cost(ResourceGraph<RealResource>& graph) {
    add_component(graph,
                  std::make_unique<ValueCostFunction<RealResource>>(),
                  std::make_unique<ValueDominanceFunction<RealResource>>());
}

/// @brief A zero cost under value dominance (a clock, a load).
inline void add_zero_cost(ResourceGraph<RealResource>& graph) {
    add_component(graph,
                  std::make_unique<TrivialCostFunction<RealResource>>(),
                  std::make_unique<ValueDominanceFunction<RealResource>>());
}

/// @brief An empty graph whose cost sums every component's (@c CompositionCostFunction), with
///        the default dominance.
inline std::unique_ptr<ResourceGraph<RealResource>> summing_graph() {
    return std::make_unique<ResourceGraph<RealResource>>(
        std::make_unique<CompositionExtensionFunction<RealResource>>(),
        std::make_unique<CompositionFeasibilityFunction<RealResource>>(),
        std::make_unique<CompositionCostFunction<RealResource>>(),
        std::make_unique<CompositionDominanceFunction<RealResource>>());
}

/// @brief A promise forward and one backward.
using Promises = std::pair<std::optional<double>, std::optional<double>>;

/// @brief @p graph's promises, read off a node's resource as the container reads them.
inline Promises promises(ResourceGraph<RealResource>& graph) {
    const auto resource = graph.get_resource_factory().create_resource(/*node_id=*/0);
    return {resource->cost_order_tolerance(), resource->back_cost_order_tolerance()};
}

/// @brief A promise of @p tolerance in both directions.
inline Promises both(std::optional<double> tolerance) {
    return {tolerance, tolerance};
}

/// @brief Machine epsilon, the tolerance of value dominance on a real value (value_leq).
constexpr double kEpsilon = std::numeric_limits<double>::epsilon();

}  // namespace cost_order_test

/// @brief The labels are kept cheapest first, labels of equal cost in the order they were stored;
///        the list is built when read, and counted without it; a label is erased by the label,
///        among those of its cost; the costliest is removed above a cost, the last stored of equal
///        cost first; clear empties the container; a copy and a copy in another direction keep the
///        order.
TEST(LabelListInCostOrder, KeepsItsLabelsInCostOrderAndErasesByTheLabel) {
    namespace cot = cost_order_test;
    auto graph = cot::two_component_graph(cot::kTolerance);
    std::vector<std::unique_ptr<Label<cot::Composed>>> labels;
    // Costs 3, 1, 2, 1, 3; times decreasing with the cost so that none dominates another.
    const std::vector<std::pair<double, double>> values = {{3.0, 1.0},
                                                           {1.0, 5.0},
                                                           {2.0, 3.0},
                                                           {1.0, 6.0},
                                                           {3.0, 2.0}};
    cot::List container(LabelOrder::Cost);
    EXPECT_TRUE(container.orders_by_cost());
    EXPECT_FALSE(cot::List().orders_by_cost());
    EXPECT_EQ(container.copy().order(), LabelOrder::Cost);
    EXPECT_EQ(container.with_direction<BackwardDirection>().order(), LabelOrder::Cost);
    static_assert(parts::declares_own_clear_v<cot::List>);
    const auto* list = &container.get_labels();
    for (size_t id = 0; id < values.size(); ++id) {
        labels.push_back(cot::make_label(*graph, id, values[id].first, values[id].second));
        container.add_label(labels.back().get());
        EXPECT_EQ(container.size(), id + 1);
    }
    EXPECT_EQ(cot::ids(container), (std::vector<size_t>{1, 3, 2, 0, 4}));
    EXPECT_EQ(container.get_labels().size(), 5U);
    EXPECT_EQ(container.get_labels().front()->id, 1U);
    EXPECT_EQ(&container.get_labels(), list) << "the list is built in place";

    container.erase_label(cot::Stored{.label = labels[3].get(), .position = {}});
    EXPECT_EQ(cot::ids(container), (std::vector<size_t>{1, 2, 0, 4}));
    EXPECT_EQ(container.size(), 4U);

    EXPECT_FALSE(container.remove_costliest_above(3.0));
    EXPECT_TRUE(container.remove_costliest_above(2.5));
    EXPECT_TRUE(labels[4]->dominated);
    EXPECT_EQ(cot::ids(container), (std::vector<size_t>{1, 2, 0}));

    container.clear();
    EXPECT_EQ(container.size(), 0U);
    EXPECT_TRUE(container.get_labels().empty());
    EXPECT_EQ(container.order(), LabelOrder::Cost);
}

/// @brief With a promise, a label is tested only against the stored labels whose costs allow a
///        dominance; without one, against every stored label, as in storing order.
TEST(LabelListInCostOrder, TestsOnlyThePairsTheCostsAllow) {
    namespace cot = cost_order_test;
    for (const bool promise : {true, false}) {
        SCOPED_TRACE(promise ? "a promise" : "no promise");
        auto counts = std::make_shared<cot::Counts>();
        auto graph = cot::two_component_graph(
            promise ? std::optional<double>(cot::kTolerance) : std::nullopt,
            counts);
        std::vector<std::unique_ptr<Label<cot::Composed>>> labels;
        cot::List container(LabelOrder::Cost);
        // Costs 1 to 5, times 5 to 1: none dominates another.
        for (size_t id = 0; id < 5; ++id) {
            labels.push_back(cot::make_label(*graph,
                                             id,
                                             static_cast<double>(id + 1),
                                             static_cast<double>(5 - id)));
            container.add_label(labels.back().get());
        }
        // Cost 2.5, time 0: dominates the labels of cost 3 to 5; dominated by none.
        auto probe = cot::make_label(*graph, 9, 2.5, 0.0);
        counts->tests = 0;
        EXPECT_FALSE(container.is_dominated(*probe));
        const size_t tested_by_is_dominated = counts->tests;
        counts->tests = 0;
        EXPECT_EQ(container.remove_dominated_labels(*probe), 3U);
        const size_t tested_by_remove = counts->tests;
        EXPECT_EQ(cot::ids(container), (std::vector<size_t>{0, 1}));
        if constexpr (!kVerifyCostOrder) {
            // A promise: only the labels of cost 1 and 2 can dominate it, only those of cost 3 to
            // 5 can be dominated. No promise: every label, both times.
            EXPECT_EQ(tested_by_is_dominated, promise ? 2U : 5U);
            EXPECT_EQ(tested_by_remove, promise ? 3U : 5U);
            EXPECT_EQ(counts->outside, 0U);
        }
    }
}

/// @brief A negative tolerance is refused when the first label is stored, naming the dominance
///        function.
TEST(LabelListInCostOrder, ANegativeToleranceIsRefused) {
    namespace cot = cost_order_test;
    auto graph = cot::two_component_graph(-1.0);
    auto label = cot::make_label(*graph, 0, 1.0, 1.0);
    cot::List container(LabelOrder::Cost);
    try {
        container.add_label(label.get());
        ADD_FAILURE() << "a negative tolerance must be refused";
    } catch (const std::invalid_argument& e) {
        EXPECT_NE(std::string(e.what()).find("DeclaringDominance"), std::string::npos) << e.what();
    }
}

/// @brief With a dominance function that declares the cost order, every single-direction search
///        in cost order does what it does in storing order: the same extensions in the same
///        order, the same pool counts and status, and the same labels and solutions, under every
///        parity setting (quota, phases, memory pressure, which erases the labels stored aside,
///        dominated solutions, early stops, repeat solves).
TEST(LabelListInCostOrder, SearchesMatchStoringOrderWithAPromise) {
    namespace cot = cost_order_test;
    cot::expect_same_searches([] { return cot::declaring_graph<RealResource>(cot::kTolerance); });
}

/// @brief Without a promise (a dominance function that declares none and infers none), the same.
TEST(LabelListInCostOrder, SearchesMatchStoringOrderWithoutAPromise) {
    namespace cot = cost_order_test;
    cot::expect_same_searches([] { return cot::declaring_graph<RealResource>(std::nullopt); });
}

/// @brief With a promise, a search in cost order makes fewer dominance tests than in storing
///        order, and none outside the tolerance; with or without one, the same solutions.
///
/// Without a promise both orders test every stored label, but a scan stops at the first label
/// that dominates, and they scan in different orders (by cost, in storing order), so the counts
/// differ a little either way: the unit test above checks that every label is a candidate.
TEST(LabelListInCostOrder, APromiseSavesDominanceTests) {
    namespace cot = cost_order_test;
    size_t saved = 0;
    for (const auto& config : cot::random_configs()) {
        SCOPED_TRACE(test_util::describe(config));
        for (const bool promise : {true, false}) {
            const std::optional<double> tolerance =
                promise ? std::optional<double>(cot::kTolerance) : std::nullopt;
            auto on_list = std::make_shared<cot::Counts>();
            auto on_order = std::make_shared<cot::Counts>();
            auto list_graph =
                test_util::build_instance(config,
                                          cot::declaring_graph<RealResource>(tolerance, on_list))
                    .graph;
            auto order_graph =
                test_util::build_instance(config,
                                          cot::declaring_graph<RealResource>(tolerance, on_order))
                    .graph;
            const auto expected =
                list_graph->solve<strategy::Pulling, cot::List>(AlgorithmParams<cot::List>(),
                                                                /*preprocess=*/false);
            const auto actual = order_graph->solve<strategy::Pulling, cot::List>(
                AlgorithmParams<cot::List>(cot::by_cost()),
                /*preprocess=*/false);
            EXPECT_EQ(cot::solution_set(actual), cot::solution_set(expected));
            if constexpr (!kVerifyCostOrder) {  // the verification tests the skipped pairs too
                if (promise) {
                    EXPECT_LE(on_order->tests, on_list->tests);
                    EXPECT_EQ(on_order->outside, 0U);
                    saved += on_list->tests - on_order->tests;
                }
            }
        }
    }
    if constexpr (!kVerifyCostOrder) {
        EXPECT_GT(saved, 0U) << "a promise should save tests on these instances";
    }
}

/// @brief Bidirectional searches, and the ng model in every direction, find the same solutions on
///        in both orders, with a promise.
TEST(LabelListInCostOrder, BidirectionalAndNgSearchesMatchStoringOrder) {
    namespace cot = cost_order_test;
    for (const auto& config : cot::random_configs()) {
        SCOPED_TRACE(test_util::describe(config));
        const auto built =
            test_util::build_instance(config, cot::declaring_graph<RealResource>(cot::kTolerance));
        for (const bool use_half_way : {true, false}) {
            const auto set = [&](auto& params) {
                params.direction = SearchDirection::Bidirectional;
                params.critical_resource_index = built.clock_index;
                params.half_way_point =
                    use_half_way && built.clock_is_usable ? built.clock_upper_bound / 2.0 : 0.0;
            };
            cot::expect_same_solve<strategy::Simple>(*built.graph, set);
            cot::expect_same_solve<strategy::Pulling>(*built.graph, set);
        }

        auto ng_config = config;
        ng_config.with_ng_path = true;
        const auto ng = test_util::build_ng_instance(
            ng_config,
            cot::declaring_graph<RealResource, SizeTBitsetResource>(cot::kTolerance));
        for (const auto direction : {SearchDirection::Forward,
                                     SearchDirection::Backward,
                                     SearchDirection::Bidirectional}) {
            const auto set = [&](auto& params) {
                params.direction = direction;
                params.critical_resource_index = ng.clock_index;
                params.half_way_point = ng.clock_is_usable ? ng.clock_upper_bound / 2.0 : 0.0;
            };
            cot::expect_same_solve<strategy::Simple>(*ng.graph, set);
        }
    }
}

/// @brief A dominance function that declares a cost order it does not keep: the verification
///        (RCSPP_VERIFY_COST_ORDER, the Debug builds) throws, naming it; without it, the search
///        runs.
TEST(LabelListInCostOrder, AWrongPromiseIsCaughtByTheVerification) {
    namespace cot = cost_order_test;
    size_t thrown = 0;
    for (const auto& config : cot::random_configs()) {
        auto graph =
            test_util::build_instance(
                config,
                cot::graph_with<RealResource>(std::unique_ptr<DominanceFunction<cot::Composed>>(
                    std::make_unique<cot::LooseDominance<RealResource>>())))
                .graph;
        try {
            (void)graph->solve<strategy::Simple, cot::List>(
                AlgorithmParams<cot::List>(cot::by_cost()),
                /*preprocess=*/false);
        } catch (const std::logic_error& e) {
            ++thrown;
            EXPECT_NE(std::string(e.what()).find("LooseDominance"), std::string::npos) << e.what();
        }
    }
    if constexpr (kVerifyCostOrder) {
        EXPECT_GT(thrown, 0U) << "the verification should catch the wrong promise";
    } else {
        EXPECT_EQ(thrown, 0U);
    }
}

/// @brief The promise is read in the container's direction (cost_order_tolerance forward,
///        back_cost_order_tolerance backward), and again from the first label stored after clear.
TEST(LabelListInCostOrder, ThePromiseIsReadPerDirectionAndAgainAfterClear) {
    namespace cot = cost_order_test;
    using Backward = LabelList<cot::Composed, BackwardDirection>;
    const auto graph_declaring = [](std::optional<double> forward,
                                    std::optional<double>
                                        backward,
                                    const std::shared_ptr<cot::Counts>& counts) {
        return cot::two_component_graph(
            std::make_unique<cot::DeclaringDominance<RealResource>>(forward, backward, counts));
    };
    // The verification tests the skipped pairs too: the counts are those of a Release build.
    const size_t with = kVerifyCostOrder ? 5U : 2U;
    for (const bool forward_declares : {true, false}) {
        SCOPED_TRACE(forward_declares ? "forward declares" : "backward declares");
        auto counts = std::make_shared<cot::Counts>();
        const std::optional<double> declared(cot::kTolerance);
        auto graph = forward_declares ? graph_declaring(declared, std::nullopt, counts)
                                      : graph_declaring(std::nullopt, declared, counts);
        std::vector<std::unique_ptr<Label<cot::Composed>>> labels;  // after its graph
        cot::List forward(LabelOrder::Cost);
        Backward backward(LabelOrder::Cost);
        EXPECT_EQ(cot::tests_to_check(forward, *graph, *counts, &labels),
                  forward_declares ? with : 5U);
        EXPECT_EQ(cot::tests_to_check(backward, *graph, *counts, &labels),
                  forward_declares ? 5U : with);
    }

    auto counts = std::make_shared<cot::Counts>();
    auto declaring = cot::two_component_graph(cot::kTolerance, counts);
    auto silent = cot::two_component_graph(std::nullopt, counts);
    std::vector<std::unique_ptr<Label<cot::Composed>>> labels;  // after their graphs
    cot::List container(LabelOrder::Cost);
    EXPECT_EQ(cot::tests_to_check(container, *declaring, *counts, &labels), with);
    container.clear();
    EXPECT_EQ(cot::tests_to_check(container, *silent, *counts, &labels), 5U);
    container.clear();
    EXPECT_EQ(cot::tests_to_check(container, *declaring, *counts, &labels), with);
}

/// @brief The scans include the labels exactly at cost + eps and cost - eps, and the labels of
///        equal cost when eps is 0.
TEST(LabelListInCostOrder, TheBoundsAreInclusive) {
    namespace cot = cost_order_test;
    // Costs within 0.5 may dominate, and the promise says so: a true one, at its bound.
    auto loose = cot::two_component_graph(
        std::make_unique<cot::LooseDominance<RealResource>>(/*slack=*/0.5, /*declared=*/0.5));
    {
        cot::List container(LabelOrder::Cost);
        auto stored = cot::make_label(*loose, 0, 2.5, 0.0);
        auto probe = cot::make_label(*loose, 1, 2.0, 1.0);
        container.add_label(stored.get());
        EXPECT_TRUE(container.is_dominated(*probe)) << "a label at cost + eps can dominate";
    }
    {
        cot::List container(LabelOrder::Cost);
        auto stored = cot::make_label(*loose, 0, 1.5, 1.0);
        auto probe = cot::make_label(*loose, 1, 2.0, 0.0);
        container.add_label(stored.get());
        EXPECT_EQ(container.remove_dominated_labels(*probe), 1U)
            << "a label at cost - eps can be dominated";
    }
    auto exact = cot::two_component_graph(0.0);
    {
        cot::List container(LabelOrder::Cost);
        auto stored = cot::make_label(*exact, 0, 2.0, 1.0);
        auto later = cot::make_label(*exact, 1, 2.0, 2.0);
        auto earlier = cot::make_label(*exact, 2, 2.0, 0.0);
        container.add_label(stored.get());
        EXPECT_TRUE(container.is_dominated(*later)) << "eps 0: a label of equal cost dominates";
        EXPECT_EQ(container.remove_dominated_labels(*earlier), 1U)
            << "eps 0: a label of equal cost is dominated";
    }
}

/// @brief With a promise, the capped (KBest) and relaxed (Relaxed) admission rules, which reach
///        remove_costliest_above and the masked tests, and the heuristics, which store nothing at
///        the nodes, find in cost order what they find in storing order.
TEST(LabelListInCostOrder, CappedRelaxedAndHeuristicSearchesMatchStoringOrder) {
    namespace cot = cost_order_test;
    for (const auto& config : cot::random_configs()) {
        SCOPED_TRACE(test_util::describe(config));
        const auto built =
            test_util::build_instance(config, cot::declaring_graph<RealResource>(cot::kTolerance));
        const auto capped = [](auto& params) {
            params.admission_rule = parts::AdmissionRule::KBest;
            params.max_admitted_labels_per_node = 2;
        };
        const auto relaxed = [](auto& params) {
            params.admission_rule = parts::AdmissionRule::Relaxed;
            params.dominance_ignored_components = {1};
        };
        const auto bounded = [](auto& params) { params.max_iterations = 50; };
        cot::expect_same_solve<strategy::Simple>(*built.graph, capped);
        cot::expect_same_solve<strategy::Pulling>(*built.graph, capped);
        cot::expect_same_solve<strategy::Simple>(*built.graph, relaxed);
        cot::expect_same_solve<strategy::Pulling>(*built.graph, relaxed);
        cot::expect_same_solve<strategy::Greedy>(*built.graph, bounded);
        cot::expect_same_solve<strategy::BoundGuidedGreedy>(*built.graph, bounded);
        cot::expect_same_solve<strategy::Tabu>(*built.graph, bounded);
        cot::expect_same_solve<strategy::ImprovingTabu>(*built.graph, bounded);
        cot::expect_same_solve<strategy::Diversification<strategy::Tabu>>(
            *built.graph,
            [](auto& params) { params.max_iterations = 5; });
    }
}

/// @brief The default model (the graph's default cost, component 0's value, and component-wise
///        dominance) has its promise inferred: machine epsilon for a real cost, 0 for an integer
///        one, in both directions; a model whose costs are all zero, 0.
TEST(CostOrderInference, TheDefaultModelInfersItsCostOrder) {
    namespace cot = cost_order_test;
    {
        ResourceGraph<RealResource> graph;
        presets::add_cost_resource<RealResource>(graph);
        presets::add_window_resource<RealResource>(graph, {{0, {0.0, 10.0}}});
        EXPECT_EQ(cot::promises(graph), cot::both(cot::kEpsilon));
        const auto resource = graph.get_resource_factory().create_resource(/*node_id=*/0);
        EXPECT_NE(resource->cost_order_source(false).find("inferred"), std::string::npos)
            << resource->cost_order_source(false);
    }
    {
        ResourceGraph<IntResource> graph;
        presets::add_cost_resource<IntResource>(graph);
        const auto resource = graph.get_resource_factory().create_resource(/*node_id=*/0);
        EXPECT_EQ(resource->cost_order_tolerance(), std::optional<double>(0.0));
        EXPECT_EQ(resource->back_cost_order_tolerance(), std::optional<double>(0.0));
    }
    {
        ResourceGraph<UIntResource> graph;
        presets::add_cost_resource<UIntResource>(graph);
        const auto resource = graph.get_resource_factory().create_resource(/*node_id=*/0);
        EXPECT_EQ(resource->cost_order_tolerance(), std::optional<double>(0.0));
        EXPECT_EQ(resource->back_cost_order_tolerance(), std::optional<double>(0.0));
    }
    {
        ResourceGraph<RealResource> graph;
        cot::add_zero_cost(graph);
        cot::add_zero_cost(graph);
        EXPECT_EQ(cot::promises(graph), cot::both(0.0));
    }
}

/// @brief The cost component tells the order only when its cost is its value and its dominance
///        orders values: a cost of another kind, or a dominance that declares no value order,
///        gives none; a dominance that swaps backward (a limit) gives none backward.
TEST(CostOrderInference, TheCostComponentMustBeAValueUnderAValueOrder) {
    namespace cot = cost_order_test;
    {
        ResourceGraph<RealResource> graph;
        cot::add_component(graph,
                           std::make_unique<cot::HalfCost>(),
                           std::make_unique<ValueDominanceFunction<RealResource>>());
        EXPECT_EQ(cot::promises(graph), cot::both(std::nullopt));
    }
    {
        ResourceGraph<RealResource> graph;
        cot::add_component(graph,
                           std::make_unique<ValueCostFunction<RealResource>>(),
                           std::make_unique<cot::SlackValueDominance>(0.0, std::nullopt));
        EXPECT_EQ(cot::promises(graph), cot::both(std::nullopt));
    }
    {
        ValueDominanceFunction<RealResource> dominance;
        EXPECT_EQ(dominance.value_order_tolerance(), std::optional<double>(cot::kEpsilon));
        EXPECT_EQ(dominance.back_value_order_tolerance(), std::optional<double>(cot::kEpsilon));
        dominance.set_back_dominance_reversed(true);
        EXPECT_EQ(dominance.value_order_tolerance(), std::optional<double>(cot::kEpsilon));
        EXPECT_EQ(dominance.back_value_order_tolerance(), std::nullopt);
        EXPECT_EQ(TrivialDominanceFunction<RealResource>().value_order_tolerance(), std::nullopt);
    }
    {
        // A value cost whose backward value is a limit (a time window's: add_resource swaps the
        // backward comparison): the promise holds forward only.
        ResourceGraph<RealResource> graph;
        const std::map<size_t, std::pair<double, double>> windows = {{0, {0.0, 10.0}}};
        graph.add_resource<RealResource>(
            std::make_unique<TimeWindowExtensionFunction<RealResource>>(windows),
            std::make_unique<TimeWindowFeasibilityFunction<RealResource>>(windows),
            std::make_unique<ValueCostFunction<RealResource>>(),
            std::make_unique<ValueDominanceFunction<RealResource>>());
        EXPECT_EQ(cot::promises(graph), cot::Promises(cot::kEpsilon, std::nullopt));
    }
    {
        // A class derived from ValueDominanceFunction may test otherwise: it promises nothing.
        class Derived : public Clonable<Derived,
                                        ValueDominanceFunction<RealResource>,
                                        DominanceFunction<RealResource>> {};
        EXPECT_EQ(Derived().value_order_tolerance(), std::nullopt);
    }
}

/// @brief A cost that sums the components' (@c CompositionCostFunction) keeps the tolerance of
///        its one nonzero cost among zero costs, and promises nothing once two are nonzero (the
///        sum's rounding could break the promise) or one tells nothing.
TEST(CostOrderInference, ASumKeepsTheToleranceOfItsOneNonzeroCost) {
    namespace cot = cost_order_test;
    auto graph = cot::summing_graph();
    cot::add_zero_cost(*graph);
    EXPECT_EQ(cot::promises(*graph), cot::both(0.0));
    cot::add_value_cost(*graph);
    EXPECT_EQ(cot::promises(*graph), cot::both(cot::kEpsilon));
    cot::add_value_cost(*graph);
    EXPECT_EQ(cot::promises(*graph), cot::both(std::nullopt));

    auto untold = cot::summing_graph();
    cot::add_value_cost(*untold);
    // A zero cost needs no order: whatever its dominance, it adds 0 to both labels.
    cot::add_component(*untold,
                       std::make_unique<TrivialCostFunction<RealResource>>(),
                       std::make_unique<cot::SlackValueDominance>(0.0, std::nullopt));
    EXPECT_EQ(cot::promises(*untold), cot::both(cot::kEpsilon));
    cot::add_component(*untold,
                       std::make_unique<cot::HalfCost>(),
                       std::make_unique<ValueDominanceFunction<RealResource>>());
    EXPECT_EQ(cot::promises(*untold), cot::both(std::nullopt));

    // A class derived from either cost function may compute its cost otherwise (a weight, a sign):
    // it gives nothing.
    class DerivedSum : public Clonable<DerivedSum,
                                       CompositionCostFunction<RealResource>,
                                       CostFunction<cot::Composed>> {};
    class DerivedComponent : public ComponentCostFunction<0, RealResource> {
        public:
            DerivedComponent() : ComponentCostFunction<0, RealResource>(0) {}
            [[nodiscard]] auto clone() const
                -> std::unique_ptr<CostFunction<cot::Composed>> override {
                return std::make_unique<DerivedComponent>(*this);
            }
    };
    const auto promises_with = [](std::unique_ptr<CostFunction<cot::Composed>> cost) {
        ResourceGraph<RealResource> derived(
            std::make_unique<CompositionExtensionFunction<RealResource>>(),
            std::make_unique<CompositionFeasibilityFunction<RealResource>>(),
            std::move(cost),
            std::make_unique<CompositionDominanceFunction<RealResource>>());
        cot::add_value_cost(derived);
        return cot::promises(derived);
    };
    EXPECT_EQ(promises_with(std::make_unique<DerivedSum>()), cot::both(std::nullopt));
    EXPECT_EQ(promises_with(std::make_unique<DerivedComponent>()), cot::both(std::nullopt));
}

/// @brief A declaration comes first; a function derived from CompositionDominanceFunction infers
///        nothing (it may test otherwise) unless it declares requires_component_dominance; the
///        messages say whether the promise was declared or inferred.
TEST(CostOrderInference, ADeclarationComesFirstAndADerivedFunctionInfersOnlyIfItSays) {
    namespace cot = cost_order_test;
    auto declared = cot::two_component_graph(cot::kTolerance);
    EXPECT_EQ(cot::promises(*declared), cot::both(cot::kTolerance));
    const auto source =
        declared->get_resource_factory().create_resource(/*node_id=*/0)->cost_order_source(false);
    EXPECT_NE(source.find("DeclaringDominance"), std::string::npos) << source;
    EXPECT_EQ(source.find("inferred"), std::string::npos) << source;

    auto silent = cot::two_component_graph(std::nullopt);
    EXPECT_EQ(cot::promises(*silent), cot::both(std::nullopt));

    auto inferring = std::make_unique<cot::DeclaringDominance<RealResource>>(std::nullopt);
    inferring->infer_from_components();
    auto told = cot::two_component_graph(
        std::unique_ptr<DominanceFunction<cot::Composed>>(std::move(inferring)));
    EXPECT_EQ(cot::promises(*told), cot::both(cot::kEpsilon));
}

/// @brief With the default model's inferred promise, every single-direction search does in cost
///        order what it does in storing order (as with a declared promise), and the verification
///        (Debug) finds no pair the inference wrongly ruled out.
TEST(CostOrderInference, SearchesMatchStoringOrderWithAnInferredPromise) {
    namespace cot = cost_order_test;
    cot::expect_same_searches([] { return std::make_unique<ResourceGraph<RealResource>>(); });
}

/// @brief The inferred promise saves dominance tests, with the same solutions.
TEST(CostOrderInference, AnInferredPromiseSavesDominanceTests) {
    namespace cot = cost_order_test;
    const auto inferring_graph = [](std::shared_ptr<cot::Counts> counts) {
        auto dominance = std::make_unique<cot::DeclaringDominance<RealResource>>(std::nullopt,
                                                                                 std::move(counts));
        dominance->infer_from_components();
        return cot::graph_with<RealResource>(
            std::unique_ptr<DominanceFunction<cot::Composed>>(std::move(dominance)));
    };
    size_t saved = 0;
    for (const auto& config : cot::random_configs()) {
        SCOPED_TRACE(test_util::describe(config));
        auto on_list = std::make_shared<cot::Counts>();
        auto on_order = std::make_shared<cot::Counts>();
        auto list_graph = test_util::build_instance(config, inferring_graph(on_list)).graph;
        auto order_graph = test_util::build_instance(config, inferring_graph(on_order)).graph;
        EXPECT_EQ(cot::promises(*order_graph), cot::both(cot::kEpsilon));
        const auto expected =
            list_graph->solve<strategy::Pulling, cot::List>(AlgorithmParams<cot::List>(),
                                                            /*preprocess=*/false);
        const auto actual = order_graph->solve<strategy::Pulling, cot::List>(
            AlgorithmParams<cot::List>(cot::by_cost()),
            /*preprocess=*/false);
        EXPECT_EQ(cot::solution_set(actual), cot::solution_set(expected));
        if constexpr (!kVerifyCostOrder) {  // the verification tests the skipped pairs too
            EXPECT_LE(on_order->tests, on_list->tests);
            saved += on_list->tests - on_order->tests;
        }
    }
    if constexpr (!kVerifyCostOrder) {
        EXPECT_GT(saved, 0U) << "the inferred promise should save tests on these instances";
    }
}

/// @brief A cost component that promises a wrong value order makes a wrong inferred promise,
///        which the verification catches, naming the inference, forward and backward. Without the
///        verification (Release) the search runs and finds the cheapest path.
TEST(CostOrderInference, AWrongComponentPromiseIsCaughtByTheVerification) {
    namespace cot = cost_order_test;
    // Component 0, the graph's cost, dominates within 1 but promises 0; component 1, a time, by
    // value. Two paths reach the sink 3: through 1, cost 1.5 and time 0; through 2, cost 1 and
    // time 5. The first dominates the second (1.5 <= 1 + 1, 0 <= 5) although it costs more, a
    // pair the inferred promise rules out, whichever label is stored first.
    ResourceGraph<RealResource> graph;
    cot::add_component(graph,
                       std::make_unique<ValueCostFunction<RealResource>>(),
                       std::make_unique<cot::SlackValueDominance>(1.0, 0.0));
    cot::add_zero_cost(graph);
    graph.add_node(0, /*source=*/true, /*sink=*/false);
    graph.add_node(1);
    graph.add_node(2);
    graph.add_node(3, /*source=*/false, /*sink=*/true);
    graph.add_arc<RealResource, RealResource>({1.5, 0.0}, 0, 1);
    graph.add_arc<RealResource, RealResource>({0.0, 0.0}, 1, 3);
    graph.add_arc<RealResource, RealResource>({1.0, 5.0}, 0, 2);
    graph.add_arc<RealResource, RealResource>({0.0, 0.0}, 2, 3);
    EXPECT_EQ(cot::promises(graph), cot::both(0.0));
    for (const auto direction : {SearchDirection::Forward, SearchDirection::Backward}) {
        SCOPED_TRACE(to_string(direction));
        AlgorithmParams<cot::List> params(cot::by_cost());
        params.direction = direction;
        if constexpr (kVerifyCostOrder) {
            try {
                (void)graph.solve<strategy::Simple, cot::List>(params, /*preprocess=*/false);
                ADD_FAILURE() << "the verification should catch the wrong component promise";
            } catch (const std::logic_error& e) {
                EXPECT_NE(std::string(e.what()).find("inferred"), std::string::npos) << e.what();
                EXPECT_NE(std::string(e.what()).find("CompositionDominanceFunction"),
                          std::string::npos)
                    << e.what();
            }
        } else {
            // Without the verification the search runs, keeping a label dominance would remove.
            const auto result =
                graph.solve<strategy::Simple, cot::List>(params, /*preprocess=*/false);
            ASSERT_FALSE(result.solutions.empty());
            EXPECT_DOUBLE_EQ(result.solutions.front().cost, 1.0);
        }
    }
}

/// @brief A LabelList in storing order stays the default container, of the algorithms a graph
///        builds and of its solves; a model chooses the cost order through its params' container,
///        without changing its algorithm's type, and finds what the default finds.
TEST(CostOrderInference, StoringOrderStaysTheDefault) {
    namespace cot = cost_order_test;
    static_assert(std::is_same_v<Algorithm<cot::Composed>, Algorithm<cot::Composed, cot::List>>);
    static_assert(
        std::is_same_v<decltype(std::declval<ResourceGraph<RealResource>&>().create_algorithm()),
                       std::unique_ptr<Algorithm<cot::Composed, cot::List>>>);
    EXPECT_EQ(AlgorithmParams<cot::List>().labels.order(), LabelOrder::Storing);
    EXPECT_EQ(AlgorithmBaseParams{}.with_container<cot::List>().labels.order(),
              LabelOrder::Storing);
    for (const auto& config : cot::random_configs()) {
        SCOPED_TRACE(test_util::describe(config));
        auto by_default = test_util::build_instance(config).graph;
        auto cost_ordered = test_util::build_instance(config).graph;
        const auto expected =
            by_default->solve(AlgorithmBaseParams{}, cot::kInf, /*preprocess=*/false);
        const auto actual = cost_ordered->solve<strategy::Simple, cot::List>(
            AlgorithmParams<cot::List>(cot::by_cost()),
            /*preprocess=*/false);
        EXPECT_EQ(actual.status, expected.status);
        EXPECT_EQ(cot::solution_set(actual), cot::solution_set(expected));
    }
}

/// @brief With the inferred promise, bidirectional searches, and the ng model in every direction,
///        find in cost order what they find in storing order.
TEST(CostOrderInference, BidirectionalAndNgSearchesMatchStoringOrderWithAnInferredPromise) {
    namespace cot = cost_order_test;
    for (const auto& config : cot::random_configs()) {
        SCOPED_TRACE(test_util::describe(config));
        const auto built = test_util::build_instance(config);
        ASSERT_EQ(cot::promises(*built.graph), cot::both(cot::kEpsilon));
        const auto set = [&](auto& params) {
            params.direction = SearchDirection::Bidirectional;
            params.critical_resource_index = built.clock_index;
            params.half_way_point = built.clock_is_usable ? built.clock_upper_bound / 2.0 : 0.0;
        };
        cot::expect_same_solve<strategy::Simple>(*built.graph, set);
        cot::expect_same_solve<strategy::Pulling>(*built.graph, set);

        auto ng_config = config;
        ng_config.with_ng_path = true;
        const auto ng = test_util::build_ng_instance(ng_config);
        for (const auto direction : {SearchDirection::Forward,
                                     SearchDirection::Backward,
                                     SearchDirection::Bidirectional}) {
            const auto ng_set = [&](auto& params) {
                params.direction = direction;
                params.critical_resource_index = ng.clock_index;
                params.half_way_point = ng.clock_is_usable ? ng.clock_upper_bound / 2.0 : 0.0;
            };
            cot::expect_same_solve<strategy::Simple>(*ng.graph, ng_set);
        }
    }
}

// ── Dominance keys ───────────────────────────────────────────────────────────────────────────────

namespace cost_order_test {

/// The components of the random instances, numbered as dominance keys number them: the cost, the
/// time window, then the capacity, all of type RealResource.
constexpr size_t kTimeComponent = 1;
constexpr size_t kCapacityComponent = 2;

/// @brief An empty graph whose dominance declares @p tolerance, says it needs every component's
///        dominance (it is the AND of the components', as its base), and counts into @p counts:
///        dominance keys refuse pairs on it, but a pair they let through is compared in full,
///        since it is not exactly CompositionDominanceFunction.
template <typename... ResourceTypes>
std::unique_ptr<ResourceGraph<ResourceTypes...>> component_wise_graph(
    std::optional<double> tolerance, std::shared_ptr<Counts> counts = nullptr) {
    auto declaring =
        std::make_unique<DeclaringDominance<ResourceTypes...>>(tolerance, std::move(counts));
    declaring->infer_from_components();
    std::unique_ptr<DominanceFunction<ResourceTypeComposition<ResourceTypes...>>> dominance =
        std::move(declaring);
    return graph_with<ResourceTypes...>(std::move(dominance));
}

/// @brief @p graph solved by @p Strategy in storing order and in cost order with the dominance
///        keys @p keys, with @p set's settings: the same status and solutions, as sets.
template <typename Strategy, typename ParamsCallable, typename... ResourceTypes>
void expect_same_solve_with_keys(ResourceGraph<ResourceTypes...>& graph, const ParamsCallable& set,
                                 const std::vector<size_t>& keys) {
    using GraphList = LabelList<ResourceTypeComposition<ResourceTypes...>>;
    AlgorithmParams<GraphList> list_params;
    AlgorithmParams<GraphList> keyed_params{GraphList(LabelOrder::Cost, keys)};
    set(list_params);
    set(keyed_params);
    const auto expected =
        graph.template solve<Strategy, GraphList>(list_params, /*preprocess=*/false);
    const auto actual =
        graph.template solve<Strategy, GraphList>(keyed_params, /*preprocess=*/false);
    EXPECT_EQ(actual.status, expected.status);
    EXPECT_EQ(solution_set(actual), solution_set(expected));
}

/// @brief Each direction, its clock set from @p built: forward, backward and bidirectional.
template <typename Built, typename Callable>
void for_each_direction(const Built& built, const Callable& run) {
    for (const auto direction :
         {SearchDirection::Forward, SearchDirection::Backward, SearchDirection::Bidirectional}) {
        SCOPED_TRACE(direction == SearchDirection::Forward    ? "forward"
                     : direction == SearchDirection::Backward ? "backward"
                                                              : "bidirectional");
        run(direction, [&](auto& params) {
            params.direction = direction;
            params.critical_resource_index = built.clock_index;
            params.half_way_point = built.clock_upper_bound / 2.0;
        });
    }
}

}  // namespace cost_order_test

/// @brief With keys on the time and the capacity, every direction finds the same solutions as
///        storing order: on the default dominance (CompositionDominanceFunction, where a pair the
///        keys let through is compared on the cost alone), and on a derived component-wise one
///        (compared in full). The Debug builds also compare every refused pair, and every pair
///        compared on the other components only, in full.
TEST(DominanceKeys, SearchesMatchStoringOrderWithKeys) {
    namespace cot = cost_order_test;
    for (const auto& config : cot::random_configs()) {
        SCOPED_TRACE(test_util::describe(config));
        for (const bool default_dominance : {true, false}) {
            SCOPED_TRACE(default_dominance ? "CompositionDominanceFunction" : "derived");
            const auto built = test_util::build_instance(
                config,
                default_dominance ? nullptr
                                  : cot::component_wise_graph<RealResource>(cot::kTolerance));
            ASSERT_TRUE(built.clock_is_usable);
            ASSERT_EQ(built.clock_index, cot::kTimeComponent);
            const std::vector<size_t> keys{cot::kTimeComponent, cot::kCapacityComponent};
            cot::for_each_direction(built, [&](SearchDirection direction, const auto& set) {
                cot::expect_same_solve_with_keys<strategy::Simple>(*built.graph, set, keys);
                if (direction != SearchDirection::Backward) {
                    cot::expect_same_solve_with_keys<strategy::Pulling>(*built.graph, set, keys);
                }
            });
        }
    }
}

/// @brief On the ng instances, a time key leaves the ng memory and the cost to compare after a key
///        pass: the same solutions as storing order in every direction.
TEST(DominanceKeys, NgSearchesMatchStoringOrderWithATimeKey) {
    namespace cot = cost_order_test;
    for (auto config : cot::random_configs()) {
        config.with_ng_path = true;
        SCOPED_TRACE(test_util::describe(config));
        const auto ng = test_util::build_ng_instance(config);
        ASSERT_TRUE(ng.clock_is_usable);
        cot::for_each_direction(ng, [&](SearchDirection /*direction*/, const auto& set) {
            cot::expect_same_solve_with_keys<strategy::Simple>(*ng.graph, set, {ng.clock_index});
        });
    }
}

/// @brief A key on a component whose dominance is the model's own (here
///        TrivialDominanceFunction, the capacity left out of dominance) calls that function, so it
///        refuses nothing: the same solutions as storing order, beside a time key on a built-in
///        ValueDominanceFunction (each key then calls its function through the vtable).
TEST(DominanceKeys, AKeyCallsAnyDominanceFunction) {
    namespace cot = cost_order_test;
    for (auto config : cot::random_configs()) {
        config.capacity_in_dominance = false;
        SCOPED_TRACE(test_util::describe(config));
        const auto built = test_util::build_instance(config);
        ASSERT_TRUE(built.clock_is_usable);
        cot::for_each_direction(built, [&](SearchDirection /*direction*/, const auto& set) {
            cot::expect_same_solve_with_keys<strategy::Simple>(*built.graph,
                                                               set,
                                                               {cot::kCapacityComponent});
            cot::expect_same_solve_with_keys<strategy::Simple>(
                *built.graph,
                set,
                {cot::kTimeComponent, cot::kCapacityComponent});
        });
    }
}

/// @brief Keys save full dominance tests on a component-wise dominance, with the same solutions;
///        on one that does not say it needs every component's, they refuse nothing, so the tests
///        are those without keys.
TEST(DominanceKeys, KeysSaveTestsOnlyWhereDominanceIsComponentWise) {
    namespace cot = cost_order_test;
    size_t saved = 0;
    for (const auto& config : cot::random_configs()) {
        SCOPED_TRACE(test_util::describe(config));
        for (const bool component_wise : {true, false}) {
            SCOPED_TRACE(component_wise ? "component-wise" : "not said");
            const auto empty = [&](std::shared_ptr<cot::Counts> counts) {
                return component_wise
                           ? cot::component_wise_graph<RealResource>(cot::kTolerance, counts)
                           : cot::declaring_graph<RealResource>(cot::kTolerance, counts);
            };
            auto plain = std::make_shared<cot::Counts>();
            auto keyed = std::make_shared<cot::Counts>();
            auto plain_built = test_util::build_instance(config, empty(plain));
            auto keyed_built = test_util::build_instance(config, empty(keyed));
            const auto expected = plain_built.graph->solve<strategy::Pulling, cot::List>(
                AlgorithmParams<cot::List>(cot::by_cost()),
                /*preprocess=*/false);
            const auto actual = keyed_built.graph->solve<strategy::Pulling, cot::List>(
                AlgorithmParams<cot::List>(cot::List(LabelOrder::Cost, {cot::kTimeComponent})),
                /*preprocess=*/false);
            EXPECT_EQ(cot::solution_set(actual), cot::solution_set(expected));
            if constexpr (!kVerifyCostOrder) {  // the verification compares refused pairs too
                if (component_wise) {
                    EXPECT_LE(keyed->tests, plain->tests);
                    saved += plain->tests - keyed->tests;
                } else {
                    EXPECT_EQ(keyed->tests, plain->tests);
                }
            }
        }
    }
    if constexpr (!kVerifyCostOrder) {
        EXPECT_GT(saved, 0U) << "a time key should save tests on these instances";
    }
}

/// @brief Keys need the cost order, at most kMaxDominanceKeys of them, each named once; copies
///        keep them. When a label is stored, a key naming no component, or a component whose value
///        does not fit in a key (the ng bitset), is refused.
TEST(DominanceKeys, KeysAreCheckedAndKept) {
    namespace cot = cost_order_test;
    EXPECT_THROW(cot::List(LabelOrder::Storing, {cot::kTimeComponent}), std::invalid_argument);
    EXPECT_THROW(cot::List(LabelOrder::Cost, std::vector<size_t>(kMaxDominanceKeys + 1, 0)),
                 std::invalid_argument);
    EXPECT_THROW(cot::List(LabelOrder::Cost, {1, 1}), std::invalid_argument);
    EXPECT_NO_THROW(cot::List(LabelOrder::Storing, std::vector<size_t>{}));

    const cot::List keyed(LabelOrder::Cost, {cot::kTimeComponent});
    EXPECT_EQ(keyed.copy().dominance_keys(), std::vector<size_t>{cot::kTimeComponent});
    EXPECT_EQ(keyed.with_direction<BackwardDirection>().dominance_keys(),
              std::vector<size_t>{cot::kTimeComponent});

    auto config = cot::random_configs().front();
    config.with_ng_path = true;
    using NgList = LabelList<ResourceTypeComposition<RealResource, SizeTBitsetResource>>;
    // The ng instances: the cost, the time window and the capacity (RealResource), then the ng
    // memory (SizeTBitsetResource), component 3; there is no component 4.
    constexpr size_t kNgComponent = 3;
    for (const size_t key : {kNgComponent, kNgComponent + 1, size_t{99}}) {
        SCOPED_TRACE("key component " + std::to_string(key));
        auto ng = test_util::build_ng_instance(config);
        const auto solve = [&] {
            return ng.graph->solve<strategy::Simple, NgList>(
                AlgorithmParams<NgList>(NgList(LabelOrder::Cost, {key})),
                /*preprocess=*/false);
        };
        EXPECT_THROW((void)solve(), std::invalid_argument);
    }
}
