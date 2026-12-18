---
title: Algorithms and preprocessing
---

# 4. Algorithms and preprocessing

Pages 2 and 3 described *what* the search does: grow labels, discard infeasible and dominated ones. This page is
about *how* to run it:

- in what **order** labels are processed, and why `rcspp` offers several algorithms;
- which algorithms and settings are **exact** (they prove optimality) and which are **heuristics** (fast, no proof);
- what a solve's **status** tells you, and how to combine both kinds in column generation;
- how **preprocessing** shrinks the graph before the search starts;
- how the **label containers** speed up dominance checks.

All numbers on this page come from running the library on the pricing graph of page 2 (time windows, capacity 11,
all duals $\pi_i = 20$). Its two negative routes are 0→1→2→0′ (−16) and 0→1→3→0′ (−15).

---

## 4.1 Two families of algorithms

![Order in which labels are processed: labeling vs dive](img/search-orders.svg)

- **Labeling algorithms** keep many labels alive at once, compare labels at the same node, and discard the dominated
  ones. When they finish, they have *proved* that nothing better exists. These are `simple`, `pushing`, `pulling` and
  `astar`.
- **Dive algorithms** follow one partial path at a time, depth first: take the cheapest extension, keep going until
  the sink or a dead end, then back up and try the next option. They reach complete routes quickly. `greedy`,
  `bound_guided_greedy` and `tabu` keep no labels per node and do no dominance; `dominance_dive`, `dominance_tabu` and
  `dominance_improving_tabu` dive in the same order, with dominance. A dive proves something only if it runs out of
  options, which on a real instance takes too long (section 4.5).

---

## 4.2 The exact labeling algorithms

All four run the loop of page 2 (extend, check feasibility, check dominance) and return the same result when run
to completion. They differ only in **which label is processed next**.

| algorithm | processing order |
|---|---|
| `simple` (default) | one global queue, first in, first out (page 2, section 2.6) |
| `pushing` | node by node, in a fixed node order: take every waiting label at the current node and **push** it along the out-arcs, then move to the next node; repeat the sweep until nothing is left |
| `pulling` | node by node, in the same order: at the current node, **pull** the waiting labels of every predecessor along the in-arcs, then move on; repeat the sweep |
| `astar` | always the label with the smallest *current cost + lower bound on the cost still to come* |

On page 2's graph, all four return exactly the same two routes (−16 and −15) with status `complete`.

### Why the order matters

The order doesn't change the final answer, but it changes **how much work** is done. A label that is extended and
later dominated was wasted effort. Good orders create the "strong" labels early, so the weak ones are dominated
before they are extended.

- **Pushing and pulling** follow the node order computed during preprocessing (section 4.6): sources first, sinks
  last, and a node before the nodes it leads to whenever possible. On an **acyclic** graph in that order, every
  label reaching a node comes from nodes that are already finished, so a single sweep settles each node. This is
  common when time only moves forward, for example in time-expanded networks. On graphs with cycles, the sweep is
  repeated until no label is waiting.
- **`astar`** needs a lower bound $h(n)$ on the cost from node $n$ to the sink. It computes one with a backward
  Bellman–Ford pass on the cost alone, ignoring all other resources. The search is still complete, so the result
  is the same for any $h$; only the order changes. The lower bound matters most when the search is cut short
  (section 4.3), because then the most promising labels are the ones kept. If the reduced costs contain a
  **negative cycle**, no finite lower bound exists: $h$ is set to 0 and `astar` simply processes the cheapest label
  first.

:::{note}
In column generation, reduced costs almost always contain negative cycles. On page 2's graph, $1 \to 2 \to 1$ costs
$-32$. Even at page 1's final duals, $1 \to 2 \to 1$ costs $(4 - 11.5) + (4 - 12.5) = -16$. So in pricing, `astar`
usually runs without its heuristic. The same applies to the shortest-path preprocessing of section 4.6.
:::

All four search **forward**, from the sources. `simple` can also search **backward**, from the sinks, or
**bidirectionally**: one search from each end, with the two halves joined in the middle. Neither `pushing` nor
`pulling` is bidirectional; they only sweep the nodes in a different order. Page 5 explains how a search from the
sink works and when it pays off.

Which exact algorithm is fastest depends on the graph, so it is worth benchmarking on representative instances;
`examples/cpp/benchmark_main.cpp` shows how.

---

## 4.3 Trading exactness for speed

Exact labeling can be slow on large instances. These parameters (all in `AlgorithmParams`) cut the work down:

| parameter | what it does | still exact? |
|---|---|---|
| `max_solutions = X` | return only the X cheapest routes | **yes**: routes are only recorded when the search ends, then cut to the X cheapest |
| … with `return_dominated_solutions = True` | record routes the moment they reach the sink, and **stop** after X of them | no: the first routes to reach the sink need not be the cheapest |
| `max_extended_labels_per_node = k` | extend at most k labels per node; the others are set aside | no |
| `max_phases = m` | after the first pass, give the set-aside labels up to m − 1 more passes. With `max_solutions = X` also set, stop after the first pass that has X routes | no, unless the last pass finishes with nothing left aside |
| `timeout_s`, `max_iterations` | stop after a time or iteration budget | no |
| `prune_by_threshold = True` | drop a partial route when its cost, plus a lower bound on the cost still to come, reaches `upper_bound` | **yes**: the same routes, fewer labels. A cost the library cannot bound is refused when the solve starts |
| `prune_by_incumbent = True` | the same test, against the best route found so far | the cheapest route is still found, but routes that cannot beat the best one so far are dropped, so fewer columns may come back. On a cost the library cannot bound, it compares the cost alone, and the answer is no longer a proof (section 4.5) |
| memory limits (`max_memory_gb`, `limit_to_available_ram`, …) | trim queues when memory runs low, stop when it runs out | no |

On the toy graph:

| settings | routes returned |
|---|---|
| `simple`, default | −16, −15 (optimal) |
| `pushing`, `max_solutions = 1` | −16 |
| `pushing`, `max_solutions = 1`, `return_dominated_solutions = True` | −15 only: it reached the sink first |
| `simple`, `max_extended_labels_per_node = 1` | **none** |
| `simple`, `max_extended_labels_per_node = 1`, `max_phases = 3` | −16, −15 |
| `simple`, `max_extended_labels_per_node = 1`, `max_phases = 3`, `max_solutions = 1` | −16 only: the first pass found no route, the second found both and kept the cheapest |
| `simple`, `prune_by_incumbent = True` | −16, −15 |

With one label per node, `simple` misses both routes. It extends labels in the order they were created, so 0→2 and
0→3 reach customers 2 and 3 before 0→1→2 and 0→1→3 do, and take the one place there. Both negative routes go
through customer 1, so both are set aside. Leaving out arc 0→2 brings back −16, and leaving out 0→3 brings back −15.

Truncating to k labels per node means different things in different algorithms. `pushing` and `pulling` keep the
**k cheapest** labels at a node, while `simple` extends the **first k** labels that reach it. With k = 1,
`pushing` and `pulling` still find both routes on the toy graph.

---

## 4.4 The dive algorithms

| algorithm | how it works |
|---|---|
| `greedy` | at every step, extend along all feasible arcs, sort the new labels by cost, continue with the cheapest; at a dead end, back up to the most recent alternative |
| `bound_guided_greedy` | `greedy`, but the new labels are sorted by their cost plus a lower bound on the cost still to come, so each step heads for the cheapest completion |
| `tabu` | repeated greedy dives, each stopping at its first route; arcs used by recently found routes become *tabu* (forbidden) for the next few dives (`tabu_tenure`), which pushes later dives towards *different* routes. If every extension is tabu, one is allowed anyway |
| `dominance_dive` | `greedy`'s order, but labels stay at the nodes and dominance discards labels, as in a labeling search |
| `dominance_tabu`, `dominance_improving_tabu` | the tabu dives, with dominance inside each dive |

On the toy graph, `greedy` with `max_solutions = 1` returns −16 after 4 steps (see the figure above). Here
that is the optimum, but only by luck. `tabu` with `max_iterations = 5` returns three distinct routes (−16, −15 and
−15 via 0→3→1→0′). That variety is useful when many columns per pricing round are wanted.

Always give a dive a stopping rule (`max_solutions`, `max_iterations` or `timeout_s`). `greedy`, `bound_guided_greedy`
and `tabu` never discard a label by dominance, so on a large graph they could spend a very long time backtracking.

The C++ library has two more heuristics that Python doesn't expose. `strategy::ImprovingTabu` dives once with no arc
tabu, then runs tabu dives, and lengthens the tabu period after dives that find nothing cheaper than the best route
so far. `strategy::Diversification` wraps another algorithm and re-solves repeatedly, temporarily leaving out the
arcs of the routes it found. It needs a finite `max_iterations`.

---

## 4.5 What a status proves

Every solve returns a `status`:

| status | meaning |
|---|---|
| `complete` | no label was left to extend: each was extended, or dropped by a rule of the search (dominance, a prune) |
| `max_solutions` | stopped once it had `max_solutions` routes, with labels still to extend |
| `truncated` | labels were left unextended for another reason: `max_iterations` reached, the last of `max_phases` passes ended with labels set aside, or a tabu search stopped its dives |
| `timeout` | `timeout_s` reached |
| `interrupted` | stopped from outside (e.g. Ctrl+C in Python) |
| `memory_limit` | memory limit reached |

A `complete` status is not enough to prove that no better route exists: the search may have dropped labels along
the way, and still have run out of labels to extend. **`result.proven` says whether the answer is a proof.** It is
true when the status is `complete` and nothing was dropped that could have led to a better route. When it is false,
`result.proof_lost_by` says why. In column generation, a pricing call that returns no negative route lets you stop
only if `result.proven` is true.

On the toy graph with duals $\pi = (12, 12.5, 0)$, the exact search finds one route, with reduced cost −0.5. With
`max_extended_labels_per_node = 1` it returns **no route**, with status `truncated` and `proven` false: labels were
set aside and never extended, so "no route" proves nothing. (In C++, `is_optimal()` on the algorithm answers the
same question as `proven`, for the last solve.)

Three cases where the status is `complete` but `proven` is false:

- **Pruning by the incumbent on a cost the library cannot bound.** `prune_by_incumbent` then compares a label's
  cost alone with the best route so far. With negative reduced costs, a partial route can still get much cheaper,
  so routes may be lost (section 4.3). `proof_lost_by` is `"incumbent_prune"`.
- **Relaxed or k-best admission** (`admission_rule`): these keep fewer labels per node than dominance would, so
  labels that could have led to the best route may be gone. `proof_lost_by` is `"relaxed_admission"`.
- **Memory pressure.** When memory runs low, every algorithm throws away some labels it has not extended yet, to
  keep going. The search then ends `complete`, because it did process every label it *kept*.
  `proof_lost_by` is `"memory_pressure"`.

A dive can prove optimality too, but only by running out of options. `greedy` with no stopping rule returns
`complete` with `proven` true on the toy graph, after trying every path. On a real instance that takes too long,
so a dive is given a budget, and a dive stopped by its budget proves nothing. A `tabu` search is a proof only when
its first dive, with no arc tabu, found no route.

### A pricing strategy for column generation

A common pattern is to use cheap heuristics while they still find improving columns, and exact pricing only to
confirm the end:

1. Price with a heuristic, such as `tabu`, `greedy`, or `simple` with a small `max_extended_labels_per_node`. Add
   whatever negative columns it finds.
2. When the heuristic finds nothing, price with an exact algorithm and default parameters.
3. Stop only when the **exact** pricing returns no negative route and `result.proven` is true.

### Why `upper_bound=-1e-9`, and not 0

Every pricing call on these pages passes `upper_bound=-1e-9`: return only the routes whose reduced cost is below
$-10^{-9}$. In theory the test is $\bar c_p < 0$, but the duals come from an LP solver, in floating point. A column
the master already uses has reduced cost exactly 0 in theory (complementary slackness, page 1, section 1.7), but
rounding can make it come out as $-10^{-12}$. With a bound of 0, pricing would return that column as improving,
the master would add it again without changing anything, and the loop would never stop. The small negative bound
absorbs the rounding.

The pricing pools use the same threshold, `DEFAULT_PRICE_THRESHOLD` in `rcspp.pricing_pool`. Its right size depends
on the scale of the costs: with costs in the millions, rounding errors are larger, and a bound relative to the
costs is safer.

Returning several routes per round (the default for labeling algorithms, which return every non-dominated route at
the sink) also cuts the number of rounds, as page 1 showed.

---

## 4.6 Preprocessing

With `solve(preprocess=True)` (the default), three things happen before the search.

### Removing arcs that can never be used

For every node, the solver works out the states a path could be in right after arriving there, by extending the
starting state along each incoming arc. Then it checks every arc: if no such state can cross it feasibly, the arc is
removed. On page 2's graph this removes two arcs:

![Feasibility preprocessing removes two arcs](img/feasibility-preprocessing.svg)

Page 2's label tree had rejected exactly these extensions (`0→2` could not continue to 1 or 3). Now they aren't even
tried.

- This check runs only when the graph has **changed** since the last solve, and removed arcs **stay removed**. That
  is fine in column generation, because it depends only on resources like time and load, never on the duals.
- It relies on the same property as dominance (page 3): a path's starting state must be its best possible state,
  and extension must keep the order.

### Removing arcs that are too expensive

When `upper_bound` is finite, the solver computes two shortest-path distances on the cost alone (Bellman–Ford, other
resources ignored): $\text{from}(u)$ from the source to every node, and $\text{to}(v)$ from every node to the sink.
An arc $u \to v$ with cost $c$ is removed for this solve if

$$
\text{from}(u) + c + \text{to}(v) \;>\; \text{upper bound} ,
$$

because even the cheapest path through that arc would be too expensive. For example, take the toy distances
**without** duals and ask for routes of length at most 24. Arc $1 \to 3$ is removed, since the cheapest route through
it costs $10 + 5 + 10 = 25 > 24$. Arc $1 \to 2$ stays ($10 + 4 + 10 = 24$).

- These arcs are **restored after the solve**, since they depend on the costs, and the costs change with the duals.
- This step is **skipped** when `upper_bound` is infinite (the default) or when the costs contain a negative cycle.
  As the note in section 4.2 explains, the second case is the usual one in column generation pricing. It is most
  useful for standalone RCSPPs with non-negative costs and a known budget.

### Ordering the nodes

The nodes are sorted: sources first, sinks last, and a node before the nodes it can reach but that cannot reach it
back. Ties are broken by distance from the source. `pushing` and `pulling` sweep the nodes in this order.

### Checking the model

A backward or bidirectional search (page 5) first runs **model checks**. They verify that every resource says how
to extend from the sink, and how to join two halves, and they refuse the model otherwise. Unlike the three steps
above, they run whatever `preprocess` says, and they never change the graph. Forward searches skip them. Page 5,
section 5.6, explains what they check.

---

## 4.7 Label containers: faster dominance checks

Every new label is compared with the labels already at its node. With the default container, `LabelList`, that is a
check against **every** stored label, which becomes the bottleneck when nodes hold hundreds of labels.

`LabelBuckets` splits the labels at each node into **buckets** along one resource, typically time, and sorts each
bucket by another resource. With lower-is-better dominance, a label with time $t$ can only be dominated by labels
with time $\le t$, and can only dominate labels with time $\ge t$. So whole buckets can be skipped without comparing
anything.

Suppose node 2 holds 300 labels spread over times 20 to 30, in buckets of width 1. A new label with time 21.5 only
needs to be checked, for "am I dominated?", against the labels in the buckets up to 22. Most of the 300 are never
looked at.

```python
from rcspp.graph import BucketAlgorithmParams

bp = BucketAlgorithmParams()
bp.bucket_width = 1             # bucket WIDTH (an integer) along the bucket resource, not a count
bp.bucket_resource_index = 1    # resource 1 (time) defines the buckets
bp.sort_resource_index = 0      # sort each bucket by resource 0 (cost)
result = rg.solve(params=bp)
```

The result is the same as with `LabelList`; only the speed changes.

---

## 4.8 In code

```python
from rcspp.graph import AlgorithmParams

result = rg.solve(algorithm="simple")              # exact: "simple", "pushing", "pulling", "astar"
                                                   # heuristics: "greedy", "bound_guided_greedy", "tabu",
                                                   # "dominance_dive", "dominance_tabu",
                                                   # "dominance_improving_tabu"
print(result.status_string())                      # "complete", "truncated", "timeout", "max_solutions", ...
if not result.proven:                              # no better route exists only if proven
    print(result.proof_lost_by)                    # why not: "truncated", "memory_pressure", ...

p = AlgorithmParams()
p.max_solutions = 10                               # exact: the 10 cheapest routes
result = rg.solve(upper_bound=-1e-9, params=p)

p = AlgorithmParams()
p.max_extended_labels_per_node = 5                 # heuristic: at most 5 labels extended per node
p.max_phases = 2
p.timeout_s = 1.0
result = rg.solve(upper_bound=-1e-9, params=p)

p = AlgorithmParams()
p.max_iterations = 50                              # tabu: 50 dives
p.tabu_tenure = 5
result = rg.solve(algorithm="tabu", upper_bound=-1e-9, params=p)

p = AlgorithmParams()
p.critical_resource_index = 1                      # bidirectional: the halves split on resource 1 (time)...
p.half_way_point = 50.0                            # ...and meet around time 50; 0 turns the split off
result = rg.solve(direction="bidirectional", upper_bound=-1e-9, params=p)

result = rg.solve(direction="backward")            # "simple" searching from the sinks

result = rg.solve(preprocess=False)                # skip preprocessing (backward and bidirectional
                                                   # solves still run their model checks)
```

In C++ the algorithm is a template parameter, for example
`graph.solve<rcspp::strategy::Pushing>(upper_bound, params)`. See [Algorithms](../advanced/algorithms.md) for more
examples.

---

## Check yourself

1. `pushing` and `simple` always return the same routes when they complete. So why offer both?
2. You set `max_solutions = 1` on `simple`. Is the returned route guaranteed to be the cheapest? What if you
   also set `return_dominated_solutions = True`?
3. Why does `astar` usually run without its heuristic in column generation pricing?
4. The feasibility preprocessing removed $2 \to 1$ permanently. Why is this safe in column generation, but the
   cost-based removal must be undone after each solve?
5. Column generation priced with `tabu` for 30 rounds, and `tabu` now finds no negative route. Can you stop?

### Answers

1. They process labels in different orders, which changes how many labels are created and extended before the
   dominated ones are discarded. The answer is the same; the running time is not.
2. Yes: without `return_dominated_solutions`, the labeling search still runs to completion and only the output is
   trimmed to the best route. With `return_dominated_solutions = True`, it stops at the first route reaching the
   sink, which need not be the cheapest: on the toy graph, `pushing` then returns −15 instead of −16.
3. The heuristic needs a finite lower bound on the remaining cost, and reduced costs usually contain negative
   cycles, so no finite bound exists. The algorithm then falls back to cheapest-label-first.
4. Whether a path can use $2 \to 1$ depends only on time windows, which never change. Whether an arc is too
   expensive depends on the reduced costs, which change with the duals every round.
5. No. `tabu` is a heuristic: finding nothing does not mean nothing exists. Run an exact algorithm with default
   parameters, and stop only if it returns no negative route and `result.proven` is true.
