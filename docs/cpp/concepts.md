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

- **Forward only, unless the join completes the cost.** A penalty depends on everything before
  it, so the cost is not additive: a model whose cost reads it is solved forward only (a backward
  or bidirectional solve refuses it), but for a soft range ("Soft and hard bounds") and a machine
  given its sources ("Finite-state resources"), whose join completes their cost.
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
| `PenaltyExtensionFunction<T>(rule)` | `result = current + arc_value`, lifted to the node's lower bound when the rule waits; adds the rule's charges to the penalty (forward only, but for a soft range; see "Soft and hard bounds") |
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
| `MinMaxDominanceFunction<T>(bounds)` | `lhs.value ≤ rhs.value`, and `lhs` past every minimum or the values equal; and no more penalty paid (`MinMaxFeasibilityFunction`'s pair: sound with a positive minimum, where `ValueDominanceFunction` is not) |
| `TotalCostDominanceFunction<Ts...>` (whole label) | every component but the objective dominates, and the label's total cost is no larger |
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
| `FiniteStateCostFunction` | a machine's penalty, read both ways: the join charges what the forward state owes (`CostKind::Joined`) |
| `JoinedPenaltyCostFunction<T>(rule)` | a soft range's penalty, read both ways: the join charges what the two totals owe together (`CostKind::Joined`) |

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

#### A cost the join completes

A backward or bidirectional solve prices a path from its two halves, so it needs to know what a
cost function computes (`cost_kind()`): a zero cost and a value cost under an addition are
**additive**, a path paying the sum of its halves. A penalty that depends on both halves, such as a
run, a pattern or a total across the node where they meet, is not: neither half knows it. Such a
cost declares `CostKind::Joined`, and overrides `join_cost(forward, backward)`:

- each half pays what it completes on its own, and `join_cost` what the pair owes on top, **at
  least 0**, so that the halves' costs stay a lower bound: the join prunes on them;
- it must be finite whenever the feasibility function's `can_be_joined` accepts the pair;
- the bidirectional join adds it to each pair it accepts, and a backward label reaching a source,
  a finished path, is priced joined with the source's forward start label (the type default under
  the source's functions);
- it gives **no completion bound**: what an arc adds depends on the label it extends, so
  `prune_by_threshold` refuses the model, and `prune_by_incumbent` compares the cost alone;
- the model checks compare, on the model's pairs of arcs into a sink, the forward cost of a path
  with its backward cost joined at the source (`BackwardExtensionCheck`), and with its two halves
  joined where they meet (`JoinCheck`, for a bidirectional solve): a sample, not a proof.

`CompositionCostFunction` sums its components' join costs, and `ComponentCostFunction`, the
default graph's, passes on its one component's: the join adds only what the graph's cost counts. A
composition cost function of your own adds nothing at the join, and a backward solve refuses a
component it reads that declares `Joined`, unless it overrides `is_joinable` and `join_cost`.
`FiniteStateCostFunction` and `JoinedPenaltyCostFunction` are the built-in ones (see "Backward
and bidirectional" under "Finite-state resources", and "Soft and hard bounds"). A total priced by
its square, for example:

<!-- docs-check: skip -->

```cpp
class SquareCostFunction : public Clonable<SquareCostFunction, CostFunction<IntResource>> {
    public:
        double get_cost(const IntResource& total) const override {
            return double(total.get_value()) * total.get_value();
        }
        CostKind cost_kind() const override { return CostKind::Joined; }
        // (a + b)^2 = a^2 + b^2 + 2ab: the halves pay their squares, the join 2ab.
        double join_cost(const IntResource& forward, const IntResource& backward) const override {
            return 2.0 * forward.get_value() * backward.get_value();
        }
};
```

## Soft and hard bounds

A bounded value (a time window, a capacity, a total that must end in a range) is described once,
by a **rule**, and the same rule gives a hard constraint or a soft one: switching between them
changes a `Penalty`, not the code around it.

<!-- docs-check: skip -->

```cpp
using Time = PenalizedRealResource;
using Load = PenalizedIntResource;
auto graph = make_total_cost_graph<RealResource, Time, Load>();
presets::add_cost_resource<RealResource>(*graph);

const auto late = Penalty<double>::hard();                          // hard windows
// const auto late = LinearPenalty<double>::make(10.0);             // soft: 10 per unit late
// const auto late = LinearPenalty<double>::make(10.0, 30.0);       // soft, never more than 30 late
add_penalized_window_resource<Time>(*graph, windows, late);

add_penalized_range_resource<Load>(*graph, {.max = Q});             // a hard capacity
// add_penalized_range_resource<Load>(*graph, {.max = Q, .above = LinearPenalty<int>::make(50.0)});
```

- **`Penalty<V>`**: what a violation costs, as a function of the excess (how far past the bound),
  refused beyond a limit (an excess, not a value). An abstract class, shared as a
  `SharedPenalty<V>`; each shape's `make` returns the simplest class for the function:
  - `Penalty<V>::hard()`: no excess allowed, the default of every side;
  - `LinearPenalty<V>::make(slope, up_to)`: `slope` per unit, refused past `up_to` (none: no
    limit);
  - `PiecewiseLinearPenalty<V>::make({{.slope = 2.0, .up_to = 1}, {.slope = 3.0, .up_to = 3}})`:
    a slope per piece, each piece given by where it ends; the last end is the limit;
  - `QuadraticPenalty<V>::make(a, b, up_to)`: `a e² + b e`.

  **A shape of one's own** derives from `Penalty<V>` (`cost_of_excess`, `constant_rate_from`,
  `equals`) and must be zero at 0, non-decreasing and convex, and refused past its limit only: the
  dominances and the bidirectional join rely on it. The rules check it on the integers for an
  integer value (`check_penalty`), and throw otherwise.
- **`PenaltyBounds<V>`**, the rule (`make_penalty_bounds`): per-node bounds `[lower, upper]` (a
  `SharedNodeBounds`); below the lower bound the value **waits** (`Below::wait()`, a time window's
  opening) or the shortfall is charged by a `Penalty` (refused when it is `hard()`); above the upper
  bound the excess is charged or refused, at each node (`Charge::EachVisit`, time windows) or once
  for the largest excess (`Charge::Worst`, a total that only grows); defaults plus per-node sides.
  It gives today's feasibility functions their hard limits (`hard_bounds()`).
- **`add_penalized_resource<R>(graph, rule)`** registers it. When no side charges, and the lower
  sides all wait or none does, it registers **today's functions** (`TimeWindow*` when the lower
  sides wait, `Capacity*` and `MinMaxFeasibilityFunction` otherwise), so a hard model solves
  exactly as with the presets, backward and bidirectionally. When a side charges, it registers `PenaltyExtensionFunction`,
  `MinMaxFeasibilityFunction` on the hard limits, `PenaltyCostFunction` and
  `MinMaxDominanceFunction`: the model is then **forward only**, but for a soft range (below). A
  rule that charges needs a graph from `make_total_cost_graph`, and throws on any other: rcspp's
  default graph counts the first component only, and would ignore the penalties. The shortcuts
  know the graph by its type, when compiling: pass it as the `TotalCostResourceGraph` it is, not
  as a `ResourceGraph&` (nor a `clone()`, which returns one), or the rule is refused.
  `add_penalized_window_resource` and `add_penalized_range_resource` build the usual rules; a
  range's maximum applies at every node, its minimum at the nodes given (the sinks).
- **A soft range reads backward.** A rule that charges a total that only grows once, for its
  largest excess (`Charge::Worst`), with the same upper bound and upper side at every node and at
  most one minimum, the same at every node that has one and charged rather than refused
  (`PenaltyBounds::reads_backward`; `add_penalized_range_resource` makes one with a soft side), is
  solved backward and bidirectionally too. Each half of a path pays the growth of its own excess,
  and the join (`JoinedPenaltyCostFunction`, `CostKind::Joined`; see "A cost the join completes")
  what the two totals `a` and `b` owe together:
  `above(a + b - max) - above(a - max) - above(b - max) + below(min - (a + b))`. The join charges
  the shortfall as at a sink, so **the minimum must apply at every sink and nowhere else**: the
  model checks compare, on the model's arcs into a sink, the forward cost of a path with its
  backward and joined costs, which tells a sink left out, but only on the arcs they probe. The
  feasibility function's window is then `[0, max + the excess limit]` at every node
  (`join_bounds()`): the same verdicts on a total of at least 0, and a join that tests `a + b`. A
  per-node upper bound, two different minimums or a hard minimum keep the rule forward only.
- **`make_total_cost_graph<Rs...>()`**: a graph whose label cost is the sum of every component's,
  penalties included (rcspp's default graph counts the objective only, and would ignore them), and
  whose dominance compares that total cost (`TotalCostDominanceFunction`): a soft constraint then
  needs only its value compared, not the penalty it has paid, so labels do not multiply with the
  number of soft constraints. The objective is the first component of the first type. **Every
  other component must cost 0 unless it charges a penalty**: the presets and the shortcuts register
  `TrivialCostFunction` for what does not charge, but a cost function registered by hand (a
  `ValueCostFunction` on a time, say) is added to the objective, and no check tells it.
- **A hard minimum above 0** (the hard range: a total that must reach 3 at the sink; arrivals
  before an opening refused rather than waited for). With every side hard, the shortcuts register
  today's functions with `MinMaxDominanceFunction` in place of `ValueDominanceFunction`, which
  loses feasible paths under a minimum (a smaller value is the one less able to reach it). Such a
  model is **forward only**: a backward label cannot check a floor, and the model checks refuse
  it. The graph preprocessing leaves minimums out (`is_feasible_for_reduction`), so it keeps the
  paths that meet them. From Python, which has no penalised types,
  `presets.add_range_resource(rg, "int", maximum, minimum=3, min_at=sinks)` registers the same
  functions on an `"int"` or `"real"` slot.

## Finite-state resources

A **state moved by a table** follows a rule on the sequence of arcs a path takes: at most two
nights in a row, no early shift right after a late one, a penalty for a run that starts on a
weekend. Three pieces, of which one is a resource type (C++ only):

- **`FiniteStateMachine`**, the table: states `0 .. n - 1` (0 is the initial state) and letters.
  A letter gives, for each state, the next state and a penalty of at least 0, or
  `FiniteStateMachine::kDead` when the move is forbidden. Letters that move every state alike are
  one letter (`add_letter` returns the first one's id). An arc that stands for several letters in a
  row takes the letter of their `word`. `minimized()` merges the states no word can tell apart and
  drops those no path reaches; every letter keeps its id. A machine is built once, then shared,
  read-only (`share_finite_state_machine`, a `SharedFiniteStateMachine`), as node bounds are.
- **`FiniteStateResource`**, the value type: a label's state and the penalties its moves charged
  (L0's `PenalizedResource` layout, with a tag of its own). On an arc, the value is the letter.
- **`add_finite_state_resource(graph, machine)`** registers `FiniteStateExtensionFunction` (the
  state moves by the arc's letter, the penalty grows by the move's), `LiveStateFeasibilityFunction`
  (the state is not dead), `FiniteStateDominanceFunction` (the same state, and no more penalty,
  which a graph from `make_total_cost_graph` leaves to the total cost), and as the cost
  `PenaltyCostFunction`, or `TrivialCostFunction` for a **hard machine**, which charges nothing
  and only forbids: its cost is then known to be 0, and the solve keeps its completion bound and
  inferred cost order.

A soft machine needs a graph from `make_total_cost_graph`, whose cost includes its penalties:
`add_finite_state_resource` throws on any other, and on one passed as a `ResourceGraph&` (the
check reads the type, as the penalty shortcuts' does). A machine is **forward only** unless it is
given the graph's sources: then it is read backward too, hard or soft (see "Backward and
bidirectional" below). The graph preprocessing gets no test from it (`is_feasible_for_reduction`
accepts every state): whether a letter kills a state depends on the state a path brings, which the
preprocessing does not know.

<!-- docs-check: file-scope -->
```cpp
// A nurse's shifts, one arc per day: at most two nights in a row (hard), and a run of nights
// costs 1 when it starts (soft). The state counts the nights in a row: 0, 1 or 2.
inline auto make_rota() {
    FiniteStateMachine table(3);
    const int day = table.add_letter({{0, 0.0}, {0, 0.0}, {0, 0.0}});
    const int night = table.add_letter({{1, 1.0}, {2, 0.0}, {FiniteStateMachine::kDead, 0.0}});
    const int two_days = table.word({day, day});  // an arc that stands for two days

    auto rota = make_total_cost_graph<RealResource, FiniteStateResource>();
    presets::add_cost_resource<RealResource>(*rota);
    add_finite_state_resource(*rota, share_finite_state_machine(std::move(table)));
    for (size_t node = 0; node < 4; ++node) {
        rota->add_node(node, node == 0, node == 3);
    }
    rota->add_arc<RealResource, FiniteStateResource>({-3.0, night}, 0, 1, -3.0);
    rota->add_arc<RealResource, FiniteStateResource>({-3.0, night}, 1, 2, -3.0);
    rota->add_arc<RealResource, FiniteStateResource>({-3.0, night}, 2, 3, -3.0);  // a third: dead
    rota->add_arc<RealResource, FiniteStateResource>({-1.0, two_days}, 1, 3, -1.0);
    return rota;  // the best path: 0-1-3, a night then two days, -4 plus the run's 1
}
```

### Builders of common machines

Four builders return a common machine, minimised, and the ids of its letters (a `BuiltMachine`:
`machine` and `letters`). The ids are known only once the machine is built, since letters that
move every state alike are one letter. Bounds on a count are a `CountBounds`: `lower` and `upper`,
and the `Penalty<int>` of a shortfall (`below`) and of an excess (`above`), hard by default, as a
range's sides are.

| Builder | Rule | Letters |
|---|---|---|
| `make_bounded_runs(bounds, options)` | the length of each run of a counted letter | `count`, `reset`, `keep` |
| `make_period_count(bounds)` | the number of periods with a worked day, each counted once | `work`, `close`, `end`, `keep` |
| `make_period_runs(bounds, options)` | each run of consecutive periods with a worked day | `work`, `close`, `end`, `keep` |
| `make_forbidden_sequence(elements, alphabet_size, penalty)` | the occurrences of a sequence of sets of symbols | one per symbol, `keep` |

- **The maximum** is charged as the count grows, by the excess's increment: a soft maximum pays each
  unit of excess at once, a hard one forbids it.
- **The minimum** is charged when a run ends (`reset`; for period runs, a period not worked or
  `end`), or at `end` for a period count (which then starts the count over), so the arcs into the
  sink take `reset` or `end`. A run's
  minimum skips empty runs and, with `RunOptions::enforce_lower_at_start` off, the run under way
  when the path starts. `RunOptions::initial_length` is that run's length (a history).
- **A forbidden sequence** counts every occurrence, overlapping ones too, and charges the number by
  its `Penalty<int>` (an excess over 0): `Penalty<int>::hard()` forbids the first.
- **`keep`** changes nothing: an arc the rule does not see. A symbol in no element of a sequence
  breaks an occurrence under way; `keep` does not.

`add_bounded_runs_resource`, `add_period_count_resource`, `add_period_runs_resource` and
`add_forbidden_sequence_resource` build the machine and register it in one call, returning the
letters, for arcs of one letter each. An arc that stands for several letters takes their `word`:
build the machine, add the words, then `add_finite_state_resource`. They take the same
`FiniteStateOptions` as their last argument: the dominance, and the sources that read a hard
machine backward.

<!-- docs-check: file-scope -->
```cpp
// Days of early (E) or night (N) shifts, or off (O): runs of 2 to 4 worked days, each day past
// 4 costing 10 and each missing day 5; no early shift right after a night (hard).
inline auto make_shifts() {
    enum : int { kEarly, kNight, kOff };
    // Both machines are components of the FiniteStateResource type: add_arc names one type per
    // component.
    auto shifts = make_total_cost_graph<RealResource, FiniteStateResource>();
    presets::add_cost_resource<RealResource>(*shifts);
    const auto runs = add_bounded_runs_resource(*shifts,
                                                {.lower = 2,
                                                 .below = LinearPenalty<int>::make(5.0),
                                                 .upper = 4,
                                                 .above = LinearPenalty<int>::make(10.0)});
    const auto turns =
        add_forbidden_sequence_resource(*shifts, {{kNight}, {kEarly}}, 3, Penalty<int>::hard());
    for (size_t node = 0; node < 4; ++node) {
        shifts->add_node(node, node == 0, node == 3);
    }
    shifts->add_arc<RealResource, FiniteStateResource, FiniteStateResource>(
        {-2.0, runs.count, turns.symbols[kNight]}, 0, 1, -2.0);
    shifts->add_arc<RealResource, FiniteStateResource, FiniteStateResource>(
        {-2.0, runs.count, turns.symbols[kEarly]}, 1, 2, -2.0);  // after a night: forbidden
    shifts->add_arc<RealResource, FiniteStateResource, FiniteStateResource>(
        {-1.0, runs.count, turns.symbols[kNight]}, 1, 2, -1.0);
    shifts->add_arc<RealResource, FiniteStateResource, FiniteStateResource>(
        {0.0, runs.reset, turns.keep}, 2, 3, 0.0);  // the end: the last run's minimum
    // The best path: two nights, -3 (an early shift after the night, -4, is forbidden).
    return shifts;
}
```

### Dominance between different states

`FiniteStateDominanceFunction` compares labels in the same state only. A machine's
**corrections** let labels in different states compare: `correction(s1, s2)` is the most a label
in `s1` may still pay more than one in `s2` on any word that follows (at least 0; +∞ when some word
allowed from `s2` is forbidden from `s1`), so a label in `s1` that has paid `p1` is never worse
than one in `s2` that has paid `p2` when `p1 + correction(s1, s2) <= p2`.

- **`FiniteStateCorrections`** (`make_finite_state_corrections(machine, max_length)`, shared) holds
  them, computed from the machine by a recurrence on the letters, `states² × letters` per round,
  until no value grows; a pair that keeps growing lies on a cycle of words that pays `s1` more
  each time round, and gets +∞. A machine without penalties has corrections 0 or +∞: 0 where every
  word allowed from `s2` is allowed from `s1`.
- **Over words of at most `L` letters** the corrections are smaller: near the end of a horizon a
  path has few letters left to read. The tables are kept for `L = 0 .. max_length`.
- **`CorrectedFiniteStateDominanceFunction`** tests `p1 + correction(s1, s2) <= p2`, per node over
  the letters a path from the node may still read when given. Under `make_total_cost_graph`, where
  the penalties are compared through the total cost, it accepts a pair only when its correction is
  0: `s1` never pays more, whatever follows. Its fast check accepts every pair, so it is not for the
  bucket axis of `LabelBuckets`.

`add_finite_state_resource` and the builders' shortcuts register it with a `FiniteStateOptions`:
`{.corrected_dominance = true}`, and `.letters_left`, the most letters a path from each node may
still read (a word counting as its length; nodes not listed may read any number).

<!-- docs-check: given auto rota = make_total_cost_graph<RealResource, FiniteStateResource>(); -->
```cpp
// Runs of 2 to 3 days, soft; on a 4-day horizon whose day d is node d + 1, a path from node n
// still reads 5 - n letters (the days left and the arc into the sink).
add_bounded_runs_resource(*rota,
                         {.lower = 2,
                          .below = LinearPenalty<int>::make(5.0),
                          .upper = 3,
                          .above = LinearPenalty<int>::make(10.0)},
                         {},
                         {.corrected_dominance = true,
                          .letters_left = {{0, 5}, {1, 4}, {2, 3}, {3, 2}, {4, 1}}});
```

The corrections are sound over every word; a graph may allow fewer, so a model that knows its graph
may find smaller ones.

### Backward and bidirectional

A machine can be read backward, from the sinks, so a backward or a bidirectional search accepts it.
Its extension then declares `DirectionalResourceKind::Automaton`.

- **A hard machine** (no penalties): a backward label holds a set of states, those from which the
  machine reads the rest of the path without dying. At a sink it is every state; a letter read
  before the rest leaves the states that read the letter into one of the set. A forward label in
  state `f` and a backward label meeting at a node form a path the machine accepts if and only if
  `f` is in the backward set: the join's test (`JoinRule::Custom`), exact. A backward label whose
  set includes another's dominates it.
- **A soft machine**: what the rest of the path costs depends on the state a forward label brings,
  so a backward label holds what the rest still owes from each state (infinity where the machine
  dies, so the states that may read it are still a set). As it goes, it pays the least the rest
  costs from any state; at the join, the path owes what the forward state owes beyond that, which
  `FiniteStateCostFunction` charges (a cost the join completes, `CostKind::Joined`; see "A cost the
  join completes" below). A backward label that owes no more than another from every state, and
  has paid no more, dominates it.
- **`FiniteStateReversal`** (`make_finite_state_reversal(machine)`, shared) numbers these vectors
  and tabulates their steps, once, from the machine: a backward label's value is one integer, as a
  forward label's. A hard machine may have up to `2^states` of them; a soft machine on which two
  states read arbitrarily long words at costs that drift apart has infinitely many. A machine past
  `FiniteStateReversal::kDefaultMaxBackStates` is refused (`std::length_error`). The builders'
  machines have about as many as they have states.
- **The sources**: a backward label at a source is a finished path, which the machine accepts only
  if state 0, where every forward path starts, is in its set. The functions see node ids only, so
  the sources are given: `FiniteStateOptions::sources`, which turns the backward reading on. They
  must be the graph's: a source left out accepts paths the machine rejects, and a node listed that
  is not a source loses paths through it.

A machine is never the bidirectional search's clock (that is a `Threshold` resource, such as a
day counter from `presets::add_window_resource`).

<!-- docs-check: given auto rota = make_total_cost_graph<RealResource, FiniteStateResource>(); -->
```cpp
// No night (symbol 1) right after an early shift (symbol 0), on days of three symbols; node 0 is
// the source, so a backward or bidirectional search may solve it.
add_forbidden_sequence_resource(*rota, {{0}, {1}}, 3, Penalty<int>::hard(), {.sources = {0}});
```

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
