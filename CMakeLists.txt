# Root CMakeLists.txt for rcspp

cmake_minimum_required(VERSION 3.26)

project(rcspp-lib LANGUAGES CXX)

include(GNUInstallDirs)

option(CXX "enable C++ compilation" ON)
option(USE_VRP "Enable vrp testing" OFF)
option(USE_PYTHON "Enable Python bindings via pybind11" OFF)
option(USE_TESTS "Enable tests for RCSPP" ON)
option(USE_COVERAGE "Instrument C++ targets with gcov-style coverage" OFF)
option(USE_EXAMPLES "Build the self-contained examples (examples/cpp/custom_strategies)" ON)

enable_testing()

# Coverage instrumentation -----------------------------------------------------
# When enabled, every target that compiles cpp/rcspp or python/bindings code links
# this INTERFACE target so it emits .gcno/.gcda. The header-only templates are
# instantiated into BOTH tests-rcspp and _core; gcovr unions the two object trees.
# Force -O0 (keep NDEBUG from the build type) so line attribution is faithful. -g0 because gcov
# does not need debug info, and with -g MinGW overflows the COFF string table on the test binary.
if(USE_COVERAGE)
  add_library(rcspp_coverage INTERFACE)
  target_compile_options(rcspp_coverage INTERFACE --coverage -O0 -g0)
  target_link_options(rcspp_coverage INTERFACE --coverage)
  # Atomic counter updates avoid races in multi-threaded algorithm code (GCC only;
  # Clang accepts --coverage but not this flag).
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(rcspp_coverage INTERFACE -fprofile-update=atomic)
  endif()
  # Coverage instrumentation can exceed the default COFF section limit; MinGW's equivalent of
  # MSVC's /bigobj.
  if(MINGW)
    target_compile_options(rcspp_coverage INTERFACE -Wa,-mbig-obj)
  endif()
endif()

if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
endif()

if (POLICY CMP0148)
  cmake_policy(SET CMP0148 NEW)
endif()

set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# /usr/local/include is a cmake-detected "implicit" path on macOS but the arm64
# compiler does not actually search it — remove it so cmake adds it explicitly
# when targets (Gurobi, Boost) declare it in their interface includes.
list(REMOVE_ITEM CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES "/usr/local/include")

# Clang-Tidy & compile_commands ------------------------------------------------
# Skipped under USE_COVERAGE: the coverage gate doesn't need linting (pre-commit
# handles that) and clang-tidy roughly doubles build time on the template headers.
# A -DCMAKE_CXX_CLANG_TIDY=... on the command line wins; the CI workflows pass an empty one to
# turn it off. A plain set() would shadow that cache entry, so only set it when there is none.
if(NOT SKBUILD AND NOT USE_COVERAGE AND NOT DEFINED CACHE{CMAKE_CXX_CLANG_TIDY})
  set(CMAKE_CXX_CLANG_TIDY
      "clang-tidy;-config-file=${CMAKE_SOURCE_DIR}/.clang-tidy"
  )
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Set global output directories
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")   # .a, .lib
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")   # .so, .dylib
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")   # executables
set(CMAKE_PDB_OUTPUT_DIRECTORY     "${CMAKE_BINARY_DIR}/bin")   # .pdb (Windows)
set(BUILD_INCLUDE_DIR          "${CMAKE_BINARY_DIR}/include")   # for headers
file(MAKE_DIRECTORY ${BUILD_INCLUDE_DIR})

# Build the core librairy ------------------------------------------------------
add_subdirectory(cpp/rcspp)

# Self-contained examples ------------------------------------------------------
# Built with the library, and run as tests, so that they keep compiling; not in a wheel build.
if(USE_EXAMPLES AND NOT SKBUILD)
  add_subdirectory(examples/cpp/custom_strategies)
endif()

# VRP column generation example + benchmarks -----------------------------------
# The VRP application is an example consumer of the rcspp library; it and its
# benchmark drivers live entirely under examples/cpp/.
if(USE_VRP)
  message("Building vrp column generation example")
  add_subdirectory(examples/cpp)
endif()

# Python bindings --------------------------------------------------------------
if(USE_PYTHON)
  message("Building python wrapper")

  set(PYBIND11_FINDPYTHON ON)
  find_package(Python COMPONENTS Interpreter Development.Module REQUIRED)

  find_package(pybind11 CONFIG QUIET)
  if(pybind11_FOUND)
    message(STATUS "Using installed pybind11 package")
  elseif(EXISTS "${CMAKE_SOURCE_DIR}/extern/pybind11/CMakeLists.txt")
    message(STATUS "Using vendored pybind11 submodule")
    add_subdirectory(extern/pybind11)
  else()
    message(FATAL_ERROR "pybind11 was not found. Install it in the Python build environment or initialize extern/pybind11.")
  endif()

  add_subdirectory(python)
endif()

# Headers and CMake package in the wheel ---------------------------------------
# A wheel ships the headers and a header-only CMake package under the Python package, so that
# extensions can be compiled against the installed rcspp (find_package(rcspp)).
if(SKBUILD)
  include(CMakePackageConfigHelpers)

  set(RCSPP_VERSION "${SKBUILD_PROJECT_VERSION}")
  set(RCSPP_PYBIND11_VERSION "${pybind11_VERSION}")
  set(_rcspp_cmake_dir "${CMAKE_BINARY_DIR}/rcspp-cmake")

  configure_file(cmake/rcsppConfig.cmake.in "${_rcspp_cmake_dir}/rcsppConfig.cmake" @ONLY)
  write_basic_package_version_file("${_rcspp_cmake_dir}/rcsppConfigVersion.cmake"
    VERSION "${RCSPP_VERSION}"
    COMPATIBILITY ExactVersion
    ARCH_INDEPENDENT
  )

  # The library's headers, and the headers an extension adds (rcspp/extension.hpp), which need
  # pybind11 and so are not part of the umbrella header.
  install(DIRECTORY cpp/rcspp DESTINATION rcspp/include FILES_MATCHING PATTERN "*.hpp")
  install(DIRECTORY python/include/rcspp DESTINATION rcspp/include FILES_MATCHING PATTERN "*.hpp")

  # The example extension, for python -m rcspp.new_extension --example: its sources, tests,
  # example.py and guides. Not its packaging files, which the command writes for the installed
  # rcspp, nor its build folder.
  install(DIRECTORY examples/cpp_extension/ DESTINATION rcspp/examples/cpp_extension
    PATTERN "build" EXCLUDE
    PATTERN "__pycache__" EXCLUDE
    PATTERN ".pytest_cache" EXCLUDE
    PATTERN "pyproject.toml" EXCLUDE
    PATTERN "CMakeLists.txt" EXCLUDE
  )
  install(FILES
      "${_rcspp_cmake_dir}/rcsppConfig.cmake"
      "${_rcspp_cmake_dir}/rcsppConfigVersion.cmake"
    DESTINATION rcspp/share/cmake/rcspp
  )
endif()

# RCSPP tests --------------------------------------------------
if(USE_TESTS)
  message("Building tests for RCSPP")
  add_subdirectory(tests/cpp)
endif()

# (Optional) If you are seeing -nostartfiles / -nostdlib unexpectedly, check:
#   - CMAKE_EXE_LINKER_FLAGS
#   - Toolchain file overrides
# and remove those flags unless you *really* intend to supply your own CRT startup.

# target_compile_options(rcspp PRIVATE /W4 /WX)  # Re-enable if desired

# To install the library -------------------------------------------------------
# to be used with: cmake --install build --prefix /usr/local (or .)
if(NOT SKBUILD)
install(TARGETS rcspp
    EXPORT rcsppTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(DIRECTORY ${BUILD_INCLUDE_DIR}/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# set cmake file for package
# to be used with:
# find_package(rcspp)
# target_link_libraries(app PRIVATE rcspp::rcspp)
install(EXPORT rcsppTargets
    FILE rcsppTargets.cmake
    NAMESPACE rcspp::
    DESTINATION lib/cmake/rcspp
)
endif()
