---
title: Python Quick Start
---

# Python Quick Start

## Installation

```bash
pip install rcspp
```

## Minimal example

```python
from rcspp.graph import ResourceGraph
from rcspp.resource import (
    AdditionExtensionFunction,
    MinMaxFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

rg = ResourceGraph()

# One real resource: distance, must stay ≤ 50
rg.add_real_resource(
    AdditionExtensionFunction(),
    MinMaxFeasibilityFunction(0.0, 50.0),
    ValueCostFunction(),
    ValueDominanceFunction(),
)

rg.add_node(0, source=True)
rg.add_node(1)
rg.add_node(2)
rg.add_node(3, sink=True)

# add_arc(resource_consumption_tuple, origin, dest, cost)
rg.add_arc((10.0,), 0, 1, cost=10.0)
rg.add_arc((15.0,), 1, 3, cost=15.0)
rg.add_arc((20.0,), 0, 2, cost=20.0)
rg.add_arc((10.0,), 2, 3, cost=10.0)

result = rg.solve()
print(result.solutions[0].cost)           # 25.0
print(result.solutions[0].path_node_ids)  # [0, 1, 3]
print(result.status_string())             # "complete"
```

---

## Two resources — time windows + capacity

```python
from rcspp.graph import ResourceGraph
from rcspp.resource import (
    TimeWindowExtensionFunction, TimeWindowFeasibilityFunction, ValueDominanceFunction,
    AdditionExtensionFunction, MinMaxFeasibilityFunction,
    ValueCostFunction, TrivialCostFunction,
)

# time windows: {node_id: (ready_time, due_time)}
tw = {0: (0.0, 0.0), 1: (5.0, 20.0), 2: (0.0, 100.0)}

rg = ResourceGraph()

# Resource 0: time (objective = total time)
rg.add_real_resource(
    TimeWindowExtensionFunction(tw),
    TimeWindowFeasibilityFunction(tw),
    ValueCostFunction(),
    ValueDominanceFunction(),
)

# Resource 1: demand / capacity ≤ 10
rg.add_int_resource(
    AdditionExtensionFunction(),
    MinMaxFeasibilityFunction(0, 10),
    TrivialCostFunction(),
    ValueDominanceFunction(),
)

rg.add_node(0, source=True)
rg.add_node(1)
rg.add_node(2, sink=True)

# arc: (time, demand)
rg.add_arc((5.0, 3), 0, 1, cost=5.0)
rg.add_arc((8.0, 4), 1, 2, cost=8.0)

result = rg.solve()
```

---

## From a NetworkX graph

```python
import networkx as nx
from rcspp.graph import ResourceGraph
from rcspp.resource import AdditionExtensionFunction, TrivialFeasibilityFunction, \
    ValueCostFunction, ValueDominanceFunction

G = nx.DiGraph()
G.add_node(0, source=True)
G.add_node(1)
G.add_node(2, sink=True)
G.add_edge(0, 1, cost=3.0, resource=(3.0,))
G.add_edge(1, 2, cost=5.0, resource=(5.0,))

rg = ResourceGraph()
rg.add_real_resource(  # resources first: the arcs' tuples follow their order
    AdditionExtensionFunction(),
    TrivialFeasibilityFunction(),
    ValueCostFunction(),
    ValueDominanceFunction(),
)
rg.from_networkx(G)
result = rg.solve()
```

---

## Multiple solutions (diversification)

```python
from rcspp.graph import AlgorithmParams, Algorithm

params = AlgorithmParams()
params.max_solutions = 10
params.max_iterations = 100
params.seed = 42

result = rg.solve(algorithm="greedy", params=params)
for sol in result.solutions:
    print(sol.cost, sol.path_node_ids)
```

---

## Column generation loop

```python
import math

rg = ResourceGraph()
# … build graph, add rows to arcs …
# rg.add_arc((10.0,), 0, 1, cost=10.0, rows=[(constraint_idx, coefficient)])

duals = [0.0] * n_constraints

while True:
    rg.update_reduced_costs(duals, cost_index=0)
    result = rg.solve(upper_bound=-1e-9)

    if not result.solutions:
        break  # no negative reduced-cost column

    for sol in result.solutions:
        master.add_column(sol.column)

    duals = master.get_duals()
```

---

## Set-based resource

```python
from rcspp.graph import ResourceGraph
from rcspp.resource import (
    AdditionExtensionFunction, TrivialFeasibilityFunction,
    ValueCostFunction, ValueDominanceFunction,
    UnionExtensionFunction, SizeFeasibilityFunction,
    TrivialCostFunction, SubsetDominanceFunction,
)

rg = ResourceGraph()

# The first resource must be a real cost resource — every model starts here.
rg.add_real_resource(
    AdditionExtensionFunction(),
    TrivialFeasibilityFunction(),
    ValueCostFunction(),
    ValueDominanceFunction(),
)

# Track visited nodes (set); no two paths that visit the same node dominate
rg.add_int_set_resource(
    UnionExtensionFunction(),            # each arc carries the set it adds
    SizeFeasibilityFunction(0, 10),      # path length ≤ 10 nodes
    TrivialCostFunction(),
    SubsetDominanceFunction(),        # L1 dominates L2 if visited(L1) ⊆ visited(L2)
)

# Arcs now carry one value per resource, in registration order:
#   rg.add_arc((cost, {node_ids_added}), origin, dest, cost=...)
```

:::{admonition} ng-paths and elementary paths
:class: note

A visited set built from the arcs' values, as above, cannot be searched backward. For an
ng-path or an elementary-path memory, use the presets, which read the memory from the arcs'
endpoints and work in every direction:

```python
from rcspp import presets

presets.add_cost_resource(rg)
presets.add_ng_path_resource(rg, "bitset", {1: {1, 2}, 2: {1, 2}, 3: {3}})
# or: presets.add_elementary_resource(rg, "bitset", [0, 1, 2, 3])

# The memory ignores each arc's value for it: pass an empty set.
#   rg.add_arc((cost, set()), origin, dest, cost=...)
```

See [Algorithms](../advanced/algorithms.md) for what the ng-path memory requires.
:::

---

## Soft constraints

A window or a range may be **soft**: a violation costs a penalty instead of making the path
infeasible. Give the side a penalty from `rcspp.penalty`; leave it `None`, the default, for a hard
side. Switching between hard and soft changes that argument only:

```python
from rcspp import presets
from rcspp.graph import ResourceGraph
from rcspp.penalty import LinearPenalty, PiecewiseLinearPenalty

rg = ResourceGraph()
presets.add_cost_resource(rg)

# Arriving late costs 10 per unit (soft); arriving early waits, as in a hard window.
presets.add_window_resource(rg, "real", {0: (0, 0), 1: (5, 20), 2: (0, 100)},
                            late=LinearPenalty(10.0))

# A load of 6 to 10 at the sink: 3 per unit short of 6; above 10, 1 per unit for 2 units,
# then 5 per unit.
presets.add_range_resource(rg, "int", 10, minimum=6, min_at=[2],
                           below=LinearPenalty(3.0),
                           above=PiecewiseLinearPenalty([(1.0, 2), (5.0, None)]))

rg.add_node(0, source=True)
rg.add_node(1)
rg.add_node(2, sink=True)

# arc: (cost, travel time, load)
rg.add_arc((5.0, 25.0, 3), 0, 1, cost=5.0)    # arrives at 25 at node 1: 5 late
rg.add_arc((8.0, 8.0, 4), 1, 2, cost=8.0)
rg.add_arc((30.0, 10.0, 2), 0, 2, cost=30.0)  # a load of 2: 4 short

result = rg.solve()
# The direct arc: 30 + 3 * 4 = 42; through node 1: 13 + 10 * 5 = 63.
assert result.solutions[0].cost == 42.0
```

A solution's cost includes the penalties its path pays: a model with a soft side is solved on a
**total-cost** graph, whose cost is the sum of every resource's. `ResourceGraph` picks it by
itself; a model with hard sides only keeps the usual graph.

The penalties are `LinearPenalty(slope, up_to=None)`, `PiecewiseLinearPenalty([(slope, up_to),
...])` and `QuadraticPenalty(a, b=0.0, up_to=None)`; `up_to` is the largest violation allowed,
beyond which the path is infeasible. A penalty must be convex (its slopes never decrease): any
other raises `ValueError`. On an `"int"` resource, `PiecewiseLinearPenalty.from_function(f,
up_to)` samples a convex function of your own at every unit.

A soft window is **forward only**. A soft range solves in every direction when its minimum
applies at every sink and no shortfall is refused (`below` has no limit, or one of at least the
minimum); otherwise it is forward only. A backward or bidirectional solve of a forward-only
model raises `RuntimeError` (see `ResourceGraph.check_model`).

### Rules on sequences

Four presets register a rule on the **sequence** of a path's arcs, hard or soft: bounded runs
(at most 5 days in a row), a count of periods (at most 2 weekends worked of 4), runs of periods
(at most 2 weekends worked in a row) and a forbidden sequence (no early shift right after a
night). Each returns its **letters**; give each arc one of them as its value for the rule:

```python
from rcspp import presets
from rcspp.graph import ResourceGraph
from rcspp.penalty import LinearPenalty

rg = ResourceGraph()
presets.add_cost_resource(rg)

# At most 2 working days in a row; each day beyond costs 2.
letters = presets.add_bounded_runs_resource(rg, 2, above=LinearPenalty(2.0))

for day in range(4):
    rg.add_node(day, source=(day == 0), sink=(day == 3))

# Each day: work (cost 1, the run grows) or rest (cost 4, the run ends).
for day in range(3):
    rg.add_arc((1.0, letters.count), day, day + 1, cost=1.0)
    rg.add_arc((4.0, letters.reset), day, day + 1, cost=4.0)

result = rg.solve()
# Working all three days: 3 + 2 for the third day in a row; resting one day costs 6.
assert result.solutions[0].cost == 5.0
```

With `above=None` (hard), the best path rests one day, for 6. The letters are a named tuple
(`RunLetters(count, reset, keep)`; `PeriodLetters(work, close, end, keep)`;
`SequenceLetters(symbols, keep)`); letters that act alike are one, so two may be equal. A rule
always makes a total-cost graph, even when hard.

A rule is **forward only** unless it is given the graph's sources (`sources=[0]`): it then also
solves backward and bidirectionally. `corrected_dominance=True` compares labels in different
states of the rule, which may keep fewer labels.
