---
title: Installation
---

# Installation

## Python (recommended)

```bash
pip install rcspp
```

This installs pre-built wheels for Linux (x86_64), macOS, and Windows (AMD64), for CPython 3.11
and 3.12. The package requires Python 3.11+; other versions build from the source distribution.

## C++ library

### Prerequisites

- **CMake ≥ 3.26**
- **C++23 compiler** — Clang 21+ or GCC 13+

### Build from source

```bash
git clone --recursive https://github.com/lab-core/rcspp.git
cd rcspp
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

To also build the Python bindings in the build tree (`import rcspp` from `python/src` finds the
extension under `build/python/rcspp`):

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DUSE_PYTHON=ON
cmake --build build
```

To install the Python package from the source tree instead (scikit-build-core runs CMake itself):

```bash
pip install .
```

### Include in your CMake project

```cmake
find_package(rcspp REQUIRED)
target_link_libraries(my_target PRIVATE rcspp::rcspp)
```

Or via FetchContent:

```cmake
include(FetchContent)
FetchContent_Declare(
    rcspp
    GIT_REPOSITORY https://github.com/lab-core/rcspp.git
    GIT_TAG        main
)
FetchContent_MakeAvailable(rcspp)
target_link_libraries(my_target PRIVATE rcspp)
```
