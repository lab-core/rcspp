---
title: Beginner C++ API
---

# Beginner C++ API

These are the classes you will instantiate directly when using rcspp.
You never need to subclass them — just construct and call.

Include the umbrella header:

```cpp
#include "rcspp/rcspp.hpp"
using namespace rcspp;
```

---

## Graph

The main entry point. `ResourceGraph<R1, R2, …>` is a directed graph whose
labels carry a composition of resource types.

```{doxygenclass} rcspp::ResourceGraph
:members:
:undoc-members:
```

```{doxygenclass} rcspp::Graph
:members:
:undoc-members:
```

---

## Nodes and Arcs

```{doxygenclass} rcspp::Node
:members:
:undoc-members:
```

```{doxygenclass} rcspp::Arc
:members:
:undoc-members:
```

```{doxygenstruct} rcspp::Row
:members:
:undoc-members:
```

---

## Algorithm parameters and results

```{doxygenstruct} rcspp::AlgorithmParams
:members:
:undoc-members:
```

```{doxygenstruct} rcspp::SolveResult
:members:
:undoc-members:
```

```{doxygenstruct} rcspp::Solution
:members:
:undoc-members:
```

```{doxygenenum} rcspp::AlgorithmStatus
```

```{doxygenstruct} rcspp::BidirectionalStats
:members:
```

```{doxygenenum} rcspp::ProofLoss
```

```{doxygenenum} rcspp::SearchDirection
```

A backward or bidirectional solve checks the model first, and throws `ModelRefused` when the
checks find a problem; `ResourceGraph::check_model` runs them without solving.

```{doxygenclass} rcspp::ModelRefused
:members:
```

```{doxygenstruct} rcspp::ModelReport
:members:
```

## Strategies

A solve names its algorithm by a strategy, a struct of `rcspp::strategy`:
`graph.solve<strategy::AStar>(params)`. See "How the labelling algorithms are built" in the
algorithms guide.

```{doxygennamespace} rcspp::strategy
:members:
```

---

## Checking a path

`PathEvaluator` replays a path through the graph's resources, as a forward search extends a label,
and reports the first fault it finds. It shares nothing with the searches but the model's own
functions, so it checks what any of them returns, a heuristic's included. Evaluate on the graph the
solve ran on, after it returned.

```cpp
const SolveResult result = graph.solve<strategy::Greedy>();
const PathEvaluator evaluator(graph);
for (const Solution& solution : result.solutions) {
    const PathEvaluation evaluation = evaluator.evaluate(solution);
    if (!evaluation.is_valid()) {
        std::cout << "fault " << static_cast<int>(evaluation.fault) << " at arc "
                  << evaluation.position << "\n";
    }
}
```

```{doxygenclass} rcspp::PathEvaluator
:members:
```

```{doxygenstruct} rcspp::PathEvaluation
:members:
```

```{doxygenenum} rcspp::PathFault
```

---

## Presets

One call per common resource kind, registering four functions that agree in every direction.

```{doxygennamespace} rcspp::presets
:members:
```

---

## Label containers

```{doxygenclass} rcspp::LabelList
:members:
:undoc-members:
```

```{doxygenclass} rcspp::LabelBuckets
:members:
:undoc-members:
```

---

## Built-in Extension Functions

```{doxygenclass} rcspp::AdditionExtensionFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::DifferenceExtensionFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::TimeWindowExtensionFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::CapacityExtensionFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::UnionExtensionFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::IntersectionExtensionFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::NgPathExtensionFunction
:members:
:undoc-members:
```

---

## Built-in Feasibility Functions

```{doxygenclass} rcspp::TrivialFeasibilityFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::MinMaxFeasibilityFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::TimeWindowFeasibilityFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::SizeFeasibilityFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::IntersectionFeasibilityFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::ReachableFeasibilityFunction
:members:
:undoc-members:
```

---

## Built-in Dominance Functions

```{doxygenclass} rcspp::TrivialDominanceFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::ValueDominanceFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::SubsetDominanceFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::SupersetDominanceFunction
:members:
:undoc-members:
```

---

## Built-in Cost Functions

```{doxygenclass} rcspp::TrivialCostFunction
:members:
:undoc-members:
```

```{doxygenclass} rcspp::ValueCostFunction
:members:
:undoc-members:
```

---

## Solution pool

```{doxygenclass} rcspp::SolutionPool
:members:
:undoc-members:
```
