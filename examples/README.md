# Examples

Demonstration programs that use the `rcspp` library and the VRP column-generation
solver. They are not part of the installable packages.

## C++ (`examples/cpp/`)

[`custom_strategies/`](cpp/custom_strategies/custom_strategies_main.cpp) builds strategies of
one's own from the labelling kernel's parts: the program of the tutorial in
[`docs/advanced/custom-strategies.md`](../docs/advanced/custom-strategies.md). It is
self-contained (no data file, no solver), built by default (`USE_EXAMPLES=ON`) and run as a
test:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target rcspp-custom-strategies
./build/bin/rcspp-custom-strategies
```

Benchmark drivers for the VRP solver over the Solomon and Gehring & Homberger
instances under [`../instances/`](../instances). They link the reusable
`rcspp-vrp-lib` target and require Gurobi (and optionally Boost).

Build and run (from the repository root):

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DUSE_VRP=ON
cmake --build build --target rcspp-vrp-benchmark
./build/bin/rcspp-vrp-benchmark 2          # 2 instances per C1/R1/RC1 family
```

The large benchmark target is `rcspp-vrp-benchmark-large`.

## Python (`examples/python/`)

[`solve_vrp.py`](python/solve_vrp.py) solves a single VRPTW instance. Build the
Python extension first (`cmake -B build -DUSE_PYTHON=ON && cmake --build build`),
then run:

```bash
# RCSPP subproblem only — no Gurobi required
python examples/python/solve_vrp.py instances/C101_5.txt --subproblem-only

# Full column generation — requires Gurobi + mip
python examples/python/solve_vrp.py instances/C101_5.txt
```
