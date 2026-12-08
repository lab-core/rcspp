# Column generation: every feature and its status (2026-12-03)

For the colleagues' review; generated with the page (`simplification.md` §5).
Statuses: Keep, Keep, simplified, Planned, To decide, Remove, Parked, Idea or direction.

**As of 2026-12-03; superseded since by `refactor.md`** (`D-532`-`D-588`): e.g. the bound and its stops
dropped (`D-534`), the pool parked (`D-539`), the benchmark off the new stack (`D-532`). Read `refactor.md` §5 for
what is current.

## The loop

| feature | what it does | where | status | note |
|---|---|---|---|---|
| Column generation loop | Solve the master LP, price its duals, add the columns found, repeat until no improving column is left | package | Keep |  |
| Several pricers | One pricer per block (a vehicle type, a crew base), each adding its own columns | package | Keep |  |
| Convexity row per pricer | A row limiting how many of a pricer's paths the solution uses (a fleet size); its dual enters the pricing threshold | package | Keep, simplified | The user builds the row in their model and gives its index; the package no longer creates it |
| Starting columns | Columns given by the user before the run | package | Keep, simplified | Given as plain cost and rows, without the engine's private types |
| Artificial start | One costly column per row so the first LP is feasible, cost chosen automatically | package | Remove | The user adds starting or artificial columns themselves |
| Iteration and time limits | Stop after a number of iterations or seconds | package | Keep |  |
| Continuing a run | Run again from the columns already there, after changing the graph (e.g. growing ng neighbourhoods) | package | Keep | Replaces the after-convergence hook |
| After-convergence hook | A callback deciding to stop or continue each time the run converges | package | Remove | Running again does the same |
| Per-iteration callback | Called after every iteration with its measurements; can stop the run | package | Keep |  |
| Progress log | A log line every N iterations and at the end | package | To decide |  |
| Tolerances | Reduced-cost, feasibility and gap tolerances: absolute or relative to the costs, or a custom class | package | To decide | Proposal: plain numbers, absolute only |
| Ctrl-C | Interrupts pricing and LP solves cleanly | package | Keep |  |
| Run statuses | Optimal, not proven, infeasible, master infeasible, unbounded, time and iteration limits, early stops, solver error | package | Keep |  |
| Result | LP value, lower bound, iterations, statistics | package | Keep |  |
| Used columns with their paths | The columns of the solution, their values, costs and paths, in one call | package | Planned | Today: read by id through the master solver |
| Integer solve of the restricted master | A MIP over the columns generated: a heuristic integer solution | package | To decide | Proposal: keep, one call |
| Statistics | Times (LP solves, each pricer, each stage), label counts, duals, master values and added columns, per iteration | package | Keep | The base of every measurement |
| Debug checks | Recompute reduced costs, check dual signs and the LP value; off by default | package, C++ example | Remove | For now |
| Names for components | Tolerances, starts and algorithms chosen by name | package | Remove | Moves to the benchmark |

## The master solver

| feature | what it does | where | status | note |
|---|---|---|---|---|
| HiGHS master | Column generation over the user's own highspy model | package | Keep |  |
| Gurobi master | Column generation over the user's own gurobipy model | package | Keep |  |
| Model passed directly | Give the highspy or gurobipy model; the matching master is chosen from its type | package | Planned |  |
| A user's own master | Any LP solver, by implementing the master solver interface | package | Keep, simplified | 3 required methods (add columns, solve, duals) instead of about 15; the rest optional |
| HiGHS cycling retry | Solves again when HiGHS cycles on a warm start | package | Keep | Internal |
| Columns in arrays | Columns stored and sent as numpy arrays, one call per batch, no Python loop per column | package, bindings | Planned |  |
| Solver options through the package | Set a solver option by name | package | Remove | Set on the model directly |
| Rows added by the package | The package appends rows to the master | package | Remove | Rows are the user's |
| Farkas ray | Infeasibility ray of the master | package | Remove | Never used |
| Master self-test | Checks a master implementation against known LPs | package | Remove | Stays in the tests |

## Pricing

| feature | what it does | where | status | note |
|---|---|---|---|---|
| Graph pricer | Prices a resource graph with the engine | package | Keep |  |
| Stages | Searches tried in order (heuristics, then exact); stop at the first that returns columns, proves none exists, or runs out of time | package | Keep |  |
| Any engine algorithm in a stage | By name, with its parameters and direction (forward, backward, bidirectional) | package | Keep |  |
| A user's own stage | A function running the engine its own way and returning its search result | package | Keep, simplified | Was a field of a stage; now a stage itself |
| A user's own pricer | Any pricing written in Python | package | Keep |  |
| Proof and bound from a pricer | Whether no improving column exists, and a bound on the best reduced cost | package | Keep, simplified | One flag and the bound; the status kept for statistics |
| Label buckets, half-way point, preprocessing | Engine options set through a stage's parameters | engine, package | Keep |  |
| Telling a pricer its graph changed | A hook for branch-and-price | package | Remove | Never called by the loop |
| Pricing schedule | Budgets, sequences, parallel searches and gates as one configurable tree | package (closed PR) | Parked | Doable with a user's own stage |
| Escalating pricing budget | Grow the search's limits until it proves | engine PR (draft) | Parked | Doable with a user's own stage |
| Parallel pricing | Several searches or pricers at once | design | Parked |  |
| Horizon-limited heuristic stage | Search with the time horizon capped, then widen | idea | Idea or direction |  |
| Boost's shortest-path algorithm | A reference algorithm in the benchmark | idea | Parked |  |

## Bounds and early stops

| feature | what it does | where | status | note |
|---|---|---|---|---|
| Lagrangian lower bound | A lower bound at every iteration, from the pricers' bounds and the convexity rows | package | Keep |  |
| Gap stops | Stop when the LP value minus the bound is small, absolute or relative | package | To decide | Or left to the user through the callback |
| Cutoff | Stop when the bound reaches the cost of a known solution | package | To decide | Or left to the user through the callback |
| Integer-objective stop | Stop when the rounded-up bound reaches the rounded-up LP value | package | To decide | Or left to the user through the callback |

## Features to come

| feature | what it does | where | status | note |
|---|---|---|---|---|
| Stabilization | Dual smoothing with an automatic parameter, fewer iterations on hard instances | package | Planned | Next |
| Column pool | Keep columns aside, price them first, remove unused ones | package | Planned |  |
| Branch-and-price | Branching on arcs, column bounds per node | design constraints only | Idea or direction |  |
| SCIP pricer, SoPlex master | Our pricer inside SCIP; SoPlex as a master | design constraints only | Idea or direction |  |
| Robust cuts | Cuts added to the master during the run | design constraints only | Idea or direction |  |

## Examples and docs

| feature | what it does | where | status | note |
|---|---|---|---|---|
| Python VRP example | VRPTW on Solomon instances: HiGHS or Gurobi, time limit, columns per pricing, integer solve | examples | Keep, simplified | Rewritten on the simpler API |
| Several vehicle types example | One pricer per vehicle type, each with its fleet | examples | Keep |  |
| Docs page | A first run on three customers, reading the solution, the building blocks | docs | Keep, simplified | The first example in about 20 lines |
| Your own pricing loop | Docs section: a budget or a sequence written as a stage | docs | Planned |  |
| C++ column generation code | Master, loop, graph pricer, stages, statistics, tolerances; HiGHS and Gurobi C++ masters | C++ example | Keep | Frozen: a speed reference, no new features |
| C++ VRP program | VRPTW in C++: ng or elementary routes, integer solve, time limit | C++ example | Keep | Frozen |
| Python bindings of the C++ code | The C++ code driven from Python | C++ example | Remove | About 3,500 lines |

## Benchmark

| feature | what it does | where | status | note |
|---|---|---|---|---|
| Three layers | Python package, C++ code through Python, native C++ | benchmark | Keep, simplified | Python package only |
| Input files | Run and benchmark files: matrix of options, presets, named pricing setups, dotted names, command-line overrides, run names with fingerprints | benchmark | To decide | Simplify; TOML or YAML |
| Instances | Solomon VRPTW, with an optional fleet row | benchmark | Keep |  |
| Master options | HiGHS or Gurobi, with solver parameters | benchmark | Keep |  |
| Pricing options | Stages, label buckets, bidirectional search, preprocessing | benchmark | Keep |  |
| Starts | Artificial with a cost factor, or one route per customer | benchmark | To decide | The artificial start leaves the package |
| Route relaxations | None, ng-routes with a size, elementary | benchmark | Keep |  |
| Run options | Limits, gap stops, threads, integer solve | benchmark | Keep | Follow the package |
| Repeats and summary | Each run repeated; median and spread of every time | benchmark | Keep |  |
| Output files | Run record, result, solution, per-iteration data, build record | benchmark | Keep | Verbose outputs stay |
| Drawing from results alone | The graph saved with the results; nodes placed from positions or from distances | benchmark, analysis | Planned |  |
| Speed comparison | Package against native C++ on the same instances, one table | benchmark | Planned | A short script |
| Replay of recorded duals | Price a run's dual sequence again with other algorithms, on every layer | benchmark (draft PR) | Parked | With the analysis tool |
| All-features test files | Every option in one benchmark run, checked | benchmark | To decide |  |
| Tuner | irace, SMAC or Optuna over the benchmark | idea | Parked |  |
| Regression results online | Results over commits on GitHub Pages | idea | Parked |  |

## Analysis tool

| feature | what it does | where | status | note |
|---|---|---|---|---|
| compare | Two runs, one checked against a reference | analysis | Keep | As is, maybe on its own branch |
| convergence | LP value and bound, iteration after iteration | analysis | Keep | As is |
| draw | An instance, the LP's arc flows, the integer routes and their time windows | analysis | Keep | As is |
| duals | A run's duals written to a file | analysis | Keep | As is |
| replay | Replays checked against their source, with their times | analysis | Keep | As is |
| sweep | One option swept: results against its values | analysis | Keep | As is |
| Dual plots | Duals per iteration, drawn | a script | Idea or direction | A candidate command |
