# AGENT.md — RCSPP Library Guide for AI Agents

This file gives an AI agent the minimum context needed to understand, use, and
extend the `rcspp` library correctly and efficiently.

---

## What the library does

**RCSPP** solves the *Resource-Constrained Shortest Path Problem*: find the
minimum-cost path from a source node to a sink node in a directed graph, where
each arc consumes one or more resources and the path must stay within resource
limits.

It is most commonly used as the **pricing subproblem** in column-generation
algorithms for vehicle routing, crew scheduling, and similar combinatorial
optimisation problems.

---

## Repository layout

```text
cpp/rcspp/            ← C++ header-only library (the "engine")
python/
  bindings/           ← pybind11 C++ source (wraps the C++ engine)
  src/rcspp/          ← pure-Python package (the public Python API)
tests/
  cpp/                ← GoogleTest suite (test_*.hpp headers, split across
                        test_main.cpp / test_resources.cpp / test_algorithms.cpp)
  python/             ← pytest suite
examples/
  cpp/                ← VRP C++ benchmark
  python/             ← VRP Python example (solve_vrp.py)
extern/pybind11/      ← submodule
```

The C++ library is **header-only**.  The umbrella include is:

```cpp
#include "rcspp/rcspp.hpp"
```

All C++ symbols live in namespace `rcspp`.

---

## Core data model

### Graph

- `ResourceGraph<R₁, R₂, …>` — main entry point; templated by resource types
- `Graph<ResourceType>` — base directed graph (node/arc management, CSR)
- `Node` — has `id`, `source`, `sink`, `in_arcs`, `out_arcs`
- `Arc` — has `id`, `cost`, `origin`, `destination`, `extender`, `rows`
- `Row{int index, double coefficient}` — LP master constraint coefficient

### Resources

Each resource slot is defined by four functions.  For the five common shapes
(cost, window, capacity, ng-path, elementary) use **`rcspp/resource/presets.hpp`** —
one call per resource, constructing a quadruple that cannot disagree — and drop to
the four-object form below for anything else.  From Python, `rcspp.presets` has the
first three, and `add_range_resource` (a capacity with a minimum at the sinks: the hard range,
forward only, with `MinMaxDominanceFunction`). The window and the range take soft sides, a penalty
from `rcspp.penalty` (`late=`; `below=`, `above=`), which make the graph a total-cost one. The four
rules on sequences (`add_bounded_runs_resource`, `add_period_count_resource`,
`add_period_runs_resource`, `add_forbidden_sequence_resource`) return their letters. The two
container shapes are C++-only:

| Function | Interface | Responsibility |
|---|---|---|
| `ExtensionFunction<R>` | `extend(current, arc_val, result*)` | How an arc modifies the resource |
| `FeasibilityFunction<R>` | `is_feasible(resource) → bool` | Whether the resource is within bounds |
| `DominanceFunction<R>` | `check_dominance(lhs, rhs) → bool` | Whether lhs makes rhs redundant |
| `CostFunction<R>` | `get_cost(resource) → double` | Resource's contribution to objective |

Built-in resource types: `RealResource` (double), `IntResource` (int),
`UIntResource`, `SetResource<T>`, `BitsetResource`, and `PenalizedResource<R, Tag>`
(`PenalizedIntResource`, `PenalizedRealResource`, `PenalizedUIntResource`: the numerical
resource `R` plus `penalty()`, the penalties paid for it; C++ only; today's functions work on it
and leave the penalty at 0, and a cost that reads the penalty is forward only, but for a soft
range or a machine given its sources).

### Labels

A `Label` represents a partial path.  It stores the accumulated resource state
and a pointer back to the parent label.  The solver keeps non-dominated labels
at each node.

---

## Python API — essential patterns

### Import

```python
from rcspp.graph    import ResourceGraph, AlgorithmParams, BucketAlgorithmParams
from rcspp.resource import (
    AdditionExtensionFunction, DifferenceExtensionFunction,
    CapacityExtensionFunction,
    TimeWindowExtensionFunction, TimeWindowFeasibilityFunction,
    UnionExtensionFunction, IntersectionExtensionFunction,
    TrivialFeasibilityFunction, MinMaxFeasibilityFunction,
    SizeFeasibilityFunction,
    TrivialCostFunction, ValueCostFunction,
    ValueDominanceFunction, MinMaxDominanceFunction,
    SubsetDominanceFunction, SupersetDominanceFunction,
)
from rcspp import presets          # add_cost_resource, add_window_resource, add_capacity_resource,
                                   # add_range_resource, add_bounded_runs_resource, ...
from rcspp.penalty import LinearPenalty, PiecewiseLinearPenalty, QuadraticPenalty  # soft sides
from rcspp.pricing_pool import PricingPool
from rcspp.graph        import Solution, Column, Row, Algorithm, AlgorithmStatus, AdmissionRule
```

**Not exposed to Python.** `NgPathExtensionFunction`, `IntersectionFeasibilityFunction` and
`TrivialDominanceFunction` have no Python descriptors, so **an ng-path or elementary-path model
cannot be built from Python at all** — those need the C++ API.  `rcspp.presets` mirrors
`rcspp::presets` minus the two container presets, for the same reason.

### Build and solve

```python
rg = ResourceGraph()

# 1. Register resources (must match order of tuple elements in add_arc)
rg.add_real_resource(ext, feas, cost, dom)   # index 0
rg.add_int_resource(ext, feas, cost, dom)    # index 1

# 2. Add nodes
rg.add_node(0, source=True)
rg.add_node(1)
rg.add_node(2, sink=True)

# 3. Add arcs: (resource_tuple, origin, dest, cost, rows)
rg.add_arc((10.0, 3), 0, 1, cost=10.0)
rg.add_arc((5.0,  2), 1, 2, cost=5.0)

# 4. Solve
result = rg.solve()                          # returns SolveResult
result = rg.solve(algorithm="simple",        # or "pushing", "pulling", "astar",
                                             # "greedy", "tabu"
                  upper_bound=-1e-9,         # prune cost ≥ this
                  params=AlgorithmParams(),
                  preprocess=True,
                  cost_index=0,
                  direction=None)            # or "forward", "backward",
                                             # "bidirectional" (the
                                             # labelling algorithms)
problems = rg.check_model("backward")        # the model checks, without solving
```

### SolveResult

```python
result.solutions            # list[Solution], best-first
result.status               # AlgorithmStatus enum
result.status_string()      # "complete" | "timeout" | "max_solutions" | …
result.proven               # True only when the result is a proof of optimality
result.proof_lost_by        # why not: "truncated", "relaxed_admission", "memory_pressure", …
result.bidirectional        # BidirectionalStats, or None unless direction="bidirectional"
# How many labels the search extended is on the algorithm, not on SolveResult:
#   auto algo = graph.create_algorithm<strategy::Simple>(params);
#   graph.solve(algo.get());
#   algo->get_number_of_extended_labels();

sol = result.solutions[0]
sol.cost            # float
sol.path_node_ids   # list[int]
sol.path_arc_ids    # list[int]
sol.column          # Column(cost, rows=[Row(index, coefficient)])
```

### Column generation

```python
# Set rows on arcs at construction
rg.add_arc((dist,), i, j, cost=dist, rows=[(constraint_idx, 1.0)])

# Update reduced costs from LP duals
rg.update_reduced_costs(duals, cost_index=0)

# Find negative-RC columns only
result = rg.solve(upper_bound=-1e-9)

# Or keep one solver for the pricing problem: each solve reuses the labels of the
# solves before it (params.max_retained_labels bounds them), and may set its own limits
pricing = rg.solver("pulling", params=AlgorithmParams())   # once
result = pricing.solve(upper_bound=-1e-9, timeout_s=10.0)  # every iteration
```

See "One solver per pricing problem" in `docs/advanced/column-generation.md`.

### Arc manipulation

```python
rg.remove_arcs([arc_id])           # temporarily remove
rg.restore_arcs([arc_id])          # undo removal
rg.remove_arcs_if(lambda arc: …)   # predicate-based remove, returns removed ids
rg.restore_arcs_if(lambda arc: …)
rg.clone()                          # deep copy, independent remove/restore state
```

### AlgorithmParams

```python
p = AlgorithmParams()
p.max_solutions           = 10
p.max_iterations          = 1000
p.timeout_s               = 30.0
p.tabu_tenure             = 5
p.seed                    = 42
p.prune_by_threshold      = True       # drop labels that cannot beat upper_bound
p.admission_rule          = AdmissionRule.KBest   # heuristic: at most max_admitted_labels_per_node per node
p.max_admitted_labels_per_node             = 5
p.limit_to_available_ram  = True
p.memory_limit_fraction   = 0.8

# Bidirectional only
p.critical_resource_index = 1      # the clock's slot within the cost resource type
p.half_way_point          = 500.0  # H; the clock's range is taken as [0, 2H]
```

### `direction="bidirectional"`

Searches forward from the sources and backward from the sinks, stops each
direction at a half-way point `H` on one designated resource, and joins the halves
at the node where that resource crosses `H`. The requirements:

- **The critical resource must be a clock**: monotone, bounded, and a *threshold*
  backwards (`TimeWindowExtensionFunction` or `CapacityExtensionFunction`, never
  `AdditionExtensionFunction` and never the cost). If it is not, the half-way point
  switches itself off — the answer stays correct, the solve is just slower, and it
  logs a warning once per reason per process. The default `half_way_point = 0` is one
  of those reasons: set `H` to about half the clock's range.
- **Every resource must declare its backward semantics**, or the model checks refuse
  the solve (`ModelRefused`) before the first label, naming the offending component. A capacity may be written as
  `AdditionExtensionFunction` + `MinMaxFeasibilityFunction(0, cap)` or as
  `CapacityExtensionFunction(cap)` (signed numerical types only) + the same feasibility
  function; either way its loads must be non-negative.
- **Prefix questions are refused outright.** `IntersectionFeasibilityFunction` with
  *required* values, `SizeFeasibilityFunction` with a non-zero minimum,
  `ReachableFeasibilityFunction`, and a `MinMaxFeasibilityFunction` floor (any non-zero
  minimum) under a threshold extension ask what the path has done *so far*, which a
  backward label cannot answer. Solve those models with a forward algorithm.
- **A per-node cap goes on both functions.** A threshold extension clamps its backward
  label to its own bound at each node, so build it and the feasibility function from
  one `NodeBounds` (`make_node_bounds`, or the feasibility function's `bounds()`).
  The checks refuse a clamp that differs from the feasibility function's bound.
- **A container that forbids anything must forbid each node at itself, and its memory
  must be read from the arc's endpoints.** `IntersectionFeasibilityFunction` asks what
  the label has collected *so far*, which is a predicate on a prefix; only
  `forbidden[v] = {v}` carried by `NgPathExtensionFunction` has a backward reading.
  Anything else is refused by the model checks, naming the component — including the obvious
  elementary-path spelling, a visited set built with `UnionExtensionFunction`. Use
  `presets::add_ng_path_resource` or `presets::add_elementary_resource`.

Unlike the clock, the other requirements are refusals rather than slowdowns: a model that
cannot express backward semantics cannot produce a correct answer at all.

Every labelling algorithm searches bidirectionally: in Python
`rg.solve(algorithm="simple", direction="bidirectional", params=p)`, in C++
`params.direction = SearchDirection::Bidirectional`; the class behind it is internal
(`rcspp::detail::BidirectionalLabellingAlgorithm`). An int clock beside a real cost is
`solve<strategy::Simple, LabelContainerType, RealResource, IntResource>`: the clock's
type is the last template parameter and defaults to the cost's. `SolveResult::bidirectional`,
empty from every other algorithm, reports `half_way_used`, `half_way_off_reason` and
`number_of_joined_paths`.

See `docs/advanced/algorithms.md` for the full description.

---

## C++ API — essential patterns

### Single resource

```cpp
ResourceGraph<RealResource> graph;
graph.add_resource<RealResource>(
    std::make_unique<AdditionExtensionFunction<RealResource>>(),
    std::make_unique<MinMaxFeasibilityFunction<RealResource>>(0.0, 100.0),
    std::make_unique<ValueCostFunction<RealResource>>(),
    std::make_unique<ValueDominanceFunction<RealResource>>());

graph.add_node(0, /*source=*/true);
graph.add_node(1, false, /*sink=*/true);
graph.add_arc<RealResource>({10.0}, 0, 1, /*cost=*/10.0);

auto result = graph.solve();
```

### Multiple resources

<!-- docs-check: skip -->

```cpp
ResourceGraph<RealResource, IntResource> graph;
graph.add_resource<RealResource>(…);   // index 0
graph.add_resource<IntResource>(…);    // index 1

// arc: {real_val, int_val}
graph.add_arc<RealResource, IntResource>({10.0, 3}, origin, dest, cost);
```

### Column generation

<!-- docs-check: skip -->

```cpp
// Arcs with LP rows
graph.add_arc(…, origin, dest, cost, {Row{constraint_idx, 1.0}});

// CG loop
graph.update_reduced_costs(duals, /*cost_index=*/0);
auto result = graph.solve(/*upper_bound=*/-1e-9);

// Or keep one algorithm for the pricing problem (params.release_after_solve = false): each
// solve reuses its labels, and a SolveLimitParams gives that solve its own limits
auto pricing = graph.create_algorithm<strategy::Pulling>(params);
auto next = graph.solve(pricing.get(), -1e-9, true, 0, SolveLimitParams{.timeout_s = 10.0});
```

---

## Resource function quick reference

### Extension

| Class | Resource | Effect |
|---|---|---|
| `AdditionExtensionFunction<T>` | Numerical | `+=` |
| `TimeWindowExtensionFunction<T>(tw)` | Numerical | `max(cur + travel, ready[node])` |
| `CapacityExtensionFunction<T>(cap)` | Numerical | `+=`, read backward as a *threshold*; per-node caps come as a `NodeBounds` shared with the paired feasibility function |
| `UnionExtensionFunction<T>` | Container | `∪=` the arc's value |
| `IntersectionExtensionFunction<T>` | Container | `∩=` the arc's value |
| `DifferenceExtensionFunction<T>` | Container | removes the arc's value (set difference) |
| `NgPathExtensionFunction<T>(ng)` | Set | `(memory ∪ {node left}) ∩ ng[node arrived]` — ignores the arc's value |

The last four are all containers, but they split into two **directional resource kinds**, and
pairing the wrong one with a forbidden-set feasibility is refused by the model checks:

- `NgPathExtensionFunction` reads node identities off the arc's *endpoints* and swaps them per
  direction (`DirectionalResourceKind::ArcEndpoints`), so the memory at a node excludes that node
  going both ways.  Only this can carry the ng-route condition `forbidden[v] = {v}`.
- The other three accumulate the arc's *value*, which is the same object in both directions
  (`DirectionalResourceKind::ArcValue`).  Right for genuine per-arc set data; wrong for node
  identities.

### Feasibility

| Class | Condition |
|---|---|
| `TrivialFeasibilityFunction<T>` | always true |
| `MinMaxFeasibilityFunction<T>(min, max)` | `min ≤ val ≤ max` |
| `TimeWindowFeasibilityFunction<T>(tw)` | `val ≤ due[node]` |
| `SizeFeasibilityFunction<T>(min, max)` | `min ≤ size ≤ max` |
| `IntersectionFeasibilityFunction<T>(sets)` | forbidden (default): `∩ = ∅`; required: `∩ ≠ ∅` |

The graph preprocessing (`preprocess=true`) removes, for good, an arc after which the smallest
values a path brings all fail `is_feasible_for_reduction` (defaults to `is_feasible`). That test
must be downward closed: a custom feasibility function with a minimum (or any condition a path
meets by collecting more) overrides it to leave the minimum out, as `MinMax`, `Size` and
`Intersection` (required values) do.

### Dominance

| Class | Condition |
|---|---|
| `TrivialDominanceFunction<T>` | never |
| `ValueDominanceFunction<T>` | `lhs ≤ rhs` |
| `SubsetDominanceFunction<T>` | `lhs ⊆ rhs` |
| `SupersetDominanceFunction<T>` | `lhs ⊇ rhs` |

### Cost

| Class | Returns |
|---|---|
| `TrivialCostFunction<T>` | 0 |
| `ValueCostFunction<T>` | `double(value)` |
| `PenaltyCostFunction<T>` | the penalty of a `PenalizedResource` (not additive: forward only) |
| `FiniteStateCostFunction` | a machine's penalty read both ways; the join charges what the forward state owes (`CostKind::Joined`) |
| `JoinedPenaltyCostFunction<T>` | a soft range's penalty read both ways; the join charges what the two totals owe together (`CostKind::Joined`) |

Soft and hard bounds (C++ only): `Penalty<V>` (abstract; `Penalty<V>::hard()`,
`LinearPenalty`, `PiecewiseLinearPenalty`, `QuadraticPenalty`, each by its `make`, shared as
`SharedPenalty<V>`; a convex cost of the excess),
`PenaltyBounds<V>` (the rule: per-node bounds, what each side does, `Charge::EachVisit` or
`Worst`), `add_penalized_resource` / `add_penalized_window_resource` /
`add_penalized_range_resource` (today's functions when every side is hard and the lower sides
all wait or none does; otherwise `PenaltyExtensionFunction`, forward only; the graph's cost must
include the penalties: `make_total_cost_graph`, else they throw), `MinMaxDominanceFunction` (sound with a positive
minimum; the hard path uses it under a hard minimum above 0, the hard range, which is forward
only), and `make_total_cost_graph` (cost = sum of components; `TotalCostDominanceFunction`). A
soft range reads backward (`PenaltyBounds::reads_backward`: `Charge::Worst`, one upper side, at
most one minimum, charged): each half pays its own excess, the join
(`JoinedPenaltyCostFunction`) the crossing excess and the shortfall, so its minimum must apply at
every sink and nowhere else; `JoinCheck` probes a joined cost on arc pairs into a sink.

Finite-state resources (forward only, unless given the sources; from Python, the four builders'
presets only, which return their letters as named tuples, on a total-cost graph): a
`FiniteStateMachine` (states, 0 initial;
letters moving each state with a penalty, or to `kDead`; `word`, `minimized()`), shared with
`share_finite_state_machine`; `FiniteStateResource` holds a label's state (an arc's letter);
`add_finite_state_resource(graph, machine)` registers its four functions (cost
`TrivialCostFunction` for a machine without penalties; one with penalties needs
`make_total_cost_graph`, else it throws). Builders (`finite_state_builders.hpp`):
`make_bounded_runs`, `make_period_count`, `make_period_runs`, `make_forbidden_sequence` return a
`BuiltMachine` (minimised machine + letter ids), with bounds as `CountBounds` (a `SharedPenalty<int>`
per side; a penalty whose cost per unit keeps growing needs a limit); the `add_*_resource`
shortcuts register one and return its letters. Dominance across states: `FiniteStateCorrections`
(most extra one state may pay over another, +∞ if it cannot follow it; per word length) and
`CorrectedFiniteStateDominanceFunction` (`p1 + corr <= p2`; zero corrections only through the
total cost), opted into with `FiniteStateOptions{.corrected_dominance = true, .letters_left =
...}`. Backward and bidirectional: `FiniteStateOptions{.sources = {...}}` (the graph's sources)
builds its `FiniteStateReversal` (a backward label holds what the rest still owes from each
state, infinity where it dies: for a hard machine, the set of states that may read it; join: the
forward state owes a finite amount, charged by `FiniteStateCostFunction` for a soft machine;
backward dominance: owes no more from any state) and its extension declares
`DirectionalResourceKind::Automaton`. A cost may be completed by the join: `CostKind::Joined` with
`CostFunction::join_cost(forward, backward)` (at least 0), added by the bidirectional join and to
a backward label at a source; no completion bound. See "Finite-state resources" and "A cost the
join completes" in `docs/cpp/concepts.md`.

---

## Build

```bash
# C++ only
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel

# With Python bindings
cmake -B build -DCMAKE_BUILD_TYPE=Release -DUSE_PYTHON=ON
cmake --build build --parallel

# CMake options
# USE_PYTHON=ON   — build pybind11 extension
# USE_TESTS=ON    — build GoogleTest suite (default: ON)
# USE_VRP=ON      — build VRP benchmark (needs Gurobi)
# USE_COVERAGE=ON — instrument with gcov (gcc only)
```

### FetchContent

```cmake
FetchContent_Declare(rcspp
  GIT_REPOSITORY https://github.com/lab-core/rcspp.git
  GIT_TAG main
  GIT_SUBMODULES "extern/pybind11")
FetchContent_MakeAvailable(rcspp)
target_link_libraries(my_target PRIVATE rcspp)
```

---

## Tests

```bash
# C++ tests
ctest --test-dir build -C Release --output-on-failure

# Python tests
cd tests/python && pytest -v --tb=short
```

Test files:

- `tests/cpp/test_rcspp.hpp` — labelling, algorithms, graph ops
- `tests/cpp/test_solution_pool.hpp` — SolutionPool API
- `tests/python/test_rcspp.py` — Python solver tests
- `tests/python/test_bindings_coverage.py` — binding coverage

The C++ code blocks of `docs/`, `AGENT.md` and `README.md` compile as part of the build (target
`docs-samples`, written by `scripts/extract_cpp_doc_samples.py`), and an error names the Markdown
line. A fragment states what it takes from the reader in a comment above it, such as
`<!-- docs-check: given double capacity = 10.0; -->`. The other markers, `file-scope`, `skip` and
`broken`, are explained at the top of the script.

---

## Common pitfalls

1. **Resource order must match** — the tuple in `add_arc` must have one element
   per registered resource, in registration order.

2. **`update()` / flush** — Python `ResourceGraph` buffers nodes and arcs.
   They are flushed automatically before `solve()` and read operations, including
   `number_of_nodes()` and `number_of_arcs()`.  Call `rg.update()` explicitly if you
   need the C++ graph up-to-date before a custom operation.

3. **Preprocessing** — `solve(preprocess=True)` (default) removes arcs that
   cannot appear in any optimal path.  Arcs are restored after `solve()`, so
   the graph is unchanged for subsequent calls.  Pass `preprocess=False` to
   skip this (e.g. if you call solve in a tight loop and the graph hasn't
   changed).

4. **`update_reduced_costs` does not rebuild the graph** — it only changes arc
   costs.  You do NOT need to rebuild nodes/arcs between CG iterations.

5. **`strategy::Diversification` requires `max_iterations`** — without a finite
   limit the outer loop never terminates.

6. **Label containers** — `LabelList` (default) is O(N) per dominance check.
   Use `LabelBuckets` + `BucketAlgorithmParams` for problems with many labels
   per node (e.g. > 100 non-dominated labels). `LabelList(LabelOrder::Cost)`
   (Python: `params.label_container = LabelContainer.CostOrdered`) keeps the
   labels in cost order and skips the dominance tests the costs rule out, when
   the dominance function declares `cost_order_tolerance()` or, for the default
   component-wise dominance, the order is inferred.

7. **`clone()` is not free** — it deep-copies all nodes, arcs, and the
   resource factory.  Prefer `remove_arcs` / `restore_arcs` over clone-per-node
   in B&B.

8. **Thread safety** — `ResourceGraph` is NOT thread-safe.  `SolutionPool` /
   `PricingPool` ARE thread-safe for concurrent `add` + `price` calls.

9. **No source or sink inside a path** — every algorithm returns paths that start at
   a source and end at a sink with neither in between: a search never continues past
   a sink and never extends into a source. `add_arc` refuses an arc into a source or
   out of a sink (`std::invalid_argument`; `ValueError` in Python). Model a depot a
   route passes through as separate source and sink nodes.

10. **Backward semantics are checked, not trusted** — `graph.check_model(direction)`
    runs the model checks a backward or bidirectional search needs
    (`BackwardExtensionCheck`, `JoinCheck`) without solving, and lists every problem.
    A forward-only model may fail them: a forward search reads none of it.

11. **The search direction is a parameter** — `params.direction` in C++.
    `solve(direction=...)` in Python, which raises `ValueError` for a direction the algorithm
    does not search.
    `SearchDirection::Backward` makes every labelling algorithm (Simple, A\*, Pushing, Pulling)
    search backward, and `SearchDirection::Bidirectional` both ways, each with its own order on
    both halves. A strategy is a descriptor (`rcspp::strategy`), and the library builds the
    class for each direction from its parts. A strategy asked for a direction it does not
    search throws `std::invalid_argument`, and `create_algorithm<Strategy>(params)` returns
    `std::unique_ptr<Algorithm<ResourceType, LabelContainerType>>`.
    A backward or bidirectional solve runs the model checks before any preprocessing and throws
    `ModelRefused` on a failing model, with `preprocess=false` too, and on a direct
    `Algorithm::solve`.

---

## Naming conventions

Follow these when adding a name, in C++ and in Python. CI checks what a tool can check, and fails
on a name that breaks it:

- `.clang-tidy-naming` checks the case of C++ names, and the pre-commit workflow runs it over the
  whole library. Run it locally with:

  ```bash
  clang-tidy --config-file=.clang-tidy-naming cpp/rcspp/rcspp.hpp -- -xc++ -std=c++20 -Icpp
  ```

- flake8 checks the case of Python names (`pep8-naming`), and that no name shadows a built-in
  (`flake8-builtins`).
- The `retired-names` pre-commit hook rejects the names that renames replaced, so that a rebased
  branch cannot bring them back. When you rename a public name, add the old one to its list.

Whether a name is spelled out, and says what it does, is left to review.

- **Case.** Classes, structs, enums, concepts and enum values are `CamelCase`
  (`SearchDirection::Forward`, `AlgorithmStatus::MaxSolutions`). Functions, methods, variables and
  data members are `snake_case`. Type traits follow the standard library: `snake_case`, with `_v`
  or `_t` for the value or type (`declares_directional_resource_kind_v`, `directed_container_t`). A
  trait struct in `CamelCase` keeps its words in its `_v` or `_t` (`DirectionalResourceKindOf` /
  `directional_resource_kind_of_v`, `ComponentTypeIndex` / `component_type_index_v`).
- **Members.** Non-public data members end in `_` (`back_dominance_reversed_`); public fields of a
  struct do not (`AlgorithmBaseParams::max_solutions`).
- **Constants** are `kCamelCase` (`kNoId`, `kDefaultMemoryCheckInterval`). The static members of
  traits and policies follow the standard library instead (`value`, `kind`, `records_at_take`).
  A few older constants are still in SCREAMING_CASE: the `FNV_*` constants,
  `DEFAULT_LABEL_POOL_SIZE`, and the `timer.cpp` constants.
- **Member types** follow the standard library too: `snake_case` (`value_type`, `container_type`,
  and a `SearchParts`' `schedule`, `admission` and `retention`), so that code can read them from any
  type it is given. A type alias at namespace scope is `CamelCase`.
- **Template parameters** are spelled out, and usually end in `Type` when they stand for a type
  (`ResourceType`, `LabelContainerType`, `GraphType`); a full word also does (`Container`, `Base`,
  `Compare`). Direction policies are `TargetDirection` or `LabelDirection`. Two idioms stay short:
  `T` for "any type" in a generic trait or utility (`is_numerical_resource<T>`), and `Args...` for
  forwarded arguments. A `T` with a specific meaning gets its name (`ElementType`).
- **Python local variables** may keep a mathematical name: `G` for a graph, `A` for a matrix.
- **"Form" and "Kind".** A `…Form` is a mixin base that declares a kind and implements the members
  that follow from it (`ThresholdExtensionForm`, `DirectionalExtensionForm`). A `…Kind` is the
  declared enum (`DirectionalResourceKind`, `CostKind`).
- **"back" and "backward".** `_back` marks the backward twin of an operation whose forward name is
  bare: `extend` / `extend_back`, `start` / `start_back`, `is_feasible` / `is_back_feasible`,
  `check_dominance` / `check_back_dominance`. Everything else says `backward`: types
  (`BackwardDirection`, `SearchDirection::Backward`), names paired with an explicit `forward_`
  (`forward_value` / `backward_value`), and the backward search's own state
  (`backward_`, `backward_labels`).
- **Limits and counts.** A cap is `max_…` (`max_solutions`, `max_phases`,
  `max_extended_labels_per_node`); a count is `number_of_…` (`get_number_of_extended_labels`).
- **Say what a name does.** A predicate that only answers is `should_…` or `is_…`
  (`should_remove_arc`, `should_stop`); a method that changes state says so
  (`mark_unmodified`, `remove_infeasible_arcs`). An id says what it identifies (`node_id`,
  `arc_id`, `column_id`), in Python keywords too, where a bare `id` would shadow the built-in.

## Extending the library

### Custom resource type (C++)

A resource type needs `reset()`, `get_value()`, `set_value()` and `to_string()`
(`ResourceTypeConcept`), plus whatever the functions you pair it with call: here
`ValueDominanceFunction`, which compares with `leq()`, against another resource and against a
raw value. Derive a function through `Clonable<Derived, Base>`, which supplies `clone()`.

<!-- docs-check: file-scope -->

```cpp
struct MyResource {
    double value = 0.0;
    void reset() { value = 0.0; }
    double get_value() const { return value; }
    void set_value(double v) { value = v; }
    std::string to_string() const { return std::to_string(value); }
    bool leq(const MyResource& other) const { return value <= other.value; }
    bool leq(double v) const { return value <= v; }
};

class MyExtensionFn : public Clonable<MyExtensionFn, ExtensionFunction<MyResource>> {
  public:
    void extend(const MyResource& cur, const MyResource& arc, MyResource* res) override {
        res->value = cur.value + arc.value * 2.0;  // custom rule
    }
};

// Registered like any resource; the graph also needs a real cost resource.
void add_my_resource(ResourceGraph<RealResource, MyResource>& graph) {
    graph.add_resource<MyResource>(std::make_unique<MyExtensionFn>(),
                                   std::make_unique<TrivialFeasibilityFunction<MyResource>>(),
                                   std::make_unique<TrivialCostFunction<MyResource>>(),
                                   std::make_unique<ValueDominanceFunction<MyResource>>());
}
```

### Custom algorithm (C++)

Inherit from `Algorithm<ResourceType, LabelContainerType>` and implement its hooks:
`initialize_labels`, `number_of_waiting_labels`, `main_loop`, `labels_at_end_nodes` and
`get_path_arc_ids`. Name the class in a descriptor,
`struct MyStrategy { template <typename ResourceType, typename LabelContainerType>
using algorithm = MyAlgorithm<ResourceType, LabelContainerType>; };`,
and solve it as any strategy, `graph.solve<MyStrategy>(params)`, forward only:

<!-- docs-check: file-scope -->

```cpp
template <typename ResourceType, typename LabelContainerType = LabelList<ResourceType>>
class MyAlgorithm : public Algorithm<ResourceType, LabelContainerType> {
  public:
    using Algorithm<ResourceType, LabelContainerType>::Algorithm;

  protected:
    void initialize_labels() override { /* create and queue the start labels */ }
    [[nodiscard]] size_t number_of_waiting_labels() const override { return 0; /* queued */ }
    void main_loop() override { /* custom label expansion */ }
    [[nodiscard]] std::list<Label<ResourceType>*> labels_at_end_nodes() const override {
        return {};  // the labels the solutions are read from
    }
    std::vector<size_t> get_path_arc_ids(const Label<ResourceType>& label) override {
        return {};  // the arcs of the path label holds, in order
    }
};
```

A new *labelling* search, or a new heuristic, needs no loop of its own: it is a descriptor of its
parts, as every `strategy::` but `Diversification` is (`docs/advanced/algorithms.md`, "How the
labelling algorithms are built" and "A strategy of one's own"). That section gives the two
routes: combining the library's parts (`rcspp::parts`), or writing a part of one's own against its
concept and the contract, with an example of each kind of part; `docs/advanced/custom-strategies.md`
walks through them on one graph, with the program `examples/cpp/custom_strategies/`. The kernel's
files:

```text
cpp/rcspp/algorithm/
  strategies.hpp                 rcspp::strategy: Simple, AStar, Pushing, Pulling; Greedy,
                                 BoundGuidedGreedy, Tabu, ImprovingTabu, Diversification<Inner>
  make_algorithm.hpp             make_algorithm, search_parts_t, can_search, check_strategy: from a
                                 descriptor and a direction to a class
  arc_mask.hpp                   ArcMask: arcs open, soft or hard, for Algorithm::set_arc_mask
  dominance_mask.hpp             DominanceMask: the components the relaxed rule leaves out
  proof_record.hpp               ProofLoss, ProofRecord: whether a result is a proof, and why not
  diversification_search.hpp     DiversificationSearch: an inner strategy solved under a hard mask
  tabu/tabu_list.hpp             TabuList: the tabu searches' tenures
  tabu/tabu_arcs.hpp             TabuArcs: tabu arcs kept in step with an arc mask (Tabu,
                                 Diversification)
  path_evaluator.hpp             PathEvaluator, PathEvaluation: replays a path through the model
  labelling/
    parts/                       rcspp::parts: the parts a strategy is built from, one header per
                                 kind, each with its concept
      stored_label.hpp           StoredLabel
      extension_outcome.hpp      ExtensionOutcome
      admission/                 Admission (the concept), AdmissionRule, AdmissionContext,
                                 NodeView, EmptyNodeView, DominanceAdmission, AdmitAll
      retention/                 Retention (the concept), KeepAtNodes, KeepWhileWaiting, Retain
      observer/                  Observer (the concept), NoObserver
      interleave/                Interleave (the concept), LeastWorkFirst
      schedule/                  the schedule concepts (schedule.hpp), PerNodeQuota,
                                 StoredAsideLabels, NodeQueues; FifoSchedule, BestFirstSchedule
                                 with CostKey and CostPlusBoundKey, SweepSchedule, PullSchedule,
                                 DepthFirstSchedule with ChildFilter, KeepAllChildren and
                                 TabuChildFilter; split_off_excess, a queue's cut under memory
                                 pressure
      driver/                    Driver (the concept), RunEnd; TabuEpisodes and
                                 ImprovingTabuEpisodes, the tabu searches' drivers
    context.hpp                  SearchContext, Role: what every part reads of its solve
    take_rule.hpp                TakeRule, Decision, Verdict: the checks a label goes through
                                 when it is taken
    step.hpp                     step, step_node: one unit of work
    search.hpp                   Search, SearchParts: one direction's labels, parts, bound and work
    completion_bound.hpp         CompletionBound, compute_completion_bound: the cost still to pay, by node
    half_way.hpp                 HalfWay, make_half_way
    half_way_checks.hpp          half_way_off_reason and its checks
    join.hpp                     JoinOptions, join: pairs the two halves
    labelling_algorithm.hpp      LabellingAlgorithm: one search, forward or backward
    driven.hpp                   Driven: a search run by a driver
    bidirectional_labelling_algorithm.hpp
                                 BidirectionalLabellingAlgorithm: two searches and the join
cpp/rcspp/test_support/
  optimum_problem.hpp            rcspp::test_support::optimum_problem: an exact strategy against
                                 forward Simple
tests/cpp/util/parity.hpp        the parity harness: two searches compared extension by extension,
                                 for a port (its own tests are in test_kernel_properties.cpp)
```
