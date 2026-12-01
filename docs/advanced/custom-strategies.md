---
title: Building a strategy from the kernel's parts
---

# Building a strategy from the kernel's parts

Every labelling search in rcspp, exact or heuristic, is assembled from a few parts: the order in
which labels are taken, the rule that decides which new labels are kept, where they are stored,
and, for some heuristics, a driver that runs the search several times. A **strategy** is a small
C++ struct that names these parts. This page builds strategies step by step, changing one part at
a time, and shows on one graph what each change does to the answer, to the work, and to the proof.

Each step comes from one program, `examples/cpp/custom_strategies/custom_strategies_main.cpp`.
It needs no data file: it builds its graph in code. It is built with the library (the CMake option
`USE_EXAMPLES`, on by default) and runs with no argument:

```text
cmake --build build --target rcspp-custom-strategies
build/bin/rcspp-custom-strategies
```

The rules behind these steps, and an example of every kind of part, are in the reference,
[A strategy of one's own](algorithms.md#a-strategy-of-ones-own). Strategies are C++ types, so
this page is C++ only: Python offers the library's strategies by name.

## How a search runs

![The step of a labelling search: the schedule hands out a waiting label, the take rule checks it,
the search extends it along each arc, the admission rule decides which new labels are kept, and
the retention stores them; the kept labels wait in the schedule. Phases put back the labels stored
aside; a driver runs the whole search again.](../_static/labelling-search.svg)

A **label** stands for a path from a start node, with its cost and its resource values. The search
starts with one label at each source, and then repeats one **step**:

1. The **schedule** hands out the next waiting label. Which one is the schedule's choice: this is
   where FIFO, best-first and depth-first searches differ.
2. The **take rule** checks it. A label dominated since it was queued, or one that cannot lead to a
   path cheap enough (when a prune is on), is dropped. A label at a sink is a path: it is recorded,
   and not extended. The take rule is the same for every strategy.
3. The search **extends** the label along each arc leaving its node. A new label that breaks a
   resource constraint is dropped.
4. The **admission** rule decides whether each new label is kept. The exact searches keep one only
   if no label at its node dominates it; the heuristics keep every feasible label.
5. The **retention** decides where a kept label is stored: at its node, so that later labels are
   compared with it, or nowhere, so that it only waits in the schedule.

A run ends when no label waits. Labels over the per-node quota (`max_extended_labels_per_node`) are
stored aside, and put back in a new **phase**. A **driver**, when the strategy names one, runs the
search again after each run, and may change it in between.

## The graph

The program builds a small vehicle-routing **pricing** graph: a route leaves the depot, visits
customers, and comes back. Each customer has a time window, a demand and a dual value; an arc
costs its distance minus the dual of the customer it leaves, so a path with a negative cost is a
route worth adding in a column generation. It has 14 customers and three resources, declared with
the presets: the cost, the time window and the capacity. To keep every enumeration small, an arc
only goes to a customer whose window opens later.

The program solves it with each strategy below, and prints:

```text
    strategy                best cost   paths   extended  status       proven
0   Simple                    -307.70      28        643  complete     yes
1   SimpleWrittenOut          -307.70      28        643  complete     yes
2   UniformCost               -307.70      28        919  complete     yes
3   AStarWrittenOut           -307.70      28        627  complete     yes
4   EveryPath                 -307.70    1045       2375  complete     yes
5   KCheapest (k = 5)         -307.70       5        178  max_solutions no
6   Dive (40 labels)          -119.80      19         62  truncated    no
7   DiveWithDominance (40)    -119.80      10         92  truncated    no
7   DiveWithDominance         -307.70      28        922  complete     yes
8   Tabu (10 episodes)         -92.54       5        220  truncated    no
9   WeightedAStar             -307.70      28        630  complete     yes
```

- **best cost**: the cheapest path found;
- **paths**: how many paths the solve returned;
- **extended**: how many times a label was extended along an arc, a measure of the work that does
  not depend on the machine;
- **status** and **proven**: why the search ended, and whether the result is a proof that no path
  is cheaper (`SolveResult::proven`).

## Step 1: `Simple`, written out

`strategy::Simple` names only its schedule; the other parts are the defaults. Written out, it is:

<!-- docs-check: file-scope -->

```cpp
struct SimpleWrittenOut {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::FifoSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::DominanceAdmission;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepAtNodes>;
};
```

- `schedule`: labels are taken first in, first out.
- `admission`: a new label is kept only if no label at its node dominates it (`DominanceAdmission`,
  which also reads `admission_rule`, for the `Relaxed` and `KBest` rules).
- `retention`: the labels kept stay at their nodes (`KeepAtNodes`), so that later labels are
  compared with them, and the paths are read from the sinks when the search ends.

Each member is a template on the resource type and the direction, so that a strategy can choose a
different part forward and backward. It is solved as a library strategy is:

<!-- docs-check: skip -->

```cpp
auto algorithm = graph.create_algorithm<SimpleWrittenOut>(params);
const rcspp::SolveResult result = graph.solve(algorithm.get());
```

The output is `Simple`'s, line for line: the same 28 paths, the same 643 extensions.

## Step 2: another order, the schedule

Change one part, the schedule: take the cheapest label first (a uniform-cost search).

<!-- docs-check: file-scope -->

```cpp
struct UniformCost {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::BestFirstSchedule<ResourceType, rcspp::parts::CostKey>;
};
```

The answer does not change: with dominance and no budget, every order finds every path dominance
keeps, so the result is still a proof. The work does: 919 extensions instead of 643. The order
decides how many labels are extended before a label that dominates them arrives at their node.
Under a time limit, a different order also stops at different paths.

## Step 3: the key, A\*

A best-first schedule orders labels by a **key**. `CostKey` is the label's cost; `CostPlusBoundKey`
adds the **completion bound**, a lower bound on the cost still needed to reach a sink, computed
once per solve. That is A\*:

<!-- docs-check: file-scope -->

```cpp
struct AStarWrittenOut {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::BestFirstSchedule<ResourceType, rcspp::parts::CostPlusBoundKey>;
};
```

The bound steers the search toward the sink: 627 extensions, the fewest of the exact searches
here. It is `strategy::AStar`.

## Step 4: no dominance, every path

Now keep Simple's order, and change the two parts that decide what is kept: `AdmitAll` keeps every
feasible label, and `KeepWhileWaiting` stores none at the nodes (a path is recorded when its sink
label is taken, and a label is released once extended).

<!-- docs-check: file-scope -->

```cpp
struct EveryPath {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::FifoSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        static constexpr bool bidirectional = false;
};
```

With no dominance, the search tries every feasible path: 1045 of them, for 2375 extensions. It is
still a proof, since it keeps every label dominance would keep, and more. With nothing stored at
the nodes, a bidirectional search would have nothing to join, so the strategy refuses that
direction (`bidirectional = false`); asked for it, `create_algorithm` throws.

On a larger graph the number of paths explodes: this combination is useful on small graphs, or
with a budget.

## Step 5: the k cheapest paths

Combine the two previous steps: no dominance, and A\*'s order. With a consistent completion bound,
the sink labels are then taken in order of their cost, so the first k recorded are the k cheapest
paths. With `max_solutions = 5`, the search stops at the fifth:

<!-- docs-check: file-scope -->

```cpp
struct KCheapest {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::BestFirstSchedule<ResourceType, rcspp::parts::CostPlusBoundKey>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        static constexpr bool bidirectional = false;
};
```

Five paths for 178 extensions, the cheapest of them the optimum. The status is `max_solutions`:
the search stopped early, so the result is not a proof that no other path is cheaper than the
fifth, although the first is the optimum. The claim needs a finite completion bound (no
negative-cost cycle once the resource constraints are dropped) and an additive cost.

## Step 6: a dive

Change the schedule again, to depth first: once a label is extended, its children are taken
before any older label, cheapest child first. With `AdmitAll` and `KeepWhileWaiting` this is a
greedy dive, `strategy::Greedy`:

<!-- docs-check: file-scope -->

```cpp
struct Dive {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::DepthFirstSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        static constexpr bool bidirectional = false;
};
```

A dive is meant for a **budget**: `max_iterations` counts the labels taken. With 40, it returns 19
paths, the best at −119.80, far from the optimum, and the status is `truncated`. With no budget it
would try every path, as step 4 does, only in another order.

## Step 7: a dive with dominance

Keep the dive's order, and go back to the exact searches' admission and retention, the defaults:

<!-- docs-check: file-scope -->

```cpp
struct DiveWithDominance {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::DepthFirstSchedule<ResourceType>;
};
```

Under the same budget it finds the same best path, and returns fewer paths (10): dominance dropped
the others. With no budget it is exact: it finds the optimum, with 922 extensions, and the result
is a proof. It is `strategy::DominanceDive`, the dive that reads `admission_rule`: with `KBest` it
keeps at most k labels at each node.

## Step 8: several runs, a driver

A **driver** runs the search several times in one solve. `TabuEpisodes` makes each run stop at its
first path, and then makes the arcs of that path **tabu** (forbidden) for the next few runs, so
that the next dives look elsewhere. The schedule's child filter, `TabuChildFilter`, is what skips
the children reached along a tabu arc, so the driver needs it:

<!-- docs-check: file-scope -->

```cpp
struct TabuWrittenOut {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::DepthFirstSchedule<ResourceType, rcspp::parts::CostKey,
                                                          rcspp::parts::TabuChildFilter>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        using driver = rcspp::parts::TabuEpisodes;
};
```

This is `strategy::Tabu`. Each run is an **episode**, and `max_iterations` now counts episodes:
with 10, it returns 5 distinct paths. Each episode stops at its first path, so on this graph it
does worse than the dive of step 6; a tabu search pays off when diversity matters more than the
best single path. A strategy with a driver never searches bidirectionally, and a driver that
changes the search marks the result as not a proof.

## Step 9: a part of one's own, a key

When no library part does what you need, write that part. A key is the simplest: a function of the
label and the search's context, lowest first, that says whether it reads the completion bound.
This one weights the bound twice, as weighted A\* does:

<!-- docs-check: file-scope -->

```cpp
struct CostPlusTwiceBound {
        static constexpr bool reads_completion_bound = true;
        static constexpr double kBoundWeight = 2.0;

        template <typename ResourceType>
        double operator()(const rcspp::Label<ResourceType>& label,
                          const rcspp::parts::SearchContext<ResourceType>& context) const {
            return label.get_cost() + (kBoundWeight * context.completion_bound->order_term(label));
        }
};

struct WeightedAStar {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::BestFirstSchedule<ResourceType, CostPlusTwiceBound>;
};
```

- `reads_completion_bound = true` tells the search to compute the bound; a key that does not read
  it says `false`, and the search skips the computation.
- `order_term(label)` is the bound for the label's node, or 0 where the bound is −∞.
- The key only orders the labels. Nothing the search proves depends on it, so the search stays
  exact even though twice the bound is no longer a lower bound: the same optimum, 630 extensions.

## What to read next

- [A strategy of one's own](algorithms.md#a-strategy-of-ones-own): the reference. What each part
  reads and needs from the others, the contract a part of one's own must keep, an example of every
  kind of part (an admission rule, a child filter, a schedule, a driver, an observer), and how to
  test a strategy.
- [Every strategy as an assembly](algorithms.md#every-strategy-as-an-assembly): the library's
  strategies, part by part.
- The glossary at the top of `cpp/rcspp/algorithm/strategies.hpp`: the words the kernel's comments
  use.
