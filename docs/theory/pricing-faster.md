---
title: Pricing faster
---

# 7. Pricing faster, and when the answer is a proof

Column generation spends most of its time in pricing. Page 4 listed the settings that make a pricing call
cheaper, and which of them keep it exact. This page explains when giving up exactness is safe:

- the two jobs a pricing call does, and why only one of them needs a **proof**;
- **pruning with a bound** on the cost still to come, which stays exact;
- keeping **fewer labels per node**, which does not;
- **dives with dominance**, and a pricing schedule that uses heuristics while they work and an exact call at the
  end.

The first section runs column generation on the [crew scheduling case study](case-studies/crew-scheduling.md):
6 tasks, exactly $K = 4$ crews, a first plan by hand of cost 4, and a master LP worth **2.5**. The other sections
use page 2's pricing graph at $\pi_i = 20$, whose two negative routes are 0→1→2→0′ (−16) and 0→1→3→0′ (−15).

The work a solve does is counted in **labels taken**. `max_iterations` caps the labels a labeling search takes, so
the smallest cap at which a solve still ends `complete` is the number of labels it takes.

---

## 7.1 Two jobs for pricing

A pricing call answers one of two questions, depending on when it is made:

- **While column generation iterates**, the question is "give me a column with negative reduced cost". Any such
  column will do: adding it to the master never makes the LP worse (page 1). A heuristic that finds one has done
  the job, even if a better one exists.
- **At the end**, the question is "is there *no* column with negative reduced cost?". Only a proof answers it.
  In `rcspp`, that is a call whose `result.proven` is true (page 4, section 4.5).

There is a third use, which also needs a proof. Page 1, section 1.12 bounds the LP from below before the end:

$$
z_{\text{LP}} \;\ge\; z_{\text{RMP}} + \kappa \, \bar c^{\min},
$$

where $\bar c^{\min}$ is the best reduced cost that pricing found and $\kappa$ bounds the number of columns used.
The derivation needs $\bar c^{\min}$ to be the **minimum** over all columns, so only a proven call may supply it.

### With exact pricing

In the crew problem every plan uses exactly 4 crews, so $\kappa = 4$. Priced exactly (`simple`), column generation
takes 5 iterations:

| iteration | $z_{\text{RMP}}$ | best reduced cost | bound $z_{\text{RMP}} + 4\,\bar c^{\min}$ |
|---|---|---|---|
| 0 | 4 | −2 | −4 |
| 1 | 4 | −4 | −12 |
| 2 | 4 | −6 | −20 |
| 3 | 4 | −3 | −8 |
| 4 | 2.5 | none | **2.5** |

The bound is valid at every iteration, but weak until the end, as is usual. When pricing finds nothing, it equals
$z_{\text{RMP}}$, and the LP is solved.

### Stopping on a heuristic

Now price with a dive alone (`dominance_dive`, section 7.4) capped at 3 labels per call, and stop when it finds
nothing:

| iteration | $z_{\text{RMP}}$ | best reduced cost found by the dive |
|---|---|---|
| 0 | 4 | −2 |
| 1 | 4 | −4 |
| 2 | 4 | −2 |
| 3 | 4 | none |

The dive stops with `proven` false, at $z_{\text{RMP}} = 4$. Exact pricing at the same duals finds two columns,
−4 (tasks 5, 6) and −2 (task 6): the LP is not solved, and its value is 2.5, not 4. Reading the dive's "nothing" as
$\bar c^{\min} = 0$ would also "prove" $z_{\text{LP}} \ge 4$, which is false.

The dive also took a different path from iteration 2 on: it found a column of −2 where the exact search found −6.
That is the trade a heuristic makes, and it is fine while column generation iterates. Only the stop was wrong.

### Dive first, exact to confirm

The usual schedule keeps the dive while it finds columns, and calls the exact search when it finds none:

| iteration | $z_{\text{RMP}}$ | pricing calls | best reduced cost | `proven` |
|---|---|---|---|---|
| 0 | 4 | dive | −2 | false |
| 1 | 4 | dive | −4 | false |
| 2 | 4 | dive | −2 | false |
| 3 | 4 | dive, then `simple` | −4 | true |
| 4 | 4 | dive, then `simple` | −3 | true |
| 5 | 2.5 | dive, then `simple` | none | true |

It reaches 2.5 with 3 exact calls instead of 5, at the cost of one more iteration. On an instance this small that
is no saving, but on a real one an exact call can cost far more than a capped dive, and the trade usually pays.
[Algorithms](../advanced/algorithms.md#the-heuristics-with-dominance) gives measurements on the Solomon
instances. The bound of page 1 can be read only at iterations 3 to 5, where the last call was proven.

---

## 7.2 A bound on the cost still to come

Let $b(v)$ be the cost of the cheapest path from node $v$ to a sink, on the reduced costs alone, all other resources
ignored. Every way to complete a label $L$ at $v$ into a route costs at least $b(v)$ more, so every route through
$L$ costs at least

$$
c(L) + b(v).
$$

If that is at or above the `upper_bound` of the solve, no route through $L$ can be returned, and $L$ can be dropped
before it is extended. This is `prune_by_threshold`. It is **exact**: the solve returns the same routes, and
`proven` stays true. `astar` orders its labels by the same quantity (page 4, section 4.2). The library computes
$b$ once per solve, with a Bellman–Ford pass backward from the sinks.

The test is the label-by-label version of page 4's cost-based preprocessing. That one removes arc $u \to v$ when
$\text{from}(u) + c_{uv} + \text{to}(v)$ is above the bound, where $\text{to}(v) = b(v)$ and $\text{from}(u)$ is the
cheapest cost of reaching $u$. A label at $u$ costs at least $\text{from}(u)$, so the label test is the tighter
one, but preprocessing applies it before the search starts. On the crew graph at the first iteration's duals:

| | labels taken |
|---|---|
| no preprocessing | 11 |
| no preprocessing, `prune_by_threshold` | 10 |
| preprocessing (the default) | 5 |
| preprocessing, `prune_by_threshold` | 5 |

On an instance this small, preprocessing leaves the prune nothing to do. On a large one, most labels cost much more
than the cheapest way to reach their node, and the label test drops many that the arc test keeps.

### Negative cycles

$b(v)$ is finite only if no negative cycle can be reached from $v$. On page 2's graph at $\pi_i = 20$, the cycle
1→3→1 survives the feasibility preprocessing (page 4, section 4.6) and costs $(5 - 20) + (5 - 20) = -30$. Going
round it once more always lowers the cost, so $b(1) = b(3) = -\infty$, and no label is ever dropped:
`prune_by_threshold` takes 10 labels, as the default does. The time windows forbid going round the cycle, but $b$
ignores them. This is the usual case in vehicle routing, where a customer's dual is often larger than the arcs
around it (page 4, section 4.2, note).

The crew graph has no cycle, since every connection goes forward in time (the case study's "No cycles"). There,
$b$ is always finite. Pricing graphs built on a clock that only moves forward, as in crew scheduling or timetabling,
are where this prune helps most.

The bound also needs an additive cost: when a resource could make a route cheaper than the sum of its arcs, $b$ is
not a lower bound, and the solve refuses `prune_by_threshold` with a `ValueError`.

### Against the best route so far

`prune_by_incumbent` runs the same test against the cheapest route found so far, which falls as the search goes,
instead of the fixed `upper_bound`. It prunes more, and still finds the cheapest route. But it drops the routes
that cannot beat that one, and in pricing those are columns too. At the crew problem's second iteration:

| settings | columns returned |
|---|---|
| default | −4 (tasks 4, 5), −2 (task 5), −2 (task 4) |
| `prune_by_threshold` | −4 (tasks 4, 5), −2 (task 5), −2 (task 4) |
| `prune_by_incumbent` | −4 (tasks 4, 5), −2 (task 4) |

For pricing, `prune_by_threshold` keeps every column; `prune_by_incumbent` suits a standalone RCSPP, where only the
best path matters. When the cost has no valid bound, `prune_by_incumbent` falls back to the cost alone, and the
answer is no longer a proof (page 4, section 4.5).

---

## 7.3 Keeping fewer labels

Dominance (page 3) keeps a new label unless a label at the same node is at least as good on **every** resource.
Two admission rules keep fewer, for one solve:

- **`Relaxed`** leaves the resources in `dominance_ignored_components` out of the test. More labels are then
  dominated.
- **`KBest`** keeps, after dominance, at most `max_admitted_labels_per_node` labels per node: the cheapest.

On page 2's graph:

| rule | labels taken | routes | `proven` |
|---|---|---|---|
| exact | 10 | −16, −15 | true |
| `Relaxed`, load left out | 9 | −16, −15 | false |
| `Relaxed`, time left out | 9 | −16 | false |
| `KBest`, k = 1 | 5 | −16 | false |
| `KBest`, k = 2 | 9 | −16, −15 | false |

Leaving time out loses −15 at the sink. The −16 route arrives at time 30 with load 9, and the −15 route at time 25
with load 10. With time, neither label dominates the other, and both routes are returned. Without time, −16 is
cheaper and lighter, and −15 is discarded. Leaving the load out costs nothing here: it is the resource that decides
less often. That is what `Relaxed` is meant for, a resource that rarely binds.

Look at the `proven` column. With the load left out, and with k = 2, the routes are exactly right, yet `proven` is
false, with `proof_lost_by` set to `"relaxed_admission"`. The library cannot know that the labels it discarded led
nowhere, so it does not claim it. Both rules are heuristics, whatever they return. They belong in the first stage
of a pricing schedule, as the dive does in section 7.1, never in the call that ends column generation.

---

## 7.4 Dives with dominance

A dive (page 4, section 4.4) follows the cheapest extension first, so it reaches routes early. `greedy` keeps no
labels at the nodes and does no dominance; `dominance_dive` dives in the same order, but keeps labels at the nodes
and discards dominated ones, as `simple` does. With no stopping rule, on page 2's graph:

| algorithm | labels taken | routes | `proven` |
|---|---|---|---|
| `greedy` | 15 | −16, −15, −15 (0→3→1→0′), −14 | true |
| `dominance_dive` | 10 | −16, −15 | true |

Both try everything and so prove their answer; on a real instance that takes too long, and neither would be run
without a budget. `greedy` takes more labels because nothing stops it from extending a label that another one
dominates, and it returns every route it reaches, dominated or not. Without a budget, `dominance_dive` does the work
of an exact search, in a different order. Its order is what matters under a budget: capped at 3 labels, it already
returns −16 (status `truncated`, `proven` false). This is the dive of section 7.1.

The tabu searches have the same pair: `tabu` and `dominance_tabu` (page 4, section 4.4).

---

## 7.5 In code

The schedule of section 7.1, with the bound of page 1:

```python
from rcspp.graph import AlgorithmParams

dive = AlgorithmParams()
dive.max_iterations = 3                            # labels a dive may take per call

columns = list(first_columns)
while True:
    z_rmp, duals = solve_master(columns)           # the application's LP
    rg.update_reduced_costs(duals)
    result = rg.solve(algorithm="dominance_dive", upper_bound=-1e-9, params=dive)
    if not result.solutions:
        result = rg.solve(upper_bound=-1e-9)       # the dive found nothing: ask for a proof
    if result.proven:
        best = min((s.cost for s in result.solutions), default=0.0)
        lower_bound = z_rmp + kappa * best         # page 1, section 1.12
    if not result.solutions:
        if result.proven:
            break                                  # no negative column exists: the LP is solved
        raise RuntimeError(f"pricing stopped early: {result.proof_lost_by}")
    columns += [s.path_node_ids for s in result.solutions]
```

The other settings of this page:

```python
from rcspp.graph import AdmissionRule, AlgorithmParams

p = AlgorithmParams()
p.prune_by_threshold = True                        # exact: drop labels that cannot get below upper_bound
result = rg.solve(upper_bound=-1e-9, params=p)

p = AlgorithmParams()
p.admission_rule = AdmissionRule.Relaxed           # heuristic: leave resource 2 (load) out of dominance
p.dominance_ignored_components = {2}
result = rg.solve(upper_bound=-1e-9, params=p)

p = AlgorithmParams()
p.admission_rule = AdmissionRule.KBest             # heuristic: at most 2 labels per node
p.max_admitted_labels_per_node = 2
result = rg.solve(upper_bound=-1e-9, params=p)
print(result.proven, result.proof_lost_by)         # False relaxed_admission
```

In Python, a resource is named by its position in the order the resources were registered, the cost being 0.
[Algorithms](../advanced/algorithms.md#keeping-fewer-labels-relaxed-and-k-best-admission) has the C++ forms, and
[Custom strategies](../advanced/custom-strategies.md) shows how the library's algorithms are assembled from an order,
an admission rule and the other parts this page used, and how to assemble one's own.

---

## Check yourself

1. A heuristic pricing call returns a column of reduced cost −3, but the best column has −6. Is adding the −3
   column a mistake?
2. Why may the bound of page 1, section 1.12 not use the best reduced cost found by a dive?
3. `prune_by_threshold` drops labels, yet `proven` stays true. `KBest` drops labels, and `proven` turns false.
   What is the difference?
4. On page 2's graph, `prune_by_threshold` drops no label at all. Would adding an elementarity resource (page 3)
   change that?
5. You price with `KBest`, k = 2, and it returns exactly the routes the exact search would. Can you stop column
   generation when it returns none?

### Answers

1. No. Any column with negative reduced cost may be added: the master LP cannot get worse, and column generation
   goes on. It may take more iterations than with the best column (section 7.1, iteration 2), but it stays correct.
2. The derivation needs the minimum reduced cost over **all** columns. A dive returns the best one it reached, which
   can be higher. On the crew problem, a dive that found nothing would "prove" $z_{\text{LP}} \ge 4$, while the LP
   is worth 2.5.
3. A label dropped by the threshold cannot lead to any route below `upper_bound`: the bound $c(L) + b(v)$ proves
   it. A label dropped by `KBest` was only costlier than k others at its node; a route through it may still be
   the best, so nothing proves that dropping it was safe.
4. No. $b(v)$ ignores every resource but the cost, so it still goes round the cycle 1→3→1, however the search
   itself forbids it. The cycle has to disappear from the graph, or the duals have to make it non-negative.
5. No. `proven` is false whatever it returns: an empty answer from `KBest` does not mean that no negative column
   exists. Call an exact search, and stop only if it returns nothing with `proven` true.
