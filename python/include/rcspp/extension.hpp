// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

/// @file extension.hpp
/// @brief Registration of C++ resource functions for an rcspp extension module.
///
/// An extension is a Python module, built by `rcspp_add_extension()` (rcspp's CMake package),
/// whose classes work with rcspp's graphs. Each source file registers its classes at namespace
/// scope:
///
/// @code
/// #include <rcspp/extension.hpp>
///
/// class MyExtension
///     : public rcspp::Clonable<MyExtension, rcspp::ExtensionFunction<rcspp::RealResource>> {
///     ...
/// };
///
/// RCSPP_REGISTER_FUNCTION(MyExtension, double);  // the constructor's argument types
/// @endcode
///
/// The module that `rcspp_add_extension()` generates imports `rcspp._core`, then binds every
/// registered class as a subclass of the function base it derives from.

#pragma once

// The same define and includes, in the same order, as rcspp's own bindings: the classes bound
// here derive from classes bound in rcspp._core with py::smart_holder.
#ifndef PYBIND11_USE_SMART_HOLDER_AS_DEFAULT
#define PYBIND11_USE_SMART_HOLDER_AS_DEFAULT
#endif
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <string>
#include <type_traits>
#include <vector>

#include "rcspp/python/graph_bindings.hpp"
#include "rcspp/python/resource_bindings.hpp"
#include "rcspp/rcspp.hpp"

namespace rcspp::extension {

/// @brief A function that binds one registered class into the extension module.
using Registration = void (*)(pybind11::module_&);

/// @brief The registrations of this extension, in the order the source files add them.
///
/// The list lives in the extension's own shared library: each extension has its own.
inline std::vector<Registration>& registrations() {
    static std::vector<Registration> list;
    return list;
}

/// @brief Adds a registration; returns true so that it can initialize a static variable.
inline bool add_registration(Registration registration) {
    registrations().push_back(registration);
    return true;
}

/// @brief The registrations of resource types, bound before the functions: a function of a new
///        type derives from the type's function bases.
inline std::vector<Registration>& type_registrations() {
    static std::vector<Registration> list;
    return list;
}

/// @brief The Python names of the resource types this extension adds, in registration order.
inline std::vector<std::string>& resource_type_names() {
    static std::vector<std::string> names;
    return names;
}

/// @brief Adds a resource type; returns true so that it can initialize a static variable.
inline bool add_resource_type(const char* name, Registration registration) {
    resource_type_names().emplace_back(name);
    type_registrations().push_back(registration);
    return true;
}

/// @brief The value type of a numerical resource type (`NumericalResource<T>` -> `T`).
template <typename ResourceType>
struct NumericalValue;

template <typename T>
struct NumericalValue<NumericalResource<T>> {
        using type = T;
};

// MARK: Function base

// Overload resolution on a pointer to the class finds the function base it derives from, and the
// resource type with it. A class that derives from none of them, or from two, does not compile.
template <typename ResourceType>
ExtensionFunction<ResourceType>* function_base(ExtensionFunction<ResourceType>*);

template <typename ResourceType>
FeasibilityFunction<ResourceType>* function_base(FeasibilityFunction<ResourceType>*);

template <typename ResourceType>
CostFunction<ResourceType>* function_base(CostFunction<ResourceType>*);

template <typename ResourceType>
DominanceFunction<ResourceType>* function_base(DominanceFunction<ResourceType>*);

/// @brief The function base (extension, feasibility, cost or dominance) a class derives from.
template <typename Class>
using FunctionBase = std::remove_pointer_t<decltype(function_base(static_cast<Class*>(nullptr)))>;

/// @brief The Python name of a class: its C++ name without namespaces.
inline std::string python_name(const std::string& cpp_name) {
    const auto pos = cpp_name.rfind("::");
    if (pos == std::string::npos) {
        return cpp_name;
    }

    return cpp_name.substr(pos + 2);
}

}  // namespace rcspp::extension

#define RCSPP_EXTENSION_CONCAT_INNER(a, b) a##b
#define RCSPP_EXTENSION_CONCAT(a, b) RCSPP_EXTENSION_CONCAT_INNER(a, b)

/// @brief Registers a resource function class: the extension module binds it as a subclass of
///        its function base, with a constructor taking the given argument types.
///
/// Use at namespace scope, once per class: `RCSPP_REGISTER_FUNCTION(MyExtension, double, int);`.
#define RCSPP_REGISTER_FUNCTION(Class, ...)                                                       \
    [[maybe_unused]] static const bool RCSPP_EXTENSION_CONCAT(                                    \
        rcspp_registered_,                                                                        \
        __LINE__) = ::rcspp::extension::add_registration([](pybind11::module_& m) {               \
        pybind11::class_<Class, ::rcspp::extension::FunctionBase<Class>, pybind11::smart_holder>( \
            m,                                                                                    \
            ::rcspp::extension::python_name(#Class).c_str())                                      \
            .def(pybind11::init<__VA_ARGS__>());                                                  \
    })

/// @brief Registers a numerical resource type under a Python name: the extension module binds its
///        function bases, its built-in functions (addition, value cost, value dominance, min-max
///        feasibility, time windows, trivial ones) and a graph class with a `real` cost, and adds
///        the type to rcspp's ResourceGraph (`add_<name>_resource`) when it is imported.
///
/// Use at global namespace scope: `RCSPP_REGISTER_RESOURCE_TYPE(MyFloatResource, "my_float");`.
#define RCSPP_REGISTER_RESOURCE_TYPE(Type, name)                                                  \
    template <>                                                                                   \
    inline constexpr const char* py_type_name<Type>() {                                           \
        return name;                                                                              \
    }                                                                                             \
    template <>                                                                                   \
    inline constexpr const char* add_resource_method_name<Type>() {                               \
        return "add_" name "_resource";                                                           \
    }                                                                                             \
    [[maybe_unused]] static const bool RCSPP_EXTENSION_CONCAT(rcspp_registered_type_, __LINE__) = \
        ::rcspp::extension::add_resource_type(name, [](pybind11::module_& m) {                    \
            using Value = ::rcspp::extension::NumericalValue<Type>::type;                         \
            ::rcspp::python::bind_function_bases<Type>(m, name);                                  \
            ::rcspp::python::bind_numerical_functions<Type, Value>(m, name);                      \
            bind_auto_rg<::rcspp::RealResource, Type>(m);                                         \
        })
