# Pricing schedule: the steps (`T-2.1`)

Each feature designed alone (`D-454`), in `pricing-schedule.md` §10's order; the frame, the contract (§3.1), the
shape (§3.2) and the rules (§3.3) are there. Points marked **proposed** wait for the user.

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
- Under `PricingParallel`, a budget per child escalates that child only.

### 2.7 Outputs and the tuner

- Per call, in the search details (`T-2.5`): attempts, the last attempt's limits, the time and labels of the cut
  attempts (the restart cost), whether `at_maximum` applied.
- Tuner knobs: `start` per unit, `growth`, `maximum` per unit (numbers); `at_maximum`, `carry_over`, `mode`
  (categories). Label units give reproducible escalations (`D-451`).
- Several pricers: a budget around one pricer's search escalates even when another pricer found columns this round;
  escalating only when the whole round is empty is a cross-pricer rule, left to step 5 (`Q-86`).
