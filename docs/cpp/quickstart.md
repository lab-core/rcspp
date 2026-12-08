---
title: C++ Quick Start
---

# C++ Quick Start

## Minimal example — single resource

```cpp
#include "rcspp/rcspp.hpp"
using namespace rcspp;

// Graph with one real resource (distance, max = 50)
ResourceGraph<RealResource> graph;
graph.add_resource<RealResource>(
    std::make_unique<AdditionExtensionFunction<RealResource>>(),
    std::make_unique<MinMaxFeasibilityFunction<RealResource>>(0.0, 50.0),
    std::make_unique<ValueCostFunction<RealResource>>(),
    std::make_unique<ValueDominanceFunction<RealResource>>());

graph.add_node(0, /*source=*/true);
graph.add_node(1);
graph.add_node(2);
graph.add_node(3, false, /*sink=*/true);

graph.add_arc<RealResource>({10.0}, 0, 1, /*cost=*/10.0);
graph.add_arc<RealResource>({15.0}, 1, 3, /*cost=*/15.0);
graph.add_arc<RealResource>({20.0}, 0, 2, /*cost=*/20.0);
graph.add_arc<RealResource>({10.0}, 2, 3, /*cost=*/10.0);
// path 0→1→3 costs 25, path 0→2→3 costs 30: the solve returns 0→1→3

SolveResult result = graph.solve();
std::cout << "Cost: " << result.solutions[0].cost << "\n"; // 25.0
```

---

## Two resources — time window + capacity

```cpp
#include "rcspp/rcspp.hpp"
using namespace rcspp;

// time windows per node: {node_id: {ready, due}}
std::map<size_t, std::pair<double, double>> tw = {
    {0, {0.0, 0.0}},
    {1, {5.0, 20.0}},
    {2, {0.0, 100.0}},
};

ResourceGraph<RealResource, IntResource> graph;

// Resource 0: time (drives objective via ValueCostFunction)
graph.add_resource<RealResource>(
    std::make_unique<TimeWindowExtensionFunction<RealResource>>(tw),
    std::make_unique<TimeWindowFeasibilityFunction<RealResource>>(tw),
    std::make_unique<ValueCostFunction<RealResource>>(),
    std::make_unique<ValueDominanceFunction<RealResource>>());

// Resource 1: demand (capacity ≤ 10, no cost)
graph.add_resource<IntResource>(
    std::make_unique<AdditionExtensionFunction<IntResource>>(),
    std::make_unique<MinMaxFeasibilityFunction<IntResource>>(0, 10),
    std::make_unique<TrivialCostFunction<IntResource>>(),
    std::make_unique<ValueDominanceFunction<IntResource>>());

graph.add_node(0, true);
graph.add_node(1);
graph.add_node(2, false, true);

// arc: {travel_time, demand}
graph.add_arc<RealResource, IntResource>({5.0, 3}, 0, 1, 5.0);
graph.add_arc<RealResource, IntResource>({8.0, 4}, 1, 2, 8.0);

auto result = graph.solve();
```

---

## Presets and search direction

`rcspp::presets` registers the four functions of a common resource in one call, built so that
they agree in every direction: `add_cost_resource`, `add_window_resource`,
`add_capacity_resource`, `add_ng_path_resource` and `add_elementary_resource` (see
[Presets](../advanced/algorithms.md#presets-declaring-a-resource-in-one-call)).

The search direction is `params.direction`: `SearchDirection::Forward` (the default), `Backward`
or `Bidirectional`. A backward or bidirectional solve first checks the model and throws
`ModelRefused` if it fails; `graph.check_model(direction)` runs the same checks without solving.

```cpp
#include "rcspp/rcspp.hpp"
using namespace rcspp;

std::map<size_t, std::pair<double, double>> tw = {
    {0, {0.0, 0.0}},
    {1, {5.0, 20.0}},
    {2, {0.0, 100.0}},
};

ResourceGraph<RealResource, IntResource> graph;
presets::add_cost_resource<RealResource>(graph);         // real 0: the cost
presets::add_window_resource<RealResource>(graph, tw);   // real 1: time
presets::add_capacity_resource<IntResource>(graph, 10);  // int 0: demand ≤ 10

graph.add_node(0, true);
graph.add_node(1);
graph.add_node(2, false, true);

// arc: {cost, travel_time, demand}
graph.add_arc<RealResource, RealResource, IntResource>({5.0, 5.0, 3}, 0, 1, 5.0);
graph.add_arc<RealResource, RealResource, IntResource>({8.0, 8.0, 4}, 1, 2, 8.0);

AlgorithmParams<LabelList<ResourceTypeComposition<RealResource, IntResource>>> params;
params.direction = SearchDirection::Bidirectional;
try {
    auto result = graph.solve(params);
} catch (const ModelRefused& refused) {
    for (const std::string& problem : refused.problems()) {
        std::cout << problem << "\n";
    }
}
```

---

## Column generation loop

<!-- docs-check: given size_t n_constraints = 1;
     struct MasterProblem {
         void add_column(const Column&) {}
         std::vector<double> get_duals() { return {}; }
     } master_problem; -->

```cpp
#include "rcspp/rcspp.hpp"
using namespace rcspp;

using Resources = ResourceTypeComposition<RealResource, IntResource>;

ResourceGraph<RealResource, IntResource> graph;
// … build graph with rows on arcs …

// arc with LP row: arc contributes 1 unit to constraint 5
graph.add_arc<RealResource, IntResource>({10.0, 2}, 0, 1, 10.0, {Row{5, 1.0}});

// Solve loop
std::vector<double> duals(n_constraints, 0.0);

while (true) {
    graph.update_reduced_costs(duals);
    SolveResult result = graph.solve(/*upper_bound=*/-1e-9);

    if (result.solutions.empty()) break;          // no negative-RC column

    for (auto& sol : result.solutions) {
        master_problem.add_column(sol.column);    // hand column to LP solver
    }

    duals = master_problem.get_duals();           // solve LP, get new duals
}
```

---

## Choosing an algorithm

<!-- docs-check: given using Resources = ResourceTypeComposition<RealResource, IntResource>; -->

```cpp
// Default (optimal): strategy::Simple
auto optimal = graph.solve();

AlgorithmParams<LabelList<Resources>> params;

// Greedy: fast and non-optimal within a budget; with none it tries every path
params.max_iterations = 10'000;  // labels taken
auto greedy = graph.solve<strategy::Greedy>(ub, params);

// Diversification search — collect N diverse solutions
params.max_solutions = 10;
params.max_iterations = 50;
auto diverse = graph.solve<strategy::Diversification<>>(ub, params);
```

---

## Memory-limited solve

<!-- docs-check: given using Resources = ResourceTypeComposition<RealResource, IntResource>; -->

```cpp
AlgorithmParams<LabelList<Resources>> params;
params.limit_to_available_ram         = true;   // auto-limit to system free RAM
params.memory_limit_fraction          = 0.8;    // use at most 80% of available RAM
params.memory_pressure_fraction       = 0.6;    // start pruning at 60%
params.memory_pressure_max_labels_per_node = 50; // trim waiting labels to 50/node under pressure
params.memory_check_interval          = 10000;  // check every 10k iterations (labels taken)

auto result = graph.solve(ub, params);
if (result.status == AlgorithmStatus::MemoryLimit) {
    // solver hit the RSS limit; solutions may be incomplete
}
```
