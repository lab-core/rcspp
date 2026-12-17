---
title: Algorithms
---

# Algorithms

This page has three parts. First, each algorithm and what it returns (`Simple` to
`Diversification`, and whether a result is a proof). Then the options every labelling search
shares (arc masks, threshold pruning, admission rules, search directions, model checks, bucket
containers). Last, how the algorithms are built from parts, and how to write one of your own.

## Choosing an algorithm

| Algorithm | Optimal | Speed | When to use |
|---|---|---|---|
| `Simple` | ✓ | medium | Default; correct answer needed |
| `Pushing` | ✓ | medium–fast | Dense graphs; pushing dominance forward |
| `Pulling` | ✓ | medium–fast | Dense graphs; pulling dominance from in-arcs |
| `Simple`, `AStar`, `Pushing` or `Pulling` with `direction="bidirectional"` | ✓ | fast–slow | Long routes with a tight, monotone clock |
| `AStar` | ✓ | fast–slow | Good heuristic available |
| `Greedy` | ✗ | fast | Quick feasible solution; large graphs |
| `BoundGuidedGreedy` | ✗ | fast | Greedy guided by a lower bound on the cost still to pay; with `prune_by_threshold` and a tight `upper_bound` |
| `Tabu` | ✗ | medium | Metaheuristic diversity |
| `ImprovingTabu` (C++) | ✗ | medium | Tabu that counts the episodes that do not improve |
| `DominanceDive` | ✓ with no budget | fast–medium | Greedy's order with dominance: early paths under a budget; the dive that reads `admission_rule` |
| `DominanceTabu`, `DominanceImprovingTabu` | ✗ | medium | Tabu and ImprovingTabu with dominance within each episode: more columns per episode |
| `Diversification` (C++) | ✗ | configurable | Generate a diverse pool of solutions |

✗: no guarantee within a budget (`max_iterations`). With no budget, a heuristic tries every path,
and so finds the optimum, at a cost that grows with the number of paths.

## What every algorithm returns

A path starts at a **source** and ends at a **sink**, with **neither a source nor a sink strictly
inside it**. The graph refuses an arc that no path could use: `add_arc` throws
`std::invalid_argument` for an arc into a source or out of a sink (in Python, a `ValueError` when the
buffered arcs are sent to the graph). The algorithms keep the rule as well: none continues past a
sink it reaches, and none extends a path into a source. A walk that returns to the depot and leaves
again is two routes; priced as one column, with the vehicle-count row counted once, a
set-partitioning master would buy it and be wrong.

:::{admonition} Changed
:class: note

The rule used to hold only in part. Every algorithm could pass through a *source*, and `pulling`
and `greedy` -- with the tabu and diversification searches built on the same dive -- could also
continue past a sink. With sources `0` and `1`, sink `2`, and arcs `0 → 1` (−5), `1 → 2` (−1),
`0 → 2` (0), the optimum was −6 through `0 1 2`. That graph is now refused when it is built, at
`0 → 1`; without that arc the optimum is −1 through `1 2`. A route that genuinely continues through
a depot is two routes: give the depot separate source and sink copies, which is what the VRP example
does.
:::

## Is the result a proof? `status` and `proven`

`status` says why a search stopped; `complete` means it ran out of labels to extend. A search can
finish and still not have proved anything:

- **Memory pressure.** Every algorithm prunes its label queues when RSS crosses
  `memory_pressure_fraction ×` the effective limit, and tightens the per-node extension quota
  along with it. The trim stores aside, for the next phase, the labels it takes off the queues (a
  side of a bidirectional search abandons them). A later trim releases what an earlier one stored
  aside, so those labels are never extended. `status` can then still read `complete`, because the
  label sets really were exhausted *of what survived the trims*. `memory_pressure_triggered`
  reports it.
- **An arc mask** that is not all open (C++, "Leaving arcs out of a solve" below; a soft-only mask
  too): the search was exhaustive on the graph without the masked arcs, not on the graph.
- **An admission rule that is not exact**: `Relaxed` or `KBest` ("Keeping fewer labels" below),
  or a strategy of one's own whose `is_exact` answers `false`.
- **A heuristic driver**: the tabu searches make the arcs of each path tabu between episodes. A
  solve that did so is not a proof. A tabu solve is a proof only when its first episode, with no
  arc tabu, found no path.
- **The incumbent prune with no valid completion bound** (`prune_by_incumbent`): on a cost that is
  not additive, or one where an arc adds less than its share of the cost (a floor, a ceiling or a
  maximum in a priced extension, which the solve finds at the start by running the extension on
  the model's arcs), it compares a label's cost alone, which may drop the cheapest path.

`result.proven` combines them: it is true when `status` is `complete` and none of these happened,
so that no path better than those returned exists. When none is returned, no path exists below
the upper bound (none at all, with no upper bound).
`result.proof_lost_by` says why not: the status's name when the search did not finish
(`"truncated"`, `"timeout"`, ...), otherwise the first loss: `"memory_pressure"`,
`"arcs_masked"`, `"relaxed_admission"`, `"heuristic_driver"` or `"incumbent_prune"`. A quota that
cut nothing leaves the proof intact.

```python
result = rg.solve(params=p)
if not result.proven:
    print("not a proof:", result.proof_lost_by)
```

Code that treats `complete` as proof of optimality — a column-generation loop deciding it has
converged, say — should read `proven` instead. `could_be_non_optimal()` will not tell you: it
reads the *parameters*, and memory pressure is a property of the run. In C++,
`Algorithm::is_optimal()` answers `proven` for the last solve.

## `Simple` (default)

Labels are taken first in, first out (`parts::FifoSchedule`). Each label taken is extended along
every arc of its direction. A new label is kept at its node unless a label there dominates it, and
it evicts the labels it dominates. A label dominated while it waits is dropped when it is taken.
This is a label-correcting search: a label extended may still be dominated later. It searches
forward, backward and bidirectionally.

```python
result = rg.solve()                        # algorithm="simple" by default
result = rg.solve(algorithm="simple")
```

## `Pulling`

Like `Pushing`, node by node in sweep order (ascending positions forward, descending backward).
But each visit *pulls* into the node the labels of its predecessors (forward) or successors
(backward), instead of each label being *pushed* along its out-arcs. It searches forward, backward
and bidirectionally; bidirectionally, a label past the half-way point is stored but never pulled
from.

(bidirectional)=

## Bidirectional search (`direction="bidirectional"`)

Searches forward from the sources and backward from the sinks, stopping each
direction half-way along one designated resource, and joins the surviving halves
at the node where that resource crosses the middle.  Because dominance is
checked within each half rather than over whole paths, the number of labels grows
with half the path length instead of all of it.

```python
from rcspp.graph import AlgorithmParams

p = AlgorithmParams()
p.critical_resource_index = 1     # slot 1 is the clock (time), not the cost
p.half_way_point          = 500.0 # H; the resource range is taken as [0, 2H]

result = rg.solve(direction="bidirectional", params=p)
```

`half_way_point` has no useful default: **0 turns the bound off**, it does not derive one.  The
algorithm has no way to read a feasibility function's upper bound, so `H` is the only number it
has to go on — it takes the range to be `[0, 2H]` rather than the other way round.  With the bound
off both searches run to completion and the join considers every pair, which is correct but
*slower* than a forward solve rather than faster, since it is a forward search plus a backward
search plus a join.  That is the supported way to ask for an unbounded run, and
`result.bidirectional.half_way_used` tells you which of the two you got.  A solve that wants
the speed-up sets `H` explicitly, to roughly half the clock's range.

Because the default gets you the slow case without asking for it, a solve that runs with the
bound off — for this reason or any of those in the next section — logs a warning saying why.  It
does so once per reason per process, since the Python bindings build a new algorithm for every
solve and a pricing loop would otherwise repeat it on every iteration; later solves log the same
sentence at debug level.  `result.bidirectional.half_way_off_reason` holds it for every solve,
empty when the bound was in force.

### The critical resource

One resource acts as the **clock** that says where "half-way" is.  It must be:

- **monotone** — never decreasing along an arc, so its value crosses `H` exactly
  once along any path;
- **bounded**, with a known finite range;
- **a threshold backwards** — read backward, it must carry a *ceiling* on the
  forward scale (the latest arrival still admissible here), not the consumption
  from here to the sink.  `TimeWindowExtensionFunction` and
  `CapacityExtensionFunction` are thresholds; `AdditionExtensionFunction` is not.
- **inside the dominance order, increasing** — the resource's `DominanceFunction` must say that a
  smaller value dominates a larger one. `ValueDominanceFunction` does; `TrivialDominanceFunction`
  does not. Without it a dominating label can sit *above* the half-way point while the label it
  evicted sat below, and the path through the evicted label is lost.

Cost is never a valid clock: reduced costs go negative during column generation,
which breaks monotonicity.

**The answer matches a forward search exactly only when the clock's arithmetic is exact**: an
integer clock, or real values whose sums never round.  The backward search subtracts an arc's
time from a deadline, and in floating point `b - a` is not always the inverse of `t + a`.  So a
path that reaches a deadline exactly can be lost: arcs of 0.1, 0.1 and 3.9 against a deadline of
`0.2 + 3.9` returned nothing where `simple` finds the path.  With preprocessing off, a path that
misses a deadline by one rounding can also be accepted: 0.1 + 0.2 against 0.3.  If paths land on
their deadlines, as they do with one-decimal times and integer service times, scale the times to
integers.

If the chosen resource fails any of these, **the half-way point is switched off**
and a `LOG_DEBUG` line says why.  The solve stays correct — both directions simply
run to completion and every pair is considered — it is only slower.  A *wrong*
bound would be far worse: it can discard a valid path in both directions and then
report `complete`.

`critical_resource_index` is an index within the **cost resource type's** slot, so
the clock must share that type (a real-valued time alongside a real-valued cost is
the usual case).  A model whose clock is an `int` resource while its cost is
`real` needs the C++ API, where the clock's type is the last template parameter of `solve` and
`create_algorithm`, after the cost's, and defaults to it:

```cpp
using Resources = rcspp::ResourceTypeComposition<rcspp::RealResource, rcspp::IntResource>;
using Labels = rcspp::LabelList<Resources>;
rcspp::AlgorithmParams<Labels> params;
params.direction = rcspp::SearchDirection::Bidirectional;
params.critical_resource_index = 0;  // the first int component
params.half_way_point = 500;
// cost type RealResource, clock type IntResource
auto result = graph.solve<rcspp::strategy::Simple, Labels, rcspp::RealResource,
                          rcspp::IntResource>(std::move(params));
```

### What the model must declare

Every resource in the model must declare how it behaves backwards, and how two halves join.  A
bidirectional solve runs the model checks first, `BackwardExtensionCheck` and `JoinCheck`, and
refuses a model that fails them **before the first label is created**, with a `ModelRefused` that
lists every problem:

```text
a bidirectional search cannot run on this model:
  - component 1: arc 1 -> 2 consumes -3.000000, but its backward reading assumes no arc
    lowers the value: a backward label carries only a ceiling, so a path dipping below the
    floor would be accepted; loads must be non-negative
```

[Model checks](#model-checks) lists the twenty-two complaints, what each means and what to do, and
`ResourceGraph::check_model(SearchDirection::Bidirectional)` runs the checks without solving.

A **capacity written as an addition**, `AdditionExtensionFunction` with
`MinMaxFeasibilityFunction(0, capacity)`, is not one of them: `MinMaxFeasibilityFunction` picks its
join test from the extension it is paired with.  Under an addition a backward label starts at
the empty suffix and counts its load *up* from zero, and the join tests
`prefix + suffix <= capacity`.  That is exact while loads are non-negative, which the checks
verify.  `CapacityExtensionFunction` is the other way to write it, and the one that can also be the
half-way clock:

```python
from rcspp.resource import CapacityExtensionFunction, MinMaxFeasibilityFunction

rg.add_real_resource(
    CapacityExtensionFunction(capacity),         # additive forward, threshold backward
    MinMaxFeasibilityFunction(0.0, capacity),  # the same capacity
    TrivialCostFunction(),
    ValueDominanceFunction(),
)
```

`CapacityExtensionFunction` is available for the signed numerical types (`"real"`
and `"int"`) only — extending backwards subtracts, and on an unsigned type that
wraps to a huge positive value that reads as a very loose bound.

One pairing needs no refusal: a time window's extension with a feasibility function whose floor is
lower, such as `MinMaxFeasibilityFunction(0, cap)`.  A threshold extension marks a backward
deadline below the node's opening time as unmeetable itself, whatever the feasibility function
tests.

Two things the join does *not* take from a component's declarations, so there is nothing to get
wrong.  Its join test compares values, never the dominance function: a relaxed dominance on a
time window — ignoring time in dominance is a common heuristic pricing choice — costs optimality,
as it does forward, and never lets an arrival past the deadline join.  And a threshold extension
clamps its backward label to each node's upper bound **as its own bounds state it**, so those must
be the feasibility function's.  Give both functions one `NodeBounds`, as the presets do:

<!-- docs-check: given double capacity = 10.0;
     std::map<size_t, std::pair<double, double>> per_node_caps; -->

```cpp
auto caps = rcspp::make_node_bounds(0.0, capacity, per_node_caps);  // {node: {0, cap}}
graph.add_resource<RealResource>(
    std::make_unique<CapacityExtensionFunction<RealResource>>(caps),
    std::make_unique<MinMaxFeasibilityFunction<RealResource>>(caps),
    std::make_unique<TrivialCostFunction<RealResource>>(),
    std::make_unique<ValueDominanceFunction<RealResource>>());
```

`TimeWindowExtensionFunction` and `TimeWindowFeasibilityFunction` take a `NodeBounds` of windows
the same way, and every feasibility function that has one returns it from `bounds()`.  The
checks refuse a clamp that differs from the node's bound, in either direction.

#### C++ callers can ask for one of these at compile time

One of the checks can be answered from the *types* alone, and C++ exposes it as a trait,
`rcspp::declares_directional_resource_kind_v<ExtensionFunctionType>` (in
`rcspp/resource/functions/extension/extension_function.hpp`): the extension function declares a
`DirectionalResourceKind` other than `Unspecified`.

Every preset asserts it on its own extension, so a preset whose extension has no backward
reading does not compile.  It says nothing about the feasibility function paired with it: that
depends on the function's settings, which the model checks test before the solve.  For an
extension of your own, assert it yourself:

<!-- docs-check: given using MyExtension = AdditionExtensionFunction<RealResource>; -->

```cpp
static_assert(rcspp::declares_directional_resource_kind_v<MyExtension>);
```

`add_resource` itself does **not** assert it, on purpose.  A model that is never solved
bidirectionally owes the check nothing — a custom extension function with no declared kind
and an unsigned time window are both valid forward-only models — so a hard error there would
reject correct code.

So the trait is an **early warning on a subset**, not a replacement: every backward or
bidirectional solve runs the model checks first, from C++ and from Python alike, with the same
messages and component numbering.

The full inventory — all six checks, which fires where, and why no one of them subsumes
another — is in `cpp/rcspp/resource/functions/directional_resource_kind.hpp`.

### One rule the join imposes, and what it requires of a container resource

A container resource can declare that two halves may only be joined when their remembered sets are
**disjoint**.  `IntersectionFeasibilityFunction` declares a refinement of that when it forbids each
node at itself, which is what the ng-path relaxation means: two halves conflict only on a node both
remember **and** that forbids itself.  A node both remember but that has no forbidden entry is one
the model lets a path revisit, so it does not block the join.

That test needs two things, and the second one is the one people miss.

#### The forbidden sets have to be `forbidden(v) = {v}`

`is_feasible` here asks *what has this label collected so far* — a predicate on a **prefix** — and
`is_back_feasible` is inherited unchanged, so a backward label's **suffix** is asked it too. Only
the self-forbidden form survives that: forwards it reads "the prefix already visited `v`",
backwards "the suffix visits `v` again", and the cross case is exactly what disjointness tests.

Any other entry, `forbidden(u) = {w}` for some other node `w`, is refused by the model checks.
It would fail by **accepting**: a forward half can collect `w` before the meeting node while the
suffix passes through `u`, and nothing checks it — the backward label never sees `w`, and the join
test does not either, because `w` is not on the suffix.  The solve would return a path the model
forbids, with a `complete` status.

A node with **no** entry is not refused, and needs no refusal.  Both halves may remember it — an ng
neighbourhood that mentions a charging station the model lets a route revisit, say — and the join
test ignores it, since it forbids nothing.  Plain disjointness would refuse that splice, and
`bidirectional` would answer a stricter question than `simple`.

Forward-only solves are unaffected by all of this — the restriction is on the backward reading, not
on the model.

#### The memory has to come from the arc's endpoints, not its value

`forbidden(v) = {v}` needs the memory at `v` to exclude `v` **in both directions**, and that
depends on where the container's elements come from:

- `NgPathExtensionFunction` reads them off the arc's *endpoints* and swaps which endpoint is "the
  node being left" per direction — `DirectionalResourceKind::ArcEndpoints`. The memory at `v` is the
  nodes before it going forward and the nodes after it going backward. Correct.
- `UnionExtensionFunction`, `IntersectionExtensionFunction` and `DifferenceExtensionFunction`
  accumulate the arc's *value*, which is the same object both ways —
  `DirectionalResourceKind::ArcValue`. With the usual `{origin}` payload the backward memory at `v`
  contains `v` itself, so the feasibility test rejects every backward label the moment it is created
  and the backward search keeps nothing but its start label.

The second is the obvious way to write an elementary path and it fails silently, so the model
checks refuse that pairing for a backward or bidirectional solve. Use
`presets::add_elementary_resource`.

#### The stored set has to be the memory the label carries out of its node

Because at the join a forward half and a backward half compare their memories at the node where
they meet, and the forward half's must already have been filtered by that node. Two ways to satisfy
it:

- the memory never forgets — a plain visited set built with `UnionExtensionFunction`; or
- the memory forgets, but the narrowing has already been applied on arrival. That is what
  `NgPathExtensionFunction` does: it stores `(memory ∪ {node left}) ∩ ng(node arrived)`.

If neither holds, the join compares a one-step-stale set against a current one and refuses splices
the model permits. The symptom is specific and worth recognising: **`bidirectional` returns a worse
optimum than `simple` on the same graph, and a worse one with the half-way point on than with it
off** — because with the bound off most paths are found end-to-end and never reach the join. Every
path refused that way contains a cycle and no *elementary* route is ever lost, so a
column-generation bound stays valid; what is lost is that the answer stops depending only on the
model.

So if you attach a container resource of your own to a model that permits revisits, either make its
extension narrow on arrival as above, or give it a `join_rule()` of `AlwaysTrue`; do not give it
forbidden sets it does not mean.

The simplest way to get both conditions right is `presets::add_ng_path_resource`, which pairs
`NgPathExtensionFunction` with an `IntersectionFeasibilityFunction` and derives
`forbidden_by_node[v] = {v}` itself, at every node the neighborhoods mention.

`SizeFeasibilityFunction` shows the other half of the same question. Its join test counts
`|forward ∪ backward|` — the union, because two halves that meet have both collected whatever they
share and the joined path holds it once — against the cap. For a container that only grows, that
count is the one at the sink and bounds every set earlier on the path, so with a single cap the
test is exact. That is why per-node caps are refused rather than joined: the join would have to
know which caps the suffix passed under, and two values do not say.

Every join rule in the library is exact, and the join trusts both its "yes" and its "no". If you
write a join rule that cannot decide its question exactly from two values, declare
`JoinRule::Unspecified` so that a bidirectional solve refuses, rather than over- or
under-rejecting quietly.

### Parameters that behave differently here

| Parameter | Under `simple` / `pushing` / `pulling` / `astar` | Under `bidirectional` |
|---|---|---|
| `return_dominated_solutions` | a path reaching a sink is recorded immediately, so paths later dominated are still returned | the same, in both directions: a forward path reaching a sink and a backward path reaching a source are both recorded when they are found.  Joined paths are **not** filtered by dominance at the sink, whatever the flag says: see below |
| `max_solutions` | stops the search once that many solutions exist | stops the *search* the same way, but never cuts the join short: the join still considers every pair, splices only the cheapest `max_solutions` distinct joined paths, and the result list is resized afterwards, so a `complete` status still means the search was exhaustive |
| `prune_by_incumbent` | drops a label whose own cost is at or above the incumbent — valid for a complete path, not for a frontier | drops a half whose cost *plus a lower bound on its completion* is at or above the incumbent, and drops a join that is no better than the incumbent. When the reduced-cost graph has a negative cycle there is no finite lower bound, and no half is dropped for its cost. With it off **and a finite `upper_bound`**, every join that bound admits is returned — which is what a pricing pool wants. With no `upper_bound` at all the join keeps pruning against the incumbent whatever the flag says: see below |
| `timeout_s`, the memory limit | stop the search; whatever was found is returned | stop the search, then **still run the join**, with the incumbent cutoff forced on. With the half-way point in force few forward labels reach a sink, so without the join a truncated solve would return almost nothing, and a pricing loop would stall on it. The join hands back the improving paths the two halves already hold — both halves, since the two searches are interleaved by the work each has done, so a stop finds each partly built; the status still says the run was cut short. `join_after_early_stop = false` skips the join instead |
| `should_stop` | stops the search | stops the search **and skips the join**: an interrupt means stop now |

Why the last row depends on `upper_bound` being finite: a solve that supplies none has expressed no
filter, and returning every admissible pair there is nobody's question.  Measured on the full C201
instance, doing so produced **3 065 288 solutions in 12.2 s** where the forward search finished the
same optimum in 0.68 s — while the bidirectional *search* extended 1.46× **fewer** labels.  On
RC201 the same run reached 9.3 GB resident.  None of that is search cost; it is recording and
de-duplicating the set.  So the incumbent cutoff stays on when there is no bound, and the flag is
honoured where it means something.

The bidirectional solution *set* is not the forward search's, and with a finite bound and pruning
off it is usually **larger**.  The join pairs every forward half with every backward half the
bound admits, and a pair that would be dominated at the sink is still returned: two halves are
each non-dominated where they meet, not as a whole path.  On Solomon pricing graphs at half the
horizon, with a uniform dual and pruning off, it returned 12 to 19 times the forward search's
columns.  Every one of them is feasible at its stated cost, and the optimum is the same.  If the
master should see only non-dominated columns, use a forward algorithm, or cap the count with
`max_solutions`, which the join honours without building the rest.

### Where the two halves are paired

How the join forms a pair belongs to the same discussion, because it is the other thing that decides
how many columns come back.

The forward search has already built the label that crosses `H`.  It extends a half whose clock is
at or below `H`, the result lands past it, and that result is then stored and dropped without being
extended again.  Those **boundary labels** are paired with the backward labels sitting at the same
node.  Nothing is rebuilt: the boundary label *is* the crossing, it is feasible because an
infeasible label is never stored, and the join arc is already inside its cost.

The alternative — rebuilding, for each arc `(u, v)`, a forward half at `u` across the arc and
comparing it with a backward half at `v` — was implemented, measured against this one, and removed.
Both always returned the same optimum.  What differed is which forward halves are eligible: a
boundary label had to survive dominance at the meeting node, while a rebuilt one never faced that
filter, so the arc-based form also paired halves whose prefix was dominated there.  The optimum
cannot be among those — a dominated prefix completes no better than the prefix that beat it — and
the *forward* algorithms would not have returned them either, which is why the surviving join is the
one that agrees with `simple` about which prefixes count.  It also walks 31–47× fewer candidate
pairs.

**Measured against a forward-only solve**, which is the comparison that matters if you are switching
from `simple`: on 96 generated configurations the forward search returned 1 608 columns and both
joins reproduced the same 1 601 of them; on five Solomon instances forward returned 2 770 and both
reproduced the same 1 767.  The join loses no column a forward-only solve would have produced.  What
it misses relative to forward is the **half-way point**, not the join — the bound stops forward
labels before they reach a sink.

One caveat, and it only applies in modes that are already inexact.  When the per-node extension
quota binds — `max_extended_labels_per_node` (truncated labeling), or `on_memory_pressure` tightening
it automatically — a forward label can be stored and never grown, so it never produces the boundary
label the join reads, and that pair is lost.  At the default quota of "unlimited" this never arises.

### Quotas in a bidirectional search

A bidirectional search runs one phase. So when the per-node quota or memory pressure cuts a label
off a half's queue, that label is **abandoned**: it stays in its node's container, where the join can
still pair it, but it is never extended, and no later phase gives it back. That holds for every
algorithm's order. Such a solve reports `Truncated`, not `Complete`, and `is_optimal()` answers
`false`. `Pushing` and `Pulling` apply the quota at each visit of a node, as they do forward, so
under the same quota they extend more labels than `Simple` or `AStar`, which count a node's labels
over the whole search.

### Presets: declaring a resource in one call

Most resources are one of five shapes, and for those the four function objects can be
constructed for you, so they cannot disagree:

| Preset | What it is | C++ | Python |
|---|---|---|---|
| cost | unbounded accumulation; the objective | `presets::add_cost_resource<R>` | `presets.add_cost_resource` |
| window | per-node `[earliest, latest]`; a threshold | `presets::add_window_resource<R>` | `presets.add_window_resource` |
| capacity | bounded accumulation — capacity, duration | `presets::add_capacity_resource<R>` | `presets.add_capacity_resource` |
| ng-path | memory read from the arc's endpoints + forbidden sets | `presets::add_ng_path_resource<R>` | *not available* |
| elementary | ng-path with nothing ever forgotten | `presets::add_elementary_resource<R>` | *not available* |

<!-- docs-check: given using TimeResource = RealResource; using DemandResource = IntResource;
     ResourceGraph<RealResource, IntResource>* graph = nullptr;
     std::map<size_t, std::pair<double, double>> windows; int capacity = 10; -->

```cpp
#include "rcspp/rcspp.hpp"

rcspp::presets::add_cost_resource<RealResource>(*graph);
rcspp::presets::add_window_resource<TimeResource>(*graph, windows);   // the map, once
rcspp::presets::add_capacity_resource<DemandResource>(*graph, capacity);
```

```python
from rcspp import presets

presets.add_cost_resource(rg)                      # must come first, and be "real"
presets.add_window_resource(rg, "real", windows)
presets.add_capacity_resource(rg, "int", capacity)
```

`add_capacity_resource` is the one that earns the feature: it is the correct spelling of a bounded
accumulation, and writing it by hand is where the capacity-as-an-addition mistake above comes
from. `add_elementary_resource` earns it the same way — the obvious hand-written elementary path
is a visited set (`UnionExtensionFunction` over arcs carrying `{origin}`), and that is incoherent
backwards for the reason given above, under "One rule the join imposes".

**The four-object `add_resource` form remains normative.** Presets are sugar over it: each one's
doc comment names exactly what it expands to, and a model that needs a flipped dominance, a
non-trivial cost on a capacity, or a floor on a capacity uses the general form. Presets
deliberately do not chase constructor parity.

The C++ capacity preset takes optional per-node capacities, as a map from node id to cap —
`add_capacity_resource<R>(*graph, capacity, per_node)` — and hands them to the feasibility
function, the model's one statement of them; the extension takes its backward clamp from there.
There is no floor, because a backward label on a threshold carries only a ceiling and a minimum
would never be checked on the backward side.

Three asymmetries worth knowing. Python presets take the resource type as an argument
(`"real"`, `"int"`) because there is no template parameter to carry it. The Python capacity
preset takes a uniform capacity only, because `MinMaxFeasibilityFunction` takes a single window
from Python. And Python has **no**
ng-path preset — neither `NgPathExtensionFunction` nor `IntersectionFeasibilityFunction` is
exposed to Python, so an ng-path model cannot be assembled from Python at all today, with or
without a preset.

### When it pays, and when it does not

What decides this is **how many labels dominance has to sift at each node**, not how
long the horizon is and not how tight the windows are.  Dominance compares a new
label against every label held at its node, so halving the set at each node makes
each comparison cheaper as well as making fewer of them — which is why the
wall-clock gain, where there is one, is larger than the reduction in label
extensions.

Measured in a Release build across all six Solomon families, nineteen instances,
every one run to completion and every one agreeing on the optimum (the disabled
`*ExactComparison*` benchmark in `tests/cpp/test_bidirectional_benchmark.hpp` reprints the full
table).  What predicts the
gain is **label pressure** — how many labels the forward search extends — and not
the horizon, the window tightness, or the customer count on their own:

| Forward extensions | Effect |
|---|---|
| under ~13 000 | 0.8× — a consistent small loss; the overhead exceeds the saving |
| ~13 000 – 100 000 | 1.0–4.2× |
| ~100 000 – 1 M | 1.3–6.2×, widening as instances grow |
| over 3 M | **35–41×**, on the two hardest instances in the set |

The last row is the one worth designing for.  Dominance is quadratic in the labels
held per node, so halving the path length pays off super-linearly, and only the
largest instances are big enough to show it: R202_50 goes from 1 820 s to 44 s and
C202_50 from 107 s to 3.0 s, both proving the same optimum as the forward search.

> Label *counts* reproduce across machines and across build configurations; the
> wall-clock ratios do not.  A Debug build is roughly 20× slower than a Release
> one and unevenly so — it flatters bidirectional — so figures measured there read
> higher than these.

So it is **not a default**.  It does not pay when:

- **Few labels survive per node**, whatever the horizon.  A clustered instance with
  tight windows can have a horizon five times longer than another and still hold
  smaller label sets — and there the second set of containers, plus a join pass that
  pairs the labels at every node, costs more than the halving saves.
- **Short routes**, which is the same thing seen from the other side: nothing to halve.
- **No usable clock**, in which case the bound turns itself off and the search becomes
  a forward search plus a backward search plus a join — strictly more work than
  `Simple`.  The result reports it:

  ```python
  result = rg.solve(direction="bidirectional", params=p)
  stats = result.bidirectional  # None from every other algorithm
  if not stats.half_way_used:
      print("the clock was rejected; this solve was slower than a forward one")
  print(stats.number_of_joined_paths, "paths came from the join")
  ```

  `half_way_used` is worth checking rather than assuming. `number_of_joined_paths`
  tells the two payoff failures apart: zero with a correct answer means the answer came
  from a search reaching a terminal rather than from the join, so `H` is placed such that
  nothing crosses it.

## `Greedy`

A dive: from each label it takes, it extends along every arc and goes on with the cheapest child,
keeping the other children for later; at a dead end it goes back to the last label still waiting.
Each path to a sink is recorded when its label is taken. It compares no labels: every feasible label
is kept until it is extended, and none is stored at the nodes. A label is released once its
children are made, and lives on only while a label extended from it still waits. With no budget it
tries every path, and so finds the optimum, but its work grows
with the number of paths; with one, it is fast, with no optimality guarantee.

Like the tabu searches, it dives forward from the sources by default, or backward from the sinks
(`direction="backward"`), with the model's backward semantics; neither searches bidirectionally.
Backward and forward dives under the same budget find different columns: on fixed duals, backward
Tabu and Improving Tabu found cheaper best columns than forward ones on four of five R2 and RC2
pricing graphs, the families where forward dives do worst, and dearer ones on others, so a
pricing loop can run both.

As in every labelling search, `max_iterations` counts the labels taken, and
`max_extended_labels_per_node` (with `max_phases`) caps the labels taken at each node.

```python
params = AlgorithmParams()
params.max_iterations = 10_000            # take at most 10 000 labels
params.max_extended_labels_per_node = 5   # extend at most 5 labels per node

result = rg.solve(algorithm="greedy", params=params)
```

### Bound-guided Greedy

`BoundGuidedGreedy` (`algorithm="bound_guided_greedy"`) is Greedy's dive with a label's children
taken by cost plus a lower bound on the cost still to pay, not by cost alone, so each step goes
toward the cheapest completion. It is meant with `prune_by_threshold`, which drops, under the same bound, the
labels that cannot beat the upper bound. The bound costs one Bellman–Ford run at the start of each
solve. With no budget, it finds the optimum, as Greedy does.

```python
params = AlgorithmParams()
params.max_iterations = 20_000
params.prune_by_threshold = True
result = rg.solve(algorithm="bound_guided_greedy", upper_bound=0.0, params=params)
```

On fixed duals, with 20 000 labels and an upper bound of 0, its best column was never dearer than
that of plain Greedy without the prune on 25 pricing graphs, and cheaper on four: C101 at 25 and 50
customers (-401.5 to -524.1, -429.7 to -579.3) and R101 at the first two column-generation
iterations measured (-245.7 to -319.9, -16.0 to -23.7). The order accounts for the cheaper
columns: with the prune on both, the same four are cheaper (R101's second: -19.8 to -23.7). On the
others, it found the same best column in about the same time.

## `Tabu`

Episodes of Greedy's dive. Each episode dives from the sources and ends at the first path it
reaches; the arcs of that path then become **tabu** for the next `tabu_tenure` − 1 episodes (plus
an adaptive extra, which grows after an episode that found nothing new and shrinks after one that
did): the episode that makes an arc tabu also ages the list, so a tenure of 1 makes no arc tabu. A
dive releases a child reached along a tabu arc, unless every child is (aspiration by default): it
can always go on. The graph is
not edited: the tabu arcs are the soft arcs of the search's mask. `max_iterations` counts
episodes, and must be finite. An episode that runs out of paths while no arc is tabu has proved
that no path exists below the upper bound, and ends the solve; any other result is not a proof
(`result.proven` is false).

```python
params = AlgorithmParams()
params.tabu_tenure        = 5
params.tabu_random_noise  = True      # random ±1 tenure noise
params.max_iterations     = 100
params.tabu_exempt_node_ids     = {source_id, sink_id}  # never make their arcs tabu

result = rg.solve(algorithm="tabu", params=params)
```

`ImprovingTabu` (C++, `strategy::ImprovingTabu`) dives once with no arc tabu, then runs
`max_iterations` tabu episodes, counting those that find no path strictly cheaper than the best
so far: `non_improving_episodes_before_growth` of them in a row grow the tenure. Each episode
still stops at its first path, whatever it costs; only the count reads the best cost. With
`max_iterations = 0`, ImprovingTabu returns its construction; Tabu, which has no construction,
returns nothing.

## The heuristics with dominance

Greedy and the tabu searches keep every feasible label (`AdmitAll`) and store none at the nodes.
Three strategies use the same orders with the exact searches' admission and retention instead: a
new label is kept only if no label at its node dominates it, and the labels stay at their nodes.
So they read `admission_rule`, which Greedy and the tabu searches ignore (building one of those
under `Relaxed` or `KBest` logs a warning).

- **`DominanceDive`** (`algorithm="dominance_dive"`): Greedy's order, depth first and cheapest
  child first. With no budget and the exact rule it finds the optimum, in every direction,
  bidirectionally included. Its first paths come early: stopped by `max_iterations` (labels
  taken) or `timeout_s`, it returns the paths of the labels then at the end nodes. As in `Simple`,
  a path is read from the end nodes when the search ends, so `max_solutions` does not stop it
  early. With `KBest` it is a dive that keeps at most k labels per node.
- **`DominanceTabu`** (`algorithm="dominance_tabu"`) and **`DominanceImprovingTabu`**
  (`algorithm="dominance_improving_tabu"`): Tabu's and ImprovingTabu's episodes with dominance.
  Dominance holds within one episode: each episode starts again from the start labels, with empty
  nodes. An episode still stops at its first path, and also returns the paths of the other labels
  then at the end nodes, so it may return several. They search forward or backward, and
  `max_iterations` counts episodes, as for Tabu.

A child reached along a tabu arc is admitted before the tabu filter drops it, so in
`DominanceTabu` it can evict a sibling it dominates at the same node, and the dive then loses
both. Tabu, which keeps every label, does not.

On fixed duals with upper bound 0, on 25 pricing graphs (the 20 Solomon instances with 25 or 50
customers, and R101 at five column-generation iterations), forward:

| Strategy | Against, same budget | Beats it on | How |
|---|---|---|---|
| `DominanceDive` | `Greedy`, 20,000 labels | 18 of 25 | a cheaper best column each time; never a dearer one, but far fewer columns |
| `DominanceTabu` | `Tabu`, 100 episodes | 25 of 25 | a cheaper best column on 4; the same one with more columns per second on 21 |
| `DominanceImprovingTabu` | `ImprovingTabu`, 100 episodes | 25 of 25 | a cheaper best column on 3; the same one with more columns per second on 22 |

```python
params = AlgorithmParams()
params.max_iterations = 20_000           # labels taken
params.admission_rule = AdmissionRule.KBest
params.max_admitted_labels_per_node = 3  # a dive that keeps at most 3 labels per node
result = rg.solve(algorithm="dominance_dive", params=params)
```

## `Diversification`

Wraps another strategy (default: `Greedy`) and solves the graph again and again, collecting a
pool of diverse solutions. After each solve, the arcs of the path found are left out of the next
`tabu_tenure` − 1 solves, plus an adaptive extra, so that each solve looks for a different path.
The arcs are left out through the inner algorithm's arc mask: the graph is not copied or edited,
so arc ids, and the order in which a node's arcs are tried, stay the graph's. `max_iterations`
counts the inner solves, and must be finite.

The inner strategy can be any strategy that searches forward: `Diversification<strategy::AStar>`,
`<strategy::DominanceDive>` or `<strategy::Tabu>`, for example. Each inner solve keeps one path,
whatever the params say, and has its own budget: for a labelling search, 20 labels taken per node
of the graph, and never fewer than 1000; for a search with a driver (the tabu searches), 1000
episodes. Diversification's result is never a proof: its status is never `complete`.

Diversification is C++ only: Python does not offer it.

<!-- docs-check: skip -->

```cpp
AlgorithmParams<LabelList<Resources>> params;
params.max_solutions = 20;    // collect 20 distinct solutions
params.max_iterations = 100;  // at most 100 inner solves
params.tabu_tenure = 5;       // a path's arcs stay out of the next 4 solves, or more
params.seed = 42;
// Greedy by default; strategy::Diversification<strategy::AStar> diversifies another
const SolveResult result = graph.solve<strategy::Diversification<>>(ub, params);
```

## Leaving arcs out of a solve

An `ArcMask` leaves arcs out of a solve without editing the graph. A **hard** arc is never used: no
labelling search extends a label along it, in any direction, as if it were not in the graph. A
**soft** arc is used as any other, unless the search's schedule reads it (a depth-first schedule's
child filter may). Arc ids, and the bounds a search computes on the whole graph, are unchanged, so every path
returned names the graph's own arcs, and A\*'s bound is still a lower bound.

```cpp
rcspp::ArcMask mask(graph.get_arc_id_bound());   // every arc open
mask.set(0, rcspp::ArcMask::State::Hard);        // leave arc 0 out

auto algorithm = graph.create_algorithm<strategy::AStar>();
algorithm->set_arc_mask(&mask);  // read at the start of each solve; it must outlive them
const SolveResult result = graph.solve(algorithm.get(), ub);
```

The mask is sized by `get_arc_id_bound()`, one past the largest arc id, removed arcs included; an
id it was not sized for is open. It is a C++ feature: Python does not offer it.

## Dropping labels that cannot beat the upper bound

`prune_by_threshold` has a labelling search drop a label when no path through it could be
returned: when its cost plus a lower bound on the cost still to pay from its node is at or above
the `upper_bound` the solve was given. The bound is computed at the start of each solve, by one
Bellman–Ford run over the arcs' shares of the cost, from the end nodes. The paths returned are
those of the solve without it, and fewer labels are extended. It pays when the upper bound is
tight: in pricing, `upper_bound=0` asks only for columns of negative reduced cost.

```python
params = AlgorithmParams()
params.prune_by_threshold = True
result = rg.solve(upper_bound=0.0, params=params)   # the same columns, fewer labels
```

With no upper bound, only labels that reach no end node are dropped, whatever the tolerance. A
negative-cost cycle leaves no finite bound, and nothing is dropped. A margin of `tolerance`
(relative to the upper bound when that is large; a negative tolerance counts as 0) keeps rounding
in the bound from dropping a path that would be returned. The bound needs an additive cost: every
resource the cost reads has a zero cost (`TrivialCostFunction`) or a value cost
(`ValueCostFunction`) under an addition that does not clamp, so a floor
(`AdditionExtensionFunction`'s `min_value`, C++ only) is refused. It also needs every arc to add at
least its share of the cost, whatever the label it extends: the solve runs the extension on pairs
of the model's arcs, and a floor or a ceiling the extension does not declare (`is_clamped()`), or
a maximum, in a priced extension fails. Those pairs are a sample, so an extension of your own that
clamps should say so. A cost that fails either raises `ValueError` (`std::invalid_argument`) when
the solve starts.

Every labelling search reads it, Greedy and the tabu searches included, in every direction, and
both halves of a bidirectional search, each against its own end nodes. Unlike `prune_by_incumbent`,
it compares with the fixed upper bound, not the best path found so far, so on a cost that passes
these checks it never cuts a path the solve would return.

## Keeping fewer labels: relaxed and k-best admission

A labelling search keeps a new label at its node unless a label there dominates it.
`admission_rule` makes it keep fewer, for one solve:

- **`Relaxed`** leaves the components in `dominance_ignored_components` out of the dominance test.
  Two labels that differ only in those components compare as if they were equal there, so labels
  are dropped that an exact search keeps.
- **`KBest`** keeps, after dominance, at most `max_admitted_labels_per_node` labels at each node, the cheapest: at a
  full node, a new label takes the place of the costliest when it costs less, and is dropped
  otherwise. The end nodes are nodes too, so a solve returns at most k paths for each sink (each
  source, backward), whatever `max_solutions` is.

Either is a heuristic. Every path returned is feasible and correctly priced, since feasibility and
the cost never read dominance, but the optimum may be missed: `result.proven` is false, and
`proof_lost_by` reads `"relaxed_admission"`. At its limit a rule is exact, and the proof stands: a
relaxed rule that leaves nothing out, a k-best rule with no limit.

```python
from rcspp.graph import AdmissionRule

params = AlgorithmParams()
params.admission_rule = AdmissionRule.Relaxed
params.dominance_ignored_components = {2}   # the third resource registered
relaxed = rg.solve(params=params)

params = AlgorithmParams()
params.admission_rule = AdmissionRule.KBest
params.max_admitted_labels_per_node = 5                      # at most 5 labels at each node
k_best = rg.solve(params=params)
```

In Python, a resource is named by its position in the order the resources were registered, the
cost's being 0. In C++, components are numbered as the model checks' messages number them: type
slots in the order of the `ResourceGraph`'s template parameters, then registration order within a
type. With `ResourceGraph<RealResource, IntResource>` holding a cost and a time window in the real
slot and a load in the int slot, the cost is 0, the time 1 and the load 2, whatever the order they
were registered in:

```cpp
AlgorithmBaseParams params;
params.admission_rule = parts::AdmissionRule::Relaxed;
params.dominance_ignored_components = {2};  // leave the load out of dominance
const SolveResult relaxed = graph.solve<strategy::Simple>(params);
```

A component the model does not have, or an `max_admitted_labels_per_node` of 0, raises `ValueError`
(`std::invalid_argument`) when the solve starts; a field the chosen rule does not read is warned
about.

The relaxed rule is meant for a resource that rarely decides feasibility, a loose capacity say:
leaving out one that binds drops the labels whose paths the optimum needs. The relaxed test
compares component by component over the others, as the default `CompositionDominanceFunction`
does, whichever composition dominance function the model was built with. With bucket
containers, leaving out the bucket or sort resource weakens the relaxation, since the buckets'
early exits assume those resources order dominance.

Every labelling search reads the rule (`simple`, `pushing`, `pulling`, `astar`), in every
direction, and so do both halves of a bidirectional search; Greedy and the tabu searches keep
every label and ignore it, though a rule that cannot be honoured raises for them too. In a
bidirectional solve, leaving the clock out of dominance turns the
half-way point off, as a clock outside the dominance order does, and
`result.bidirectional.half_way_off_reason` says so. The k-best rule keeps the half-way point: a
label past `H` may then take the place of one below it, which the search would have extended.

## Search directions

A labelling search runs **forward** by default: from the sources, along each node's out-arcs, until
its labels reach a sink. It can also run **backward**, from the sinks along in-arcs until its labels
reach a source, or **bidirectionally**, a forward and a backward half joined where they meet. In
C++, the direction is a parameter, `AlgorithmBaseParams::direction`:

```cpp
rcspp::AlgorithmBaseParams params;
params.direction = rcspp::SearchDirection::Backward;
const rcspp::SolveResult result = graph.solve<rcspp::strategy::Simple>(params);
```

In Python, it is an argument of `solve`, and a direction the algorithm does not search raises
`ValueError`:

```python
result = rg.solve(algorithm="simple", direction="backward")  # "forward" (default), "bidirectional"
```

With `direction="bidirectional"`, `simple`, `astar`, `pushing`, `pulling` and `dominance_dive` each
run their own order on both halves.

Whatever its direction, a search returns the same kind of paths, in forward order: each starts at a
source and ends at a sink.
A bidirectional search also reads `critical_resource_index` and `half_way_point`
([Bidirectional search](#bidirectional-search-directionbidirectional)); the class that runs it is internal.

| Direction | Searched by |
|---|---|
| Forward | every algorithm |
| Backward | `Simple`, `AStar`, `Pushing`, `Pulling`, and the heuristics: `Greedy`, `BoundGuidedGreedy`, `Tabu`, `ImprovingTabu`, `DominanceDive`, `DominanceTabu`, `DominanceImprovingTabu` |
| Bidirectional | `Simple`, `AStar`, `Pushing`, `Pulling`, `DominanceDive` |

Backward, each labelling algorithm runs as it does forward, on the graph read in reverse. `Pushing`
and `Pulling` sweep the nodes in descending position order, and `Pulling` pulls into a node from
its successors. `AStar` bounds the cost still to pay from a source to a node, with a Bellman-Ford
run from the sources.

Bidirectionally, each runs its own order on both halves, with the same half-way point and the same
join. `AStar` takes each half's labels lowest cost plus that half's completion bound first.
`Pushing` and `Pulling` run their forward order on the forward half and their backward order on
the backward half. In `Pulling`, a label past the half-way point is stored but never pulled, so it
is the boundary label the join pairs.

An algorithm asked for a direction it does not support throws `std::invalid_argument`: when
`ResourceGraph::create_algorithm` builds it, or, for one you constructed yourself, when it solves
(`Algorithm::supported_directions()` lists what it supports). A backward search keeps its labels in
the container you pass, turned backward: `LabelList` (in either order) and `LabelBuckets` each
declare `with_direction<TargetDirection>()`, an empty copy of themselves that compares in direction
`TargetDirection`. A container of your own that does not declare it is refused for a backward
search. `create_algorithm<Strategy>(params)` returns a
`std::unique_ptr<Algorithm<ResourceType, LabelContainerType>>`: the class that searches is built
from the strategy's parts, in the direction the params ask for.

**The model checks run first, always.** A backward or bidirectional solve runs the checks its
direction needs ([Model checks](#model-checks)) on the whole model before anything else: before any
preprocessing, whatever `preprocess` says, and also when `Algorithm::solve` is called directly, or by
an algorithm such as `Diversification` that runs another one inside it. So `preprocess` only says
whether the solve may reduce the graph; it never skips a check. A forward search needs no check.

## Model checks

A forward search reads nothing but the forward functions. A search that also extends labels
**backward**, from the sinks, reads each resource's backward semantics: its
`directional_resource_kind()`, its backward extension, start and feasibility test. A
**bidirectional** search also **joins** a forward and a backward half into one path, so it reads
each component's `join_rule()` as well. A model whose backward semantics are missing or incoherent
would let those searches return infeasible paths, or none, while reporting `complete`. The model
checks find that before any label exists:

| Check | Needed by | What it checks |
|---|---|---|
| `BackwardExtensionCheck` | backward and bidirectional searches | every component and the composition can extend, start, test and compare backward, and the backward values mean what the forward search enforces |
| `JoinCheck` | bidirectional searches | every component declares how two halves join, and the halves the join adds are sums |

`ResourceGraph::check_model(direction)` runs the checks a search in that direction needs, without
solving, and returns one line per problem (an empty `problems` list means the model is ready):

```cpp
const rcspp::ModelReport report = graph.check_model(rcspp::SearchDirection::Bidirectional);
for (const auto& problem : report.problems) {
    std::cerr << problem << '\n';
}
```

In Python, `rg.check_model("backward")` returns the list, for `"bidirectional"` by default.

The checks read the whole model, arcs that preprocessing removed included, so a verdict never
depends on what one solve's bound happened to remove. They never change the graph.
A backward or bidirectional solve runs them itself, before any preprocessing and whatever
`preprocess` says.
A model that fails them is refused with a `ModelRefused` (a `std::runtime_error`, so Python sees a
`RuntimeError`):

```text
a bidirectional search cannot run on this model:
  - component 1: arc 1 -> 2 consumes -3.000000, but its backward reading assumes no arc
    lowers the value: a backward label carries only a ceiling, so a path dipping below the
    floor would be accepted; loads must be non-negative
```

There are twenty-two complaints, in two groups. The last column says which searches each one
refuses: a backward search is refused for sixteen of them, a bidirectional search for twenty-one.

**Something was not declared, or was declared for the wrong kind of resource:**

| Complaint | What to do | Refuses |
|---|---|---|
| `no node carries a resource` | The checks read the declarations off a node's resource; give the nodes their resources. | both |
| `its extension function declares no directional_resource_kind()` | Derive the extension function from `DirectionalExtensionForm` or a form built on it (`resource/functions/extension/directional_extension_form.hpp` explains them), or declare `static constexpr DirectionalResourceKind kind`. | both |
| `its feasibility function declares no join_rule()` | Return a `JoinRule` from `join_rule()` — `AlwaysTrue` if the resource genuinely cannot block a join, and say why. | bidirectional |
| `its feasibility function's test cannot be read backward` | The component is not a threshold, and its feasibility function declares no `join_rule()`: in the library that means a test of what the path has collected *up to* a node (the table below), which a backward label, holding what the rest of the path collects, cannot answer.  A backward search would lose feasible paths or return infeasible ones.  The fixes are the ones in the table below. | both |
| `its feasibility function declares JoinRule::ValueOrder … on a resource that has none` | `ValueOrder` is `forward <= backward` on two scalar values.  A container resource has no such order: declare `JoinRule::Custom` and write the test. | bidirectional |
| `the model's composition dominance function cannot be read backward` | A composition dominance function you passed to `ResourceGraph`'s constructor overrides `check_dominance` only, which is all a forward solve needs.  Override `check_back_dominance` too, or keep the default `CompositionDominanceFunction`. | both |
| `the model's composition extension function cannot be read backward`, `… has no backward start`, `… feasibility function cannot be read backward` | The same for a composition extension or feasibility function: one that overrides only `extend` or `is_feasible` compiles and solves forward, but has no `extend_back`, `start_back` or `is_back_feasible`.  Override those too, or keep the defaults `CompositionExtensionFunction` and `CompositionFeasibilityFunction`. | both |
| `the model's composition feasibility function has no join test` | The same for `can_be_joined`.  A `can_be_joined` of your own must be exact, like a component's: no check can tell one that refuses too much. | bidirectional |
| `the model's cost function is not additive` | A backward label that reaches a source is a complete path, and the join prices a path as the forward half's cost plus the backward half's.  That is exact only when every component the cost reads has a zero cost (`TrivialCostFunction`) or a value cost (`ValueCostFunction`) under an accumulating extension that does not clamp.  A threshold's backward value is a deadline or a remaining capacity, not a cost, so a `CompositionCostFunction` over a time window with a `ValueCostFunction` is refused.  Give that component a `TrivialCostFunction`, or keep the default cost function, which reads component 0 only.  A clamped sum is not a sum either: a floor (`AdditionExtensionFunction`'s `min_value`, which `is_clamped()` declares) is met at the start of a forward label and at the end of a backward one.  Search forward, or price only extensions that add. | both |
| `the model's cost is not the same read backward` | The cost is declared additive, but the extension, run on the model's arcs, totals a path differently from its two ends: a floor or a ceiling on an addition that the extension does not declare (`is_clamped()`) is met at the start of a forward label and at the end of a backward one.  A backward search would return a path at the wrong cost, or lose it.  Search forward, or price only extensions that add.  A maximum (a bottleneck) reads the same in either order and passes. | both |

The `join_rule()` one has **two causes, and only one of them is yours.** A function you wrote that
never answered is the first. (For a component that is not a threshold, the same declaration also
refuses a backward search, with `its feasibility function's test cannot be read backward`: a
backward search does not join, but its labels carry the same suffix.)
The second is a library function that answers `Unspecified` on
purpose, because the configuration you gave it has no backward reading: its test is a question
about what a label has collected *so far* — a predicate on a **prefix** — and a backward label
carries a **suffix**. Each of these would fail silently, returning an infeasible path or nothing at
all with a `complete` status, so they are refused instead:

| Component | When it refuses | What to do instead |
|---|---|---|
| `IntersectionFeasibilityFunction` | **required** values (`forbidden = false`) | Model the requirement on the whole path, not per node: there is no backward reading of "collected one of these already". |
| `IntersectionFeasibilityFunction` | **forbidden** values that are not `{v}` at node `v` | Use the ng-route condition, `forbidden_by_node[v] = {v}`, with `NgPathExtensionFunction`: see "One rule the join imposes" under [Bidirectional search](#bidirectional-search-directionbidirectional). |
| `SizeFeasibilityFunction` | a non-zero **minimum** size anywhere, or a **per-node cap** that differs from the default | Use one cap for every node, or solve forward.  A single cap is suffix-safe: a backward label that reaches a source holds the whole set, and every set along the path is a subset of it.  A floor or a per-node cap bounds what the path has collected *up to* a node, which a suffix cannot see. |
| `MinMaxFeasibilityFunction` | a non-zero **minimum** anywhere, default or per node, under a threshold extension (`CapacityExtensionFunction`, `TimeWindowExtensionFunction`) | The same fix, for the same reason: a backward label carries only a *ceiling*, so neither the join nor a backward label that reaches a source can tell whether the forward value got as high as the floor. |
| `MinMaxFeasibilityFunction` | under an accumulating extension (`AdditionExtensionFunction`), any window other than a single `[0, max]` | Use `CapacityExtensionFunction`.  A per-node window is the same prefix question as a per-node size cap, and a non-zero minimum rejects the empty suffix a backward label starts from; either way the sum of the two halves cannot be tested exactly. |
| `ReachableFeasibilityFunction` | always | Its `is_reachable` asks what the label has already collected, which a suffix cannot answer. |

In every one of these, forward-only solves are unaffected.

**Or two declarations were each legal on their own and incoherent together.** All eleven of these
are a *pairing* fault: nothing is wrong with either half in isolation, which is why only a check
that sees both catches them.

The clamps a threshold extension applies are not declared: the checks observe them, by running the
extension on values beyond every bound (the infinities, or an integral type's extremes) through an
arc leaving and an arc entering each node, so a threshold of your own is checked however it is
written, and must accept any value of its type.  The same goes for where a backward label starts at
a sink: the checks call `start_back` through an arc entering the sink, as a backward search does.
Each clamp and start is then put to the node's forward test, which must admit it and reject a
value just above it: a backward label starts at, and is clamped to, the largest value the forward
test admits.  So that test must handle any value, and be exact at its ceiling.  A feasibility
function's floor is not declared either: the checks ask the node's backward test directly, at the
lowest value a forward label can hold there (the forward clamp, or 0), so that test must handle any
value too.  An arc that preprocessing removed still counts, here and in the negative-load scan
below.  A node no arc leaves is never the arrival of a backward step, so its backward clamp is not
checked, though a sink's start is; likewise the forward clamp at a node no arc enters.

| Complaint | What it means | Refuses |
|---|---|---|
| `its extension accumulates but its feasibility function declares JoinRule::ValueOrder` | `ValueOrder` compares the forward value against the backward one, which reads the backward value as a *bound*.  Under an accumulation it is not a bound, it is the suffix's own consumption, so the comparison tests nothing the model contains — and it fails by *accepting*.  Use a threshold extension, or declare `JoinRule::Custom` with a body that adds the two halves. | bidirectional |
| `its feasibility function rejects a backward value of … at node …, the lowest value a forward label can hold there` | The feasibility function's backward test has a floor, a node's opening time say, above that value: the extension never waits for it going forward, and the forward test does not check it either.  The backward search would then reject deadlines a forward path meets.  Build the extension and the feasibility function from the same windows (`TimeWindowExtensionFunction` with `TimeWindowFeasibilityFunction`), or pair `CapacityExtensionFunction` with `MinMaxFeasibilityFunction(0, capacity)`. | both |
| `its backward labels at node … are not clamped at all, but its feasibility function rejects values above some bound there` | The extension's backward step does not clamp, so a deadline can stay above the node's upper bound and the backward search admits deadlines the forward search rejects — under a time window's backward test, which reads only the opening time, the join or a backward label reaching a source would accept an infeasible path.  Clamp each backward label to its node's upper bound, as `ThresholdExtensionForm` does, built from the feasibility function's `NodeBounds`. | both |
| `its backward labels at sink … start at the type default, but its feasibility function rejects values above some bound there` | The extension's `start_back` sets nothing, so a backward label at the sink keeps the type default, 0, as its deadline, and the backward search rejects deadlines a forward path meets.  Start each backward label at the sink's upper bound, as `ThresholdExtensionForm::start_back` does. | both |
| `its backward labels at node … are clamped to …` (or `at sink … start at …`) `, which its feasibility function rejects there` | A threshold extension clamps each backward label to its own upper bound at the node.  If the node's `is_back_feasible` rejects that value, every backward label there is lost: the extension was built with other caps than the feasibility function, typically `CapacityExtensionFunction(capacity)` beside per-node caps on the feasibility function.  Build both from one `NodeBounds` (`make_node_bounds(0, capacity, per_node)`, or `feasibility->bounds()`), or use `presets::add_capacity_resource`. | both |
| `its backward labels at node … are clamped to …` (or `at sink … start at …`) `, above` (or `below`) `the largest value its feasibility function admits there` | The same mismatch where the node's backward test cannot see it.  The node's ceiling is the largest value its forward test admits.  A clamp or start *above* it lets the backward search admit deadlines the forward search rejects — a time window's backward test reads only the opening time, so the join would accept infeasible paths; one *below* it rejects deadlines a forward path meets.  The fix is the one above.  A forward test of your own that admits values a little above its ceiling, beyond the library's own `epsilon` tolerance, reads as a ceiling higher than the clamp and is refused: make it exact. | both |
| `a forward label leaves source … at …, below the lower bound its backward reading enforces there` | A forward label starts at a source with that node's resource value (0 unless you gave the node one), and no forward step raises it to the source's opening time.  A backward label that reaches the source with a deadline below the opening is marked unmeetable, although the forward search departs earlier and meets it, so a backward search would miss paths the forward search finds.  Open the source's window at the start value or earlier.  A bidirectional search is not refused: it finds such paths through its forward half and the join. | backward |
| `arc … consumes …, but its backward reading assumes no arc lowers the value` | A backward label carries only a ceiling, so it cannot see a path's value dip below a floor inside the suffix: with a negative load, a `MinMaxFeasibilityFunction(0, capacity)` under `CapacityExtensionFunction` or `AdditionExtensionFunction` accepts a path whose load went below 0.  Loads must be non-negative.  A time window is exempt, since it waits at each node's opening time. | both |
| `its extension declares DirectionalResourceKind::Accumulate, but along … it is not a sum` | The join adds the component's two halves, through its cost (`ValueCostFunction`) or its feasibility function's join test (`MinMaxFeasibilityFunction` under an accumulation tests `forward + backward`), which is exact only if a path's value is the sum of one amount per arc.  `Accumulate` promises less: that the step is the same in both directions.  A bottleneck, the largest load seen, is such a step, but its halves 3 and 5 add up to 8 where the path's value is 5.  The check runs the extension: from the type default, two steps along the model's arcs must give the sum of the two single steps.  Write the step as an addition, or keep the component's halves apart: a `TrivialCostFunction`, and a feasibility function whose join test does not add. | bidirectional |
| `its extension declares DirectionalResourceKind::Accumulate, but starts its backward labels at sink …` | A forward label starts at the type default, so a backward label whose halves are added must start there too: any other start is counted on top of the path's own sum.  Leave `start_back` to its default. | bidirectional |
| `its feasibility function forbids each node at itself … does not declare DirectionalResourceKind::ArcEndpoints` | The feasibility test asks *am I already in my own memory*, which needs the memory at a node to exclude that node in **both** directions.  Only an `ArcEndpoints` extension gives that.  A `DirectionalResourceKind::ArcValue` container takes its elements from the arc's *value*, which is the same object going each way, so the backward label reaches a node already holding it and is rejected there — every time.  Use `NgPathExtensionFunction`, or `presets::add_elementary_resource` for an elementary path. | both |

(The messages are generated by `BackwardExtensionCheck` and `JoinCheck`, in
`cpp/rcspp/validation/`; if you change a message there, change these tables too.)

A **capacity written as an addition**, `AdditionExtensionFunction` with
`MinMaxFeasibilityFunction(0, capacity)`, is not one of them: `MinMaxFeasibilityFunction` picks its
join test from the extension it is paired with.  Under an addition a backward label starts at the
empty suffix and counts its load *up* from zero, and the join tests `prefix + suffix <= capacity`.
That is exact while loads are non-negative, which the checks verify.  `CapacityExtensionFunction`
is the other way to write it: additive forward, a threshold backward.

One pairing needs no refusal: a time window's extension with a feasibility function whose floor is
lower, such as `MinMaxFeasibilityFunction(0, cap)`.  A threshold extension marks a backward deadline
below the node's opening time as unmeetable itself, whatever the feasibility function tests.

A threshold extension clamps its backward label to each node's upper bound **as its own bounds state
it**, so those must be the feasibility function's.  Give both functions one `NodeBounds`:

<!-- docs-check: given double capacity = 10.0;
     std::map<size_t, std::pair<double, double>> per_node_caps; -->

```cpp
auto caps = rcspp::make_node_bounds(0.0, capacity, per_node_caps);  // {node: {0, cap}}
graph.add_resource<RealResource>(
    std::make_unique<CapacityExtensionFunction<RealResource>>(caps),
    std::make_unique<MinMaxFeasibilityFunction<RealResource>>(caps),
    std::make_unique<TrivialCostFunction<RealResource>>(),
    std::make_unique<ValueDominanceFunction<RealResource>>());
```

`TimeWindowExtensionFunction` and `TimeWindowFeasibilityFunction` take a `NodeBounds` of windows the
same way, and every feasibility function that has one returns it from `bounds()`.  The checks refuse
a clamp that differs from the node's bound, in either direction.

## Bucket label containers

For graphs with many labels per node, `LabelBuckets` speeds up dominance
checking by partitioning labels on one resource dimension.

```python
from rcspp.graph import BucketAlgorithmParams

bp = BucketAlgorithmParams()
bp.bucket_width          = 200    # each bucket spans 200 units of time
bp.bucket_resource_index = 0      # resource 0 is time
bp.sort_resource_index   = 1      # sort within bucket by resource 1

result = rg.solve(algorithm="simple", params=bp)
```

In C++:

<!-- docs-check: given ResourceGraph<RealResource> graph; -->

```cpp
using Resources = ResourceTypeComposition<RealResource>;  // the graph's resource types
// bucket on real component 0 (time), sort within a bucket on real component 1
using Buckets = LabelBuckets<RealResource, RealResource, Resources>;
AlgorithmParams<Buckets> params(Buckets(/*bucket_width=*/200, /*bucket_resource_index=*/0,
                                        /*sort_resource_index=*/1));
auto result = graph.solve<strategy::Simple, Buckets>(ub, params);
```

### A container of your own

A label container of your own derives from `LabelList`, or offers the same members. An algorithm
kept across solves (`release_after_solve` false) asks two more things of it:

- **`clear()`.** At a solve with as many nodes as the last, the search empties each node's container
  instead of making a new one from the prototype (`copy()`), when the container type declares its
  own `clear()`; one it only inherits does not count. That `clear()` must leave the container as
  `copy()` would: no labels, and nothing kept from the last solve, such as statistics or a cache.
- **List nodes.** `LabelList` keeps the node of every label it erases, for the next label it stores.
  A derived container that inserts into `labels_` itself must also erase from it itself (override
  `erase_label` and `remove_dominated_labels`, as `LabelBuckets` does), or go through the protected
  `insert_label` and `remove_label`, which take and give back the kept nodes. Otherwise the nodes its
  erasures keep are never taken back, and pile up from solve to solve.

The search erases a stored label (a label pruned by the incumbent or of infinite cost, one dropped
under memory pressure) through its node's container. It calls `erase_label(position)`, the label's
place in the list `add_label` returned, unless the container declares
`erase_label(const rcspp::parts::StoredLabel<ResourceType>&)`: it is then handed the stored label,
the label and that position, and may find the label by the label, as a container that keeps its
labels in another order than a list's must.

## Label lists in cost order

Most dominance tests a search makes compare two labels whose costs already decide it: a label that
costs more than another cannot dominate it when the dominance compares the costs first, as the
default component-wise dominance does on its cost component. A `LabelList` built in cost order
(`LabelList<R>(LabelOrder::Cost)`) keeps each node's labels in a vector sorted by cost, and skips
those tests when the model says it may.

**The promise.** A composition dominance function declares
`std::optional<double> cost_order_tolerance() const`: an `eps >= 0` such that
`check_dominance(a, b)` implies `a.get_cost() <= b.get_cost() + eps`. The container then tests a
new label only against the stored labels costing at most its cost + `eps`, and removes only those
costing at least its cost − `eps`. It looks for a dominating label from the costliest of those down:
a dominating label usually costs about as much as the label it dominates, so it is met after a few
tests. `back_cost_order_tolerance()` makes the same promise for `check_back_dominance`, which a
backward search uses. Both are empty by default: the container then tests every stored label, as
in storing order (in another order, so a scan that finds a dominating label may stop after another
number of tests). The default `CompositionDominanceFunction` needs no declaration: its promise is
inferred ("The promise inferred", below). A function of your own declares it, as here:

<!-- docs-check: skip -->

```cpp
using Resources = ResourceTypeComposition<RealResource, IntResource>;

// The default component-wise dominance compares component 0, the cost, by value: a dominance
// implies a.cost <= b.cost + the machine epsilon, so any larger tolerance is a true promise.
class CostFirstDominance
    : public Clonable<CostFirstDominance, CompositionDominanceFunction<RealResource, IntResource>,
                      DominanceFunction<Resources>> {
    public:
        [[nodiscard]] std::optional<double> cost_order_tolerance() const override { return 1e-9; }
        [[nodiscard]] std::optional<double> back_cost_order_tolerance() const override {
            return 1e-9;
        }
};

ResourceGraph<RealResource, IntResource> graph(
    std::make_unique<CompositionExtensionFunction<RealResource, IntResource>>(),
    std::make_unique<CompositionFeasibilityFunction<RealResource, IntResource>>(),
    std::make_unique<ComponentCostFunction<0, RealResource, IntResource>>(0),
    std::make_unique<CostFirstDominance>());
// ... resources, nodes and arcs ...
using List = LabelList<Resources>;
auto result = graph.solve<strategy::Pulling>(AlgorithmParams<List>(List(LabelOrder::Cost)));
```

**A wrong promise is slow, never wrong, for an exact search.** The container skips only tests that
could have removed a label, and keeping a label dominance would have removed loses no path. With a
true promise, every node keeps what it keeps in storing order, and the search extends the same
labels. Under
a cap on the labels a node keeps (`AdmissionRule::KBest`) or extends (a per-node quota), the labels
a wrong promise keeps may change which others are kept. The promise is read in exact arithmetic,
and the container widens its bounds by one ulp against rounding. To check a declaration, build with
`RCSPP_VERIFY_COST_ORDER` (the Debug builds of the test suite do): the container then also tests the
pairs it skips, and throws `std::logic_error`, naming the dominance function, when one is a
dominance. A negative tolerance is refused (`std::invalid_argument`). A dominance over the
components a `DominanceMask` leaves in (`dominance_ignored_components`) may leave out the cost, so
those tests are never skipped.

**What changes.** A node's labels are read cheapest first, labels of equal cost in the order they
were stored, so the bidirectional join reads them without sorting them (`orders_by_cost()`); a
solve still sorts its solutions by cost. The join orders labels of equal cost by their container's
order on every container (a stable sort), so both orders pair the same labels. A label is stored at
no list position: `add_label` returns none, and the search erases it by the label
(`erase_label(const parts::StoredLabel&)`). `get_labels()` still returns the `std::list`: it is
built from the vector when the labels changed since it last was, in the nodes it already has, so a
reference to it stays valid but an iterator into it may point at another label once the container
changes; `size()` counts the labels without building it. An algorithm kept from solve to solve
(`release_after_solve` false) keeps each vector's capacity and the list's nodes: a repeat solve on
a graph with as many nodes allocates nothing for the containers, unless a node keeps more labels
than it ever did. A container derived from `LabelList` (as `LabelBuckets`) keeps the storing
order.

**The promise inferred.** `CompositionDominanceFunction`, the default, declares no tolerance, but
its dominance needs every component's (`requires_component_dominance()`), so the promise is
inferred from the components and the cost function
(`CostFunction::component_wise_cost_order_tolerance`):

- each component tells what its dominance says of its cost (`Resource::component_cost_order_tolerance`): 0
  for a zero cost (`TrivialCostFunction`), whatever the dominance; for a cost that is the value
  (`ValueCostFunction`), the dominance's `value_order_tolerance()`, which `ValueDominanceFunction`
  declares (machine epsilon for a `double` value, 0 for an integer one, as `value_leq` compares);
  nothing for any other cost or dominance. Backward, a dominance that swaps its comparison (a
  limit, `set_back_dominance_reversed`) tells nothing;
- `ComponentCostFunction`, the graph's default cost, passes on the tolerance of the one component
  it reads;
- `CompositionCostFunction` passes on the tolerance of its one nonzero cost among zero costs, and
  tells nothing when two components or more have a cost that is not zero: each dominance holds
  within its tolerance, but the rounding of the sum, which grows with the costs' magnitudes, may
  break the promise by more than the ulp the container allows. Declare a tolerance for such a model
  yourself when you know one.

So the default model (`presets::add_cost_resource`, the graph's default cost and dominance), the
VRP example and the Python graphs have their promise without a line of code, once they keep their
labels in a `LabelList` in cost order (below). A declaration comes first. A function derived from
`CompositionDominanceFunction` infers nothing, since it may test
otherwise; one whose test is as strict, or stricter, overrides `requires_component_dominance()` to
return `true`. Likewise a class derived from `ValueDominanceFunction`, `ComponentCostFunction` or
`CompositionCostFunction` passes on no promise. A cost function of your own that declares
`CostKind::Value` must return exactly the value: the inference relies on it. A single-resource
dominance function of your own declares `value_order_tolerance()` when its dominance implies
`a.get_value() <= b.get_value() + eps`. `RCSPP_VERIFY_COST_ORDER` checks an inferred promise as it
does a declared one, and its message says which it was.

**Dominance keys.** In cost order, a list can also keep, beside each label's cost, the values of a
few components the model names, and refuse a pair on them without reading the stored label: most
pairs on a hard instance are refused by the time alone. The model names the components; it states
no rule. A key holds a copy of the component's value, and the list asks the node's own dominance
function of that component about the two copies (`check_dominance` forward,
`check_back_dominance` backward), so a key works with any dominance function, built-in or your
own, and can be useless but never wrong:

<!-- docs-check: skip -->

```cpp
// The components, numbered as dominance_ignored_components numbers them: by type, in the order
// of the ResourceGraph's type parameters, then in registration order. Here 0 is the cost, 1 the
// time and 2 the load, all RealResource.
using List = LabelList<ResourceTypeComposition<RealResource>>;
auto result = graph.solve<strategy::Pulling>(
    AlgorithmParams<List>(List(LabelOrder::Cost, /*key_components=*/{1, 2})));
```

- **When it is exact.** A key refuses a pair when the component's own dominance refuses it, which
  refuses the label's dominance when the composition's dominance needs every component's
  (`requires_component_dominance()`, which `CompositionDominanceFunction` declares, and which a
  derived function as strict or stricter declares by overriding it). When the composition's
  dominance says false, the keys refuse nothing and every pair is compared in full.
- **What a key can hold.** A value of at most 8 bytes that is trivially copyable, as a
  `NumericalResource`'s is (`detail::kFitsInDominanceKey`). A set or bitset, such as the ng memory,
  cannot be a key. A key naming a component the model does not have, or one whose value does not
  fit, throws `std::invalid_argument` when the first label is stored; keys in storing order, more
  than `kMaxDominanceKeys` (2, or `RCSPP_MAX_DOMINANCE_KEYS`) or a component named twice throw when
  the list is built.
- **How a key calls its function.** A key on an exact `ValueDominanceFunction` runs that
  function's own `check_dominance` without the vtable; with at most two keys, both on
  `ValueDominanceFunction`, a scan picks the code for their value types once, when it starts. A key
  on any other function calls it through the vtable.
- **After the keys.** When the composition's dominance is exactly `CompositionDominanceFunction`, a
  pair every key lets through is compared on the other components only, those whose cost is their
  value last: a key is the component's own test, on the same values, so the component would pass
  again. Under any other composition dominance it is compared in full.
- **Cost.** A list with keys keeps them in a vector beside its entries: 8 bytes a label per key
  slot (`kMaxDominanceKeys` of them, 16 bytes by default). A list without keys keeps its 16-byte
  entries and pays nothing. `RCSPP_VERIFY_COST_ORDER` compares every pair a key refuses, and every pair compared on the
  other components only, in full, and throws `std::logic_error` on a difference.

Choose components that refuse most pairs: the time, then the load, on a vehicle routing pricing
problem. Keys are not available in Python yet.

**Choosing it.** A `LabelList` in storing order stays the container a search uses when none is
given. A model chooses the cost order through its params' container, in C++
(`AlgorithmParams<LabelList<R>>(LabelList<R>(LabelOrder::Cost))`, which leaves the algorithm's type
as it is), and in Python on the params:

<!-- docs-check: skip -->

```python
params = rcspp.graph.AlgorithmParams()
params.label_container = rcspp.graph.LabelContainer.CostOrdered
result = graph.solve("pulling", params=params)
```

`BucketAlgorithmParams` keep `LabelBuckets`, and a solve with them refuses another
`label_container`. Without a promise the list in cost order tests every stored label, as in storing
order, and on the nurse pricing problems of rcspp-benchmark it was not slower: in cost order a scan
meets a dominating label sooner, so it made fewer tests.

## How the labelling algorithms are built

Every exact labelling search (`Simple`, `AStar`, `Pushing` and `Pulling`, in every direction) and
every heuristic (`Greedy`, `BoundGuidedGreedy`, `Tabu`, `ImprovingTabu`, `DominanceDive`,
`DominanceTabu` and `DominanceImprovingTabu`, forward or backward; `DominanceDive` bidirectionally
too) runs on one kernel, in `cpp/rcspp/algorithm/labelling/`. A strategy is not a class with its own loop but a
*descriptor*: a struct in `rcspp::strategy` that names its parts. The parts a descriptor may name
are public, in `rcspp::parts`; the code that runs them is internal (`rcspp::detail`). Only
`Diversification` keeps a class of its own, which solves an inner strategy again and again.

- **The search** holds one direction's labels and is the only code that extends them. Extending a
  label along an arc checks that the arc mask leaves the arc in and that the arc is reachable,
  extends the label, tests its feasibility, asks the admission rule, and stores the new label and
  hands it to the schedule. Every outcome (masked, unreachable, infeasible, rejected, accepted)
  goes to the search's observer, which by default records nothing.
- **Admission** decides whether a new label is kept at its node. `parts::DominanceAdmission` reads
  its rule from the params (`admission_rule`): exact dominance, which keeps a label no label at its
  node dominates and evicts those it dominates; `Relaxed`, the same over the components a
  `DominanceMask` leaves in; `KBest`, exact dominance and then at most k labels at each node, the
  cheapest. `parts::AdmitAll`, a heuristic's, keeps every feasible label. A rule says whether it is
  exact (`is_exact(context)`); one that is not loses the proof.
- **Retention** decides where kept labels live. `parts::KeepAtNodes` keeps them in their node's
  container until dominated or until the solve ends, when the labels at the end nodes are read as
  the solutions. `parts::KeepWhileWaiting`, a heuristic's, stores none at the nodes: a path is recorded
  when its end-node label is taken, and each label is released once extended, living on through
  its reference count while a label extended from it waits.
- **Schedules** decide the order labels are taken in. `parts::FifoSchedule` (`Simple`) hands them
  out first in, first out; `parts::BestFirstSchedule` (`AStar`) lowest cost plus completion bound
  first; `parts::SweepSchedule` (`Pushing`) node by node; `parts::PullSchedule` (`Pulling`) visits
  one node at a time and pulls into it from its neighbours; `parts::DepthFirstSchedule` (the
  heuristics) depth first, a label's children placed together once it is extended and handed out
  next, by its key (`CostKey`, or `CostPlusBoundKey` for `BoundGuidedGreedy`), after its filter
  (`TabuChildFilter` for the tabu searches) has released some. A label schedule
  (`parts::LabelSchedule`: FIFO, best-first, the sweep, depth-first) hands the step one label,
  which it extends along every arc leaving its node. A pulling schedule
  (`parts::PullingSchedule`: `PullSchedule`) has the step visit one node and extend into it the
  labels waiting at its predecessors. A schedule also applies the per-node quota
  (`max_extended_labels_per_node`) and trims itself under memory pressure. What it cuts is stored
  aside for the next phase in a single-direction search, and abandoned (left in its container,
  never extended, and counted) on a side of a bidirectional one, which runs one phase.
- **The take rule** is the checks a label goes through when it is taken, written once for every
  search. First come those whose answer can change while the label waits: dominated since it was
  queued, the prune against the best cost found so far (`prune_by_incumbent`). Then come those
  whose answer is fixed when the label is created: a label at an end node lowers that best cost and may be recorded;
  one of infinite cost is dropped; with `prune_by_threshold`, so is one whose cost plus its
  completion bound reaches the upper bound; on a side of a bidirectional search, one past the
  half-way point is kept but not extended.
- **The step** is one unit of a search's work: take a label, run the take rule, then extend the
  label along every arc its direction walks, or drop it as the rule says. With a pulling
  schedule, it pulls into the next node and runs the rule on each new label. A heuristic's step
  also places the children just pushed and releases the label it extended.
- **The completion bound** (`compute_completion_bound`) is one Bellman–Ford run over the arcs' shares of
  the cost, from the end nodes: A\*'s order, `BoundGuidedGreedy`'s, the incumbent prune and the
  threshold prune read it. It is computed at the start of a solve when something reads it. A prune
  adds it only when it is valid: the cost is additive and no arc adds less than its share
  (`find_share_shortfall`, which runs the extension on pairs of the model's arcs).
- **Arc masks.** `Algorithm::set_arc_mask` hands every later solve an `ArcMask`: its hard arcs are
  never extended along, its soft arcs only as the schedule allows (the tabu searches' tabu arcs).
  A mask that is not all open costs the solve its proof, a soft-only one included.
- **Drivers** (`parts::Driver`) run a search several times in one solve, each run up to `max_phases`
  phases, changing it between runs: `TabuEpisodes` and `ImprovingTabuEpisodes` are the tabu
  searches'. A driven strategy never searches bidirectionally.
- **The proof record** says whether a result is a proof (`SolveResult::proven`) and, if not, the
  first thing that lost it (`proof_lost_by`): a status other than `Complete`, otherwise the first
  loss recorded. That is an arc mask that is not all open (`ArcsMasked`; a soft-only mask too), an
  admission rule that is not exact (`RelaxedAdmission`) or the incumbent prune with no valid
  completion bound (`IncumbentPrune`), all recorded at the start of the solve; then a driver that
  changed the search (`HeuristicDriver`, when a tabu search first makes an arc tabu); then memory
  pressure (`MemoryPressure`, recorded when the solve ends, if it fired).
- **Three classes run the searches.** `LabellingAlgorithm` runs a single search, forward or
  backward: the loop, the memory checks and the phases. `Driven<LabellingAlgorithm, Driver>` runs
  it under a driver, run by run. `BidirectionalLabellingAlgorithm` runs two, one per direction,
  sharing one label pool and one best cost; its interleave (`parts::LeastWorkFirst`) takes the next
  unit of work from the side that has tried fewer extensions, and the join pairs the two halves at the
  end. `create_algorithm<Strategy>(params)` builds the one `params.direction` asks for, from the
  parts the descriptor names in each direction.

### Every strategy as an assembly

| Strategy | Directions | Schedule (key, filter) | Admission | Retention | Driver | Proven when it completes and |
|---|---|---|---|---|---|---|
| `Simple` | all three | `FifoSchedule` | `DominanceAdmission` | `KeepAtNodes` | none: the phases | nothing was lost |
| `AStar` | all three | `BestFirstSchedule` (`CostPlusBoundKey`) | `DominanceAdmission` | `KeepAtNodes` | none | nothing was lost |
| `Pushing` | all three | `SweepSchedule` | `DominanceAdmission` | `KeepAtNodes` | none | nothing was lost |
| `Pulling` | all three | `PullSchedule` | `DominanceAdmission` | `KeepAtNodes` | none | nothing was lost |
| `Greedy` | forward, backward | `DepthFirstSchedule` (`CostKey`, `KeepAllChildren`) | `AdmitAll` | `KeepWhileWaiting` | none | nothing was lost: it tried every path |
| `BoundGuidedGreedy` | forward, backward | `DepthFirstSchedule` (`CostPlusBoundKey`, `KeepAllChildren`) | `AdmitAll` | `KeepWhileWaiting` | none | as `Greedy` |
| `Tabu` | forward, backward | `DepthFirstSchedule` (`CostKey`, `TabuChildFilter`) | `AdmitAll` | `KeepWhileWaiting` | `TabuEpisodes` | no arc was ever tabu: no path exists |
| `ImprovingTabu` | forward, backward | the same | `AdmitAll` | `KeepWhileWaiting` | `ImprovingTabuEpisodes` | its first dive found no path |
| `DominanceDive` | all three | `DepthFirstSchedule` (`CostKey`, `KeepAllChildren`) | `DominanceAdmission` | `KeepAtNodes` | none | nothing was lost |
| `DominanceTabu` | forward, backward | `DepthFirstSchedule` (`CostKey`, `TabuChildFilter`) | `DominanceAdmission` | `KeepAtNodes` | `TabuEpisodes` | as `Tabu`, and nothing else was lost |
| `DominanceImprovingTabu` | forward, backward | the same | `DominanceAdmission` | `KeepAtNodes` | `ImprovingTabuEpisodes` | as `ImprovingTabu`, and nothing else was lost |
| `Diversification<Inner>` | forward | its own loop, solving `Inner` under a hard mask | `Inner`'s | `Inner`'s | its loop | `is_optimal()` answers `false`, and `proven` is always false: its status is never `Complete` |

A bidirectional search runs the strategy's parts on each side, with the admission rule read on
both, and joins them; it is proven when it completes and nothing was lost.

`Simple` names only its schedule; every other part is the exact search's:

<!-- docs-check: file-scope -->

```cpp
namespace my {
// strategy::Simple, as the library writes it.
struct Simple {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::FifoSchedule<ResourceType>;
};
}  // namespace my
```

## A strategy of one's own

A search the library does not name is a descriptor of your own, solved as a built-in strategy is:
`graph.solve<MyStrategy>(params)`. There are two ways to make one:

- **Combine the library's parts.** Most new searches are a new combination of the parts that
  exist: another schedule, another admission rule, a driver. Nothing new is written but the
  descriptor, and every part keeps the guarantees it was written and tested for.
- **Write a part of your own.** When no library part does what you need, write that part, and
  combine it with the library's others. A part is a small class with a fixed interface (a
  concept), and a few rules the compiler cannot check (the contract, below).

For a walkthrough that builds strategies one part at a time on one graph, with what each change
does to the answer, the work and the proof, see
[Building a strategy from the kernel's parts](custom-strategies.md). This section is the
reference. Start from the first route; write a part only for the decision no library part makes:

| To change… | Member | Library parts | Write your own when… |
|---|---|---|---|
| the order labels are taken in | `schedule` (or its key) | `FifoSchedule`, `BestFirstSchedule<R, Key>`, `SweepSchedule`, `PullSchedule`, `DepthFirstSchedule<R, Key, Filter>`; keys `CostKey`, `CostPlusBoundKey` | the order is none of these: often a key is enough |
| which children a dive keeps | the depth-first schedule's filter | `KeepAllChildren`, `TabuChildFilter` | a dive should skip some children for another reason |
| which labels a node keeps | `admission` | `DominanceAdmission` (reads `admission_rule`), `AdmitAll` | the rule is not dominance, `Relaxed` or `KBest` |
| where labels live | `retention` | `KeepAtNodes`, `KeepWhileWaiting` | rarely: these two cover storing and not storing |
| several runs in one solve | `driver` | `TabuEpisodes`, `ImprovingTabuEpisodes` | the runs change the search in another way |
| watching the extensions | `observer` | `NoObserver` | you want to count or log them |

### Combining the library's parts

Every member but the schedule is optional. The member templates (`schedule`, `admission`,
`retention`, `observer`) are given the resource type and the direction, so a strategy can choose a
different part forward and backward, and a bidirectional search gets a different part on each
side; `interleave` and `driver` are plain types. A plain `using admission = ...;` (or retention,
observer) is refused at compile time: it would not be read.

| Member | What it decides | Built in (`rcspp::parts`) | Concept |
|---|---|---|---|
| `schedule<ResourceType, Direction>` | the order labels are taken in, the per-node quota, the trim under memory pressure (required) | `FifoSchedule`, `BestFirstSchedule<R, Key>` with `CostKey` or `CostPlusBoundKey`, `SweepSchedule`, `PullSchedule`, `DepthFirstSchedule<R, Key, Filter>` with `KeepAllChildren` or `TabuChildFilter` | `Schedule`, and either `LabelSchedule` (hands the step one label at a time) or `PullingSchedule` (one node at a time, as `PullSchedule` does) |
| `admission<ResourceType, Direction>` | whether a new label is kept at its node | `DominanceAdmission` (default), `AdmitAll` | `Admission` |
| `retention<ResourceType, Direction>` | where kept labels live, as `template <typename ContainerType> using type` (`Retain<RetentionTemplate>` names a library one) | `KeepAtNodes` (default), `KeepWhileWaiting` | `Retention` |
| `observer<ResourceType, Direction>` | told of every extension | `NoObserver` (default) | `Observer` |
| `interleave` | which side of a bidirectional search works next | `LeastWorkFirst` (default) | `Interleave` |
| `driver` | runs the search several times in one solve, changing it between runs (forward or backward; not bidirectionally) | none (default: one run, of up to `max_phases` phases), `TabuEpisodes`, `ImprovingTabuEpisodes` | `Driver` |
| `backward`, `bidirectional` | whether the strategy searches in that direction | `true` (default) | |

**What each part reads, and needs from the others.** The concepts check each part alone. These
rules are about how they combine:

- `DominanceAdmission` reads `admission_rule`; `AdmitAll` ignores it, and building such a strategy
  under `Relaxed` or `KBest` logs a warning. A dive reads `KBest` or `Relaxed` only with
  `DominanceAdmission`, as `DominanceDive` does.
- Only `TabuChildFilter` reads soft arcs. A tabu driver makes arcs soft, so it needs that filter:
  with another schedule, each episode would find the same path.
- `KeepWhileWaiting` records a path when its end-node label is taken and stores nothing at the
  nodes, so a bidirectional search has nothing to join: such a strategy declares
  `bidirectional = false`. `KeepAtNodes` reads the paths from the end nodes when a run ends, so
  `max_solutions` stops such a search only at the end.
- A strategy with a driver never searches bidirectionally. `reseed()` empties the nodes, so
  dominance holds within one run only.
- With `DominanceAdmission`, a child is admitted before a depth-first schedule's filter sees it:
  a child the filter then drops may already have evicted a sibling it dominates.
- `CostPlusBoundKey` makes the search compute the completion bound. With a negative-cost cycle in
  the graph with the resource constraints dropped, the bound is −∞, its term in the key is 0,
  and the order is by cost alone.
- `AdmitAll` with a first-in, first-out or best-first schedule and no budget tries every path.
- `DepthFirstSchedule` works with `KeepAtNodes`: a child its filter drops is erased from its node.
- What each part costs the proof: `AdmitAll` nothing (it keeps every label dominance keeps); an
  admission rule that is not exact, a mask with any arc masked, and a driver that calls
  `lose_proof` make the result not a proof (`ProofLoss`).

This strategy takes labels best first forward and first in, first out backward; a bidirectional
solve then runs a best-first forward side and a FIFO backward side:

<!-- docs-check: file-scope -->

```cpp
struct BestFirstForward {
        template <typename ResourceType, typename Direction>
        using schedule = std::conditional_t<Direction::backward, rcspp::parts::FifoSchedule<ResourceType>,
                                            rcspp::parts::BestFirstSchedule<ResourceType>>;
};
```

Swapping a schedule's key changes its order. With `CostKey`, the best-first schedule takes the
cheapest label first (uniform-cost search). It is exact, as every order is with dominance and no
budget; under a time limit it stops with other paths than FIFO or A\* would:

<!-- docs-check: file-scope -->

```cpp
struct UniformCost {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::BestFirstSchedule<ResourceType, rcspp::parts::CostKey>;
};
```

This one is a dive: depth first, keeping every feasible label until it is extended, and storing
none at the nodes. It is `strategy::Greedy`, written out:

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

With `max_solutions = k`, this one returns the k cheapest feasible paths, including paths
dominance would discard. Best first by cost plus completion bound, with no dominance, it takes the
end-node labels in order of cost, as long as the bound is finite (no negative-cost cycle in the
graph with the resource constraints dropped) and the cost is additive. Without
`prune_by_threshold` and a tight `upper_bound`, its memory grows with the number of paths:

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

`Tabu`'s parts with `BoundGuidedGreedy`'s key give a bound-guided tabu search, meant with
`prune_by_threshold`. It is not a library strategy: on fixed duals (25 pricing graphs, 100
episodes) it found a cheaper best column than Tabu on 8 graphs, and the same one, a little more
slowly, on the others. Swap the driver for `ImprovingTabuEpisodes` to guide ImprovingTabu:

<!-- docs-check: file-scope -->

```cpp
struct BoundGuidedTabu {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::DepthFirstSchedule<ResourceType, rcspp::parts::CostPlusBoundKey,
                                                          rcspp::parts::TabuChildFilter>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        using driver = rcspp::parts::TabuEpisodes;
};
```

`strategy::Diversification<Inner>` takes any strategy that searches forward as its inner one, a
strategy of one's own included:

<!-- docs-check: file-scope -->

```cpp
using DiverseDives = rcspp::strategy::Diversification<rcspp::strategy::DominanceDive>;
using DiverseTabuSearches = rcspp::strategy::Diversification<rcspp::strategy::Tabu>;
```

### Writing a part of one's own

**What a part is given.** The parts that run during a search take the search's context,
`rcspp::parts::SearchContext<ResourceType>`. A part reads its fields and changes none of them:

| Field | What it holds |
|---|---|
| `graph` | the graph being solved |
| `params` | the algorithm's params (`seed` included) |
| `upper_bound` | the cost upper bound the solve was given; it does not change |
| `incumbent` | the cost of the cheapest path found so far (the take rule lowers it) |
| `quota` | the per-node quota, `max_extended_labels_per_node` (memory pressure lowers it) |
| `completion_bound` | the completion bound; read it only if the schedule says `reads_completion_bound` (its key does), since the search computes it only then |
| `arc_mask` | the arc mask, or null: every arc open |
| `pool` | the label pool: a schedule releases a label through `pool->release_with_ref_count(label)`, and nothing else |

**The contract.** `create_algorithm` checks every part of a descriptor against its concept before
it builds anything, and names the first that fails. These rules the concepts cannot check are part
of the contract:

- **An admission rule says whether it is exact.** `is_exact(context)` answers `true` only for a
  rule that keeps every label exact dominance keeps; a search whose rule is not exact is not a
  proof. It says whether it reads `admission_rule`, with
  `static constexpr bool reads_admission_rule`.
- **A schedule loses no label without a trace.** Every label pushed is handed out; released
  because it was found dominated, or evicted; stored aside through `parts::StoredAsideLabels`, so
  that it waits again in the next phase and the status reads it (or, on a bidirectional side,
  abandoned and counted); or released under memory pressure, which the solve reports.
- **A part touches only what its interface gives it.** An admission rule reads and evicts through
  the node view (`is_dominated`, `evict_dominated_by`, `size`); a schedule releases through the
  pool and erases through the callable it is handed, which takes the `parts::StoredLabel` the
  schedule holds (`erase(stored)`). The reference counts depend on it.
- **A child filter that drops children loses the proof, and nothing records it.** The library's
  filters are safe: `KeepAllChildren` drops nothing, and `TabuChildFilter` drops only children
  reached along a soft arc, which already marks the result as not a proof. Pair a filter of your
  own with a driver that calls `lose_proof`, or the result of a complete solve reads as a proof.
- **A part that draws random numbers seeds from `params.seed`** and does not use the standard
  distributions (`std::uniform_int_distribution` and the others), which draw differently on each
  standard library: a solve must give the same result on every platform.

**An admission rule** decides whether a new label is kept at its node (concept `Admission`). This
one keeps Simple's order and keeps at most three labels per node. It is not exact, and says so:

<!-- docs-check: file-scope -->

```cpp
struct AtMostThree {
        static constexpr bool reads_admission_rule = false;
        static bool is_exact(const rcspp::parts::AdmissionContext& /*context*/) { return false; }

        template <typename ResourceType, typename NodeView>
        bool admit(const rcspp::Label<ResourceType>& candidate, NodeView& node,
                   const rcspp::parts::AdmissionContext& /*context*/) const {
            if (node.is_dominated(candidate) || node.size() >= 3) {
                return false;
            }
            node.evict_dominated_by(candidate);
            return true;
        }
};

struct SimpleAtMostThree {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::FifoSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = AtMostThree;
        static constexpr bool bidirectional = false;  // forward and backward only
};
```

**A key** orders a best-first or depth-first schedule: lowest first. It is a function of the label
and the context, and says whether it reads the completion bound. This one weights the bound
twice, as weighted A\* does, to head for the end nodes faster. A bound weighted twice is no longer
a lower bound on the cost still to pay, but nothing the search proves reads the key: with
dominance and no budget the search stays exact, only its order (and so the paths a budget stops
at) changes. Use the bound's `order_term`, which is 0 where the bound is −∞:

<!-- docs-check: file-scope -->

```cpp
struct CostPlusTwiceBound {
        static constexpr bool reads_completion_bound = true;

        template <typename ResourceType>
        double operator()(const rcspp::Label<ResourceType>& label,
                          const rcspp::parts::SearchContext<ResourceType>& context) const {
            return label.get_cost() + 2.0 * context.completion_bound->order_term(label);
        }
};

struct WeightedAStar {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::BestFirstSchedule<ResourceType, CostPlusTwiceBound>;
};
```

**A child filter** decides which of a label's children a depth-first schedule keeps (concept
`ChildFilter`). The schedule calls `select(children, rejected, context)` once the label has been
extended along every arc, with the children the admission rule kept, in the order of their arcs;
`select` moves those to drop to `rejected`, and leaves the others in order. A dropped child is
erased and released: it is lost for the rest of the run. This one keeps the two cheapest
children. It drops children for a reason of its own, so its strategy names a driver that records
the loss of proof:

<!-- docs-check: file-scope -->

```cpp
#include <algorithm>

struct TwoCheapestChildren {
        template <typename ResourceType>
        void select(std::vector<rcspp::parts::StoredLabel<ResourceType>>& children,
                    std::vector<rcspp::parts::StoredLabel<ResourceType>>& rejected,
                    const rcspp::parts::SearchContext<ResourceType>& /*context*/) const {
            if (children.size() <= 2) {
                return;
            }
            std::vector<double> costs;
            for (const auto& child : children) {
                costs.push_back(child.label->get_cost());
            }
            std::nth_element(costs.begin(), costs.begin() + 1, costs.end());
            const double second_cheapest = costs[1];
            std::vector<rcspp::parts::StoredLabel<ResourceType>> kept;
            for (const auto& child : children) {
                if (kept.size() < 2 && child.label->get_cost() <= second_cheapest) {
                    kept.push_back(child);
                } else {
                    rejected.push_back(child);
                }
            }
            children = std::move(kept);
        }
};

struct RecordsTheLossOfProof {
        explicit RecordsTheLossOfProof(const rcspp::AlgorithmBaseParams& /*params*/) {}

        template <typename SearchType>
        bool begin(SearchType& search) {
            search.lose_proof(rcspp::ProofLoss::HeuristicDriver);
            return true;
        }

        template <typename SearchType>
        bool after_run(SearchType& /*search*/, size_t /*number_of_runs*/) {
            return false;  // one run
        }
};

struct NarrowDive {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::DepthFirstSchedule<ResourceType, rcspp::parts::CostKey,
                                                          TwoCheapestChildren>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        using driver = RecordsTheLossOfProof;
};
```

**A schedule** hands the step the labels in its order (concepts `Schedule` and `LabelSchedule`).
The step calls `initialize` at the start of each solve, `push` for each label kept, and `next`
for the next label to extend; `size` is how many wait. The per-node quota, the phases and the trim
under memory pressure are the schedule's too, and `parts::PerNodeQuota` and
`parts::StoredAsideLabels` do most of that work. This one takes labels last in, first out. It
hands each label out as it comes, so it does not place children together (`PlacesChildren`, which
is for schedules that order a label's children with each other, such as `DepthFirstSchedule`):

<!-- docs-check: file-scope -->

```cpp
#include <deque>

template <typename ResourceType>
class LastInFirstOut {
    public:
        using Stored = rcspp::parts::StoredLabel<ResourceType>;
        using Context = rcspp::parts::SearchContext<ResourceType>;

        void initialize(Context& context) { taken_.reset(context.graph->get_number_of_nodes()); }

        void push(const Stored& stored) { stack_.push_back(stored); }

        [[nodiscard]] size_t size() const { return stack_.size(); }

        Stored next(Context& context) {
            while (!stack_.empty()) {
                const Stored stored = stack_.back();
                stack_.pop_back();
                if (stored.label->dominated) {  // evicted since it was pushed
                    context.pool->release_with_ref_count(stored.label);
                    continue;
                }
                if (taken_.try_take(stored.label->get_end_node()->pos(), *context.quota)) {
                    return stored;
                }
                stored_aside_.store_aside(context, stored);  // over the per-node quota
            }
            return {};  // none left
        }

        void prepare_next_phase(Context& /*context*/) {
            taken_.restart();
            stored_aside_.restore_into([this](const Stored& stored) { push(stored); });
        }

        void trim(Context& context, size_t limit) {  // under memory pressure
            const size_t keep = limit * context.graph->get_number_of_nodes();
            while (stack_.size() > keep) {  // the oldest first
                const Stored stored = stack_.front();
                stack_.pop_front();
                if (stored.label->dominated) {
                    context.pool->release_with_ref_count(stored.label);
                } else {
                    stored_aside_.store_aside(context, stored);
                }
            }
        }

        template <typename EraseCallable>
        void release_stored_aside(Context& context, const EraseCallable& erase) {
            stored_aside_.release(context.pool, erase);
        }

        void clear() {
            stack_.clear();
            stored_aside_.clear();
            taken_.restart();
        }

    private:
        std::deque<Stored> stack_;
        rcspp::parts::StoredAsideLabels<ResourceType> stored_aside_;
        rcspp::parts::PerNodeQuota taken_;
};

struct LastInFirstOutSearch {
        template <typename ResourceType, typename Direction>
        using schedule = LastInFirstOut<ResourceType>;
};
```

**A driver** runs the search several times in one solve (concept `Driver`). It is built from the
params. `begin(search)` is called at the start of each solve and returns whether to run at all;
`after_run(search, number_of_runs)` is called after each run and returns whether to run again.
Between them it reads how the run ended (`search.last_run()`, a `parts::RunEnd`):

- whether it recorded a path (`recorded`), with the path's cost and arcs, and whether the path
  was new;
- whether no label was left (`exhausted`);
- whether labels the per-node quota or memory pressure stored aside were left after the last
  phase (`ended_with_stored_aside`).

A run with none of these was stopped by the time limit, an interrupt or the memory limit. The
driver may change the search: use an arc mask of its own (`use_arc_mask`, which replaces the mask
`Algorithm::set_arc_mask` set; copy `get_arc_mask()` into it to keep the caller's hard arcs), end
each run at its first path (`end_runs_at_end_node`), or start the next run from the start labels
(`reseed`). A driver that changes the search loses the proof, and says so with
`lose_proof(rcspp::ProofLoss::HeuristicDriver)`. A run counts no iterations: a driver that reads
`max_iterations` counts its runs against it. This one runs a dive until it finds nothing, masking
each path it finds:

<!-- docs-check: file-scope -->

```cpp
struct MaskEachPath {
        explicit MaskEachPath(const rcspp::AlgorithmBaseParams& /*params*/) {}

        template <typename SearchType>
        bool begin(SearchType& search) {
            mask.reset(search.graph().get_arc_id_bound());
            search.use_arc_mask(&mask);
            search.end_runs_at_end_node();
            return true;
        }

        template <typename SearchType>
        bool after_run(SearchType& search, size_t /*number_of_runs*/) {
            if (!search.last_run().recorded) {
                return false;  // nothing left to find
            }
            search.lose_proof(rcspp::ProofLoss::HeuristicDriver);
            for (const size_t arc_id : search.last_run().arc_ids) {
                mask.set(arc_id, rcspp::ArcMask::State::Hard);
            }
            search.reseed();
            return true;
        }

        rcspp::ArcMask mask;
};

struct DiveEachPathOnce {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::DepthFirstSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using admission = rcspp::parts::AdmitAll;
        template <typename ResourceType, typename Direction>
        using retention = rcspp::parts::Retain<rcspp::parts::KeepWhileWaiting>;
        using driver = MaskEachPath;
        static constexpr bool backward = false;
};
```

`strategy::Tabu` is such a strategy: Greedy's parts, with `parts::TabuChildFilter` as the
schedule's filter and `parts::TabuEpisodes` as its driver, which makes each path's arcs soft
between episodes. `strategy::ImprovingTabu` names `parts::ImprovingTabuEpisodes` instead.

**An observer** is told of every extension, with its outcome (concept `Observer`): masked,
unreachable, infeasible, rejected by the admission rule, or accepted. It changes nothing. This one
logs the extensions the admission rule rejects:

<!-- docs-check: file-scope -->

```cpp
struct LogRejections {
        template <typename ResourceType>
        void on_extension(const rcspp::Label<ResourceType>& /*label*/, const rcspp::Arc<ResourceType>& arc,
                          rcspp::parts::ExtensionOutcome outcome) {
            if (outcome == rcspp::parts::ExtensionOutcome::Rejected) {
                LOG_DEBUG("an extension along arc ", arc.id, " was rejected\n");
            }
        }
};

struct SimpleLoggingRejections {
        template <typename ResourceType, typename Direction>
        using schedule = rcspp::parts::FifoSchedule<ResourceType>;
        template <typename ResourceType, typename Direction>
        using observer = LogRejections;
};
```

**A retention** decides where kept labels live (concept `Retention`). `KeepAtNodes` and
`KeepWhileWaiting` cover the two cases a search needs, storing the labels at their nodes or
storing none, so a strategy rarely needs another; one that does says when it records a path
(`records_at_take`) and whether the step releases each label it takes (`releases_taken_labels`,
which needs `records_at_take`).

### Testing a strategy

**An exact strategy.** `rcspp::test_support::optimum_problem<Strategy>(graph, params)`
(`rcspp/test_support/optimum_problem.hpp`) solves `graph` with the strategy in every direction it
searches, and returns `""` when each finds forward Simple's optimum (or, like it, nothing) along
paths that replay through the model, and otherwise what went wrong first. An exact strategy must
pass on every model:

<!-- docs-check: skip -->

```cpp
EXPECT_EQ(rcspp::test_support::optimum_problem<BestFirstForward>(graph, params), "");
```

**A heuristic.** It may miss the optimum, so test what it promises instead:

- every path it returns replays through the model (`rcspp::test_support::path_problem(graph,
  solution)` returns `""`);
- `result.proven` is false whenever it lost something (a rule that is not exact, a driver that
  changed the search, a filter that dropped children);
- under a budget, the status is `truncated` and the paths still replay;
- a direction it refuses throws `std::invalid_argument` when the algorithm is built.

### Naming a strategy in the library

A strategy that belongs in the library is one more descriptor in
`cpp/rcspp/algorithm/strategies.hpp`, and these places:

- its doc comment there: what it is, the directions it searches, its budget, when its result is a
  proof;
- tests: `optimum_problem` for an exact one, the heuristic checks above for a heuristic, and, for a
  heuristic, a measurement against the strategy it would replace, with its pass condition written
  down first;
- this page: "Choosing an algorithm", the direction table under "Search directions", "Every
  strategy as an assembly", and a short section;
- `CHANGELOG.md`;
- in Python, if it should be reachable from there: a `SolverAlgorithm` value and its entry in the
  dispatch table (`python/bindings/graph_impl.hpp`); the enum's `.value(...)` and the docstrings
  that list the algorithms (`python/bindings/graph.cpp`); the name in `_ALGORITHM_MAP`
  (`python/src/rcspp/graph.py`); the stub (`python/src/rcspp/_core/graph.pyi`); and a test in
  `tests/python/`. A new value goes at the end, and a retired one is never reused.

### What stays internal

The take rule, the step, the classes that run the searches, the completion bound, the half-way
point and its checks, and the join are the same for every strategy, and are where correctness
lives; they are not parts, and a strategy cannot replace them.

**From Python.** A descriptor is a C++ type, so a strategy of your own is a C++ strategy. Python
offers the library's strategies by name.
