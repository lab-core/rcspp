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

A label for an extension is often a reused one, whose values are reset (to their type's default)
before the extension writes into them. An extension function that writes the whole value, from
`current` and `arc_value` alone, says so by overriding `bool overwrites_value() const` to return
`true`: such a component is then not reset first. The built-in extensions above declare it on the
library's value types; `TrivialExtensionFunction`, which leaves the value as it is, does not, and
neither does a class derived from one of them unless it declares it itself (one derived from
`TimeWindowExtensionFunction`, `CapacityExtensionFunction` or `NgPathExtensionFunction` keeps it:
their steps are final). A function that declares it must write the whole value, every field the
value's `reset` clears, in `extend` and `extend_back`.

An extension may also charge a **penalty** as it extends: a cost that depends on the value it
extends, such as a fee for every working day beyond a limit. Instead of keeping it in a field of
the value for the cost function to sum, the function overrides `bool adds_penalty() const` to
return `true` and `double extend_with_penalty(current, arc_value, extended)` to extend and return
the step's penalty, 0 or more (a negative one, or a NaN, throws `std::logic_error`). `extend` must
still be defined; it extends without the penalty. The label keeps the penalties of its path
(`get_penalty()`), and its cost is the cost function's plus them, so the cost function, which
reads the components only, can be a component's alone (the graph's default `ComponentCostFunction`).

- The whole-label extension passes the penalties on: `CompositionExtensionFunction` does, and
  declares it (`handles_penalties()`). `add_resource` refuses a penalising component under a
  whole-label extension that does not declare it. One of your own adds what
  `Extender::extend_with_penalty` returns to the label with `Resource::add_penalty`; the label
  already holds its path's penalties before the arc when its `extend` is called.
- The dominance must compare the penalties. `CompositionDominanceFunction` does, beside the
  components; a dominance function of your own that compares the labels' costs (`get_cost()`) does
  too. The component's own dominance must make sure that a value it says dominates is not charged
  more penalties later (in the example, a smaller count of working days).
- A penalising model is forward only: a penalty depends on the path before the arc, which a backward
  search does not have, so the model checks refuse a backward or bidirectional search. For the
  same reason the cost is not additive (`Resource::is_cost_additive`): an arc's share of the cost,
  which the completion bound measures from a start value, need not bound what the arc charges
  later, so `prune_by_incumbent` compares the cost alone (the result is then not a proof), and
  `prune_by_threshold` refuses the model.
- A solution's column cost (`Column::cost`, the sum of the arcs' original costs) includes the
  penalties of its path, as the master problem of a column generation needs.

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

A function that finds every value feasible, forward and backward, says so by overriding
`bool always_feasible() const` to return `true`: a resource bound to it then answers its feasibility
tests without calling it. `TrivialFeasibilityFunction` declares it (a class derived from it does
not, since it may test otherwise). Likewise, a cost function that declares `CostKind::Zero`
(`TrivialCostFunction`) is not called for its cost: it must return 0.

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

Removed arcs are restored automatically after `solve()` returns so the graph
can be reused in a column-generation loop.
