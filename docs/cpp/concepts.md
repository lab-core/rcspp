---
title: Concepts
---

# Core Concepts

## The Label-Setting Algorithm

RCSPP is solved by a *label-setting* algorithm.  A **label** represents a
partial path from a source node to some intermediate node, together with the
accumulated resource state along that path.

At each node the algorithm maintains a set of non-dominated labels.  A label
`L₁` *dominates* `L₂` when `L₁` can reach the sink at least as cheaply as
`L₂` while consuming no more of any resource — so `L₂` can be discarded.

### Label lifecycle

```text
source node
    │
    ▼  extend label along arc (extension function)
intermediate node
    │
    ▼  feasibility check (feasibility function)
    │  dominance check against existing labels (dominance function)
    │
    ├─ dominated? discard
    └─ non-dominated? keep, add to node's label set
         │
         ▼  sink node
         extract path, compute cost (cost function)
```

---

## Resource composition

`ResourceGraph<R₁, R₂, …>` is parametrised by one or more resource types.
Internally the variadic types are wrapped in a
`ResourceTypeComposition<R₁, R₂, …>` whose extension, feasibility, dominance,
and cost functions are the **composition** of the individual functions.

Two labels are compared component-wise: `L₁ ≤ L₂` iff every resource of `L₁`
dominates the corresponding resource of `L₂`.

---

## Built-in resource types

| C++ type | Python name | Underlying value | Typical use |
|---|---|---|---|
| `RealResource` | `"real"` | `double` | Distance, time, cost |
| `IntResource` | `"int"` | `int` | Demand, hop count |
| `UIntResource` | — (C++ only) | `unsigned int` | Unsigned quantities |
| `SetResource<int>` | `"int_set"` | `std::set<int>` | Visited customers |
| `SetResource<double>` | `"real_set"` | `std::set<double>` | |
| `UIntBitsetResource` (`BitsetResource<unsigned>`) | `"bitset"` | `std::vector<uint64_t>`, one bit per element | Compact visited-node tracking |
| `PenalizedIntResource` (`PenalizedResource<IntResource>`) | — (C++ only) | `int`, plus `penalty()`, the penalty paid for it | Soft bounds on a count |
| `PenalizedRealResource` (`PenalizedResource<RealResource>`) | — (C++ only) | `double`, plus `penalty()` | Soft time windows, soft bounds on a duration |
| `PenalizedUIntResource` (`PenalizedResource<UIntResource>`) | — (C++ only) | `unsigned int`, plus `penalty()` | Forward models only |

A **penalized resource** is a numerical resource that also carries the penalties of a soft
constraint: `PenalizedResource<R>` derives from the numerical resource `R` and adds `penalty()`.
Its extension function adds to the penalty as it extends (arriving late, going over a bound), and
`PenaltyCostFunction` makes that penalty the component's cost, so that a `CompositionCostFunction`
adds it to the label's cost.

It **is** a numerical resource (`is_numerical_resource_v` is true): `get_value()` is the scalar,
and `leq`, `geq` and `add` read the value alone. Every function written for a numerical resource
works on it unchanged and leaves the penalty at 0: a hard constraint is today's functions on this
type (`presets::add_window_resource<PenalizedRealResource>`, `add_capacity_resource`...),
backward and bidirectional searches included, and making it soft changes the functions, not the
type. Arcs and nodes give the value only (`std::tuple<T>`), and `set_value(value)` sets the penalty
to 0; `set_value(value, penalty)` sets both. A second template argument, a tag, makes a type of its
own with the same layout (`PenalizedResource<IntResource, MyTag>`), so that functions and
compositions tell apart resources that store different things.

- **Forward only.** A penalty depends on everything before it, so the cost is not additive: a
  model whose cost reads it is solved forward only (a backward or bidirectional solve refuses it).
- **A penalty is never negative.** An extension may only add a penalty of at least 0. The graph
  preprocessing and the pruning bounds read the other cost components only: a negative penalty (a
  reward) can make a solve with a finite upper bound miss the best path.
- **Columns.** A solution's cost (`Solution::cost`, the label's) includes the penalties;
  `Column::cost`, the sum of the path's arc costs, does not. In column generation, where the cost
  component holds each arc's cost minus the duals of its rows, a column's true cost is the
  solution's cost plus the duals of the column's rows: `Solution::cost` + Σ `duals[row.index]` ×
  `row.coefficient` over `column.rows`. `SolutionPool` prices and stores columns by
  `Column::cost`, so for a penalised model its costs leave the penalties out.

<!-- docs-check: skip -->

```cpp
ResourceGraph<RealResource, PenalizedIntResource> graph(
    std::make_unique<CompositionExtensionFunction<RealResource, PenalizedIntResource>>(),
    std::make_unique<CompositionFeasibilityFunction<RealResource, PenalizedIntResource>>(),
    std::make_unique<CompositionCostFunction<RealResource, PenalizedIntResource>>(),  // adds penalties
    std::make_unique<CompositionDominanceFunction<RealResource, PenalizedIntResource>>());
presets::add_cost_resource<RealResource>(graph);
graph.add_resource<PenalizedIntResource>(
    std::make_unique<MySoftBoundExtension>(),  // set_value(load, penalty past a bound)
    std::make_unique<TrivialFeasibilityFunction<PenalizedIntResource>>(),
    std::make_unique<PenaltyCostFunction<PenalizedIntResource>>(),
    std::make_unique<MySoftBoundDominance>());
graph.add_arc<RealResource, PenalizedIntResource>(
    std::make_tuple(std::make_tuple(-3.5), std::make_tuple(2)), 0, 1, 1.0);  // the load: 2
```

---

## Resource functions

Each resource slot has four functions that you supply at construction time.

The interfaces below are simplified: each class also has a pure virtual `clone()`, which
`Clonable<Derived, Base>` supplies when you derive through it, and the backward and
bidirectional searches read further members, which have defaults. `AGENT.md` ("Custom
resource type") shows a complete, compiled example.

### Extension function

Defines how an arc modifies the resource as a label is extended along it.

<!-- docs-check: skip -->

```cpp
template<typename ResourceType>
class ExtensionFunction {
    virtual void extend(
        const ResourceType& current,        // label's resource at origin
        const ResourceType& arc_value,      // arc's resource consumption
        ResourceType* result) = 0;          // written in-place
};
```

Built-in implementations:

| Class | Effect |
|---|---|
| `AdditionExtensionFunction<T>` | `result = current + arc_value` |
| `TimeWindowExtensionFunction<T>` | `result = max(current + travel, ready_time)` |
| `CapacityExtensionFunction<T>` | `result = current + arc_value`, as a *threshold* (a capacity read backward) |
| `UnionExtensionFunction<T>` | `result = current ∪ arc_value` |
| `IntersectionExtensionFunction<T>` | `result = current ∩ arc_value` |
| `DifferenceExtensionFunction<T>` | `result = current ∖ arc_value` (containers only) |
| `NgPathExtensionFunction<T>` | `result = (current ∪ {node left}) ∩ ng[node arrived]` — derived from the arc's endpoints, so `arc_value` is ignored |

### Feasibility function

Returns `true` when a label's resource value is still within bounds.

<!-- docs-check: skip -->

```cpp
template<typename ResourceType>
class FeasibilityFunction {
    virtual bool is_feasible(const ResourceType& resource) = 0;
};
```

Built-in implementations:

| Class | Condition |
|---|---|
| `TrivialFeasibilityFunction<T>` | Always `true` |
| `MinMaxFeasibilityFunction<T>(min, max)` | `min ≤ value ≤ max` |
| `TimeWindowFeasibilityFunction<T>(tw)` | `value ≤ due_time[node]` |
| `SizeFeasibilityFunction<T>(min, max)` | `min ≤ container.size() ≤ max` |
| `IntersectionFeasibilityFunction<T>` | `current ∩ arc_value ≠ ∅` |
| `ReachableFeasibilityFunction<T>` | A node in its `checked_nodes` is entered only if the label's set already holds it |

### Dominance function

Returns `true` when `lhs` dominates `rhs` (i.e. `rhs` can be pruned).

<!-- docs-check: skip -->

```cpp
template<typename ResourceType>
class DominanceFunction {
    virtual bool check_dominance(
        const ResourceType& lhs, const ResourceType& rhs) = 0;
    virtual bool fast_check_dominance(      // the same test, within a tolerance;
        const ResourceType& lhs,            // LabelBuckets uses it to find a
        const ResourceType& rhs, double delta) = 0;   // label's bucket
};
```

Built-in implementations:

| Class | Condition |
|---|---|
| `TrivialDominanceFunction<T>` | Never dominates (keep all labels) |
| `ValueDominanceFunction<T>` | `lhs.value ≤ rhs.value` |
| `SubsetDominanceFunction<T>` | `lhs ⊆ rhs` |
| `SupersetDominanceFunction<T>` | `lhs ⊇ rhs` |

### Cost function

Returns the contribution of this resource slot to the label's total cost.

<!-- docs-check: skip -->

```cpp
template<typename ResourceType>
class CostFunction {
    virtual double get_cost(const ResourceType& resource) const = 0;
};
```

Built-in implementations:

| Class | Returns |
|---|---|
| `TrivialCostFunction<T>` | `0.0` |
| `ValueCostFunction<T>` | `static_cast<double>(resource.value)` |
| `PenaltyCostFunction<T>` | the penalty of a penalized resource (`resource.penalty()`); not additive |

A label's cost, the cost function of its composed resource, is evaluated once after its
components change and kept until they change again: an extension, a reset, or any mutable access
to a component is a change. A cost function must therefore depend on the resource's components
only, and so must each component's own cost function, whose value a `CompositionCostFunction`
adds into the kept one. Call `invalidate_cost()` on the resource when a cost function reads
anything else that changes, when a component is written through a const composition, and when it
is written through a reference obtained before a later read of the cost: the change is recorded
when a mutable component is handed out, not when it is written.

<!-- docs-check: given Resource<ResourceTypeComposition<RealResource, IntResource>>
     resource(*graph.get_node(0)->resource); -->

```cpp
auto& waiting = resource.get_component<0>(0);  // a mutable access: recorded now
std::cout << resource.get_cost() << '\n';      // evaluated, then kept
waiting.set_value(5.0);                        // not seen: the access came before get_cost
resource.invalidate_cost();                    // declares it
std::cout << resource.get_cost() << '\n';      // evaluated again
```

Defining `RCSPP_VERIFY_COST_CACHE` makes every read of a kept value evaluate the cost function
first, and throw `std::logic_error` when the two differ: the Debug builds of the test suite do.
`rcspp::kVerifyCostCache` tells whether the check is on. Every translation unit and every shared
library of a program must define the macro alike.

---

## Arc consumption

Each arc stores a `unique_ptr<Extender<ResourceType>>`.  The extender bundles
the arc's resource consumption value together with the pre-bound extension
function, so extending a label along an arc is a single virtual call.

Arc resource consumption is specified at construction time:

<!-- docs-check: given size_t origin = 0; size_t dest = 1; double arc_cost = 1.0; -->

```cpp
// Single resource
graph.add_arc<RealResource>({10.0}, origin, dest, arc_cost);

// Two resources
graph.add_arc<RealResource, IntResource>({10.0, 3}, origin, dest, arc_cost);
```

---

## Label containers

The algorithm stores non-dominated labels at each node in a *label container*.
Two built-in containers are provided, `LabelList` in two orders:

| Type | Complexity | Best for |
|---|---|---|
| `LabelList<R>` (default) | O(N) dominance check | Few labels per node |
| `LabelList<R>(LabelOrder::Cost)` | O(N), but only the labels whose costs allow a dominance are tested | A dominance function with a cost order, declared or inferred |
| `LabelBuckets<R>` | O(log B) dominance check | Many labels; partitioned by one resource |

`LabelBuckets` requires a `BucketAlgorithmParams` specifying the bucket
resource index and sort resource index. `LabelList(LabelOrder::Cost)` keeps each node's labels in
cost order; when the composition dominance function promises that a dominance implies an order on
the costs (`cost_order_tolerance`, or the order inferred for the default component-wise dominance),
it skips the pairs the costs rule out, and otherwise tests every stored label, as in storing order.
A model chooses it through its params' container
(`AlgorithmParams<LabelList<R>>(LabelList<R>(LabelOrder::Cost))`); in Python,
`params.label_container = LabelContainer.CostOrdered` (see "Label lists in cost order" in
`docs/advanced/algorithms.md`).

---

## Preprocessing

Before the main label loop, the solver (when `preprocess=true`) runs:

1. **Feasibility preprocessor** — removes arcs whose resource consumption
   makes them immediately infeasible.
2. **Shortest-path preprocessor** — uses a Bellman-Ford variant to remove
   arcs that cannot appear in any optimal path.
3. **Connectivity check** — ensures source and sink are connected; marks
   reachable subsets.

The shortest-path preprocessor's removals are restored after `solve()` returns, so the graph can
be reused in a column-generation loop with new duals. The feasibility preprocessor's are kept,
since no change of costs makes such an arc usable; it runs again after the graph is modified.

**What the feasibility preprocessor tests.** It gives each node the values one arc from the nodes
before it (each extended from that node's own value), extends them across each arc leaving the
node, and removes the arc when the feasibility function's `is_feasible_for_reduction` rejects them
all. With extensions that never lower a value, those are the smallest values a path brings, so the
test must be **downward closed**: whenever it accepts a value, it accepts every smaller one. A
maximum is; a minimum is not (a path meets it by collecting more than one arc does).
`is_feasible_for_reduction` defaults to `is_feasible`; `MinMaxFeasibilityFunction` and
`SizeFeasibilityFunction` test only their maximum there, and `IntersectionFeasibilityFunction`
accepts every value when its values are required. A custom feasibility function with a minimum
should do the same:

<!-- docs-check: file-scope -->
```cpp
// A total that must reach a minimum and never exceed a maximum.
class TotalWithin : public Clonable<TotalWithin, FeasibilityFunction<IntResource>> {
    public:
        TotalWithin(int minimum, int maximum) : minimum_(minimum), maximum_(maximum) {}

        [[nodiscard]] auto is_feasible(const IntResource& resource) -> bool override {
            return resource.get_value() >= minimum_ && resource.get_value() <= maximum_;
        }

        [[nodiscard]] auto is_feasible_for_reduction(const IntResource& resource)
            -> bool override {
            return resource.get_value() <= maximum_;  // the minimum is left out
        }

    private:
        int minimum_;
        int maximum_;
};
```

Accepting more than `is_feasible` is always sound: the preprocessor only removes fewer arcs.
