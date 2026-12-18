// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#define PYBIND11_USE_SMART_HOLDER_AS_DEFAULT
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <limits>
#include <map>
#include <set>

#include "rcspp/python/resource_bindings.hpp"
#include "rcspp/python/resource_types.hpp"
#include "rcspp/rcspp.hpp"

namespace py = pybind11;

using namespace rcspp;

// ─────────────────────────────────────────────────────────────────────────────

void init_resource(py::module_& m) {
    // ── Abstract bases for every resource type ────────────────────────────────
    // Registered first so derived classes can reference them.

#define BIND_ABSTRACT_BASES(name, scalar, RT) rcspp::python::bind_function_bases<RT>(m, #name);
    RCSPP_ALL_RESOURCES(BIND_ABSTRACT_BASES)
#undef BIND_ABSTRACT_BASES

    // ── Concrete functions for numerical resources ────────────────────────────
    // MapRef_<name> and both time-window classes are included here so they are
    // automatically registered for every numerical resource type.

#define BIND_NUMERICAL_FUNCTIONS(name, scalar, RT) \
    rcspp::python::bind_numerical_functions<RT, scalar>(m, #name);
    RCSPP_NUMERICAL_RESOURCES(BIND_NUMERICAL_FUNCTIONS)
#undef BIND_NUMERICAL_FUNCTIONS

    // -- Concrete functions for SIGNED numerical resources only ---------------
    // CapacityExtensionFunction subtracts when extending backwards, so it needs a signed type.
    // Uniform capacity only: the Python MinMaxFeasibilityFunction has no per-node bounds either,
    // and the two must agree.

    // clang-format off
#define BIND_SIGNED_NUMERICAL_FUNCTIONS(name, scalar, RT)                                   \
    py::class_<CapacityExtensionFunction<RT>, ExtensionFunction<RT>, py::smart_holder>(       \
        m, "CapacityExtensionFunction_" #name)                                                \
        .def(py::init<scalar>(), py::arg("capacity"));
    // clang-format on
    RCSPP_SIGNED_NUMERICAL_RESOURCES(BIND_SIGNED_NUMERICAL_FUNCTIONS)
#undef BIND_SIGNED_NUMERICAL_FUNCTIONS

    // ── Concrete functions for container resources ────────────────────────────

#define BIND_CONTAINER_FUNCTIONS(name, scalar, RT)                                              \
    py::class_<TrivialCostFunction<RT>, CostFunction<RT>, py::smart_holder>(                    \
        m,                                                                                      \
        "TrivialCostFunction_" #name)                                                           \
        .def(py::init<>());                                                                     \
    py::class_<TrivialFeasibilityFunction<RT>, FeasibilityFunction<RT>, py::smart_holder>(      \
        m,                                                                                      \
        "TrivialFeasibilityFunction_" #name)                                                    \
        .def(py::init<>());                                                                     \
    py::class_<SubsetDominanceFunction<RT>, DominanceFunction<RT>, py::smart_holder>(           \
        m,                                                                                      \
        "SubsetDominanceFunction_" #name)                                                       \
        .def(py::init<>());                                                                     \
    py::class_<SupersetDominanceFunction<RT>, DominanceFunction<RT>, py::smart_holder>(         \
        m,                                                                                      \
        "SupersetDominanceFunction_" #name)                                                     \
        .def(py::init<>());                                                                     \
    py::class_<UnionExtensionFunction<RT>, ExtensionFunction<RT>, py::smart_holder>(            \
        m,                                                                                      \
        "UnionExtensionFunction_" #name)                                                        \
        .def(py::init<>());                                                                     \
    py::class_<IntersectionExtensionFunction<RT>, ExtensionFunction<RT>, py::smart_holder>(     \
        m,                                                                                      \
        "IntersectionExtensionFunction_" #name)                                                 \
        .def(py::init<>());                                                                     \
    py::class_<DifferenceExtensionFunction<RT>, ExtensionFunction<RT>, py::smart_holder>(       \
        m,                                                                                      \
        "DifferenceExtensionFunction_" #name)                                                   \
        .def(py::init<>());                                                                     \
    py::class_<SizeFeasibilityFunction<RT>, FeasibilityFunction<RT>, py::smart_holder>(         \
        m,                                                                                      \
        "SizeFeasibilityFunction_" #name)                                                       \
        .def(py::init<size_t, size_t>(), py::arg("min_size"), py::arg("max_size"));             \
    py::class_<NgPathExtensionFunction<RT>, ExtensionFunction<RT>, py::smart_holder>(           \
        m,                                                                                      \
        "NgPathExtensionFunction_" #name)                                                       \
        .def(py::init<std::map<size_t, std::set<scalar>>>(), py::arg("neighborhoods"));         \
    py::class_<IntersectionFeasibilityFunction<RT>, FeasibilityFunction<RT>, py::smart_holder>( \
        m,                                                                                      \
        "IntersectionFeasibilityFunction_" #name)                                               \
        .def(py::init<std::map<size_t, std::set<scalar>>, bool>(),                              \
             py::arg("values_by_node"),                                                         \
             py::arg("forbidden") = true);
    RCSPP_CONTAINER_RESOURCES(BIND_CONTAINER_FUNCTIONS)
#undef BIND_CONTAINER_FUNCTIONS
}
