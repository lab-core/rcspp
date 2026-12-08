# An rcspp extension in C++

This package adds a resource function and a resource type to rcspp, written in C++ and used
from Python with rcspp's graphs. It shows the mechanism of issue #145 and nothing more.

- `src/my_real_resource.cpp`: `MyRealResource`, an extension function of a `real` resource that
  adds `factor * arc value`, and its registration, `RCSPP_REGISTER_FUNCTION(MyRealResource,
  double)`.
- `src/my_float_resource.cpp`: `MyFloatResource`, a resource type rcspp does not bind
  (`NumericalResource<float>`), registered as `"my_float"` with
  `RCSPP_REGISTER_RESOURCE_TYPE(MyFloatResource, "my_float")`. Importing the module adds
  `ResourceGraph.add_my_float_resource`, the built-in functions for the type, and a graph class
  for `real` + `my_float`.
- `pyproject.toml`, `CMakeLists.txt`: written by `python -m rcspp.new_extension`, not by hand.
  They pin the rcspp version and the pybind11 version rcspp was built with.
- `tests/`: solve small graphs with `MyRealResource` as the cost, and with a `my_float`
  resource whose bound cuts the cheapest path.

## Build and test

The extension compiles against the headers and CMake package of the installed rcspp wheel, so
rcspp must come from a wheel of the same version. From the repository's root:

```sh
python -m pip wheel . -w dist --no-deps          # rcspp's wheel
python -m pip install --find-links dist rcspp    # rcspp itself
python -m pip install --find-links dist examples/cpp_extension
python -m pytest examples/cpp_extension/tests
```

Then, in Python:

```python
from rcspp.graph import ResourceGraph
from rcspp_example_extension import MyRealResource

graph = ResourceGraph()
graph.add_real_resource(MyRealResource(2.0), ...)
graph.add_my_float_resource(...)  # after importing rcspp_example_extension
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
