# Writing an rcspp extension in C++, with rcspp installed from TestPyPI

This guide shows what a user of rcspp does to add their own C++ code, with rcspp installed by
`pip`, without the rcspp repository. It builds the repository's example extension
(`examples/cpp_extension`) from scratch:

1. `ScaledAdditionExtensionFunction`: one new function of an existing type, the extension
   function of a `real` resource (it adds `factor * arc value`);
2. `FuelExtension`, `FuelFeasibility`, `FuelCost`, `FuelDominance`: a `real` resource whose four
   functions are all new, the fuel a vehicle uses;
3. `MyFloatResource`: a new resource type, `float` values, used in Python as `my_float`, with a
   graph class that combines it with `real` and `int`.

A short Python script then solves a graph with each, and one with the `int` and `my_float`
resources together. Step 5 runs the same examples, shipped with
rcspp as a ready-made extension, and their tests.

The version to use is the prototype of issue #145, published on TestPyPI as `rcspp==0.0.3.dev3`.
Once a release with extensions is on PyPI, the steps are the same without the two index variables
of step 1.

## What you need

- Python 3.11 to 3.14. TestPyPI has wheels of rcspp for Windows (x86_64), Linux (x86_64) and
  macOS (Apple silicon).
- A C++ compiler that supports C++23:
  - Windows: Visual Studio or the Build Tools, with "Desktop development with C++" (MSVC).
  - Linux: a recent GCC or Clang.
  - macOS: Xcode or the Command Line Tools.
- Nothing else: pip installs CMake, pybind11 and the build backend itself when it builds the
  extension.

Checked on Windows 11 with MSVC 19.51 and Python 3.14. On Linux and macOS, the extension must be
compiled by a compiler compatible with the one rcspp's wheel was built with: that is not checked
yet, and it is the main thing to try there.

## 1. A new folder, a venv, and rcspp from TestPyPI

Keep the folder's path short on Windows (for example `C:\work\rcspp-ext`): the build creates deep
folders, and Windows limits paths to 260 characters.

Windows (PowerShell):

```powershell
mkdir C:\work\rcspp-ext; cd C:\work\rcspp-ext
py -3.14 -m venv venv
.\venv\Scripts\Activate.ps1

# rcspp from TestPyPI; its dependencies and the build tools from PyPI.
$env:PIP_INDEX_URL = "https://test.pypi.org/simple/"
$env:PIP_EXTRA_INDEX_URL = "https://pypi.org/simple/"

python -m pip install "rcspp==0.0.3.dev3"
```

Linux and macOS:

```sh
mkdir -p ~/work/rcspp-ext && cd ~/work/rcspp-ext
python3 -m venv venv
. venv/bin/activate

export PIP_INDEX_URL=https://test.pypi.org/simple/
export PIP_EXTRA_INDEX_URL=https://pypi.org/simple/

python -m pip install "rcspp==0.0.3.dev3"
```

The two index variables also apply to the extension's build in step 3, which installs rcspp
there too. In a new terminal, set them again.

## 2. Create the extension package

```sh
python -m rcspp.new_extension my_ext
```

This writes a folder `my_ext`:

```text
my_ext/
    pyproject.toml   # requires rcspp==0.0.3.dev3 and the pybind11 version rcspp was built with
    CMakeLists.txt   # compiles every src/*.cpp into the Python module my_ext
    src/my_ext.cpp   # a commented example function, MyExtension
```

`pyproject.toml` and `CMakeLists.txt` are not meant to be edited. Your code goes in `src/`: every
`.cpp` file there is compiled into the module. For this guide, delete `src/my_ext.cpp` and add the
three files below.

In rcspp, a resource is a value type (`real`, `int`, ...) and four functions: extension,
feasibility, cost and dominance. Each function class derives from one of rcspp's function bases,
for one resource type, and can override any of its virtual methods. One registration line per
class makes it a Python class: no pybind11 code, no Python file.

### Example 1: one new function

`my_ext/src/scaled_addition_extension_function.cpp`:

```cpp
// Example 1: one new function for an existing resource type. A real resource can use it as its
// extension function, with rcspp's built-in feasibility, cost and dominance functions.

#include <rcspp/extension.hpp>

// Extends a real resource by factor times the arc's value.
class ScaledAdditionExtensionFunction
    : public rcspp::Clonable<ScaledAdditionExtensionFunction,
                             rcspp::ExtensionFunction<rcspp::RealResource>> {
    public:
        explicit ScaledAdditionExtensionFunction(double factor) : factor_(factor) {}

        void extend(const rcspp::RealResource& resource, const rcspp::RealResource& arc,
                    rcspp::RealResource* result) override {
            result->set_value(resource.get_value() + (factor_ * arc.get_value()));
        }

        // A sum along the path: a backward or bidirectional solve may use it, and the default
        // extend_back (the same formula as extend) is correct. Without this, those solves refuse
        // the resource.
        [[nodiscard]] rcspp::DirectionalResourceKind directional_resource_kind() const override {
            return rcspp::DirectionalResourceKind::Accumulate;
        }

    private:
        double factor_;
};

RCSPP_REGISTER_FUNCTION(ScaledAdditionExtensionFunction, double);  // the constructor's arguments
```

`RCSPP_REGISTER_FUNCTION(Class, Args...)` makes `Class` a Python class of the module, a subclass of
rcspp's `ExtensionFunction_real`, with a constructor taking `Args...`. Its resource uses rcspp's
built-in feasibility, cost and dominance functions.

### Example 2: a resource with four new functions

`my_ext/src/fuel_resource.cpp`:

```cpp
// Example 2: a resource of an existing type (real) whose four functions are all new: the fuel
// a vehicle uses. In Python:
//
//     graph.add_real_resource(FuelExtension(2.0), FuelFeasibility(10.0), FuelCost(1.5),
//                             FuelDominance())

#include <rcspp/extension.hpp>

using rcspp::RealResource;

// Extension: the fuel used grows by factor times the arc's value.
class FuelExtension
    : public rcspp::Clonable<FuelExtension, rcspp::ExtensionFunction<RealResource>> {
    public:
        explicit FuelExtension(double factor) : factor_(factor) {}

        void extend(const RealResource& resource, const RealResource& arc,
                    RealResource* result) override {
            result->set_value(resource.get_value() + (factor_ * arc.get_value()));
        }

    private:
        double factor_;
};

// Feasibility: the fuel used stays within the tank.
class FuelFeasibility
    : public rcspp::Clonable<FuelFeasibility, rcspp::FeasibilityFunction<RealResource>> {
    public:
        explicit FuelFeasibility(double tank) : tank_(tank) {}

        auto is_feasible(const RealResource& resource) -> bool override {
            return resource.get_value() <= tank_;
        }

    private:
        double tank_;
};

// Cost: each unit of fuel costs a price.
class FuelCost : public rcspp::Clonable<FuelCost, rcspp::CostFunction<RealResource>> {
    public:
        explicit FuelCost(double price) : price_(price) {}

        auto get_cost(const RealResource& resource) const -> double override {
            return price_ * resource.get_value();
        }

    private:
        double price_;
};

// Dominance: less fuel used is better.
class FuelDominance
    : public rcspp::Clonable<FuelDominance, rcspp::DominanceFunction<RealResource>> {
    public:
        FuelDominance() = default;

        auto check_dominance(const RealResource& lhs, const RealResource& rhs) -> bool override {
            return lhs.get_value() <= rhs.get_value();
        }

        auto fast_check_dominance(const RealResource& lhs, const RealResource& rhs, double delta)
            -> bool override {
            return lhs.get_value() <= rhs.get_value() + delta;
        }
};

RCSPP_REGISTER_FUNCTION(FuelExtension, double);
RCSPP_REGISTER_FUNCTION(FuelFeasibility, double);
RCSPP_REGISTER_FUNCTION(FuelCost, double);
RCSPP_REGISTER_FUNCTION(FuelDominance);  // no constructor arguments
```

The same macro works for the four kinds of function: it finds the base each class derives from.

### Example 3: a new resource type

`my_ext/src/my_float_resource.cpp`:

```cpp
// Example 3: a new resource type, one that rcspp does not bind: values are floats.

#include <rcspp/extension.hpp>

using MyFloatResource = rcspp::NumericalResource<float>;

// In Python: ResourceGraph.add_my_float_resource, and the built-in functions for it
// (AdditionExtensionFunction(), MinMaxFeasibilityFunction(...), ...). It also binds the graph of
// real + my_float.
RCSPP_REGISTER_RESOURCE_TYPE(MyFloatResource, "my_float");

// One more graph, for the models that also have an int resource: real + int + my_float. The
// built-in types come first, in rcspp's order (real, int, real_set, int_set, bitset), then the
// extension's types.
RCSPP_REGISTER_GRAPH(rcspp::RealResource, rcspp::IntResource, MyFloatResource);
```

`RCSPP_REGISTER_RESOURCE_TYPE(Type, "name")` adds a numerical resource type. When the module is
imported, `ResourceGraph` gains `add_my_float_resource`, and the built-in functions
(`AdditionExtensionFunction()`, `MinMaxFeasibilityFunction(...)`, ...) work with it. It also binds
a graph for `real` + `my_float`.

A graph class is compiled for a fixed list of resource types, and rcspp's own classes cannot
include a type it does not know. A model that combines the new type with others needs its own
class: `RCSPP_REGISTER_GRAPH(rcspp::RealResource, rcspp::IntResource, MyFloatResource)` adds the
one for `real` + `int` + `my_float`, in the same source file as the type. List the built-in types
first, in the order `real`, `int`, `real_set`, `int_set`, `bitset`, then the extension's types in
alphabetical order of their Python names: the import refuses a class in another order. List only
the combinations that models use, each once. A model's resources may be a subset of a class's:
the solve then uses the smallest class that has all of them. If no class has them all, rcspp says
which combination to list.

A new type is only needed for a new kind of value: a resource of an existing type with new
behaviour is example 1 or 2.

## 3. Build and install it

```sh
python -m pip install ./my_ext
```

This compiles the extension against the headers inside the installed rcspp package, in about a
minute and a half: most of it is the new type, which compiles a graph and its algorithms for
`real` + `my_float` and another for `real` + `int` + `my_float`, about 30 seconds each
(functions alone take about 20 seconds). After a change in `src/`, run the same command
again.

## 4. Use it from Python

Save this as `run.py`, next to `my_ext`. It is the repository's `examples/cpp_extension/example.py`,
with the module named `my_ext`:

```python
from rcspp import ResourceGraph
from rcspp.resource import (
    AdditionExtensionFunction,
    MinMaxFeasibilityFunction,
    TrivialCostFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)

# Importing the extension also adds ResourceGraph.add_my_float_resource (example 3).
from my_ext import (
    FuelCost,
    FuelDominance,
    FuelExtension,
    FuelFeasibility,
    ScaledAdditionExtensionFunction,
)

# Two paths from 0 to 3, as (value, weight, origin, destination):
# - through 1, values 1 + 1 = 2 and weights 4 + 4 = 8;
# - through 2, values 2 + 2 = 4 and weights 1 + 1 = 2.
ARCS = [(1.0, 4.0, 0, 1), (1.0, 4.0, 1, 3), (2.0, 1.0, 0, 2), (2.0, 1.0, 2, 3)]


def add_nodes_and_arcs(graph, with_weight=False):
    for node_id in range(4):
        graph.add_node(node_id, source=(node_id == 0), sink=(node_id == 3))

    for value, weight, origin, destination in ARCS:
        consumption = (value, weight) if with_weight else value
        graph.add_arc(consumption, origin, destination, cost=value)


def solve(name, graph):
    best = graph.solve(algorithm="simple").solutions[0]
    print(f"{name}: cost {best.cost}, path {best.path_node_ids}")
    return best


# 1. One new function: the cost is 2 * (the path's values).
graph = ResourceGraph()
graph.add_real_resource(
    ScaledAdditionExtensionFunction(2.0),
    TrivialFeasibilityFunction(),
    ValueCostFunction(),
    ValueDominanceFunction(),
)
add_nodes_and_arcs(graph)
best = solve("1. ScaledAdditionExtensionFunction(2.0)", graph)
assert best.cost == 4.0 and best.path_node_ids == [0, 1, 3]

# 2. Four new functions: fuel = 2 * the values, within a tank of 10, at 1.5 per unit.
graph = ResourceGraph()
graph.add_real_resource(FuelExtension(2.0), FuelFeasibility(10.0), FuelCost(1.5), FuelDominance())
add_nodes_and_arcs(graph)
best = solve("2. fuel resource", graph)
assert best.cost == 6.0 and best.path_node_ids == [0, 1, 3]

# 3. A new type: a my_float weight bounded by 5 cuts the cheaper path (weight 8).
graph = ResourceGraph()
graph.add_real_resource(
    AdditionExtensionFunction(),
    TrivialFeasibilityFunction(),
    ValueCostFunction(),
    ValueDominanceFunction(),
)
graph.add_my_float_resource(
    AdditionExtensionFunction(),
    MinMaxFeasibilityFunction(0.0, 5.0),
    TrivialCostFunction(),
    ValueDominanceFunction(),
)
add_nodes_and_arcs(graph, with_weight=True)
best = solve("3. my_float weight <= 5", graph)
assert best.cost == 4.0 and best.path_node_ids == [0, 2, 3]

# 3b. The new type with a built-in one: real + int + my_float, a graph class of the extension
# (RCSPP_REGISTER_GRAPH in my_float_resource.cpp). Three paths from 0 to 4, as
# (value, int weight, my_float weight, middle node), both weights bounded by 5:
# - through 1, values 1 + 1 = 2, int weights 4 + 4 = 8: the int bound cuts it;
# - through 2, values 2 + 2 = 4, my_float weights 4 + 4 = 8: the my_float bound cuts it;
# - through 3, values 3 + 3 = 6, weights 1 + 1 = 2 on both: the only feasible path.
PATHS = [(1.0, 4, 1.0, 1), (2.0, 1, 4.0, 2), (3.0, 1, 1.0, 3)]

graph = ResourceGraph()
graph.add_real_resource(
    AdditionExtensionFunction(),
    TrivialFeasibilityFunction(),
    ValueCostFunction(),
    ValueDominanceFunction(),
)
graph.add_int_resource(
    AdditionExtensionFunction(),
    MinMaxFeasibilityFunction(0, 5),
    TrivialCostFunction(),
    ValueDominanceFunction(),
)
graph.add_my_float_resource(
    AdditionExtensionFunction(),
    MinMaxFeasibilityFunction(0.0, 5.0),
    TrivialCostFunction(),
    ValueDominanceFunction(),
)
for node_id in range(5):
    graph.add_node(node_id, source=(node_id == 0), sink=(node_id == 4))

for value, int_weight, float_weight, middle in PATHS:
    graph.add_arc((value, int_weight, float_weight), 0, middle, cost=value)
    graph.add_arc((value, int_weight, float_weight), middle, 4, cost=value)

best = solve("3b. int weight <= 5 and my_float weight <= 5", graph)
assert best.cost == 6.0 and best.path_node_ids == [0, 3, 4]

print("The extension works with rcspp.")
```

```sh
python run.py
```

Expected output:

```text
1. ScaledAdditionExtensionFunction(2.0): cost 4.0, path [0, 1, 3]
2. fuel resource: cost 6.0, path [0, 1, 3]
3. my_float weight <= 5: cost 4.0, path [0, 2, 3]
3b. int weight <= 5 and my_float weight <= 5: cost 6.0, path [0, 3, 4]
The extension works with rcspp.
```

- In 1, the cost is computed by the extension's C++ function: 2 * (1 + 1) on the path through 1.
- In 2, all four functions are the extension's: fuel 2 *(1 + 1) = 4 fits the tank of 10, and
  costs 1.5* 4 = 6.
- In 3, the path through 1 is still the cheaper one (2 against 4), but it weighs 8 on `my_float`,
  above the bound of 5: rcspp's solver used the extension's resource type and took the path
  through 2.
- In 3b, the graph has `real`, `int` and `my_float` resources, which is the class that
  `RCSPP_REGISTER_GRAPH` added. The cheapest path, through 1, weighs 8 on the `int` resource; the
  next, through 2, weighs 8 on `my_float`. Both bounds are 5, so only the path through 3 is
  feasible.

During a solve, the extension's functions run in C++, called by rcspp's algorithm like its
built-in functions: they are as fast. Python only hands them to the graph, once.

## 5. Run the example shipped with rcspp, and its tests

rcspp's package also contains these three examples as a ready-made extension, with their tests
and a script: the repository's `examples/cpp_extension`. One command copies it into a new folder,
`rcspp_example_extension`, with its packaging files for the installed rcspp. In the same folder
and venv as above (the index variables of step 1 still set):

```sh
python -m rcspp.new_extension --example
python -m pip install ./rcspp_example_extension
python rcspp_example_extension/example.py
python -m pip install pytest
python -m pytest rcspp_example_extension/tests
```

`example.py` is the `run.py` of step 4, with the module named `rcspp_example_extension`, and
prints the same four lines. The tests (11) check each example's costs and paths, backward and
bidirectional solves of example 1, a tank too small for any path in example 2, a wrong
constructor argument, and that `example.py` runs to the end.

## If something goes wrong

- **No C++ compiler found, or C++23 errors** in step 3: install or update the compiler (see
  "What you need"). On Windows, a "Developer PowerShell for VS" finds MSVC for sure.
- **"rcspp ... was built with pybind11 X, but pybind11 Y was found"**: the build did not get the
  pybind11 version that `my_ext/pyproject.toml` requires. Check that pip reads PyPI
  (`PIP_EXTRA_INDEX_URL`).
- **`No matching distribution found for rcspp==0.0.3.dev3`**: the index variables of step 1 are
  not set in this terminal.
- **`TypeError: incompatible function arguments` from `add_real_resource`**, with a class of the
  extension: rcspp and the extension do not share their types, which happens when they were
  compiled by incompatible compilers. Please report it, with the platform and the compiler
  version: it is the open question on Linux and macOS.
- **`FileTracker : error FTK1011` or paths too long** on Windows: move the folder to a shorter
  path (step 1).

## What to remember

- Only `pip install rcspp` is needed: the package contains the C++ headers, the CMake package
  that builds the module, and `python -m rcspp.new_extension`.
- The extension is pinned to the exact rcspp version it was built with. After upgrading rcspp,
  change the version in `my_ext/pyproject.toml` (or run
  `python -m rcspp.new_extension my_ext --update my_ext`) and reinstall the extension.
