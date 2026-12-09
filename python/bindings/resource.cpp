// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#define PYBIND11_USE_SMART_HOLDER_AS_DEFAULT
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "penalty_handle.hpp"
#include "rcspp/rcspp.hpp"
#include "resource_types.hpp"

namespace py = pybind11;

using namespace rcspp;

// ─────────────────────────────────────────────────────────────────────────────

// The penalties of one value type: the handle Python holds (Penalty_<name>), and the C++ makes
// that rcspp.penalty's descriptors call once the value type is known. std::invalid_argument, a
// refused penalty, reaches Python as ValueError.
template <typename V>
void bind_penalties(py::module_& m, const std::string& name) {
    using Handle = PyPenalty<V>;
    py::class_<Handle>(m, ("Penalty_" + name).c_str())
        .def(
            "cost",
            [](const Handle& h, double excess) { return h.penalty->cost(excess); },
            py::arg("excess"),
            "What an excess costs: 0 for an excess of at most 0, the cost at the limit beyond it.")
        .def(
            "limit",
            [](const Handle& h) { return h.penalty->limit(); },
            "The largest excess allowed, or None.")
        .def(
            "is_hard",
            [](const Handle& h) { return h.penalty->is_hard(); },
            "Whether no excess is allowed.")
        .def(
            "kind",
            [](const Handle& h) -> std::string {
                const Penalty<V>* p = h.penalty.get();
                if (dynamic_cast<const LinearPenalty<V>*>(p) != nullptr) {
                    return "linear";
                }
                if (dynamic_cast<const PiecewiseLinearPenalty<V>*>(p) != nullptr) {
                    return "piecewise_linear";
                }
                if (dynamic_cast<const QuadraticPenalty<V>*>(p) != nullptr) {
                    return "quadratic";
                }
                return "hard";
            },
            "The C++ class make returned: 'hard', 'linear', 'piecewise_linear' or 'quadratic'.")
        .def("__eq__",
             [](const Handle& lhs, const Handle& rhs) { return *lhs.penalty == *rhs.penalty; });
    m.def(("_linear_penalty_" + name).c_str(),
          [](double slope, std::optional<V> up_to) {
              return Handle{LinearPenalty<V>::make(slope, up_to)};
          },
          py::arg("slope"),
          py::arg("up_to") = std::nullopt);
    m.def(("_piecewise_linear_penalty_" + name).c_str(),
          [](const std::vector<std::pair<double, std::optional<V>>>& pieces) {
              std::vector<typename PiecewiseLinearPenalty<V>::Piece> made;
              made.reserve(pieces.size());
              for (const auto& [slope, up_to] : pieces) {
                  made.push_back({.slope = slope, .up_to = up_to});
              }
              return Handle{PiecewiseLinearPenalty<V>::make(std::move(made))};
          },
          py::arg("pieces"));
    m.def(("_quadratic_penalty_" + name).c_str(),
          [](double a, double b, std::optional<V> up_to) {
              return Handle{QuadraticPenalty<V>::make(a, b, up_to)};
          },
          py::arg("a"),
          py::arg("b") = 0.0,
          py::arg("up_to") = std::nullopt);
}

void init_resource(py::module_& m) {
    // ── Penalties ─────────────────────────────────────────────────────────────
    // One handle class per value type of RCSPP_PENALIZED_RESOURCES.
#define BIND_PENALTIES(name, value, RT, value_name) bind_penalties<value>(m, #value_name);
    RCSPP_PENALIZED_RESOURCES(BIND_PENALTIES)
#undef BIND_PENALTIES

    // ── Abstract bases for every resource type ────────────────────────────────
    // Registered first so derived classes can reference them.

#define BIND_ABSTRACT_BASES(name, scalar, RT)                                               \
    py::class_<ExtensionFunction<RT>, py::smart_holder>(m, "ExtensionFunction_" #name);     \
    py::class_<FeasibilityFunction<RT>, py::smart_holder>(m, "FeasibilityFunction_" #name); \
    py::class_<CostFunction<RT>, py::smart_holder>(m, "CostFunction_" #name);               \
    py::class_<DominanceFunction<RT>, py::smart_holder>(m, "DominanceFunction_" #name);
    RCSPP_ALL_RESOURCES(BIND_ABSTRACT_BASES)
#undef BIND_ABSTRACT_BASES

    // ── Concrete functions for numerical resources ────────────────────────────
    // MapRef_<name> and both time-window classes are included here so they are
    // automatically registered for every numerical resource type.

    // clang-format off
#define BIND_NUMERICAL_FUNCTIONS(name, scalar, RT)                                              \
    py::class_<AdditionExtensionFunction<RT>, ExtensionFunction<RT>, py::smart_holder>(         \
        m, "AdditionExtensionFunction_" #name)                                                  \
        .def(py::init<>());                                                                     \
    py::class_<ValueCostFunction<RT>, CostFunction<RT>, py::smart_holder>(                      \
        m, "ValueCostFunction_" #name)                                                          \
        .def(py::init<>());                                                                     \
    py::class_<TrivialCostFunction<RT>, CostFunction<RT>, py::smart_holder>(                    \
        m, "TrivialCostFunction_" #name)                                                        \
        .def(py::init<>());                                                                     \
    py::class_<ValueDominanceFunction<RT>, DominanceFunction<RT>, py::smart_holder>(            \
        m, "ValueDominanceFunction_" #name)                                                     \
        .def(py::init<>());                                                                     \
    py::class_<MinMaxFeasibilityFunction<RT>, FeasibilityFunction<RT>, py::smart_holder>(       \
        m, "MinMaxFeasibilityFunction_" #name)                                                  \
        .def(py::init<scalar, scalar, std::map<size_t, std::pair<scalar, scalar>>>(),           \
             py::arg("min_value"),                                                              \
             py::arg("max_value"),                                                              \
             py::arg("min_max_by_node") = std::map<size_t, std::pair<scalar, scalar>>{});       \
    py::class_<MinMaxDominanceFunction<RT>, DominanceFunction<RT>, py::smart_holder>(           \
        m, "MinMaxDominanceFunction_" #name)                                                    \
        .def(py::init<scalar, scalar, std::map<size_t, std::pair<scalar, scalar>>>(),           \
             py::arg("min_value"),                                                              \
             py::arg("max_value"),                                                              \
             py::arg("min_max_by_node") = std::map<size_t, std::pair<scalar, scalar>>{});       \
    py::class_<TrivialFeasibilityFunction<RT>, FeasibilityFunction<RT>, py::smart_holder>(      \
        m, "TrivialFeasibilityFunction_" #name)                                                 \
        .def(py::init<>());                                                                     \
    py::class_<TimeWindowExtensionFunction<RT>, ExtensionFunction<RT>, py::smart_holder>(       \
        m, "TimeWindowExtensionFunction_" #name)                                                \
        .def(py::init([](const py::dict& d, scalar default_max_value) {                        \
                 std::map<size_t, std::pair<scalar, scalar>> map;                               \
                 for (const auto& [k, v] : d) {                                                 \
                     auto tup = v.cast<py::tuple>();                                            \
                     map.emplace(k.cast<size_t>(),                                              \
                                 std::make_pair(tup[0].cast<scalar>(), tup[1].cast<scalar>())); \
                 }                                                                               \
                 return TimeWindowExtensionFunction<RT>(std::move(map), default_max_value);     \
             }),                                                                                 \
             py::arg("tw_by_node"),                                                              \
             py::arg("default_max_value") = std::numeric_limits<scalar>::max() / 2);            \
    py::class_<TimeWindowFeasibilityFunction<RT>, FeasibilityFunction<RT>, py::smart_holder>(   \
        m, "TimeWindowFeasibilityFunction_" #name)                                              \
        .def(py::init([](const py::dict& d, scalar default_max_value) {                        \
                 std::map<size_t, std::pair<scalar, scalar>> map;                               \
                 for (const auto& [k, v] : d) {                                                 \
                     auto tup = v.cast<py::tuple>();                                            \
                     map.emplace(k.cast<size_t>(),                                              \
                                 std::make_pair(tup[0].cast<scalar>(), tup[1].cast<scalar>())); \
                 }                                                                               \
                 return TimeWindowFeasibilityFunction<RT>(std::move(map), default_max_value);   \
             }),                                                                                 \
             py::arg("tw_by_node"),                                                              \
             py::arg("default_max_value") = std::numeric_limits<scalar>::max() / 2);
    // clang-format on
    RCSPP_NUMERICAL_RESOURCES(BIND_NUMERICAL_FUNCTIONS)
#undef BIND_NUMERICAL_FUNCTIONS

    // -- Concrete functions for SIGNED numerical resources only ---------------
    // CapacityExtensionFunction subtracts when extending backwards, so it needs a signed type.
    // Uniform capacity only: a backward solve needs the caps to agree with the feasibility
    // function's maximums, so per-node bounds from Python are for minimums (the hard range).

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
