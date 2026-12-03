# The stack rebased onto `main` `bdff154d`: the licence headers (2026-12-02)

`main` moved from `9b2faf96` (`main-rebase-2026-12-02.md`) by three commits, none touching code: #140 and #141 rewrite
the header of every source file (`All rights reserved.` becomes `SPDX-License-Identifier: MIT`, with "and
contributors"), #142 adds `CONTRIBUTING.md`. The stack's own files (441 at #139) carried the old header.

## How

Not a `git rebase`: every commit of the stack (408, with #139's local branch and the plan block) was rewritten as a
snapshot, by a one-off script on git's objects:

- each blob that starts with the old two-line header gets `main`'s three-line one (the C++ and the Python comment
  forms, any year);
- `LICENSE` and `CONTRIBUTING.md` are `main`'s (the stack touches neither);
- the parents are mapped, `9b2faf96` to `bdff154d`; author, committer, dates and messages are unchanged; no commit
  was signed, none is now.

So each file has the new header from the commit that adds it, and no PR gains a header commit. Checked:

| check | result |
|---|---|
| the transform of `9b2faf96`'s tree, plus `LICENSE` and `CONTRIBUTING.md` | identical to `bdff154d`'s tree (and to `eae973b4`'s) |
| each of the 408 commits against its original: author, date, message, diff without the header lines and hunk positions | 0 different |
| each new head against its old head | only header lines, `LICENSE`, `CONTRIBUTING.md` |
| each PR's files (its head against its parent PR's head) | the same list as before |
| old headers left at any head | none |

## Branches

| PR | branch | new head | old head |
|---|---|---|---|
| #61 | `feature/column-generation-core` | `1df08dc1` | `69250f3b` |
| #69 | `-gurobi` | `503781bc` | `a71a998c` |
| #72 | `-pricer` | `9316d918` | `9cc30365` |
| #76 | `-highs` | `dabcbd23` | `76f4989a` |
| #77 | `-python` | `e2e25e7a` | `79473340` |
| #78 | `-python-masters` | `788e8284` | `d33413a2` |
| #80 | `-packaging` | `483b7925` | `91f6795c` |
| #88 | `-pure-python` | `f7c80d54` | `b7c87736` |
| #97 | `-benchmark` | `26db5c22` | `72bf201e` |
| #98 | `-vrp-example` | `5758143d` | `80fd37aa` |
| #99 | `-cpp-vrp-example` | `d46984fe` | `189ba7ee` |
| #114 | `-vehicle-types` | `11c4fa96` | `a7547314` |
| #124 | `-lagrangian-bound` | `d29e7fe8` | `f9333933` |
| #125 | `-benchmark-options` | `bdc765d3` | `10097fd3` |
| #127 | `-statistics` | `fb4cc09b` | `6ca5ba65` |
| #128 | `-all-features` | `8ce8f6a1` | `daf3eeb8` |
| #131 | `-debug-checks` | `eec0f76e` | `2e8672c7` |
| #132 | `-analysis` | `332b049e` | `0a8bf7f3` |
| #137 | `-replay` | `0f66c914` | `53bc35c0` |
| #139 (closed) | `-pricing-schedule` | `595a75a3`, local only | `044cd3ea` |
| plan block | `feature/column-generation` | on `0f66c914` | `992dbdda` |

Backups of the old heads: `backup/license-rebase-2026-12-02/` (one per row).

## Checks (at #139's head `595a75a3`, `C:\dev\rcspp-rebase`)

| check | result |
|---|---|
| build: `_core`, the example's tests, VRP example, `cpp-native` | no errors |
| `tests-column-generation` / `-highs` / `tests-vrp` / VRP command lines | 112 / 25 / 18 / 5 passed |
| package Python tests | 842 passed; 2 failed: the Gurobi interrupt tests, no scipy in `rcspp-options/.venv` |
| example's Python tests | 125 passed, 2 skipped |
| benchmark tests | 753 passed, 1 skipped (Gurobi, no licence) |

The same results as before the rewrite. The PRs' own heads: CI Full, the `run-ci` label removed and added again.

## Signed commits

`CONTRIBUTING.md` asks for signed commits; the ruleset requiring them covers `main` only, where GitHub signs the
squash merges. The stack's commits are unsigned, as before: signing them needs a signing key in git's configuration
(the user's choice) and a rewrite of every commit.

## Backups cleaned

Deleted, each provably kept elsewhere:

- `backup/main-rebase-2026-12-02/`: `core`, `debug-checks` (reachable from kept branches); `plan-branch` (every
  commit patch-equivalent to a kept one); `final-updates` (its tree is #139's old head's); `chunk-a-updates`,
  `chunk-c-updates` (every added line is in `final-updates` or #137's old head); `gurobi`, `highs`, `pricer`,
  `python`, `python-masters`, `packaging`, `pure-python` (each tip an earlier state of its origin branch, force-pushed
  over since).
- `backup/column-generation-local-2026-11-15`, `backup/pure-python-before-batch-copy`,
  `backup/pure-python-before-fixes`, `backup/python-way-fixes`: each tip an earlier state of an origin branch.

Kept, never on origin and with commits found nowhere else: `backup/before-batch-copy` (89), `backup/step-f-wip`
(95), `backup/colgen-plan-before-replay-merge` (8 plan commits), `backup/pricing-schedule-before-replay-rebase` (3).
