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
///
/// A new resource type is registered with RCSPP_REGISTER_RESOURCE_TYPE, which also binds a graph
/// of `real` + the type. RCSPP_REGISTER_GRAPH binds other graphs with the type, such as `real` +
/// `int` + the type.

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

// MARK: Graph classes

/// @brief True for the resource types rcspp._core binds (real, int, real_set, int_set, bitset).
template <typename ResourceType>
inline constexpr bool is_builtin_resource_v = false;

#define RCSPP_EXTENSION_BUILTIN(py_name, scalar, ResourceType) \
    template <>                                                \
    inline constexpr bool is_builtin_resource_v<ResourceType> = true;
RCSPP_ALL_RESOURCES(RCSPP_EXTENSION_BUILTIN)
#undef RCSPP_EXTENSION_BUILTIN

/// @brief True for a resource type that RCSPP_REGISTER_RESOURCE_TYPE registered earlier in the
///        same source file (the macro sets it).
template <typename ResourceType>
inline constexpr bool is_extension_resource_v = false;

/// @brief The first type of a graph is its cost: it must be `RealResource`.
template <typename First, typename... Rest>
inline constexpr bool real_first_v = std::is_same_v<First, RealResource>;

/// @brief Every type is built in, or registered in this source file.
template <typename... ResourceTypes>
inline constexpr bool known_types_v =
    ((is_builtin_resource_v<ResourceTypes> || is_extension_resource_v<ResourceTypes>) && ...);

/// @brief At least one type is the extension's: a graph of built-in types only is already in
///        rcspp._core, and binding it a second time would fail at import.
template <typename... ResourceTypes>
inline constexpr bool has_extension_type_v = (is_extension_resource_v<ResourceTypes> || ...);

/// @brief More than two types: the graph of `real` + one extension type is bound by
///        RCSPP_REGISTER_RESOURCE_TYPE, and binding it a second time would fail at import.
template <typename... ResourceTypes>
inline constexpr bool more_than_one_other_type_v = sizeof...(ResourceTypes) > 2;

/// @brief Binds the graph of these resource types in the extension module.
///
/// Throws an ImportError with the macro's name when the module already has the class: pybind11
/// would only say that a type is already registered.
template <typename... ResourceTypes>
void bind_registered_graph(pybind11::module_& m) {
    const std::string class_name = "_" + ::auto_mix_name<ResourceTypes...>() + "_resource_graph";
    if (pybind11::hasattr(m, class_name.c_str())) {
        throw pybind11::import_error("RCSPP_REGISTER_GRAPH: the graph class " + class_name +
                                     " is registered twice in this extension. List each "
                                     "combination once.");
    }

    ::bind_auto_rg<ResourceTypes...>(m);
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
/// For a graph with other types too (`real` + `int` + the new type), add RCSPP_REGISTER_GRAPH.
#define RCSPP_REGISTER_RESOURCE_TYPE(Type, name)                                                  \
    template <>                                                                                   \
    inline constexpr const char* py_type_name<Type>() {                                           \
        return name;                                                                              \
    }                                                                                             \
    template <>                                                                                   \
    inline constexpr const char* add_resource_method_name<Type>() {                               \
        return "add_" name "_resource";                                                           \
    }                                                                                             \
    template <>                                                                                   \
    inline constexpr bool rcspp::extension::is_extension_resource_v<Type> = true;                 \
    [[maybe_unused]] static const bool RCSPP_EXTENSION_CONCAT(rcspp_registered_type_, __LINE__) = \
        ::rcspp::extension::add_resource_type(name, [](pybind11::module_& m) {                    \
            using Value = ::rcspp::extension::NumericalValue<Type>::type;                         \
            ::rcspp::python::bind_function_bases<Type>(m, name);                                  \
            ::rcspp::python::bind_numerical_functions<Type, Value>(m, name);                      \
            bind_auto_rg<::rcspp::RealResource, Type>(m);                                         \
        })

/// @brief Registers one more graph class: the extension module binds a graph of these resource
///        types, so that a Python model can combine the extension's types with others.
///
/// RCSPP_REGISTER_RESOURCE_TYPE already binds the graph of `real` + the new type. List any other
/// combination the models need, one macro per combination:
///
/// @code
/// RCSPP_REGISTER_RESOURCE_TYPE(MyFloatResource, "my_float");
/// RCSPP_REGISTER_GRAPH(rcspp::RealResource, rcspp::IntResource, MyFloatResource);
/// @endcode
///
/// Rules (the first four are checked when the extension compiles, the last two when it is
/// imported):
/// - `rcspp::RealResource` comes first: it is the cost.
/// - At least one type is the extension's own. Each built-in combination is already in rcspp.
/// - More than two types: `real` + one new type is bound by RCSPP_REGISTER_RESOURCE_TYPE.
/// - The macro is in the same source file as the RCSPP_REGISTER_RESOURCE_TYPE of the extension's
///   types, after it.
/// - The types follow Python's order: first the built-in ones in the order real, int, real_set,
///   int_set, bitset, then the extension's own in alphabetical order of their Python names. Each
///   graph class stores one value per type in this order: another order would put an arc's values
///   in the wrong types, so the import refuses it.
/// - Each combination is listed once: the import refuses a repeated one.
///
/// Each graph class takes about as long to compile as the extension's first graph (about 30 s
/// with MSVC), so list only the combinations that are used.
#define RCSPP_REGISTER_GRAPH(...)                                                                  \
    static_assert(::rcspp::extension::real_first_v<__VA_ARGS__>,                                   \
                  "RCSPP_REGISTER_GRAPH: the first type must be rcspp::RealResource, the cost");   \
    static_assert(::rcspp::extension::known_types_v<__VA_ARGS__>,                                  \
                  "RCSPP_REGISTER_GRAPH: a type is neither built in nor registered with "          \
                  "RCSPP_REGISTER_RESOURCE_TYPE earlier in this source file");                     \
    static_assert(::rcspp::extension::has_extension_type_v<__VA_ARGS__>,                           \
                  "RCSPP_REGISTER_GRAPH: list at least one of the extension's types (a graph "     \
                  "of built-in types only belongs to rcspp)");                                     \
    static_assert(::rcspp::extension::more_than_one_other_type_v<__VA_ARGS__>,                     \
                  "RCSPP_REGISTER_GRAPH: real + one type is already bound by "                     \
                  "RCSPP_REGISTER_RESOURCE_TYPE; list at least one more type");                    \
    [[maybe_unused]] static const bool RCSPP_EXTENSION_CONCAT(rcspp_registered_graph_, __LINE__) = \
        ::rcspp::extension::add_registration([](pybind11::module_& m) {                            \
            ::rcspp::extension::bind_registered_graph<__VA_ARGS__>(m);                             \
        })
