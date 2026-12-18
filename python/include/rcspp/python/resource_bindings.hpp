// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

/// @file resource_bindings.hpp
/// @brief Helpers that bind the function bases of a resource type, and the built-in functions of
///        a numerical type, shared by rcspp's own module and the extensions that add a resource
///        type (rcspp/extension.hpp).

#pragma once

// Must be defined before any pybind11 header is included.
#ifndef PYBIND11_USE_SMART_HOLDER_AS_DEFAULT
#define PYBIND11_USE_SMART_HOLDER_AS_DEFAULT
#endif

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <cstddef>
#include <limits>
#include <map>
#include <string>
#include <utility>

#include "rcspp/rcspp.hpp"

namespace rcspp::python {

/// @brief Binds the four function bases of @p ResourceType, as `ExtensionFunction_<name>`, ...
template <typename ResourceType>
void bind_function_bases(pybind11::module_& m, const std::string& name) {
    namespace py = pybind11;
    py::class_<ExtensionFunction<ResourceType>, py::smart_holder>(
        m,
        ("ExtensionFunction_" + name).c_str());
    py::class_<FeasibilityFunction<ResourceType>, py::smart_holder>(
        m,
        ("FeasibilityFunction_" + name).c_str());
    py::class_<CostFunction<ResourceType>, py::smart_holder>(m, ("CostFunction_" + name).c_str());
    py::class_<DominanceFunction<ResourceType>, py::smart_holder>(
        m,
        ("DominanceFunction_" + name).c_str());
}

/// @brief Reads a Python dict {node id: (min, max)} into the map of a time-window function.
template <typename Scalar>
std::map<size_t, std::pair<Scalar, Scalar>> time_windows_from_dict(const pybind11::dict& d) {
    std::map<size_t, std::pair<Scalar, Scalar>> map;
    for (const auto& [k, v] : d) {
        auto tup = v.cast<pybind11::tuple>();
        map.emplace(k.cast<size_t>(), std::make_pair(tup[0].cast<Scalar>(), tup[1].cast<Scalar>()));
    }

    return map;
}

/// @brief Binds the built-in functions of a numerical resource type, as
///        `AdditionExtensionFunction_<name>`, ...
template <typename ResourceType, typename Scalar>
void bind_numerical_functions(pybind11::module_& m, const std::string& name) {
    namespace py = pybind11;
    using RT = ResourceType;
    py::class_<AdditionExtensionFunction<RT>, ExtensionFunction<RT>, py::smart_holder>(
        m,
        ("AdditionExtensionFunction_" + name).c_str())
        .def(py::init<>());
    py::class_<ValueCostFunction<RT>, CostFunction<RT>, py::smart_holder>(
        m,
        ("ValueCostFunction_" + name).c_str())
        .def(py::init<>());
    py::class_<TrivialCostFunction<RT>, CostFunction<RT>, py::smart_holder>(
        m,
        ("TrivialCostFunction_" + name).c_str())
        .def(py::init<>());
    py::class_<ValueDominanceFunction<RT>, DominanceFunction<RT>, py::smart_holder>(
        m,
        ("ValueDominanceFunction_" + name).c_str())
        .def(py::init<>());
    py::class_<MinMaxFeasibilityFunction<RT>, FeasibilityFunction<RT>, py::smart_holder>(
        m,
        ("MinMaxFeasibilityFunction_" + name).c_str())
        .def(py::init<Scalar, Scalar>(), py::arg("min_value"), py::arg("max_value"));
    py::class_<TrivialFeasibilityFunction<RT>, FeasibilityFunction<RT>, py::smart_holder>(
        m,
        ("TrivialFeasibilityFunction_" + name).c_str())
        .def(py::init<>());
    py::class_<TimeWindowExtensionFunction<RT>, ExtensionFunction<RT>, py::smart_holder>(
        m,
        ("TimeWindowExtensionFunction_" + name).c_str())
        .def(py::init([](const py::dict& d, Scalar default_max_value) {
                 return TimeWindowExtensionFunction<RT>(time_windows_from_dict<Scalar>(d),
                                                        default_max_value);
             }),
             py::arg("tw_by_node"),
             py::arg("default_max_value") = std::numeric_limits<Scalar>::max() / 2);
    py::class_<TimeWindowFeasibilityFunction<RT>, FeasibilityFunction<RT>, py::smart_holder>(
        m,
        ("TimeWindowFeasibilityFunction_" + name).c_str())
        .def(py::init([](const py::dict& d, Scalar default_max_value) {
                 return TimeWindowFeasibilityFunction<RT>(time_windows_from_dict<Scalar>(d),
                                                          default_max_value);
             }),
             py::arg("tw_by_node"),
             py::arg("default_max_value") = std::numeric_limits<Scalar>::max() / 2);
}

}  // namespace rcspp::python
