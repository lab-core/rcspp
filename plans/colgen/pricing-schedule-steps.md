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
| limits | `Limits` | one dataclass for every node |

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
  (`Q-85`). With a resume (`Q-81`), the cap counts the labels of the call, not of the whole search.

### 1.6 Left for the user

| point | proposal |
|---|---|
| names (§1.1) | `Search`, `Sequential`, `Parallel`, `Budget`, `Phase`, `PricingSchedule`, `Limits`, `SearchFunction` |
| the run's state outside the tree (§1.2) | yes |
| one kept solver per leaf position and pricer (§1.2) | yes, once #120 merges |
| the proof from `SolveResult.proven` (§1.2) | yes, once #83 merges |
| `columns` on leaves only (§1.3) | yes |
| labels per child under `Parallel` (§1.3) | yes, documented |
| the statuses (§1.4) | `TimeLimit`, `LabelLimit`, `ColumnLimit` added; `SolverLimit` kept |
| who writes the engine cap (§1.5) | `Q-85` |
