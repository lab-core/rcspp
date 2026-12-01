# Pricing schedule: the steps (`T-2.1`)

Each feature designed alone (`D-454`), in `pricing-schedule.md` §10's order; the frame, the contract (§3.1), the
shape (§3.2) and the rules (§3.3) are there. Points marked **proposed** wait for the user.

## Engine and binding needs (`T-2.9`)

What the schedule needs from the engine and the bindings, in one place. Who writes them: `Q-85` (the user asked the
colleague, 2026-11-30); the design assumes they exist.

**Proposed (`Q-88`, 2026-12-01): build on our stack, not on pamun1's.** The whole package side works on our stack
as it is: leaves call `ResourceGraph.solve` per call (`D-461`'s "until #120 merges"), the proof by today's rule,
`ResourceGraph.clone()` for parallel (#115 matters only for graphs with several sources), and per-call limits through
`AlgorithmParams` (a fresh algorithm per Python solve needs no `SolveLimitParams`). E1 and E2 become a small engine PR
on `main` (both stacks rebase on it; #83's kernel then carries the check, pamun1 to agree, `Q-85`). Waiting for
pamun1's stacks, as follow-ups that change no API: kept solvers (#120), `mode="resume"` (#120; `restart` until
then), the proof record of #83, the searches of #85 and #86.

| ID | need | for | details | depends on |
|---|---|---|---|---|
| E1 | a total cap on extended labels per solve; status `LabelLimit`; per-solve override | label limits and budgets, the tuner | §1.5, `D-453`, `F-191`, `F-198` (or `max_iterations` made fit) | #120 |
| E2 | a per-solve stop flag (an atomic read by `should_stop`, beside Ctrl-C); `Solver.stop()` or a stop token | `PricingParallel`'s stop rules | §3.4, `F-192` | #120 |
| E3 | resume a cut search: `Solver.resume(limits)`, the solutions kept, the reduced graph kept, the bidirectional join again | `PricingBudget(mode="resume")` | §2.4, `Q-81`, `F-194` | #120, #43 |
| E4 | merged, not new: #120 (`Solver`), #83 (`SolveResult.proven`), #115 (clone order), #119 (label reuse) | kept solvers, the proof, parallel clones | `F-190`, `F-193`, `F-195` | pamun1's stacks |
| - | idea, not planned: a randomized greedy (random tie-breaks) | diverse parallel copies | §1.7, `F-197` | - |

## Step 1: leaves and limits (2026-11-30)

### 1.1 Names (`D-12`, for the user)

| block | proposed name | why |
|---|---|---|
| leaf | `Search` | the existing alias `Search` (`graph_pricer.py:39`, the own-search callable) becomes `SearchFunction` |
| one after another | `Sequential` | `Sequence` would shadow `collections.abc.Sequence`, used across the package |
| together | `Parallel` | pairs with `Sequential` |
| budget, phase, the whole | `Budget`, `Phase`, `PricingSchedule` | |
| limits | `Limits` (`PricingLimits`, `D-460`) | one dataclass for every node |

Other sets, asked by the user (2026-11-30): names that show the blocks as one group. Words taken elsewhere: "node"
(graph nodes), "block" (a master's block, `pricer.py`'s `Pricer` doc), "stage" (`PricingStage`).

| set | leaf, in order, together, budget, phase, whole, base | for | against |
|---|---|---|---|
| A: `Pricing` prefix | `PricingSearch`, `PricingSequence`, `PricingParallel`, `PricingBudget`, `PricingPhase`, `PricingSchedule`, base `PricingElement` | the package's family (`PricingRequest`, `PricingResult`, `PricingStatus`); flat imports; no clash | long; `PricingSearch` next to `PricingStage` (the leaf replaces it) |
| B: a module as the group | `schedule.Search`, `.Sequence`, `.Parallel`, `.Budget`, `.Phase`, `.Schedule`, base `.Element` | short, reads well (`schedule.Sequence([...])`) | `Sequence` shadows `collections.abc.Sequence` once imported bare |
| C: `Step` suffix | `SearchStep`, `SequenceStep`, `ParallelStep`, `BudgetStep`, `PhaseStep`, `PricingSchedule`, base `ScheduleStep` | the suffix marks the group | "a parallel step" reads oddly |
| D: the first set (above) | `Search`, `Sequential`, `Parallel`, `Budget`, `Phase`, `PricingSchedule`, base to name | short | no group mark |

**Decided: A (`D-460`)**; with it `Limits` is `PricingLimits`. The names below in this file: set A.

### 1.2 The leaf

| field | what |
|---|---|
| what to run, one of | an algorithm with params and direction (today's `PricingStage`); a `SearchFunction` with `exact`; a hand-written `Pricer` |
| `limits` | §1.3 |
| `pricers` | which pricers it runs on; all by default (step 5) |

- **Proposed: the tree is a frozen description; the run's state lives outside it** (in the loop's runner): kept
  solvers, clones, a budget's current value. The same tree serializes, runs twice, goes to the tuner.
- **Proposed: one kept solver per leaf position and pricer graph** (per thread under `Parallel`): #120's `Solver`
  (`F-190`) reuses labels between solves (0.57 of the time in NurseScheduler's branch-and-price, #120); memory
  bounded by `max_retained_labels` (#119). Until #120 merges, `ResourceGraph.solve` per call, as today. The same
  leaf at two positions keeps two solvers (predictable; sharing by equal leaves is a later optimization).
- **Proposed: the proof read from the engine once #83 merges** (`SolveResult.proven`, `F-193`: masks, inexact
  admission, memory pressure, incumbent prune). The leaf's `exact` then matters only for a `SearchFunction`, or to
  forbid an exact algorithm from proving. Until then today's rule (`graph_pricer.py:360-379`: exact, `Complete`,
  no memory trim). To check at coding: `proven` is false for every heuristic that may miss a path.

### 1.3 Limits

`Limits(seconds=inf, labels=None, columns=None)`, taken by every node; heuristics' own counts (tabu's
`max_iterations`, episodes) stay in their params.

| unit | meaning | where it holds |
|---|---|---|
| `seconds` | wall clock | every node; noisy between machines (`D-451`) |
| `labels` | extended labels (`SolveResult.extended_labels`) | every node; machine-independent; needs the engine cap (§1.5) |
| `columns` | paths below the threshold returned | **proposed: leaves only** (the engine's `max_solutions`); composites cap through merge rules (`BestOverall(k)`), one way to do it |

- **Capping:** a node's limit is the smaller of its own and what its parent has left when it starts. Under
  `Sequential`, the parent's seconds and labels shrink as children spend them.
- **Proposed, under `Parallel`:** seconds are shared (one wall clock); labels go **per child** (each child gets
  what the parent has left at the start), since a total across threads needs a shared counter in the engine;
  documented.
- The loop gives the root what the run has left (`timeout_s`, as today).
- A `SearchFunction` gets `labels` and `columns` in `StageRequest` and must honor them. A hand-written `Pricer` gets
  them in `PricingRequest`, honored if it can: one that ignores labels never reports a label limit, so a label budget
  around it never escalates (safe).
- A cut leaf returns the columns found so far (valid), no proof, bound `-inf`.

### 1.4 How it ended: `PricingStatus`

**Proposed:** the status says how the search ended; whether columns came back is read from the columns.

| engine (`solve_result.hpp:18-25`) | pricing status | more time or labels help? |
|---|---|---|
| `Complete`, proven | `Optimal` (`Infeasible`: no path at all) | - |
| `Timeout` | `TimeLimit` (new) | more seconds |
| `LabelLimit` (new, §1.5) | `LabelLimit` (new) | more labels |
| `MaxSolutions` | `ColumnLimit` (new; columns came back) | - |
| `Complete` not proven (a heuristic ended), `Truncated`, `MemoryLimit` | `SolverLimit` | no |
| `Interrupted` | as today (Ctrl-C) | - |

- #49's rule, general: a budget escalates when no column came back and the status is `TimeLimit` or `LabelLimit`.
- A hand-written `Pricer` that answers `SolverLimit` stays valid; only proving statuses end the run (`D-74`).

### 1.5 The engine's label cap (`D-453`)

- **Fields:** `max_extended_labels` in `AlgorithmBaseParams` (no limit by default) and in `SolveLimitParams` (#120),
  which overrides it per solve, as `timeout_s` and `max_solutions` do; Python `AlgorithmParams.max_extended_labels`
  and `Solver.solve(..., max_extended_labels=)`.
- **Check:** in `should_end_loop` beside the time (`algorithm.hpp:646-649`): an integer compare on
  `number_of_extended_labels_` (`algorithm.hpp:410`, reset per solve at `:289`), cheaper than the timer read. The
  kernel checks before each label (#83), so it overshoots by at most one extension.
- **Status:** new `AlgorithmStatus::LabelLimit`, after `Timeout` in the status chain (`algorithm.hpp:217-229`).
- **Bidirectional:** both sides together; the join after an early stop as after a timeout (`join_after_early_stop`).
- **Heuristics:** on the kernel (#81-#87) greedy and tabu count labels too, so they get the cap (check at coding).
- **Same count, same labels** on one thread and the same graph: a reproducible budget.
- **Where:** on top of pamun1's #121 (it needs #120's `SolveLimitParams`); a small engine PR, ours or pamun1's
  (`Q-85`, the user asked the colleague; the design assumes the cap exists). With a resume (`Q-81`), the cap counts
  the labels of the call, not of the whole search.
- **What exists (`F-198`):** on the heuristics stack, `max_iterations` caps labels **taken** in a labelling search
  (`Simple`, `Pushing`, `AStar`, `Greedy`; both sides of a bidirectional one together), but nodes in `Pulling`,
  episodes in tabu, inner solves in `DiversificationSearch`; per phase; status `Truncated`, shared with other causes;
  not a per-solve limit of #120. A label budget could use it for labelling leaves (with a status of its own and a
  place in `SolveLimitParams`); the new cap gives one unit across every leaf, tabu included. To settle with the
  colleague (`Q-85`).

### 1.7 Randomness and seeds (`F-197`)

- Only the tabu searches draw random numbers: a `±1` jitter on each new tabu arc's tenure (`tabu_random_noise`, on by
  default) from `AlgorithmParams.seed` (0 by default; `tabu_list.hpp:34`, `:51`), bound in Python. Every other search
  is deterministic.
- So `Parallel` of the same tabu with seeds 1..k works today; a kept solver reseeds at each solve (#119). The jitter
  is small: the seeds may return mostly the same columns (a `Deduplicated` merge removes them). More diverse
  children: other directions (backward greedy and tabu, #86), tenures, `bound_guided_greedy`.
- Greedy has no seed: copies of it return the same paths. A randomized greedy (random tie-breaks, noise on the
  children's order) is an engine idea, not planned.

### 1.6 Decided

All of §1.2-§1.5 as proposed (`D-461`); names set A (`D-460`). Open: `Q-85` (who writes the label cap, and which form).

## Step 2: the budget (2026-11-30)

`PricingBudget(child, ...)`: gives `child` a limit and grows it, on the same duals, when the child stops on that
limit with no column; #49's rule (`pricing_budget.hpp`) made general.

### 2.1 Fields (proposed)

| field | what | default |
|---|---|---|
| `child` | any element but a phase (§2.6) | - |
| `start` | a `PricingLimits` of seconds and/or labels: the first attempt's | required |
| `growth` | the factor on every unit of `start` at each escalation; above 1 | 10 (#49) |
| `maximum` | a `PricingLimits`: the largest attempt, per unit | no limit |
| `at_maximum` | `"give_up"`, `"fail"` or `"unlimited"` (§2.3) | `"give_up"` |
| `carry_over` | `"keep"` (the next call starts from the last attempt's budget, #49's `sticky`) or `"reset"` | `"keep"` |
| `mode` | `"restart"` or `"resume"` (§2.4) | `"restart"` |

Plain fields, not rule objects (`D-458`): one method known (#49's); `at_maximum`, `carry_over`, `mode` are names the
tuner sees as categories. A rule object if a second growth method appears (additive, adaptive).

### 2.2 When it escalates

- The child returned no column, its status is `TimeLimit` or `LabelLimit`, and **the unit that stopped it is one the
  budget gives**. A time limit from a parent's remainder, or from the child's own smaller limit, is not the budget's:
  the attempt ends there, as the child answered (more of the budget's units would not help).
- Every unit of `start` grows together; each is capped by `maximum` and by the parent's remainder (`D-461`).
- In the same pricing call, on the same duals: no master solve between attempts (with no column the master would not
  change).
- Any other answer goes up as is: columns (the iteration progresses), a proof, `SolverLimit` (more time would not
  help, #49), `ColumnLimit`.

### 2.3 At the maximum

| `at_maximum` | when an attempt at `maximum` still stops on its limit with no column |
|---|---|
| `"give_up"` | answers as the child did: no column, no proof; the schedule goes on (the next sibling, the phase's rules); the run may end `NotProven`, which the exactness visitor reports |
| `"fail"` | the run stops with a new status, `ColumnGenerationStatus.PricingBudgetLimit` (the user's "fail if reached") |
| `"unlimited"` | one last attempt with no limit from the budget (the parent's still hold): finishes or is cut by the run's own `timeout_s` |

With `maximum` left unlimited (the default) the budget grows until an attempt is not cut: `at_maximum` never applies.

### 2.4 Restart or resume

- **`restart`:** each attempt runs the child again from the start. Works with any child. The attempts before the
  last cost up to `1/(growth-1)` of it.
- **`resume`:** each attempt continues the cut search; attempt k's limit is the same **total** as with restart
  (`start * growth^k`), so the knobs mean the same in both modes and only the cost differs (nothing repeated; small
  growth factors become free). Needs a resumable leaf: the engine's resume (`Q-81`) on a kept solver (#120). First
  version: a leaf only; the validation visitor refuses `resume` around a composite or a leaf that cannot resume
  (a `SearchFunction`, a hand-written `Pricer`). Composites later, if wanted.
- A paused search lives only within the call: at the call's end it is released (new duals make it stale).

### 2.5 Between calls

- `carry_over="keep"`: the next call starts from the last attempt's budget (#49: a hard iteration predicts hard ones);
  `"reset"`: from `start`.
- Reset to `start` in both modes when the pricing problem changes: an `on_converged` hook that continues the run, or
  `Pricer.update` (#49 resets on a convergence hook that changes the model).
- Proposed later, as a growth rule: shrink after a call that used little of its budget (adaptive both ways).

### 2.6 Placement and nesting

- **Not around a phase:** a budget acts within one call; a phase's time or label total over its iterations is a
  phase condition (step 4). The validation visitor refuses `PricingBudget(PricingPhase(...))` (with `Q-80`).
- Around a composite: `restart` reruns the whole composite with its limits as the parent's remainder.
- Nested budgets are allowed (an inner one escalates within the outer one's current attempt); the visitor warns when a
  child's own limit is below the budget's `start` (escalating could never reach it).
- A budget acts on its own subtree only, whatever its parent; a sibling can still end its escalation: under a
  `PricingParallel` that races (`FoundColumns(1)`), another child's columns stop it (§3.4).

### 2.7 Outputs and the tuner

- Per call, in the search details (`T-2.5`): attempts, the last attempt's limits, the time and labels of the cut
  attempts (the restart cost), whether `at_maximum` applied.
- Tuner knobs: `start` per unit, `growth`, `maximum` per unit (numbers); `at_maximum`, `carry_over`, `mode`
  (categories). Label units give reproducible escalations (`D-451`).
- Several pricers: a budget around one pricer's search escalates even when another pricer found columns this round;
  escalating only when the whole round is empty is a cross-pricer rule, left to step 5 (`Q-86`).

### 2.8 Decided

All of §2.1-§2.7 as proposed (`D-462`). A budget around a phase stays refused: it can wrap the phase's pricing.

## Step 3: parallel (2026-11-30)

`PricingParallel(children, stop=..., merge=..., ordered=False)`: runs its children at once, stops the others
when its stop rule says so, merges what they return (`D-458`, `D-459`).

### 3.1 Fields (proposed)

| field | what | default |
|---|---|---|
| `children` | at least one (`D-456`); the visitor warns at one | - |
| `stop` | a stop rule | `WaitForAll()` |
| `merge` | merge rules, applied in order | `[Deduplicated()]`: parallel searches on one pricer often find the same paths |
| `ordered` | wait for all, apply the rules in child order (`D-459`, `D-463`) | `False`; the benchmark and tuner set it |
| `threads` | most children running at once | the number of children |

`WaitForAll` rather than `FoundColumns(1)` by default: it is deterministic in its columns whatever the timing, and a
race is one argument away (`stop=FoundColumns(1)`).

### 3.2 Threads

- Python threads: the engine's solve releases the GIL (`D-306`); the Python work around it (reduced costs, columns
  from solutions, the rules) holds it, and is small next to a search. A hand-written Python `Pricer` runs in parallel
  only as far as its own code releases the GIL: documented.
- **A pool per `PricingParallel` position**, kept by the runner for the run (made at first use, closed at the end),
  sized `threads`. One shared pool would deadlock with nesting: a parent's worker waits on children queued behind it.
  The visitor counts the threads a schedule can use at once and warns above the machine's cores.
- Cost: a hand-off to a pool is tens of microseconds per child, against a search each.

### 3.3 Graph copies

- Two leaves running at once on one pricer need two graphs (`F-06`). The runner finds, with a visitor, the leaves that
  can run at once on the same pricer and gives each slot a graph: the pricer's own for the first, a clone for each
  other (#115 keeps the clone's sources in order, `F-195`). Clones are made once and kept; a `Pricer.update` that
  changes the structure makes them again; costs and bounds changes are copied.
- Each leaf updates its own graph's reduced costs in its own thread, before its search.
- A hand-written `Pricer` cannot be cloned: the validation visitor refuses one used by two leaves that can run at once.
- Memory: one graph per slot, plus each kept solver's labels (`max_retained_labels`, #119).

### 3.4 Stopping the others

- New in the engine and the bindings: a per-solve stop flag, an atomic read by `should_stop` in C++ (no GIL), next to
  Ctrl-C (`F-192`): Python `Solver.stop()` or a stop token given to `solve`. Who writes it: with the label cap (`Q-85`).
- A stopped search returns what it found so far, status `Interrupted` in the engine; in the package a new
  `PricingStatus.Stopped`: never a proof, never escalated by a budget, its columns valid.
- A child not started when the stop comes is not started.
- A `SearchFunction` or a hand-written `Pricer` sees the stop through the request (`PricingRequest.stop_requested`, a
  callable it may poll); one that ignores it runs to its end: slower, never wrong.
- A budget under a parallel that races (`FoundColumns(1)`): a sibling's columns stop its escalation.

### 3.5 What a parallel returns

- Columns: the merge's.
- Per pricer (step 5 for several): a proof when any exact child finished with nothing (a proof covers the pricing
  problem whoever found it); the bound the largest of the children's (each is a valid lower bound); dropping columns
  in a merge keeps both valid.
- How it ended: columns found; else a proof; else `TimeLimit` or `LabelLimit` when a child stopped on it (a budget
  around the parallel then escalates); else `Stopped` or `SolverLimit`.

### 3.6 The `ordered` flag, and a reproducibility visitor (`D-463`)

- The flag covers this parallel only (the user, 2026-11-30); renamed `ordered` (proposed) so that it promises no
  more: no child is stopped (stopping depends on timing), all run to their end, then the stop rule reads the outcomes
  in child order and the later ones are dropped; then the merge, in child order.
- Off: children are merged as they finish; the docs say a run may differ from the last (`D-459`).
- **Whether the whole run reproduces** is a visitor's answer, whatever the flags: it lists what can make two runs
  differ: a parallel not `ordered`; any seconds limit (leaves, budgets, the run's `timeout_s`); gates on run time; a
  `SearchFunction` or hand-written `Pricer` ("unknown"). A seeded tabu is reproducible. The benchmark and the tuner
  warn, or refuse, on its answer.
- Seconds stay allowed everywhere: the run reproduces only when no seconds limit is reached. Idea, not planned:
  seconds turned into labels by a once-per-machine measure of labels per second (reproducible on one machine only).

### 3.7 Outputs, tuner, layers

- Search details (`T-2.5`): per child its outcome, its time, whether a sibling stopped it, its wait for a thread.
- Tuner: `stop` and `merge` by name with their numbers, `threads`; the benchmark sets `ordered`.
- The C++ example layer: `std::thread` and the same rules, if it gets parallel at all (`Q-82`).

## Step 4 (proposed, the user's question): phases as a gate, the schedule as a sequence (`Q-87`)

The user (2026-11-30): do `PricingPhase` and `PricingSchedule` need to exist?

- **The schedule is a `PricingSequence`:** the root is any element (closes `Q-80`).
- **A phase is not a budget:** a budget acts within one call, its limits per call and growing; a phase's conditions
  read the run across calls (iterations, run time, gap, stagnation) and never grow.
- **A phase is a gate:** `PricingWhile(condition, child)` runs `child` while `condition` holds; otherwise it is
  skipped and answers `Skipped` (§4.2; first written `NotApplicable`), so the sequence goes to its next child.

```python
PricingSequence([
    PricingWhile(IterationsBelow(10),  PricingSequence([tabu, exact])),
    PricingWhile(RunSecondsBelow(300), PricingSequence([PricingParallel([tabu, greedy]), exact])),
    PricingSequence([greedy, tabu, PricingBudget(exact, start=50 s, growth=2, maximum=900 s, at_maximum="fail")]),
])
```

| what falls out | how |
|---|---|
| past phases skipped | a gate whose condition no longer holds answers nothing found |
| `D-450`'s hand-over | an active phase without an exact search that finds nothing: the sequence goes on to the next one, in the same call |
| a proof ends the call whichever phase | the sequence stops on columns or a proof, as today's stages do |
| fewer names, no exception | `PricingPhase` and `PricingSchedule` gone; a budget may wrap a gated element (all within one call) |

- Conditions are rule objects (`D-458`): `IterationsBelow(n)`, `RunSecondsBelow(s)`, `GapAbove(g)`,
  `ColumnsLastRoundAbove(n)`, ...; several joined by "and" or "or" (to design).
- Iterations and run time only grow, so their gates act as one-way phases; a condition that can turn true again (the
  gap) makes a gate that can open again: more general, documented.
- The exactness visitor: guaranteed when, whatever the gates, nothing found leads to a finished exact leaf (e.g.
  an ungated last child that ends exact).
- Supersedes `D-450`'s phase and `D-462`'s "never around a phase" once accepted.

### 4.1 Budget or gate (the user, 2026-11-30: a non-escalating budget as a phase?)

A budget can end a phase when the phase is **an amount the child spends**; not when it is **the run's state**.

| phase kind | example | by |
|---|---|---|
| what the child spent over the run | "at most 10 calls of this tabu", "300 s in this parallel in all", "10M labels in this exact" | a budget's **run total** |
| the run's state | "the first 10 iterations of the run", "until 300 s of run time", "while the gap is above 1 %", "when the LP stagnates", "columns last round" | a gate |

The child's calls are not the run's iterations (a sibling that found columns means no call that iteration), and the
run's clock counts the master and the other children. So, proposed (replaces the gate-only text above in `Q-87`):

- **`PricingBudget` = amounts:** per call (growing or not, §2) and a new **run total** (`run_total`, a
  `PricingLimits` of seconds, labels, calls; never grows). Each call gets at most what is left of the total; once spent,
  the child is skipped (answers `Skipped`, §4.2) and the sequence goes on. `carry_over` and the total are apart: the
  total resets only with the problem's changes (§2.5).
- **`PricingWhile` = the run's state:** conditions on iterations, run time, gap, stagnation, last round's columns.
- `calls` is a new unit, for run totals only.
- The user's example: its phases are "first 10 iterations" and "global 300 s", both the run's: gates. "300 s spent in
  the parallel" would be a run total.

### 4.2 Decided, and a correction

- §4.1 as proposed (`D-465`): no `PricingPhase` nor `PricingSchedule`; the root is any element (`Q-80`); a budget's
  run total for amounts, `PricingWhile` for the run's state; supersedes `D-450`'s phase and `D-462`'s "never around a
  phase". Step 3 as proposed, the flag named `ordered` (`D-464`).
- **Correction (found in design): a skipped child answers `Skipped`, not `NotApplicable`.** The loop takes
  `NotApplicable` as a proof (`column_generation_loop.py:485-486`): a closed gate or a spent run total would end the
  run "optimal". New `PricingStatus.Skipped`: never a proof, never escalated; a sequence goes on to its next child;
  a root that answers `Skipped` leaves the pricer unproven (the run may end `NotProven`).

## Step 4 in full: conditions, run totals, visitors (2026-11-30)

### 4.3 What a condition reads

A read-only `PricingRunState`, built by the loop for each call:

| field | what | one-way? |
|---|---|---|
| `iteration` | master solves so far | grows |
| `run_seconds` | since the run started | grows |
| `objective_values` | the LP value of every iteration so far | the LP value never rises (columns only added) |
| `best_lower_bound` | the best Lagrangian bound so far (`T-2.3`; the iteration's own is not monotone, `F-186`) | rises |
| `absolute_gap`, `relative_gap` | from the LP value and the best bound; `inf` while no bound is known | fall |
| `columns_last_iteration` | columns added at the last iteration, in all and per pricer | no |

### 4.4 Conditions (proposed names, `D-12`)

| condition | true while | one-way |
|---|---|---|
| `IterationsBelow(n)` | `iteration < n` | yes |
| `RunSecondsBelow(s)` | `run_seconds < s` | yes; not reproducible (§3.6) |
| `AbsoluteGapAbove(g)`, `RelativeGapAbove(g)` | the gap above `g` (an unknown bound counts as an infinite gap) | yes (best bound) |
| `ObjectiveImproving(iterations=k, relative=r)` | the LP value fell by more than `r` (relative) over the last `k` iterations; true for the first `k` | no |
| `ColumnsLastIterationAbove(n)` | more than `n` columns added at the last iteration | no |
| `AllOf([...])`, `AnyOf([...])`, `Not(c)` | combinations; at least one child each (`D-456`) | - |

- Rule objects (`D-458`): frozen dataclasses, one method `holds(state) -> bool`, registered by name; a condition of
  one's own implements it. No operator sugar (`&`, `|`, `~`): plain and serializable first.
- Read once per call, when the gate is reached. No latch: the built-ins on iterations, time and gap are one-way
  already; the others may reopen a gate, documented.

### 4.5 The run total (budget)

- `PricingBudget(child, start=None, run_total=None, ...)`: at least one of `start` (per call, §2) and `run_total`.
- `run_total`: a `PricingLimits` of `seconds`, `labels` and the new `calls` (the calls that reached the child; a
  call's escalation attempts count once). It counts every attempt, never grows.
- Each call's limit is the smaller of the per-call budget and the total left; a call cut by the total is not
  escalated further (its answer goes up as is). Once spent, the child answers `Skipped`.
- **Proposed:** the total counts per `run()` (a new run starts again, e.g. a branch-and-price node later), not reset
  by the convergence hook (replaces §4.1's "resets with the problem's changes"); the per-call budget still resets
  then (§2.5).

### 4.6 The visitors: plain code

- Every element has `children()`; a visitor is a function that walks the tree with `match` on the element's type
  (pyright checks every case, `assert_never`), not double-dispatch visitor classes (the user's style).
- Each answers with a verdict and its reasons, each reason with the element's path (`sequence[2].budget.search`).
- They run once when `ColumnGeneration` is built; `explain(element)` returns all their answers for the user and the
  benchmark's records. The loop still decides every proof (`D-452`).

### 4.7 The exactness visitor

Question: when no improving column is left, does every pricer's call surely end with a proof?

| element | surely proves when |
|---|---|
| exact `PricingSearch` | no finite seconds or labels limit can cut it (its own or an ancestor's), unless a budget above lifts it (no maximum, or `at_maximum="unlimited"`) |
| heuristic `PricingSearch` | never |
| hand-written `Pricer` | unknown (its own business) |
| `PricingSequence`, `PricingParallel` | one child surely proves (nothing is found, so no stop rule fires early) |
| `PricingBudget` | its child surely proves under it; a finite `run_total` can be spent before the end: no; `at_maximum="fail"` ends with a status of its own (not silent) |
| `PricingWhile` | never surely: its gate may be closed at the end |

- Answers `Guaranteed`, `NotGuaranteed` (reasons) or `Unknown` (reasons); per pricer (step 5). The run's own
  `timeout_s` and `max_iterations` are not counted: they end with statuses of their own.
- `ColumnGeneration` warns on `NotGuaranteed` (a heuristic-only run is legitimate, so never refused).

### 4.8 The validation visitor

Constructors check each element alone (`D-456`); the visitor checks across elements.

| refuses (error) | warns |
|---|---|
| `mode="resume"` around a composite or a leaf that cannot resume (`D-462`) | a child's own limit below its budget's `start` (escalating never reaches it) |
| a hand-written `Pricer` in two leaves that can run at once (§3.3) | a parallel with one child; threads above the machine's cores |
| a budget with neither `start` nor `run_total` | a child never reached (after a sibling that always stops the sequence) |
| a pricer named that the master does not have (step 5) | a seconds limit in an `ordered` parallel (the reproducibility visitor's) |

### 4.9 Left for step 5 (several pricers)

- A proof covers one pricer: a sequence over children on different pricers must not stop on one pricer's proof.
- Today's loop prices every pricer each iteration: the default tree over pricers, and how leaves name pricers.

### 4.10 Decided

§4.3-§4.9 as proposed (`D-466`), `ObjectiveImproving` kept (the stagnation gate; it may reopen); a run total counts
per `run()`, not reset by the convergence hook.

## Step 5: several pricers (2026-12-01)

Today: the master holds its pricers by index (`master_problem.py:205`, `add_pricer` returns `k`; no name); the loop
prices each, in order, every iteration, and proves only when all prove (`column_generation_loop.py:464-516`).
First draft (one tree over all pricers, a pending set per request, `PricingAcrossPricers`): replaced, see `D-467`.

### 5.1 One schedule per pricer (`D-467`, the user)

- Every pricer runs its own schedule; every element in it works on that pricer only. Steps 1-4 hold as written; the
  leaf's `pricers` field (§1.2) is dropped.
- The same frozen schedule object may serve several pricers: the run's state (kept solvers, clones, budget sizes,
  thread pools) lives in the runner, per pricer and element position.
- The proof: each schedule proves its own pricer; the iteration is proven when every pricer's schedule proved
  (today's rule). The exactness visitor answers per pricer.
- Lost: a cheap search on every pricer before any exact one (pricer 0's whole schedule runs before pricer 1's).
  A small budget `start` makes the exact searches cheap; a two-pass round is a later option if measurements ask.

### 5.2 Two leaf kinds (`D-468`)

| leaf | runs | for |
|---|---|---|
| `PricingSearch` | an algorithm (or a `SearchFunction`) on the pricer's graph | `GraphPricer`s |
| the pricer's own call (name `Q-89`: `PricingDelegate` proposed, not `PricingCall`) | the pricer's `price()` | hand-written pricers, a `GraphPricer` with its own stages |

- The default schedule is the own-call leaf: today's loop, unchanged (`D-450`).
- Validation: a `PricingSearch` in a non-`GraphPricer`'s schedule is refused; a `GraphPricer` with stages of its own
  and no own-call leaf warns (its stages never run).
- Exactness: under the own-call leaf, a `GraphPricer`'s stages are read (guaranteed or not); a hand-written pricer
  stays unknown.

### 5.3 Names and where schedules are given (`D-469`)

- `add_pricer(pricer, name=None)`: optional, unique in the master; indexes stay.
- `ColumnGeneration(..., pricing_schedule=s, pricing_schedules={"truck": t})`: a default for every pricer, overrides
  by name or index. TOML: `[pricing.schedule]`, `[pricing.schedule.truck]`. Validation refuses an override naming a
  pricer the master does not have.
- Records and statistics use the name when there is one.

### 5.4 The round over pricers: `PricerRound` (`D-470`)

At the loop's level, above the schedules: which pricers' schedules run this iteration, in what order, how many at
once, when to stop. Takes GCG's options (`D-27`, `PA-07`).

`PricerRound(order=FixedOrder(), stop=WaitForAll(), threads=1)`; the default is today's loop (`D-450`).

| field | built-ins | GCG's |
|---|---|---|
| `order` | `FixedOrder()`; `RotatingOrder()` (start one further each iteration, from the iteration number: no state); `BySuccess()` (pricers that found columns lately first; state in the runner) | pricer sorting |
| `stop` | `WaitForAll()`; `ColumnsAtLeast(n)` (stop once `n` columns in all) | max columns per round, chunks |
| `threads` | pricers' schedules at once (a pool, step 3's stop flag, `ordered` as in `PricingParallel`) | - |

- Safety, enforced by the round, not left to the rule: it stops early only once columns exist; a round with none runs
  every pricer, so partial pricing never blocks the proof. A round stopped early has no Lagrangian bound (§4.7).
- `ColumnsAtLeast` with `FixedOrder` starves the last pricers: the docs advise `RotatingOrder` with it.
- GCG's eager round (every pricer every N iterations): a condition on the early stop (name `Q-89`:
  `stop_early_while=Not(EveryNthIteration(10))` proposed, step 4's conditions, new `EveryNthIteration(n)`).
- Rule objects as in `D-458`: frozen dataclasses registered by name.

### 5.5 The budget and the other pricers (`D-471`, `Q-86`)

- `PricingBudget(..., grow_when_other_pricers_found_columns=False)`: `False`: no growth when other pricers found
  columns earlier in this iteration (the master changes anyway); a hard pricer grows once the others dry up, so the
  proof still comes. `True`: grow whenever this pricer is cut with nothing (#49's rule). One pricer: no effect.
- The round passes, in `PricingRequest`, the columns other pricers found so far this iteration.
- Bias: the first pricer in the order never sees others' columns, so grows more often: `RotatingOrder` spreads it.
  Under `threads > 1`, "so far" depends on timing: reproducible only when `ordered`.

### 5.6 Tuner and outputs

- Knobs: the round's `order`, `stop` (by name and numbers), `threads`; the budget's new flag; a schedule per pricer
  or one shared.
- Statistics (`T-2.5`): per pricer, which leaves ran and were skipped; per iteration, the pricers the round did not
  run.

### 5.7 Decided

§5.1-§5.6 (`D-467`-`D-471`, the user, 2026-12-01). Open: the names in `Q-89`.
