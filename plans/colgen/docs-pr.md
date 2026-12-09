<!-- markdownlint-disable -->
<!-- The docs PR's description, as posted: the first line is the title, the rest the body. -->

docs(column_generation): the docs page's example tested, the hand-written loop out

The column generation page, on top of #153: its package section is now run by a test, and the hand-written loop it kept from before the package is gone. Read it commit by commit: each one passes the tests on its own.

## The docs test

`tests/python/test_column_generation_docs.py` runs the Python blocks of the page's section "The column generation package" in order, in one namespace, as a reader would paste them, and checks that the example prints what its comments say. It runs once with highspy, and again with gurobipy when it is installed and licensed: the page now shows the example's master in gurobipy, and the test puts that block in place of the highspy master, without the first block's `import highspy`, so the gurobipy run needs no highspy.

- A block marked `<!-- docs test: fragment -->` uses names the page does not define and is not run: the custom pricer, which calls a rule of the user's, and Neame's smoothing (below).
- Under gurobipy, the columns' ids and order can differ: the test checks the two status lines and a route every run generates.

What the test found:

- **The printed comments were wrong**: the example prints `ColumnGenerationStatus.Optimal 37.5` and `SolverStatus.Optimal 44.0`, not `Optimal 37.5` and `Optimal 44.0`. The comments now show what is printed.
- **Neame's example did not run after the first example**: the first example ends with `run(solve_integer=True)`, which leaves the generated columns integer, and `ColumnGeneration(model, ...)` refuses a model that is no longer an LP. Its block now says it needs a new model, built as in the first example. `neame` itself stays tested through its copy in the end-to-end test and in the all-features test.

## The hand-written loop out

- **The page's "Minimal Python CG loop" is gone.** It did not run (`master` and `distance_matrix` were never defined), it added the columns one Python object at a time, and the package now runs the loop, with its master solvers and pricers as the places for one's own code.
- **The rest of "Your own loop" stays as it was**: `PricingPool`, its filtering and cleanup, the shared pool across processes, and arc rows. Its introduction now says that these parts are for a loop of one's own, that their blocks are sketches over the reader's own objects (`rg`, `master`, `n_customers`...), and that the package does not use `PricingPool` yet: it keeps every column it generates in the model.
- **The package section points to the VRP examples** (`examples/python/vrp/README.md`), one vehicle type or several.
- **The quickstart's "Column generation loop"**, the same loop with an undefined master, becomes a short paragraph: rows on arcs, `update_reduced_costs`, and a link to the column generation page.

## Commits

1. `ea1427866` the docs test; the page's printed comments, its gurobipy master, its fragments
2. `f69b31c13` the hand-written loop out of the page, the pool's sentence, the examples' pointer, the quickstart
3. `8bb398875` the gurobipy run without highspy: the variant kept the first block's `import highspy`, so with gurobipy alone installed it failed on the import; the line is dropped and a test checks it. "Your own loop" says its blocks are sketches

## Tests

- The docs test: 5 tests (the marks known, the gurobipy run without highspy, the page showing what the test checks, the example under highspy and gurobipy).
- The whole Python suite: 726 passed (Windows, highspy and gurobipy). pre-commit and pyright clean. The Sphinx build was not run (it needs Doxygen's XML); markdownlint passes.

🤖 Generated with [Claude Code](https://claude.com/claude-code)

