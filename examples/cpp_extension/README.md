# An rcspp extension in C++

This package adds resource functions and a resource type to rcspp, written in C++ and used
from Python with rcspp's graphs. It shows the three ways to extend rcspp's resources:

| Example | What it adds | Registered with |
|---|---|---|
| 1. `src/scaled_addition_extension_function.cpp` | One new function of an existing type: `ScaledAdditionExtensionFunction`, an extension function of a `real` resource that adds `factor * arc value`. | `RCSPP_REGISTER_FUNCTION` |
| 2. `src/fuel_resource.cpp` | A resource of an existing type (`real`) whose four functions are all new: `FuelExtension`, `FuelFeasibility`, `FuelCost`, `FuelDominance`. | `RCSPP_REGISTER_FUNCTION`, once per class |
| 3. `src/my_float_resource.cpp` | A new resource type, `MyFloatResource` (`NumericalResource<float>`), named `"my_float"` in Python, and a graph class that combines it with `real` and `int`. | `RCSPP_REGISTER_RESOURCE_TYPE`, `RCSPP_REGISTER_GRAPH` |

In rcspp, a resource is a value type (`real`, `int`, ...) and four functions (extension,
feasibility, cost, dominance). A new function is all that most models need (examples 1 and 2): it
is passed to `add_real_resource` like a built-in one, and runs at the same speed. A new type
(example 3) is only needed for a new kind of value. Importing the module then adds
`ResourceGraph.add_my_float_resource`, the built-in functions for the type, and a graph class for
`real` + `my_float`.

A graph class is compiled for a fixed list of resource types, so a model can only combine the
types of a class that was compiled. rcspp's own classes cover its built-in types; they cannot
include a type it does not know. For a model with `real` + `int` + `my_float`, the example adds
that class with `RCSPP_REGISTER_GRAPH(rcspp::RealResource, rcspp::IntResource, MyFloatResource)`,
in the same source file as the type. List the built-in types first, in the order `real`, `int`,
`real_set`, `int_set`, `bitset`, then the extension's types in alphabetical order of their
Python names: the import refuses a class in another order. Each class adds about 30 seconds to
the build, so list only the combinations that are used, each once. A model's resources may be a
subset of a class's: the solve then uses the smallest class that has all of them. If no class has
them all, rcspp says which combination to list.

Ctrl-C does not interrupt a solve on a graph class of an extension: only `rcspp._core` installs
the signal handler, so such a solve runs to the end.

Each function class derives from one of rcspp's function bases, of one resource type, and can
override any of its virtual methods. Example 1 also overrides `directional_resource_kind()`, so
that backward and bidirectional solves accept it; example 2 does not, so they refuse it.

The other files:

- `example.py`: solves one graph with each example, and one with `real` + `int` + `my_float`, and
  prints the costs and paths. Run it after installing the extension:
  `python examples/cpp_extension/example.py`.
- `pyproject.toml`, `CMakeLists.txt`: written by `python -m rcspp.new_extension`, not by hand.
  They pin the rcspp version and the pybind11 version rcspp was built with, and compile every
  `src/*.cpp` file into one module, `rcspp_example_extension`.
- `tests/`: one test file per example, and one that runs `example.py`.
- `TESTPYPI.md`: the same examples, built from scratch by a user who installed rcspp with pip.

## Build and test

The extension compiles against the headers and CMake package of the installed rcspp wheel, so
rcspp must come from a wheel of the same version. From the repository's root:

```sh
python -m pip wheel . -w dist --no-deps          # rcspp's wheel
python -m pip install --find-links dist rcspp    # rcspp itself
python -m pip install --find-links dist examples/cpp_extension
python -m pytest examples/cpp_extension/tests
python examples/cpp_extension/example.py
```

Then, in Python:

```python
from rcspp.graph import ResourceGraph
from rcspp.resource import AdditionExtensionFunction, MinMaxFeasibilityFunction
from rcspp_example_extension import (  # importing it also adds add_my_float_resource
    FuelCost,
    FuelDominance,
    FuelExtension,
    FuelFeasibility,
    ScaledAdditionExtensionFunction,
)

graph = ResourceGraph()
graph.add_real_resource(ScaledAdditionExtensionFunction(2.0), ...)                  # example 1
graph.add_real_resource(FuelExtension(2.0), FuelFeasibility(10.0), FuelCost(1.5),
                        FuelDominance())                                            # example 2
graph.add_my_float_resource(AdditionExtensionFunction(), MinMaxFeasibilityFunction(0.0, 5.0),
                            ...)                                                    # example 3
```

## Regenerate the packaging files

After a change of rcspp's version or of the templates:

```sh
python -m rcspp.new_extension rcspp_example_extension --update examples/cpp_extension
```

## Requirements

- A C++23 compiler; on Windows, MSVC, like rcspp's wheel.
- The exact rcspp version and pybind11 version the packaging files pin. Rebuild the extension
  after upgrading rcspp.
