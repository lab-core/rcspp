# Prototype: rcspp extensions in C++ (issue #145)

Overnight plan for one unattended session. Read it whole before starting. The design is in
<https://github.com/lab-core/rcspp/issues/145> (`gh issue view 145 --repo lab-core/rcspp`): read it
too. This plan says what to build tonight, in what order, and how to check it.

## Setting

- Worktree: `C:\dev\rcspp-options`. Branch: `prototype/cpp-extensions`, from `main` (bdff154db).
- Work only in this worktree. Never touch `C:\dev\rcspp`, `C:\dev\rcspp-dev` or their branches.
- This plan file stays **uncommitted**: never `git add` it.
- The branch is a prototype. It shows that the design works and what it costs; it is not merged.
  Correctness and a clear report matter more than polish.
- Python: 3.14 (`py -3.14`). Build tools: CMake 4.4, MSVC.

## Rules for the night

- Commit after each step below that passes its check, with a conventional message
  (`feat(extension): ...`, `build(wheel): ...`, `test(extension): ...`) and the attribution lines.
  Commits are signed (`commit.gpgsign` is true): if signing fails, stop committing, keep working,
  and say so in the report.
- The user's usual review of each commit before committing is waived for this branch only.
- Code style: ASCII only in code; blank line after blocks and before step comments; plain, direct
  code, no helper classes beyond what the step needs.
- Never merge, never push to `main`, never force-push. Push only the final branch (step 7).
- A step that fails its check after a few real attempts (about an hour): stop it, keep the work
  that passes on the branch, write down where it stopped and why, and go on with the next step that
  does not depend on it.
- Keep a log of build times (wheel build, extension build) for the report.

## What exists (checked on main)

- `pyproject.toml`: scikit-build-core, `install.components = ["python"]`, so the wheel has no
  headers. pybind11 `>=2.13`, but the bindings use `PYBIND11_USE_SMART_HOLDER_AS_DEFAULT` (pybind11
  3).
- Top `CMakeLists.txt`: headers, `rcsppTargets` and `rcsppConfig.cmake` install only
  `if(NOT SKBUILD)`. `cmake/rcsppConfig.cmake.in` is the config template.
- `cpp/rcspp/CMakeLists.txt`: the library's only `.cpp` is `cpp/rcspp/utils/timer.cpp`
  (`rcspp_objects` OBJECT library, then a SHARED `rcspp`). The umbrella header `rcspp.hpp` is
  generated.
- `python/bindings/resource.cpp`: binds `ExtensionFunction<RT>`, `FeasibilityFunction<RT>`,
  `CostFunction<RT>`, `DominanceFunction<RT>` for every type with `py::smart_holder`, as
  `ExtensionFunction_real`, ... A subclass bound in another module needs these bases registered,
  hence importing `rcspp._core` first.
- `python/bindings/graph_impl.hpp`: graph binding helpers (`bind_mixed_rg`, `bind_auto_rg`,
  `BIND_MIX`, `add_resource_method_name<T>`, `py_type_name<T>`), driven by the X-macro list in
  `python/bindings/resource_types.hpp`.
- `python/src/rcspp/graph.py`: `ResourceGraph` buffers resources, then picks its C++ class from
  `_RG_CLASS` (combination -> class name in `_core.graph`). `_resolve` passes a C++ object through
  unchanged, so a function from another module needs no Python change.
- `python/src/rcspp/_resource_types.py`: fixed `NUMERICAL`, `CONTAINER`, `_ORDER`.
- CI (`.github/workflows/ci.yml`) builds with CMake on Ubuntu and checks that the Python stubs
  match the extension. A binding change may need the stubs regenerated: see how CI checks them.

## Steps

### 1. Headers and CMake package in the wheel

- Make `timer.cpp` inline in its header; remove the source; keep the C++ build and tests working.
- In a wheel build (`SKBUILD`), install into the `python` component, under the package:
  `rcspp/include/rcspp/**.hpp` (the generated umbrella header included) and
  `rcspp/share/cmake/rcspp/rcsppConfig.cmake` + `rcsppConfigVersion.cmake`, exporting a header-only
  INTERFACE target `rcspp::rcspp` (include directory, `cxx_std_23`). Keep the existing non-wheel
  install as it is.
- Record the pybind11 version used for the wheel in the config (`RCSPP_PYBIND11_VERSION`).
- `pyproject.toml`: `[project.entry-points."cmake.prefix"] rcspp = "rcspp"`.
- Python: `rcspp.get_include()` and `rcspp.get_cmake_dir()`.

Check:

- `py -3.14 -m venv .venv-proto`, then build the wheel into `dist/`
  (`.venv-proto/Scripts/python -m pip wheel . -w dist --no-deps`) and install it in `.venv-proto`.
- The installed package contains the headers and the config.
- A scratch CMake project (in the session scratchpad, not the repo) does
  `find_package(rcspp CONFIG REQUIRED)` with `-Drcspp_DIR=<get_cmake_dir()>`, compiles a `.cpp`
  that includes `rcspp/rcspp.hpp` and builds a tiny graph.

### 2. Registration of functions and the generated module

- Installed header `rcspp/extension.hpp`:
  - the smart-holder define and pybind11 includes, in the same order as rcspp's bindings;
  - a list of registrations kept in the extension's shared library (an inline function returning
    a static vector of `void(*)(py::module_&)` or lambdas);
  - `RCSPP_REGISTER_FUNCTION(Class, Args...)`: at namespace scope, adds a registration that binds
    `py::class_<Class, Base, py::smart_holder>(m, "Class").def(py::init<Args...>())`. `Base` is
    deduced from the class by overload resolution on a pointer (`ExtensionFunction<RT>*`,
    `FeasibilityFunction<RT>*`, `CostFunction<RT>*`, `DominanceFunction<RT>*`).
- In `rcsppConfig.cmake`: `rcspp_add_extension(<name> SOURCES ...)`. It finds pybind11, stops with
  a clear message if its version is not `RCSPP_PYBIND11_VERSION`, generates the module source
  (`PYBIND11_MODULE(<name>, m)`: `py::module_::import("rcspp._core")`, then every registration),
  calls `pybind11_add_module`, links `rcspp::rcspp`, and installs the module at the wheel's root so
  that `import <name>` works without any Python file.

### 3. The example with MyRealResource

- `examples/cpp_extension/`: `pyproject.toml`, `CMakeLists.txt`, `src/my_real_resource.cpp`,
  `tests/test_my_real_resource.py`, `README.md`. Package `rcspp-cpp-extension-example`, module
  `rcspp_example_extension` (adjust if a name is taken).
- `MyRealResource`: an `ExtensionFunction<RealResource>` with one `double` constructor argument,
  `factor`, that adds `factor * arc value`. Nothing more: the example shows the mechanism.
- The test builds a small graph with rcspp's Python API, registers the cost with
  `add_real_resource(MyRealResource(2.0), ...)`, solves, and checks the cost against the value
  computed by hand. A second test checks that a wrong constructor argument raises `TypeError`.

Check:

- `.venv-proto/Scripts/python -m pip install --find-links dist examples/cpp_extension`, in the
  normal isolated build (no `--no-build-isolation`), then the example's tests pass.
- If the isolated build cannot find the local wheel, try `--find-links` with an absolute path and
  `PIP_FIND_LINKS`; `--no-build-isolation` is the fallback only, and the report says so.
- Type sharing between the two modules is the main risk. If the solve fails on an unregistered or
  mismatched type, find out why (pybind11 internals version, compiler flags) before going on.

### 4. `python -m rcspp.new_extension <name>`

- Writes `pyproject.toml`, `CMakeLists.txt` and `src/<name>.cpp` (a commented function
  registration) into a new folder named after the extension, with the installed rcspp version and
  `RCSPP_PYBIND11_VERSION` filled in. Refuses to overwrite an existing folder.
- The example's `pyproject.toml` and `CMakeLists.txt` are this command's output (re-generate them
  and commit the result), so that the two never drift apart.

Check: generate a fresh extension in the scratchpad, `pip install` it with `--find-links dist`,
import it.

### 5. MyFloatResource (stretch)

Only if steps 1 to 4 pass.

- Move the graph binding helpers that an extension needs out of `python/bindings/graph_impl.hpp`
  into installed headers (`rcspp/python/...`); rcspp's own bindings include them from there.
  Rebuild and run the existing Python tests: nothing may change for rcspp's own classes.
- Python registry: `_resource_types.py` and the `_RG_CLASS` lookup accept types and graph classes
  added at run time (names, order after the built-in types, class lookup over every registered
  module). `ResourceGraph` gains `add_<name>_resource` when a type is added.
- `RCSPP_REGISTER_RESOURCE_TYPE(Type, "name")`: binds the type's four function bases, the built-in
  functions of numerical types for it (addition, value cost, value dominance, min-max feasibility,
  trivial ones), one graph class `real` + the new type, and on import adds them to rcspp's
  registry (from the generated module, with `py::module_::import("rcspp")...`).
- Example: `using MyFloatResource = rcspp::NumericalResource<float>;` registered as `"my_float"`.
  Test: a graph with a real cost and a `my_float` resource with a min-max bound that cuts the
  cheapest path; check the cost.

Check: the example's tests and rcspp's own Python tests pass. Note the extension's build time.

### 6. CI job

- A job in `.github/workflows/ci.yml` (Ubuntu): build rcspp's wheel, install it, build the example
  with `--find-links`, run its tests. Do not change the existing jobs.

### 7. Report and draft PR

- Run rcspp's Python tests (`tests/python`) against the installed wheel, and the C++ build and
  tests if steps 1 or 5 touched C++.
- Push `prototype/cpp-extensions` and open a **draft** PR to `main`:
  `gh pr create --draft --repo lab-core/rcspp`. Title:
  `Prototype: rcspp extensions in C++ (#145)`. The description, for the user and their colleague:
  - what works, with how it was checked;
  - what does not or was not done, and where each stopped;
  - build times (rcspp wheel, the example extension, with and without MyFloatResource);
  - what the prototype taught about the design in #145 (anything the issue should change);
  - how to try it locally (the commands of steps 1 and 3);
  - `Refs #145` (not `Closes`), and the attribution line.
- Leave the PR as a draft. Do not request reviewers.

## Not tonight

Algorithms (`RCSPP_REGISTER_STRATEGY`), type stubs for extensions, function templates registered
for several types (open question 2 of the issue), documentation beyond the example's README,
publishing anything to PyPI.
