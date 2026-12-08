# Examples

Demonstration programs that use the `rcspp` library: a vehicle routing problem solved by column
generation. They are not part of the installable packages.

## C++ (`examples/cpp/`)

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

[`solve_vrp.py`](python/solve_vrp.py) solves a VRPTW instance by column generation with
`rcspp.column_generation`, over a HiGHS or Gurobi master, then picks an integer set of routes.
Install rcspp with one of the two LP solvers (`pip install ".[highspy]"` or `".[gurobipy]"` from the
repository's root), then run:

```bash
# Column generation, then the integer plan (HiGHS by default)
python examples/python/solve_vrp.py instances/C101_25.txt

# One pricing call with zero duals: no LP solver needed
python examples/python/solve_vrp.py instances/C101_5.txt --subproblem-only
```

[`solve_vehicle_types.py`](python/solve_vehicle_types.py) solves it with a fleet of several vehicle types, each
with its capacity, fixed cost, cost per distance and limits: one pricer per type, and the plan says which vehicles
to use:

```bash
python examples/python/solve_vehicle_types.py C101_25 --fleet three-sizes
```

The options (also ng-routes), the output and how to extend the model:
[`python/vrp/README.md`](python/vrp/README.md).
