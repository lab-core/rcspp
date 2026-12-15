# Column generation layer: plan

## Status (2026-11-27)

How we got here, dated: `history.md` (search it, do not read it whole); decisions: `decisions.md`; measurements and
how to run them: `benchmark-results/colgen/HANDOFF.md`.

- **What ships (`D-141`, `D-142`):** the pure-Python package `rcspp.column_generation`; the C++ layer and its bindings
  stay as an example in `examples/column_generation/` (`D-144`, `D-150`); the benchmark (`T-1.10`) runs three layers,
  `package`, `cpp-bindings`, `cpp-native`.
- **The code stack** (one PR per branch, each on the previous one, on `main` `bdff154d` since 2026-12-02,
  `main-rebase-2026-12-02.md`, `license-rebase-2026-12-02.md`, `D-374`): #61, #69, #72, #76, #77, #78, #80, #88 (the
  package), #97 (benchmark), #98, #99 (VRP examples), #114 (`T-1.9`), #124 (`T-2.3`), #125 (`T-1.31`), #127
  (`T-2.5`), #128 (`T-1.29`), #131 (`T-2.7`), #132 (`T-1.23`), #137 (`T-1.26`, the head `0f66c914`). #139 closed
  (`D-516`). All drafts; review and merge order are the user's. `main` takes squash merges only: after each, the next
  PR is rebased with `--onto origin/main <parent's old head>`.
- **This branch:** the plan, on #137's head (`D-565`). #60 (theory docs) conflicts with `main`.
- **Worktrees:** `../rcspp-dev` on `feature/column-generation-v2-docs` (L4.3, from #153, 2026-12-08;
  build `build-python/`, `implementation.md`), `../rcspp-options` on #137
  (`feature/column-generation-replay`; its own `.venv` and build `build-python/`), `../rcspp-rebase` detached on
  `595a75a3` (for rebases; Release build `build/` with tests, HiGHS and the C++ example). All builds up to date.
  `git stash` is shared (one old entry, `WIP on main: dc946fe1`, not this plan's).
- **Machines:** the home server is the timing reference (`D-267`, `server-setup.md`); the large all-features file runs
  there: on `f0a81cc7` for `T-2.7`, passed 2026-11-27 (9 tests, 1 h 33). The laptop's clones are in `C:\dev\` since 2026-11-24.
- **Next, main line:** the new stack's remaining tasks, `refactor.md` §5 (L3.2, L4, L5, L6), reviewed one by one
  with the user (2026-12-08; IDs `D-600`+, `Q-160`+): the speed rule and one check (`D-572`, `D-600`, `D-601`),
  the benchmark off `main` (`D-602`), L4.1 (`D-603`), the layout (`D-604`), L4.2 (`D-605`), the docs (`D-606`),
  no C++ port (`D-607`), one YAML runner in its own repo instead of a benchmark (`D-608`), the merge (`D-609`).
  **Order (`D-610`):** the reviews of #143, #144, #150; the examples; the runner; then `refactor.md` §6 with the
  colleagues. `T-2.1`, `T-2.2` parked (`D-516`, `D-539`); `T-2.4` is L3.2.
- **Benchmark tasks (`T-1.22`, `T-1.30`, `T-1.35`-`T-1.37`, `T-1.41`):** blocked with the benchmark, off the new
  stack on #137 (`D-532`); `T-1.8` waits for the merge.
- **Each chat adds its own short paragraph below** (task, branch, head, next) and moves the details to its task's file
  when the task is done.

### Chats in progress

- **Rebase onto `main` `9b2faf96` (2026-12-02): done, pushed.** `main-rebase-2026-12-02.md`: the conflicts, a fix
  commit at the end of #72, #77, #88, #125, #127 and #139 (`D-524`), the checks, every head.
- **Rebase onto `main` `bdff154d`, the licence headers (2026-12-02): done, pushed, `run-ci` relabelled.**
  `license-rebase-2026-12-02.md`: every commit rewritten with `main`'s header, the checks, every head, the backups
  cleaned. **Next:** CI Full on the 19 PRs.

- **Simplification (2026-12-02 to 2026-12-03, after the colleagues' meeting; no code yet):** `simplification.md`,
  organized by layers (§5, `D-526`): prerequisites, contracts, the loop, features, docs, tooling; features before the
  benchmark; statistics stay (`D-525`). Decided so far: the schedule parked, #139 closed (`D-516`), the C++ example
  frozen without bindings (`D-518`), the benchmark on the package only (`D-519`), the small points (`D-520`),
  `max_paths` dropped (`D-521`), `add_pricer` (`D-522`), numpy columns (`D-523`), the model taken as is (`D-531`).
  3 required master methods (`D-527`), the pricer's result (`D-528`).
  the stages (`D-529`): layer 1 reviewed.
  Layers 1-2 reviewed so far in `simplification-layers.md`. Layer 2 in progress: parameters `D-530`, gaps and cutoff
  open (`Q-105`). Every feature listed for the colleagues:
  `feature-list.md`, page <https://claude.ai/artifact/JTtrrX8UHnLzqSZdqLt5mW>.
  **Next:** the rest of layer 2; the backups of §5.1 wait for the user's go; code after the other
  chat's rebase onto `main`.
- **The refactor's task list (2026-12-04, `T-1.40`):** `refactor.md`, the user's feedback of 2026-12-04 on top of the
  layers: the benchmark, analysis and replay on a side branch (`D-532`), the C++ example and its bindings kept until
  the package is as fast (`D-533`), the bound dropped (`D-534`), stabilization, statistics, logs kept and performance
  first (`D-535`); the replay slide's times read (§2: the package 1.3-1.7× native on pricing alone). Local branches
  reset to origin. Since decided, one item at a time (`D-536`-`D-539`, `D-550`-`D-560`): no Python loop over columns
  (`D-536`), no row mapping (`D-537`), the convexity row kept as `convexity_row=k` (`D-538`), the pool parked
  (`D-539`), one tolerance float (`D-550`), 7 statuses plus `Stopped` (`D-551`), `on_iteration` (`D-552`), the result
  `(status, objective, iterations, statistics)` (`D-553`), `cg.columns` (`D-554`), the master's handling (`D-556`),
  starting columns the user's own variables (`D-558`, supersedes `D-557`), `run(solve_integer=True)` with
  `integer_status`, `integer_objective` (`D-559`, `D-560`, amends `D-555`). Open `Q-106` (speed rule, now with the
  replay-speed numbers), `Q-108` (branch names), `Q-115`-`Q-118` (the replay-speed chat's). **Next:** statistics'
  names (the last layer-2 item), the speed talk (`replay-speed.md` §8 ported into `refactor.md`), then L0.1, L0.2.
- **The replay's speed gap (2026-12-04, `refactor.md` L0.3-L0.5):** `replay-speed.md`; files in
  `benchmark-results/colgen/replay-speed/`. Baseline, profile and prototype done: the gap was Python per column
  (`F-230`, `F-231`); with `SolveResult.column_arrays` and the package on it, every replay cell is within 0.97-1.10 of
  native but the slide's bucket stage (1.22, `F-237`), and C201_50 runs in 2.28 s against 3.58 (the C++ bindings 2.35,
  `F-238`). The bindings' forward 1.28 s on the slide was noise (`F-232`). The prototype is on
  `test/column-generation-column-arrays` (`5ef999c62` the binding, `ec039165e` the package; from `0f66c914`; pushed
  as a test at the user's request, no PR). Open `Q-115`-`Q-118`. **Next:** the user's answers, then L0.5 on the new
  stack.
- **The precise speed measurement (2026-12-06, `refactor.md` L0.9):** `speed-measurement.md`; files in
  `benchmark-results/colgen/speed-measurement/`. Every layer now reports the engine's search and the column add apart,
  overhead = total - LP solves - search (`F-250`); code `99bf42d50` and `RC201_25` (`a6a3ba08c`, `F-255`) on
  `test/column-generation-column-arrays` in `C:\dev\rcspp-options`. Plan `speed.toml` (48 runs x 5 rounds: ng 8, the
  buckets with a half-way point, the exact stages capped at 1,000 columns per round; `D-570`, `D-571`, after the
  first server run ran out of memory, `F-254`, `F-256`, `F-257`), `speed_table.py`. **Done on the server
  (2026-12-07, §7):** 240 rounds, all Optimal and adding up; the package's extra time over the C++ example from
  Python is 0.64-1.16 ms per iteration on every run (`F-258`), 1.2-5.1x the C++ example's own time but 0.97-1.24x its
  whole run (`F-259`). **Before and after the column arrays (§9):** the package's extra time per new column fell
  from +8-10 to about 0 microseconds, the fixed ~0.7 ms per iteration unchanged (`F-264`); at 10,000 columns per call
  19-40 ms per iteration became 2.2-2.8 ms (`F-265`); whole runs barely moved (`F-266`). **Next:** the user's answer
  on `Q-106`'s threshold (`D-572`, proposed: at most 2 ms per iteration and 5 ms per 1,000 columns).
- **The new stack (`T-1.40`, 2026-12-06 to 2026-12-08, `implementation.md`):** L0 is PR #143 (draft, into
  `feature/column-generation-v2`); its second review's fixes pushed at `52d207462` (read-only column arrays,
  their ownership and empty results tested, numpy declared, an ASCII header). L1 and L2 are PR #144 (`D-575`),
  rebased onto them (`8f9988d66`); its second review's fixes are 6 commits to `026e175b4` (`D-578`, `D-579`),
  force-pushed 2026-12-08, both PRs' descriptions updated. **#143's third review (2026-12-10, `D-641`-`D-643`):**
  pamun1's 10 comments and Copilot's (fixed already by `a7993c7bd`), 3 commits in `../rcspp-dev` on #143's branch,
  not pushed: `8f402884c` (the LP names, `number_of_extended_labels`, the field docs, a comment each for no pickle
  and the GIL), `3316c542f` (`DiversificationSearch` counts its inner solves), `247f3aba0` (the `Solution` cost
  docs, CSC, `best_reduced_cost`); 396 Python and 795 C++ tests pass. `../rcspp-dev` is on #143's branch, its
  bindings built for it (not for #154). **Next:** the user's push, then #144 and above rebased onto it with the
  renames (ask first, `D-373`), the runner's `rcspp-2` pin, the replies on #143's threads.
- **Stabilization (`refactor.md` L3.2, `T-2.4`, 2026-12-08): code done, reviewed twice, fixed, PR #150 (draft,
  into #144's branch).** Designed in `stabilization.md` (`D-580`-`D-588`); reviews and fixes in
  `stabilization-review.md` (`F-274`-`F-288`, all validated and fixed in 8 commits); rebased onto #144's `d48135a33`
  and force-pushed: head `0552f58ef` (13 commits; `221ee5da2` on #144's `d102c2694` since 2026-12-09) in
  `../rcspp-dev`, bindings rebuilt there; PR text `stabilization-pr.md`, posted. **Next:** answer Copilot's comment
  (`F-274`, fixed by `f2e04620b`, now `2866f5ada`) if the user wants; the PR's next review.
- **The Python VRP example (`refactor.md` L4.1, 2026-12-08):** branch `feature/column-generation-v2-examples` from
  #150's `0552f58ef` in `../rcspp-dev` (`D-611`); plan in `implementation.md` §6 (3 commits; the docs test after
  L4.2). Commits `0810e603d` (the example on the package), `d5a4c2d90` (ng-routes), `3bf8f0474` (the READMEs,
  the changelog), checked by hand by the user; pushed, **PR #152** (draft, into #150's branch), text
  `examples-pr.md`. Then L4.2 and the docs test, each its own PR on top (`D-612`). **L4.2** (`D-613`,
  `implementation.md` §7) on `feature/column-generation-v2-vehicle-types` from #152's head, in `../rcspp-dev`.
  #152 got a log fix (`b377d7a1e`, pushed); this branch rebased onto it: `2320319cc` (helpers), `8a03f3fb1` (the
  example), `613b05adb` (the LP's slacks, `D-614`), `0234c560a` (the README); pushed, **PR #153** (draft, into
  #152's branch, the user assigned), text `vehicle-types-pr.md`. **The docs PR** (`D-612`, `D-615`,
  `implementation.md` §8): `2482b688f` (the docs test), `5db4dfaf4` (the hand-written loop out); pushed, **PR
  #154** (draft, into #153's branch, the user assigned), text `docs-pr.md`. **L4 done:** #152, #153, #154 stacked
  on #150. **Next (`D-610`):** the reviews of the stack, then the runner (`D-608`).
- **The review fixes of #152, #153, #154 (2026-12-09, `D-616`, `implementation.md` §9):** another chat's review,
  13 items, 12 kept; fix commits A-E at the top of the three branches in `../rcspp-dev`, each left for the user's
  review. **Done, pushed:** with #144's flaky time-limit test fixed (`d102c2694`, a starting solution, no clock)
  and the stack rebased on it, heads #144 `d102c2694`, #150 `221ee5da2`, #152 `f4308948a`, #153 `c5c39147c`,
  #154 `8bb398875`; the PR texts updated. Open: Copilot's comments to answer if the user wants. **Next
  (`D-610`):** the stack's next review, then the runner (`D-608`).
- **The runner's repository (`T-1.42`, 2026-12-09, `D-617`-`D-621`):** `lab-core/rcspp-runner` (public, cloned to
  `C:\dev\rcspp-runner`), submodules `external/rcspp-1` (`a6a3ba08c`) and `external/rcspp-2` (`8bb398875`, #154's head).
  **Set up and pushed (`D-620`, `D-621`):** `scripts/setup_venvs.py` builds `.venv-1` and `.venv-2` (Python 3.14, rcspp
  compiled, HiGHS) from a fresh clone; each venv imports its own `rcspp` and `rcspp.column_generation` (the older one
  exposes more of the latter: tolerances, debug checks, `MasterInitialization`; the newer adds `ColumnArrays`,
  `stabilization`) and reports its own commit; tooling, `AGENT.md`, `CLAUDE.md`, README, `SECURITY.md`, one empty test,
  an advisory pre-commit workflow (green). On GitHub: only the org's owners write, pull requests not required, ruleset
  on `main` (no deletion, no force-push, linear history, signed commits), issues open, secret scanning and private
  vulnerability reporting on. The tag `colgen-reference-2026-12` is on `lab-core/rcspp` (annotated, on `a6a3ba08c`; seen
  2026-12-10). **Open for the user:** the org's two-factor requirement (off). **Design talk done (2026-12-09,
  `runner-design.md`, `D-622`-`D-627`, all proposed):**
  the YAML (one file, no version in it), the old record formats kept (old name and meaning or null), the generator
  (a study file, points as files), the record and the two drivers, the commit and the install digest, comparing two
  versions left to a later reader of run folders, not a runner command (`D-627`, the docs reworded in the runner's
  repository, `be2a46c`); `F-289`: rcspp-2 cannot give `D-572`'s overhead; `F-290`, `F-291`: the two drivers' names
  agree on one reading, and give the same loop on five runs. **Code so far** (started on the proposals at the user's
  request, 2026-12-09; `D-622`-`D-626` stay proposed), in `C:\dev\rcspp-runner`, one commit at a time, never pushed to `main`:
  the spec `919f006`, the instance and graph `b4a74dc`, the stamp `f90c023`, the `model` driver `c107418`; the
  `master_problem` driver `021d431`; the run folder, the record and the `run` command `eb427ff`; the generator
  (`study.py`, `studies/ng-and-pricing.yaml`, 121 tests) `510310e`; draft PR `lab-core/rcspp-runner` #1 (branch
  `feat/runner`). **The user's review (evening, `runner-next.md`):** `config` and `matrix` for `spec` and `study`, the
  `_api` driver names, the matrix and a batch script outside `src/rcspp_runner`, examples and a quickstart
  (`D-628`-`D-630`, accepted); rcspp-2's statistics split the master and give the search (`D-631`, proposed, `F-292`,
  draft `I-61`). **2026-12-10:** `T-1.43`'s code and `T-1.44` are done (paragraphs below); next: the runner reads
  rcspp-2's new statistics, then the talk about the comparison run.
- **rcspp-2's statistics (`T-1.44`, 2026-12-10, `runner-next.md` §5, `D-632`-`D-634`):** decided with the user:
  `master_seconds` the LP alone, `column_add_seconds`, a run-level `search_seconds`, `total_seconds` without the
  integer solve; `I-61` not filed. **Done, pushed (2026-12-10, at the user's request):** the commit `bbfd63dd5` on
  #144 (`feat(column_generation): statistics that split the LP solves from the column adds and give the search`), the
  PR text updated; #150, #152-#154 rebased onto it (one conflict series in #150, none above; `git range-diff` all
  `=` above #150), force-pushed with a lease; the old heads (`d102c2694`, `221ee5da2`, `f4308948a`, `c5c39147c`,
  `8bb398875`) on local `backup/colgen-statistics-2026-12-10/*` in `../rcspp-dev`, which is back on #154's branch.
  Heads: #144 `bbfd63dd5`, #150 `5b9dfb239`, #152 `676611e55`, #153 `30660b820`, #154 `70633be2a`; 728 tests
  pass at #154's head (package, docs, examples). The PR texts' hashes updated.
  **Next:** the runner's chat reads the statistics (`T-1.43` step 3), its `rcspp-2` pin moves to #154's `70633be2a`.
- **The runner after the review (`T-1.43`, 2026-12-10, `runner-next.md` §1-4 and §7, `D-635`-`D-647`):** 7 commits on
  `feat/runner` (draft PR `lab-core/rcspp-runner` #1, `510310e` to `24959da`), uncommitted until the user approved each,
  pushed by the user: `spec` to `config`, the `_api` drivers (docstrings say why two), the generator to `scripts/make_runs.py`,
  `scripts/run_folder.py` (repeats, interpreters), `--output` on the three commands that write, every command a script
  in `scripts/` and no `__main__.py`, `make_parser()` in each, `examples/run.yaml` and a README quickstart; 140 tests.
  **Step 3 done (`026a579`, pushed):** the `rcspp-2` pin to `70633be2a` (only `.venv-2` rebuilt) and the drivers
  read the new statistics (`master_seconds`, `column_add_seconds`, `search_seconds`, `overhead_seconds`,
  `metadata.call_seconds`), 142 tests; `F-289` closed (`F-293`: the two versions' search agrees within a few percent on
  3 files x 3 repeats, laptop). **Steps 4-5 (`9bbb874`, `414bc3e`; `D-638`-`D-640`):** bucket stages in a run file,
  `run_folder.py --timeout`, no comparison reader (analysed by hand), and the comparison's matrices in
  `benchmark-results/colgen/comparison-2026-12/`, not in the runner. **Steps 6-8 (`b6ad917`, `bf5d0df`,
  `17a04aa`; `D-644`-`D-646`):** a batch names each round (`run_file.py --round`), so the same command again does what is
  left; `--retry-timeouts`, `--retry-crashes`, a `STOP` file. **The comparison ran on the home server
  (`comparison-server.md`):** 170 runs, all Optimal, the two versions equal in iterations, columns and LP value and in
  seconds within the noise (`comparison-results.md`). **The runner's documents (`754d37d`):** `docs/usage.md`,
  `run-file.md`, `output.md`, with tests that keep them in step; the PR #1 description rewritten. **Next:** the
  dataset's results (below); the runner's `main` still pins `8bb398875`, which no remote branch holds since the
  force-push: get the PR merged or move the pin.
- **The dataset's tier 1 (`T-1.43`, `D-647`, `D-648`, 2026-12-11):** `dataset-results.md`; steps in
  `dataset-server.md`; matrices and `tier1_table.py` in `benchmark-results/colgen/dataset-2026-12/`, the 101 runs and
  their tables in `benchmark-results/colgen/home-server/dataset-2026-12/`. **Ran on the server (2026-12-10/11, 4.7 h):
  78 Optimal, 23 TimeLimit**, none killed or crashed, rcspp-2 `70633be2a`, runner `a582cca`. All of series 1 is solved;
  of series 2 only `R201`, `RC201` and in C2 `C201`, `C205`, `C206` finish at 100 customers; 11 runs (R203-R209, R211,
  RC204, RC207, RC208) spend the whole 600 s in their first exact call (`F-295`); the search is 92 to 99% of the time
  except in C2, where HiGHS takes 26% (`F-296`); tabu gives nothing in 45% of its calls (`F-297`). The tier 2 rule
  gives about 10 instances and ties at the median in R1 and RC1 (`Q-162`, open, with the proposals). **The 23 are run
  again on the server since 2026-12-11 (`D-648`, step 9 of `dataset-server.md`)**: A the 11 near misses at 4 h, then B
  the 12 others at 1 h, into `runs/dataset-long`; **not back yet**. **Next:** the long runs' results (analyse with
  `tier1_table.py`, commit as `dataset-long/`), the answer on `Q-162`, then tier 2's matrices.
- **The reviews of #143, #144, #150 (`T-1.45`, 2026-12-14, `D-649`-`D-657`):** pamun1's comments summarized and
  decided with the user; plan in `review-143-144-150.md` (#143 one commit, #144 rebased then 11, #150 5, then #152-#154,
  the runner, the replies). #143: `5fb15894e`, `7744d2fb5` pushed, CI green; #144 rebased onto it,
  commits R, 1-5 in (4 `f66ed6606`, one proof flag, `D-658`; 5 `a3a91fce0`, the names, `D-652`,
  `run(end_with_mip=...)` by `D-659`; 6 `95dcef784`, a pricer from any form and `add_graph_pricer`; 7
  `eecb5a6db`, the master solver readable; 8 `14f83c585`, `column_arrays()`; 9 `cf7310252`, the timing tests; 10
  `6955a6c94`, the docs; 11 `3c8c66d00`, pyright for editors), pushed, described, every thread answered, CI green.
  #150 rebased onto `3c8c66d00` (head `9e37afea5`, 13 commits, each with the colgen tests passing); R
  `b7b5d645d`; 1 `3a4c3df24`; 2 `acc3e24ee`; 3 `ce062999f`; 4 `2cd8a1ea4`; 5 `a3f7b78f2`; 6 written.
  **Next:** the user's review of 6, then #150's push, description and replies, then §5.
- **`T-2.1` parked (`D-516`, 2026-12-02):** #139 closed unmerged, its branch
  `feature/column-generation-pricing-schedule` rebased onto `main` `bdff154d` at `595a75a3` (worktree
  `C:\dev\rcspp-dev`), force-pushed 2026-12-04 after a `git range-diff` check (all 10 commits matched, none lost);
  the old head `c3215efbb` on `backup/column-generation-2026-12-03/pricing-schedule`; design in
  `pricing-schedule.md`, `pricing-schedule-steps.md`, `pricing-schedule-bundle.md`, PR text `pricing-schedule-pr.md`.
- **`T-1.26` replay: done (the user, 2026-12-01), PR #137 (draft, on #132).** Designed in `replay.md`
  (`D-500`-`D-515`; IDs `D-500`+, `F-220`+, `I-100`+); code in `C:\dev\rcspp-options`, branch
  `feature/column-generation-replay` from #132 `97ec7a7e`: 1 `987c48e1` (the dual file, `analysis.py duals`),
  2 `ef532dd9` (`D-513`-`D-515`; `F-223`, `F-224`), 3 `73737a7d` (`cpp-native`), the fix `167ca454` (`F-226`),
  4 `a0d6dc35` (tests), 5 `80fff576` (`analysis.py replay`), 6 `c0da6420` (changelog), all pushed; PR description
  `replay-pr.md` (`replay.md` §10; elementary replays `F-225`, greedy `F-227`); `D-507`'s done-when not recorded.
  Example output: `benchmarks/column_generation/results/replay-example/` there (R201_25, 4 algorithms x 4
  relaxations x 3 layers). Rebased onto `main` 2026-12-02: head `0f66c914`, the plan block on it (`D-370`).
- **Colleagues' meeting 2026-12-02 (no task row):** slides, 15, in LaTeX as the earlier talks:
  `benchmark-results/colgen/presentation/analysis/slides.tex` (figures in `figures/`, `latexmk -pdf slides.tex`;
  recap, `draw` none / LP / integer, `convergence`, duals, replay; the schedule redone with the user: blocks, the
  tree with its Python, the visitors on it; questions: the stack's merge, the engine's needs E1-E3, E2 as a
  binding (`should_stop` exists in C++, Python wires Ctrl-C only, `F-192`)); an earlier web draft:
  <https://claude.ai/artifact/YWUu8M18YqT5xC3AhpiSLs>. Outputs in
  `C:\dev\rcspp-options\benchmarks\column_generation\results\meeting\`: `convergence.toml` (8 runs), `draw.toml`
  (2 runs, integer solve; R201_25 LP 461.30, integer 464.38), the analyses' folders, dual figures by `plot_duals.py`
  there (not a command of the tool: a candidate for one).

## New chat

One task per chat. Paste this, then one sentence for the task (its roadmap row is the full brief):

```text
Column generation work in rcspp, branch feature/column-generation. Read plans/colgen/README.md first and
follow its agent protocol; open other plan files only when the task needs them. Before ending, update the
README status and the task's roadmap row.
Task:
```

## Agent protocol

- **Hard rule (`D-55`):** nothing that stays (code, comments, tests, commit messages, PR and issue texts, `docs/`)
  mentions `plans/colgen`, its files, its IDs or plan-only words ("phase 1", "tier 2"). Write the reason instead.
- Read this file first. Open the others only when the task needs them (see Index).
- Before a chat ends: record decisions (`D-`) and findings (`F-`), update the status above and the task's roadmap row,
  so the next chat starts from them alone.
- Refer to items by ID (`D-`, `Q-`, `P-`, `F-`, `T-`). Do not restate another file's content: link it.
- Code facts belong in `inventory.md`, with `path:line`. Code moves, so re-check a fact before relying on it.
- Q answered → add a `D-` in `decisions.md`, then mark the Q `→ D-xx`. Accepted D are never edited:
  supersede them with a new D.
- Style: tables and bullets, no intros, at most ~200 lines per file, 120 columns (markdownlint `MD013`).
- **Reminders to raise with the user** (don't decide alone):
  - any piece that moves sparse data (masters, pools, arc flows, Python boundary): numpy vs `scipy.sparse` vs
    C++ CSR (`D-16`);
  - any new name: full words (`D-12`).
- These files are not shipped docs. User-facing docs go in `docs/` once the code exists.
- **This branch's layout (`D-565`, supersedes `D-370` from 2026-12-06):** `feature/column-generation` holds the
  plan; it stays on #137's head and is **not** rebased onto the code any more. The new stack's code lives on
  `feature/column-generation-v2` and its layer branches (`D-563`), each in its own worktree; code commits never
  touch `plans/`, plan commits hold only `plans/` and `benchmark-results/`. Commit the plan docs as you go,
  staging and committing in one command (parallel chats share this working copy). Rebasing onto another chat's
  branch or head: propose it to the user first (`D-373`). The user force-pushes.
- **A new feature adds itself to the all-features test (`D-372`):** its runs in the benchmark's two all-features
  files and its check in their test; a package-only feature in the package's all-features test.

## Goal

A **generic** column generation (CG) layer (branch-and-price designed but not implemented yet, `D-20`), built on
the `rcspp` pricing engine. Usable from Python; the C++ layer is an example to copy (`D-142`). Built from
switchable components (LP solver, pricing strategy, stabilization…).
Fast by default. Diagnostics are cheap or can be switched off. It must support a benchmark project that compares
configurations.

## Scope

| in | out (for now) |
|---|---|
| Generic master: rows with `=`/`≥`/`≤`, columns = `rcspp::Column` | Anything VRP-specific in the library (VRP stays in examples and tests) |
| LP backends: HiGHS, Gurobi; SCIP later (`D-05`, `D-06`) | Non-robust cuts (they need new resources) |
| CG loop, pricing strategies, stabilization, column pool | Automatic decomposition (GCG-style) |
| B&P with arc branching (phase 3: design only, `D-20`; SCIP study `Q-22`) | |

## Index

Colleague-facing summaries (2026-10-21): French <https://claude.ai/artifact/CZfDgEKG37NtHWKCcpj2Ab>, English
<https://claude.ai/artifact/BZLej9R9NdVA4dcYt6joCf>. Keep both in sync with `decisions.md` (not yet updated from
`D-58` on). Colleague pages of 2026-10-26: SCIP pros and cons, SoPlex vs HiGHS (links in `prior-art.md`).

| file | contains | read when |
|---|---|---|
| `history.md` | the README's dated status, 2026-11-11 to 2026-11-27, word for word | tracing when or why something happened |
| `main-rebase-2026-12-02.md` | the stack's rebase onto `main` `9b2faf96`: conflicts, fix commits, checks, heads, backups | tracing a PR's last rebase or its fix commit |
| `license-rebase-2026-12-02.md` | the stack rewritten onto `main` `bdff154d` with the new licence headers: checks, heads, backups cleaned | tracing a PR's last rebase |
| `inventory.md` | existing pieces `P-`, facts and pitfalls `F-` | before designing or coding anything |
| `architecture.md` | components, interfaces, how they plug into the existing code, perf and stats design (early proposal: names and details older than the code) | design and implementation |
| `api-sketch.md` | what user code would look like (C++, Python, configs, B&P, custom backend; early proposal, older than the code) | discussing or reviewing the API |
| `phase-1-design.md` | detailed design of phase 1 in C++: signatures, layout, tests, PR breakdown and commits, proposals `DP-` | before implementing phase 1 |
| `phase-1-python.md` | the Python layer (PRs 5–6): bindings, graph pricers, master solvers over the user's model, packaging, tests, commits | before PR 5 |
| `roadmap.md` | phases, tasks `T-`, acceptance criteria | picking up work |
| `decisions.md` | decisions `D-` | before proposing something that may already be decided |
| `questions.md` | open questions `Q-` | before deciding; when blocked |
| `prior-art.md` | SCIP, GCG, Coluna, RouteOpt, HiGHS, python-mip…: comparison + proposals `PA-` | before designing a component |
| `issues.md` + `issues/` | GitHub issues to create (`I-`, one paste-ready file each) and to close | when a finding is outside the plan's code |
| `baseline.md` | measured benchmark results (informative and golden) | before and after perf-sensitive changes |
| `packaging.md` | study notes: Gurobi from Python (B1, B2, C API, adapters), Python packages, C++ packaging and flags | before `T-1.11`, `T-1.12`, or any packaging change |
| `python-layer.md` | the pure-Python layer (`T-1.15`): contents, fix A + B, pool option, commits, comparison with the C++ layer | before coding `T-1.15` |
| `python-layer-records.md` | the pure-Python layer's step records and review findings (B., D., F.) | before fixing or reviewing that layer |
| `python-layer-runs.md` | the pure-Python layer's runs against the C++-backed one (step G): LP values, times, probes of B.15, B.16, D.12, the `ColumnBatch` copy | before deciding those items, planning the full comparison |
| `python-layer-comparison.md` | step H: where the pure layer's extra time goes, the full comparison matrix, `Q-41`'s rule, D.12 after heuristic runs | before running the full comparison or deciding `Q-41` |
| `separation.md` | the colleagues' feedback of 2026-11-09, C++ layer as an example: what moves, open questions, PR shapes, VRP comparisons | before `T-1.17`–`T-1.19` |
| `fold-map.md` (+ `-commits`, `-targets`, `tools/fold_filter.py`) | the stack's rewrite into `examples/column_generation/`: method, filter, every commit, where each item goes, PR heads, final state | before rewriting the stack |
| `fold-record.md` | the rewrite as done: heads, checks, departures, the Linux run, step 6 | before the push or a stack review |
| `fold-review.md` | the read of the eight folded PRs: heads, findings `V.`, coverage, questions | before the fixups or the merge |
| `benchmark-runner.md` | `T-1.10`'s runner: shape, TOML input, output folders, records, statistics, growth per task, coding steps | before coding the runner or a follow-up's option |
| `benchmark-options.md` | `T-1.31`: what comes in, the worktree and build, the commit list, the acceptance runs and their record | working on `T-1.31` |
| `benchmark-review.md` | the read of PR #97: checks run, blockers, should-fix, test gaps, docs, proposal | before fixing #97 |
| `benchmark-solutions.md` | the runner's solutions: `--overwrite`, `solution.json`, the integer solve, the instance's resolved solution, per-iteration data | before step 5's fixup, the integer solve or per-iteration data |
| `measurements.md` | the measurement scripts for the 2026-10-30 presentation: matrix, runner requirements, facts, environment | before writing or running them |
| `comparison-results.md` | the runner comparison's results: rcspp-1 `a6a3ba08c` against rcspp-2 `70633be2a`, 17 cases, 170 runs | before quoting the comparison's numbers |
| `dataset-server.md` | the dataset's tier 1 on the home server (`D-647`): the update, the instances, the matrices, the batch, the progress, stop and resume, the results back | running the dataset's tier 1 on the server |
| `dataset-results.md` | the dataset's tier 1 on the server: provenance, what finished by family, where the time goes, the 23 time-limit runs, tier 2's rule and its problems, the long runs (`D-648`) | before choosing tier 2's instances, or quoting tier 1's numbers |
| `comparison-server.md` | the runner comparison on the home server (`T-1.43`): checks, Python 3.14, the two environments, the smoke run, passes A and B, the results back | running the runner's comparison of rcspp-1 and rcspp-2 on the server |
| `server-setup.md` | the home server (`T-1.24`): the machine, choices, every setup step from scratch, updating, log | setting up or updating a benchmark machine |
| `overnight-runs.md` | the night of 2026-11-20/21: `T-1.19` on the laptop, `T-1.18` on the server, commands, next TOMLs | before starting or reading those runs |
| `meeting-2026-11-25.md` | the roadmap pass's output: the colleagues' questions, what exists, what Python lacks, the all-features test | before the meeting, `T-1.21` or `T-1.29` |
| `features-and-options.md` | `T-1.21`'s table: every feature and option of the engine, the bindings, the package, the C++ example layer, the benchmark and the colleague's PRs, with `path:line`, and the decision on each | before adding an option, binding a feature, or `T-1.29` |
| `phase-2-design.md` | phase 2's frame (three layers, `D-308`), `T-2.3`'s full design (bound, stops, outputs, commits, tests), the other tasks' open questions | before coding or designing a phase 2 task |
| `pricing-schedule-bundle.md` | `T-2.1`'s step 6, the bundle: the API in one place, the TOML format, the tuner's view, the three layers, the PRs | before coding `T-2.1` or its follow-up tasks |
| `pricing-schedule-steps.md` | `T-2.1`'s steps, one section each: step 1 leaves and limits (names, the leaf, limits, statuses, the engine's label cap) | working on a step of `T-2.1` |
| `pricing-schedule.md` | `T-2.1`: why, what exists, the schedule tree, visitors, limits and the label cap, restart or resume, parallel, the tuner, open PRs that help, the split | working on `T-2.1` or a pricing feature |
| `statistics-design.md` | `T-2.5`'s whole design: groups and switches, duals and master values, a pricer's details, the label count, the log, the benchmark's records, commits, checks, as built | working on `T-2.5` |
| `all-features.md` | `T-1.29`: the all-features test's files, runs, checks and commits | working on `T-1.29` or adding a feature |
| `analysis-tool.md` | `T-1.23`: the analysis tool's design (topics 1-10), the commands as designed, the drawing, as built | working on the analysis tool or adding a command |
| `debug-checks.md` (+ `-pr`) | `T-2.7`: setup, commits as built, the overhead, the server run's commands, what is left; the PR description draft | working on `T-2.7` or a check |
| `replay.md` | `T-1.26`: dual files, a replay run on every layer, what it records, the checks, commits, as built | working on `T-1.26` or a replay |
| `post-rebase-runs.md` | the server's check after the rebase onto the kernel stack: commands, files, the comparison | before starting or reading those runs |
| `simplification.md` | the 2026-12-02 feedback: sizes, the small points, YAML, the slim package, the light benchmark, the schedule dropped, merge chunks M1-M4, next steps, `Q-93`-`Q-101` | before any merge, `T-1.40`, `T-1.41` |
| `simplification-layers.md` | the review of each layer: the master solver, the convexity row, the pricer and stages, the loop's parameters | before reworking a layer |
| `refactor.md` | `T-1.40`'s task list: the 2026-12-04 feedback, the replay's speed gap, branches, the row mapping, tasks L0-L6 with status | picking up any refactor task |
| `implementation.md` | the new stack task by task: what is ported from where, the commits, the tests; L0 written (2026-12-06), each later layer before its code | coding any `refactor.md` task |
| `feature-list.md` | every column generation feature with its proposed status, for the colleagues (generated with its page) | before the colleagues' review, or deciding a feature's fate |
| `speed-measurement.md` | `refactor.md` L0.9: the timers of each layer (search, column add, overhead), the plan, the trial, the server's commands and cut rule, the results | before timing the layers or deciding `Q-106` |
| `home-server-runs.md` | the home server's benchmarks and their analysis (`layers-50`), findings for the benchmark | before reading or running a benchmark there |
| `stabilization.md` | `T-2.4` / L3.2: the stabilization callable's math, exact round, context, counts, fallback, interactions, Neame example, commits | before coding or changing stabilization |
| `stabilization-pr.md` | PR #150's description, as posted | before editing #150's description |
| `examples-pr.md` | PR #152's description (L4.1, the Python VRP example), as posted | before editing #152's description |
| `vehicle-types-pr.md` | PR #153's description (L4.2, several vehicle types), as posted | before editing #153's description |
| `docs-pr.md` | PR #154's description (L4.3, the docs test, the hand-written loop out), as posted | before editing #154's description |
| `runner-next.md` | `T-1.43`, `T-1.44`: the review's renames, the matrix and batch scripts, examples, rcspp-2's seconds, bucket stages, the batch's timeout, rounds, resume and the stop file, the runner as built (`D-628`-`D-647`, `F-292`) | before changing the runner's names or its record, or rcspp-2's statistics |
| `runner-design.md` | `T-1.42`'s design talk: the two versions' differences, the YAML, the old formats kept, the record, the commit and digest, the generator, comparing two versions (not the runner's job), `F-289` | before coding the runner or changing its record |
| `stabilization-review.md` | PR #150's review: checks run, findings `F-274`-`F-285` with fixes, what is sound | before fixing #150 |
| `review-143-144-150.md` | the reviews of #143, #144, #150: order, every commit per PR with the comments it answers, after the code, status | working on those reviews |

## Project conventions that apply here

- C++23, core in `cpp/rcspp/` (mostly headers; non-template code in `.cpp`, `D-56`), namespace `rcspp`, snake_case, clang-format/clang-tidy/cpplint/cppcheck.
- Python: pybind11 bindings in `python/bindings/`, package in `python/src/rcspp/`, black/isort/flake8.
- CMake options are named `USE_*` (`USE_PYTHON`, `USE_VRP`, `USE_TESTS`, `USE_COVERAGE`).
- Coverage gates in CI: **100 % lines** for `cpp/rcspp/` and `python/bindings/` (`gcovr.cfg`,
  `scripts/check_cpp_coverage.py`), **90 %** for Python (`ci.yml`).
- Conventional commits (`feat(scope): …`, a pre-commit hook enforces them). Large features go in stacked PRs, each
  building and passing tests at its head.
- Tests: GoogleTest in `tests/cpp/`, pytest in `tests/python/`. Solomon VRPTW instances in `instances/` (git LFS).

## Glossary

| term | meaning |
|---|---|
| RMP | restricted master problem: the master LP over the columns generated so far |
| duals `π` | one per master row, from the LP solver. Pricing turns them into reduced costs |
| pricing | find columns with negative reduced cost (here: an RCSPP solve on a `ResourceGraph`) |
| exact proof | a pricing solve that finished (`AlgorithmStatus::COMPLETE`) and found nothing: the LP is optimal |
| stabilization | smooth the duals between iterations to avoid oscillation and tailing-off |
| Lagrangian bound | lower bound available before CG converges: `z_RMP + Σ_k U_k · min_rc_k` |
| B&P | branch-and-price: branch-and-bound where every node runs CG |
| backend, master solver | adapter to an external LP/MIP solver (HiGHS, Gurobi, SoPlex). The interface `SolverBackend` is renamed `MasterSolver` (`D-67`); older plan text keeps the old name |
