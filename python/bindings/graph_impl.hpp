// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// Must be defined before any pybind11 header is included.
#define PYBIND11_USE_SMART_HOLDER_AS_DEFAULT

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include <pybind11/typing.h>

#include <atomic>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

#include "penalty_handle.hpp"
#include "rcspp/rcspp.hpp"
#include "resource_types.hpp"

namespace py = pybind11;

using namespace rcspp;

// ─── SIGINT globals (defined in graph.cpp) ────────────────────────────────────
// g_py_interrupted: set by the C signal handler; polled by the labelling loop.
// g_active_calls:   counts long-running C++ bindings holding the release guard.
extern std::atomic<bool> g_py_interrupted;
extern std::atomic<int> g_active_calls;

// ─── run_interruptible ────────────────────────────────────────────────────────
// Releases the GIL, calls f(), re-acquires the GIL, then raises KeyboardInterrupt
// if g_py_interrupted was set during the call.  Handles both void and non-void callables.
class ActiveCall {
    private:
        struct ActiveCallGuard {
                ActiveCallGuard() { g_active_calls.fetch_add(1, std::memory_order_relaxed); }
                ~ActiveCallGuard() { g_active_calls.fetch_sub(1, std::memory_order_relaxed); }
                ActiveCallGuard(const ActiveCallGuard&) = delete;
                ActiveCallGuard& operator=(const ActiveCallGuard&) = delete;
        };

    public:
        static bool any_active() { return g_active_calls.load(std::memory_order_relaxed) > 0; }

        static bool is_interrupted() { return g_py_interrupted.load(std::memory_order_relaxed); }

        template <typename Callable>
        static auto run_interruptible(Callable&& f) {
            using ResultType = std::invoke_result_t<Callable>;
            if constexpr (std::is_void_v<ResultType>) {
                {
                    ActiveCallGuard guard;
                    py::gil_scoped_release release;
                    std::forward<Callable>(f)();
                }
                check_if_throw_error();
            } else {
                std::optional<ResultType> result;
                {
                    ActiveCallGuard guard;
                    py::gil_scoped_release release;
                    result.emplace(std::forward<Callable>(f)());
                }
                check_if_throw_error();
                return std::move(*result);
            }
        }

        static void mark_interrupted() { g_py_interrupted.store(true, std::memory_order_relaxed); }

        static void check_if_throw_error() {
            if (g_py_interrupted.exchange(false, std::memory_order_relaxed)) {
                PyErr_SetNone(PyExc_KeyboardInterrupt);
                throw py::error_already_set();
            }
        }
};

// ─── Python-facing non-template AlgorithmParams ──────────────────────────────

// The per-node label container of a search's plain params: a LabelList in one order or the
// other, which C++ chooses as its params' container. Append new values at the end: the integer
// values are exposed to Python.
enum class LabelContainer : std::uint8_t {
    List,         // LabelList, the default: a node's labels in storing order
    CostOrdered,  // LabelList(LabelOrder::Cost): a node's labels in cost order
};

struct PyAlgorithmParams : AlgorithmBaseParams {
        // Read by the plain params only: BucketAlgorithmParams keep LabelBuckets, and refuse
        // another choice rather than ignore it.
        LabelContainer label_container = LabelContainer::List;

        PyAlgorithmParams() = default;
        PyAlgorithmParams(const PyAlgorithmParams&) = default;
        PyAlgorithmParams(PyAlgorithmParams&&) = default;
        PyAlgorithmParams& operator=(const PyAlgorithmParams&) = default;
        PyAlgorithmParams& operator=(PyAlgorithmParams&&) = default;
        // Virtual, so that solve() can tell a PyBucketAlgorithmParams it receives as these params.
        virtual ~PyAlgorithmParams() = default;

        template <typename LabelContainerType>
        [[nodiscard]] AlgorithmParams<LabelContainerType> to_params(
            LabelContainerType label_container = LabelContainerType{}) const {
            AlgorithmParams<LabelContainerType> p(*this, std::move(label_container));
            return p;
        }
};

struct PyBucketAlgorithmParams : PyAlgorithmParams {
        size_t bucket_width = 100;  // NOLINT(readability-magic-numbers)
        size_t bucket_resource_index = 0;
        size_t sort_resource_index = 0;
        std::string
            bucket_resource_type;  // empty = use CostResourceType; "real", "int", etc. for explicit
};

// ─── Algorithm dispatch table ─────────────────────────────────────────────────

// Append new values at the end, and never reuse a retired one: the integer values are exposed to
// Python, where Algorithm(n) must not run another algorithm than it used to. 6 was Bidirectional,
// retired for SearchDirection.Bidirectional.
enum class SolverAlgorithm {
    Simple,
    Pushing,
    Pulling,
    Greedy,
    Tabu,
    AStar,
    BoundGuidedGreedy = 7,
    DominanceDive = 8,
    DominanceTabu = 9,
    DominanceImprovingTabu = 10,
};

// Dispatch entry: the strategy, searching in params.direction. A strategy that does not search in
// that direction throws std::invalid_argument (ValueError in Python). The clock's type is the
// cost's; a clock of another type needs the C++ API.
template <SolverAlgorithm SolverId, typename Strategy>
struct AlgoEntry {
        static constexpr SolverAlgorithm value = SolverId;
        template <typename ResourceGraphType, typename CostResourceType,
                  typename LabelContainerType>
        static SolveResult run(ResourceGraphType& rg, double ub,
                               AlgorithmParams<LabelContainerType> p, bool pre, size_t ci) {
            return rg.template solve<Strategy, LabelContainerType, CostResourceType>(ub,
                                                                                     std::move(p),
                                                                                     pre,
                                                                                     ci);
        }

        template <typename ResourceGraphType, typename CostResourceType,
                  typename LabelContainerType>
        static auto create(ResourceGraphType& rg, AlgorithmParams<LabelContainerType> p) {
            return rg.template create_algorithm<Strategy, LabelContainerType, CostResourceType>(
                std::move(p));
        }
};

using AlgorithmTable = std::tuple<
    AlgoEntry<SolverAlgorithm::Simple, strategy::Simple>,
    AlgoEntry<SolverAlgorithm::Pushing, strategy::Pushing>,
    AlgoEntry<SolverAlgorithm::Pulling, strategy::Pulling>,
    AlgoEntry<SolverAlgorithm::Greedy, strategy::Greedy>,
    AlgoEntry<SolverAlgorithm::Tabu, strategy::Tabu>,
    AlgoEntry<SolverAlgorithm::AStar, strategy::AStar>,
    AlgoEntry<SolverAlgorithm::BoundGuidedGreedy, strategy::BoundGuidedGreedy>,
    AlgoEntry<SolverAlgorithm::DominanceDive, strategy::DominanceDive>,
    AlgoEntry<SolverAlgorithm::DominanceTabu, strategy::DominanceTabu>,
    AlgoEntry<SolverAlgorithm::DominanceImprovingTabu, strategy::DominanceImprovingTabu>>;

template <typename ResourceGraphType, typename CostResourceType, typename LabelContainerType,
          typename... Entries>
SolveResult dispatch_algorithm_impl(SolverAlgorithm alg, ResourceGraphType& rg, double ub,
                                    AlgorithmParams<LabelContainerType> p, bool pre, size_t ci,
                                    std::tuple<Entries...>* /*tag*/) {
    SolveResult result;
    const bool matched =
        ((Entries::value == alg
              ? (result =
                     Entries::template run<ResourceGraphType, CostResourceType, LabelContainerType>(
                         rg,
                         ub,
                         p,
                         pre,
                         ci),
                 true)
              : false) ||
         ...);
    if (!matched) {
        throw std::invalid_argument("unknown algorithm: " + std::to_string(static_cast<int>(alg)));
    }
    return result;
}

template <typename ResourceGraphType, typename CostResourceType, typename LabelContainerType>
SolveResult dispatch_algorithm(SolverAlgorithm alg, ResourceGraphType& rg, double ub,
                               AlgorithmParams<LabelContainerType> p, bool pre, size_t ci) {
    p.should_stop = &ActiveCall::is_interrupted;
    return dispatch_algorithm_impl<ResourceGraphType, CostResourceType, LabelContainerType>(
        alg,
        rg,
        ub,
        p,
        pre,
        ci,
        static_cast<AlgorithmTable*>(nullptr));
}

// Builds the algorithm alg names (a Solver's), as dispatch_algorithm solves with it.
template <typename ResourceGraphType, typename CompositionType, typename CostResourceType,
          typename LabelContainerType, typename... Entries>
std::unique_ptr<Algorithm<CompositionType, LabelContainerType>> create_algorithm_impl(
    SolverAlgorithm alg, ResourceGraphType& rg, const AlgorithmParams<LabelContainerType>& p,
    std::tuple<Entries...>* /*tag*/) {
    std::unique_ptr<Algorithm<CompositionType, LabelContainerType>> algorithm;
    const bool matched =
        ((Entries::value == alg ? (algorithm = Entries::template create<ResourceGraphType,
                                                                        CostResourceType,
                                                                        LabelContainerType>(rg, p),
                                   true)
                                : false) ||
         ...);
    // An enum value outside the table (Algorithm(42) from Python) would leave a null algorithm.
    if (!matched || algorithm == nullptr) {
        throw std::invalid_argument("unknown algorithm");
    }
    return algorithm;
}

template <typename ResourceGraphType, typename CompositionType, typename CostResourceType,
          typename LabelContainerType>
std::unique_ptr<Algorithm<CompositionType, LabelContainerType>> create_solver_algorithm(
    SolverAlgorithm alg, ResourceGraphType& rg, AlgorithmParams<LabelContainerType> p) {
    p.should_stop = &ActiveCall::is_interrupted;
    return create_algorithm_impl<ResourceGraphType,
                                 CompositionType,
                                 CostResourceType,
                                 LabelContainerType>(alg,
                                                     rg,
                                                     p,
                                                     static_cast<AlgorithmTable*>(nullptr));
}

// ─── Solver: one algorithm kept for one graph ─────────────────────────────────
// What Python's Solver holds: an algorithm built once, which solves its graph again and again and
// reuses its labels. Bound once, as _Solver, whatever the graph's resource types; SolverFor holds
// the typed graph and algorithm.

class PySolver {
    public:
        PySolver() = default;
        PySolver(const PySolver&) = delete;
        PySolver& operator=(const PySolver&) = delete;
        PySolver(PySolver&&) = delete;
        PySolver& operator=(PySolver&&) = delete;
        virtual ~PySolver() = default;

        /// @brief Solves the graph, as ResourceGraph::solve with an algorithm; the caller releases
        ///        the GIL.
        virtual SolveResult solve(double upper_bound, bool preprocess, size_t cost_index,
                                  const SolveLimitParams& limits) = 0;
        /// @brief How many labels the last solve extended.
        [[nodiscard]] virtual size_t number_of_extended_labels() const = 0;
        /// @brief How many labels the algorithm holds, for its next solve.
        [[nodiscard]] virtual size_t number_of_retained_labels() const = 0;
        /// @brief How many labels the algorithm has allocated since it was built.
        [[nodiscard]] virtual int64_t number_of_created_labels() const = 0;
};

template <typename ResourceGraphType, typename CompositionType, typename CostResourceType,
          typename LabelContainerType>
class SolverFor final : public PySolver {
    public:
        using AlgorithmType = Algorithm<CompositionType, LabelContainerType>;

        // The graph outlives the solver: _make_solver keeps it alive (py::keep_alive), and the
        // algorithm reads its resource factory.
        SolverFor(ResourceGraphType* graph, std::unique_ptr<AlgorithmType> algorithm)
            : graph_(graph), algorithm_(std::move(algorithm)) {}

        SolveResult solve(double upper_bound, bool preprocess, size_t cost_index,
                          const SolveLimitParams& limits) override {
            return graph_->template solve<AlgorithmType, CostResourceType>(algorithm_.get(),
                                                                           upper_bound,
                                                                           preprocess,
                                                                           cost_index,
                                                                           limits);
        }
        [[nodiscard]] size_t number_of_extended_labels() const override {
            return algorithm_->get_number_of_extended_labels();
        }
        [[nodiscard]] size_t number_of_retained_labels() const override {
            return algorithm_->get_label_pool().get_nb_total_labels();
        }
        [[nodiscard]] int64_t number_of_created_labels() const override {
            return algorithm_->get_label_pool().get_nb_created_labels();
        }

    private:
        ResourceGraphType* graph_;
        std::unique_ptr<AlgorithmType> algorithm_;
};

// ─── Resource type → pybind11 method name ────────────────────────────────────

template <typename T>
constexpr const char* add_resource_method_name();

#define GEN_ADD_RESOURCE_NAME(name, scalar, ResourceType)                   \
    template <>                                                             \
    inline constexpr const char* add_resource_method_name<ResourceType>() { \
        return "add_" #name "_resource";                                    \
    }
RCSPP_ALL_RESOURCES(GEN_ADD_RESOURCE_NAME)
#undef GEN_ADD_RESOURCE_NAME

// ─── Python type name per resource type ──────────────────────────────────────

template <typename T>
constexpr const char* py_type_name();

#define GEN_PY_TYPE_NAME(name, scalar, ResourceType)            \
    template <>                                                 \
    inline constexpr const char* py_type_name<ResourceType>() { \
        return #name;                                           \
    }
RCSPP_ALL_RESOURCES(GEN_PY_TYPE_NAME)
#undef GEN_PY_TYPE_NAME

#define GEN_PENALIZED_PY_TYPE_NAME(name, value, ResourceType, value_name) \
    template <>                                                           \
    inline constexpr const char* py_type_name<ResourceType>() {           \
        return #name;                                                     \
    }
RCSPP_PENALIZED_RESOURCES(GEN_PENALIZED_PY_TYPE_NAME)
#undef GEN_PENALIZED_PY_TYPE_NAME

template <>
inline constexpr const char* py_type_name<FiniteStateResource>() {
    return "finite_state";
}

// ─── Resource type resolver ───────────────────────────────────────────────────
// Iterates over ResourceTypes..., finds the first numerical type whose py_type_name
// matches type_name, and calls callback.operator()<ResourceType>() with it.
// Throws py::value_error(param_name) if no match is found.

template <typename... ResourceTypes, typename Callback>
void with_resource_type(const std::string& type_name, const char* param_name, Callback&& cb) {
    bool matched = false;
    if constexpr (sizeof...(ResourceTypes) > 0) {
        auto try_type = [&]<typename ResourceType>() -> bool {
            if constexpr (!is_numerical_resource_v<ResourceType>) {
                return false;
            }
            if (type_name != py_type_name<ResourceType>()) {
                return false;
            }
            cb.template operator()<ResourceType>();
            return true;
        };
        matched = (try_type.template operator()<ResourceTypes>() || ...);
    }
    if (!matched) {
        throw py::value_error(std::string("Unknown or non-numerical ") + param_name + ": '" +
                              type_name + "'");
    }
}

// ─── Params → label container ─────────────────────────────────────────────────
// Calls with_params(AlgorithmParams<LabelContainerType>) with the container py_p asks for: a
// LabelList in the order its label_container names (storing order by default, or cost order: one
// type, so the searches are instantiated once), or for a
// PyBucketAlgorithmParams, LabelBuckets<ResourceType, CostResourceType, CompositionType>, where
// ResourceType is named by py_p.bucket_resource_type (empty: the cost's type; non-numerical types
// are skipped).

template <typename ResourceGraphType, typename CompositionType, typename CostResourceType,
          typename... ResourceTypes, typename Callback>
void with_algorithm_params(ResourceGraphType& rg, const PyAlgorithmParams& params,
                           Callback&& with_params) {
    // One entry point for both kinds of params. With a bucket overload beside it, a call that left
    // out an argument fell through to the plain one, which ran a LabelList search and ignored the
    // bucket settings without a word.
    const auto* bucket_params = dynamic_cast<const PyBucketAlgorithmParams*>(&params);
    if (bucket_params == nullptr) {
        LabelOrder order = LabelOrder::Storing;
        switch (params.label_container) {
            case LabelContainer::List:
                order = LabelOrder::Storing;
                break;
            case LabelContainer::CostOrdered:
                order = LabelOrder::Cost;
                break;
            default:
                throw py::value_error("unknown label_container");
        }
        with_params(params.template to_params<LabelList<CompositionType>>(
            LabelList<CompositionType>(order)));
        return;
    }
    const auto& py_p = *bucket_params;
    if (py_p.label_container != LabelContainer::List) {
        throw py::value_error(
            "BucketAlgorithmParams keep their labels in LabelBuckets: label_container must be "
            "LabelContainer.List (the default), or use AlgorithmParams for another container");
    }
    auto check_index = [&](const char* param, size_t idx, size_t count) {
        if (idx >= count) {
            throw py::value_error(std::string(param) + " " + std::to_string(idx) +
                                  " out of range (graph has " + std::to_string(count) +
                                  " resource(s) of the required type, valid range [0, " +
                                  std::to_string(count - 1) + "])");
        }
    };

    auto run_func = [&]<typename ResourceType>() {
        const auto& factory = rg.get_resource_factory();
        check_index("bucket_resource_index",
                    py_p.bucket_resource_index,
                    factory.template get_num_resource_type<ResourceType>());
        check_index("sort_resource_index",
                    py_p.sort_resource_index,
                    factory.template get_num_resource_type<CostResourceType>());
        using BucketLC = LabelBuckets<ResourceType, CostResourceType, CompositionType>;
        BucketLC lc(py_p.bucket_width, py_p.bucket_resource_index, py_p.sort_resource_index);
        with_params(py_p.template to_params<BucketLC>(std::move(lc)));
    };

    // Run with default template value CostResourceType
    if (py_p.bucket_resource_type.empty()) {
        run_func.template operator()<CostResourceType>();
    } else {
        // Otherwise, retrieve the right template
        with_resource_type<ResourceTypes...>(py_p.bucket_resource_type,
                                             "bucket_resource_type",
                                             run_func);
    }
}

// ─── CostResourceType auto-selection ────────────────────────────────────────────────────
// Picks the first numerical resource in the pack; falls back to RealResource sentinel.

template <typename... ResourceTypes>
struct SelectCostResourceType {
        using type = RealResource;
};

template <typename ResourceType, typename... ResourceTypes>
struct SelectCostResourceType<ResourceType, ResourceTypes...> {
        using type = std::conditional_t<is_numerical_resource_v<ResourceType>, ResourceType,
                                        typename SelectCostResourceType<ResourceTypes...>::type>;
};

// ─── Helper: bind common Graph base methods ───────────────────────────────────

template <typename GraphType>
py::class_<GraphType>& bind_graph_methods(py::class_<GraphType>& c) {
    using ArcType = std::remove_pointer_t<decltype(std::declval<const GraphType&>().get_arc(0))>;
    using NodeType = std::remove_pointer_t<decltype(std::declval<const GraphType&>().get_node(0))>;

    // The getters return None for an id with no node or arc. Their return types say so, so that
    // the generated stubs and help() show `Node | None` rather than `Node`.
    return c
        .def(
            "get_node",
            [](const GraphType& g, size_t node_id) -> py::typing::Optional<NodeType> {
                return py::cast(g.get_node(node_id), py::return_value_policy::reference);
            },
            py::arg("node_id"),
            "The node with this id, or None if there is none.")
        .def(
            "get_arc",
            [](const GraphType& g, size_t arc_id) -> py::typing::Optional<ArcType> {
                return py::cast(g.get_arc(arc_id), py::return_value_policy::reference);
            },
            py::arg("arc_id"),
            "The arc with this id, or None if there is none or it is removed.")
        .def("get_arcs",
             &GraphType::get_arcs,
             py::arg("origin_node_id"),
             py::arg("destination_node_id"),
             py::return_value_policy::reference)
        .def("node_ids", &GraphType::get_node_ids)
        .def("arc_ids",
             [](const GraphType& g) {
                 std::vector<size_t> ids;
                 ids.reserve(g.get_number_of_arcs());
                 g.for_each_arc([&](const auto& arc) { ids.push_back(arc.id); });
                 return ids;
             })
        .def("source_node_ids", &GraphType::get_source_node_ids)
        .def("sink_node_ids", &GraphType::get_sink_node_ids)
        .def("number_of_nodes", &GraphType::get_number_of_nodes)
        .def("number_of_arcs", &GraphType::get_number_of_arcs)
        .def("is_source", &GraphType::is_source, py::arg("node_id"))
        .def("is_sink", &GraphType::is_sink, py::arg("node_id"))
        .def("to_string", &GraphType::to_string, py::arg("print_arcs") = false)
        .def("__str__", [](const GraphType& g) { return g.to_string(); })
        .def("__repr__", [](const GraphType& g) { return g.to_string(); })
        .def("sort_nodes", [](GraphType& g) { g.sort_nodes(); })
        .def(
            "sort_nodes",
            [](GraphType& g, py::function comp) {
                g.sort_nodes([comp](const auto* n1, const auto* n2) -> bool {
                    return py::cast<bool>(comp(n1, n2));
                });
            },
            py::arg("comp"))
        .def("reserve",
             &GraphType::reserve,
             py::arg("n_nodes"),
             py::arg("n_arcs"),
             "Pre-allocate hash-map buckets to avoid rehashing during bulk inserts.")
        .def("remove_arc",
             static_cast<bool (GraphType::*)(size_t)>(&GraphType::remove_arc),
             py::arg("arc_id"))
        .def(
            "remove_arc",
            [](GraphType& g, ArcType* arc) { return g.remove_arc(*arc); },
            py::arg("arc"))
        .def("restore_arc",
             static_cast<bool (GraphType::*)(size_t)>(&GraphType::restore_arc),
             py::arg("arc_id"))
        .def(
            "restore_arc",
            [](GraphType& g, ArcType* arc) { return g.restore_arc(*arc); },
            py::arg("arc"))
        .def("removed_arc_ids", &GraphType::get_removed_arc_ids)
        .def(
            "get_removed_arc",
            [](const GraphType& g, size_t arc_id) -> py::typing::Optional<ArcType> {
                return py::cast(g.get_removed_arc(arc_id), py::return_value_policy::reference);
            },
            py::arg("arc_id"),
            "The removed arc with this id, or None if no removed arc has it.")
        .def(
            "remove_arcs_if",
            [](GraphType& g, py::function pred) {
                return g.remove_arcs_if(
                    [&pred](const ArcType& arc) { return py::cast<bool>(pred(&arc)); });
            },
            py::arg("pred"))
        .def(
            "restore_arcs_if",
            [](GraphType& g, py::function pred) {
                return g.restore_arcs_if(
                    [&pred](const ArcType& arc) { return py::cast<bool>(pred(&arc)); });
            },
            py::arg("pred"))
        .def("remove_arcs",
             static_cast<std::vector<size_t> (GraphType::*)(const std::vector<size_t>&)>(
                 &GraphType::remove_arcs),
             py::arg("arc_ids"),
             py::call_guard<py::gil_scoped_release>())
        .def("restore_arcs",
             static_cast<std::vector<size_t> (GraphType::*)(const std::vector<size_t>&)>(
                 &GraphType::restore_arcs),
             py::arg("arc_ids"),
             py::call_guard<py::gil_scoped_release>())
        .def("force_arc",
             static_cast<std::vector<size_t> (GraphType::*)(size_t)>(&GraphType::force_arc),
             py::arg("arc_id"),
             "Remove all other out-arcs from the arc's origin and all other in-arcs to its "
             "destination. Returns the ids of the removed arcs.")
        .def(
            "force_arc",
            [](GraphType& g, ArcType* arc) { return g.force_arc(*arc); },
            py::arg("arc"),
            "Remove all other out-arcs from the arc's origin and all other in-arcs to its "
            "destination. Returns the ids of the removed arcs.")
        .def("add_rows_to_arc",
             &GraphType::add_rows_to_arc,
             py::arg("arc_id"),
             py::arg("rows"),
             "Append rows to an arc's rows. Returns false if arc_id is invalid.")
        .def("next_arc_id",
             &GraphType::next_arc_id,
             "Return the next arc ID that will be assigned by add_arc().")
        .def(
            "_add_rows_bulk",
            // By const reference: a by-value array would be destroyed inside the
            // py::call_guard scope below, i.e. with the GIL released.
            [](GraphType& g,
               const py::array_t<double, py::array::c_style | py::array::forcecast>& rows) {
                // rows must be sorted by arc_id (column 0) — the Python side
                // guarantees this via np.argsort in _build_base_graph.
                //
                // Process contiguous runs of the same arc_id: look up the arc
                // once per run, reserve capacity once, then push_back every row
                // in the run directly into the arc's rows vector.  This avoids:
                //   • one std::vector<Row> heap allocation per row (old code),
                //   • repeated bounds checks and pointer dereferences per row.
                auto r = rows.unchecked<2>();
                const auto n = r.shape(0);
                py::ssize_t i = 0;
                while (i < n) {
                    const auto arc_id = static_cast<size_t>(r(i, 0));
                    auto* arc = g.get_arc(arc_id);
                    // Find the end of this arc's run.
                    py::ssize_t j = i + 1;
                    while (j < n && static_cast<size_t>(r(j, 0)) == arc_id) {
                        ++j;
                    }
                    if (arc != nullptr) {
                        auto& dr = arc->rows;
                        dr.reserve(dr.size() + static_cast<size_t>(j - i));
                        for (py::ssize_t k = i; k < j; ++k) {
                            dr.push_back(Row{
                                .index = static_cast<size_t>(r(k, 1)),
                                .coefficient = static_cast<long double>(r(k, 2)),
                            });
                        }
                    }
                    i = j;
                }
            },
            py::arg("rows"),
            py::call_guard<py::gil_scoped_release>(),
            "Bulk-append rows from a (N, 3) float64 array [arc_id, row_index, coeff]. "
            "The array must be sorted by arc_id (column 0).");
}

// ─── Helper: bind common ResourceGraph methods ────────────────────────────────
// ResourceTypes: the resource types in the graph (used to dispatch LabelBuckets).

template <typename ResourceGraphType, typename CompositionType,
          typename CostResourceType = RealResource, typename... ResourceTypes>
py::class_<ResourceGraphType, Graph<CompositionType>>& bind_rg_methods(
    py::class_<ResourceGraphType, Graph<CompositionType>>& c) {
    using NodeType = Node<CompositionType>;
    constexpr double INF = std::numeric_limits<double>::infinity();

    return c
        .def("add_node",
             static_cast<NodeType& (ResourceGraphType::*)(size_t, bool, bool)>(
                 &ResourceGraphType::add_node),
             py::arg("node_id"),
             py::arg("source") = false,
             py::arg("sink") = false,
             py::return_value_policy::reference)
        .def(
            "solve",
            [](ResourceGraphType& rg,
               SolverAlgorithm alg,
               double ub,
               const PyAlgorithmParams& py_p,
               bool pre,
               size_t ci) -> SolveResult {
                return ActiveCall::run_interruptible([&] {
                    SolveResult result;
                    with_algorithm_params<ResourceGraphType,
                                          CompositionType,
                                          CostResourceType,
                                          ResourceTypes...>(
                        rg,
                        py_p,
                        [&]<typename LabelContainerType>(AlgorithmParams<LabelContainerType> p) {
                            result = dispatch_algorithm<ResourceGraphType,
                                                        CostResourceType,
                                                        LabelContainerType>(alg,
                                                                            rg,
                                                                            ub,
                                                                            std::move(p),
                                                                            pre,
                                                                            ci);
                        });
                    return result;
                });
            },
            py::arg("algorithm") = SolverAlgorithm::Simple,
            py::arg("upper_bound") = INF,
            py::arg_v("params", PyAlgorithmParams{}, "AlgorithmParams()"),
            py::arg("preprocess") = true,
            py::arg("cost_index") = 0)
        .def(
            "_make_solver",
            [](ResourceGraphType& rg,
               SolverAlgorithm alg,
               const PyAlgorithmParams& py_p) -> std::unique_ptr<PySolver> {
                std::unique_ptr<PySolver> solver;
                with_algorithm_params<ResourceGraphType,
                                      CompositionType,
                                      CostResourceType,
                                      ResourceTypes...>(
                    rg,
                    py_p,
                    [&]<typename LabelContainerType>(AlgorithmParams<LabelContainerType> p) {
                        // A solver keeps its labels for its next solve; max_retained_labels bounds
                        // them.
                        p.release_after_solve = false;
                        solver = std::make_unique<SolverFor<ResourceGraphType,
                                                            CompositionType,
                                                            CostResourceType,
                                                            LabelContainerType>>(
                            &rg,
                            create_solver_algorithm<ResourceGraphType,
                                                    CompositionType,
                                                    CostResourceType,
                                                    LabelContainerType>(alg, rg, std::move(p)));
                    });
                return solver;
            },
            py::arg("algorithm"),
            py::arg("params"),
            py::keep_alive<0, 1>(),
            "Build the algorithm of a Solver (rcspp.graph.Solver), which keeps this graph alive.")
        .def(
            "check_model",
            [](const ResourceGraphType& rg, SearchDirection direction) {
                return rg.check_model(direction).problems;
            },
            py::arg("direction") = SearchDirection::Bidirectional,
            "Run, without solving, the model checks that a search in `direction` needs. Returns "
            "one string per problem found; empty when the model is ready for that search.")
        .def("remove_infeasible_arcs", &ResourceGraphType::remove_infeasible_arcs)
        .def("is_connected",
             &ResourceGraphType::is_connected,
             py::arg("origin_node_id"),
             py::arg("destination_node_id"))
        .def(
            "_add_nodes_bulk",
            [](ResourceGraphType& rg, const std::vector<std::tuple<size_t, bool, bool>>& nodes) {
                for (const auto& [id, source, sink] : nodes) {
                    rg.add_node(id, source, sink);
                }
            },
            py::arg("nodes"),
            py::call_guard<py::gil_scoped_release>())
        .def(
            "clone",
            [](ResourceGraphType& rg, bool include_rows, bool clone_removed_arcs) {
                return rg.clone(include_rows, clone_removed_arcs);
            },
            py::arg("include_rows") = true,
            py::arg("clone_removed_arcs") = false,
            py::call_guard<py::gil_scoped_release>(),
            "Clone this ResourceGraph. Arc IDs are stable across the clone. "
            "The clone has an independent remove/restore state.");
}

// ─── Helper: bind one add_resource method ────────────────────────────────────

template <typename ResourceGraphType, typename CompositionType, typename ResourceType>
void bind_add_resource(py::class_<ResourceGraphType, Graph<CompositionType>>& rg) {
    rg.def(
        add_resource_method_name<ResourceType>(),
        static_cast<void (ResourceGraphType::*)(std::unique_ptr<ExtensionFunction<ResourceType>>,
                                                std::unique_ptr<FeasibilityFunction<ResourceType>>,
                                                std::unique_ptr<CostFunction<ResourceType>>,
                                                std::unique_ptr<DominanceFunction<ResourceType>>)>(
            &ResourceGraphType::template add_resource<ResourceType>),
        py::arg("extension_function"),
        py::arg("feasibility_function"),
        py::arg("cost_function"),
        py::arg("dominance_function"));
}

// ─── Helper: bind resource-specific methods ───────────────────────────────────

template <typename ResourceGraphType, typename CompositionType, typename... ResourceTypes>
void bind_resource_graph_impl(py::class_<ResourceGraphType, Graph<CompositionType>>& rg) {
    using AddArcTuple =
        std::tuple<std::vector<component_initializer_type_tuple_t<ResourceTypes>>...>;

    // A penalised type has no add_<type>_resource: the presets register it, through the
    // registrars of bind_total_cost_rg.
    (
        [&] {
            if constexpr (!CarriesPenalty<ResourceTypes>) {
                bind_add_resource<ResourceGraphType, CompositionType, ResourceTypes>(rg);
            }
        }(),
        ...);

    rg.def("add_arc",
           static_cast<Arc<CompositionType>& (
               ResourceGraphType::*)(const AddArcTuple&, size_t, size_t, double, std::vector<Row>)>(
               &ResourceGraphType::add_arc),
           py::arg("resource_consumption"),
           py::arg("origin_node_id"),
           py::arg("destination_node_id"),
           py::arg("cost") = 0.0,
           py::arg("rows") = std::vector<Row>{},
           py::return_value_policy::reference);

    rg.def("update_arc",
           static_cast<void (ResourceGraphType::*)(Arc<CompositionType>*,
                                                   const AddArcTuple&,
                                                   std::optional<double>)>(
               &ResourceGraphType::update_arc),
           py::arg("arc"),
           py::arg("resource_consumption"),
           py::arg("cost") = std::nullopt);

    rg.def(
        "_add_arcs_bulk",
        [](ResourceGraphType& rg,
           const std::vector<AddArcTuple>& consumptions,
           const std::vector<size_t>& origins,
           const std::vector<size_t>& dests,
           const std::vector<double>& costs,
           const std::vector<std::vector<Row>>& rows) {
            // Check every arc before adding any, so a refused arc leaves the graph unchanged
            // instead of holding the arcs before it.
            for (size_t i = 0; i < consumptions.size(); ++i) {
                rg.check_new_arc(origins[i], dests[i]);
            }
            for (size_t i = 0; i < consumptions.size(); ++i) {
                rg.add_arc(consumptions[i], origins[i], dests[i], costs[i], rows[i]);
            }
        },
        py::arg("consumptions"),
        py::arg("origin_ids"),
        py::arg("destination_ids"),
        py::arg("costs"),
        py::arg("rows"),
        py::call_guard<py::gil_scoped_release>());

    if constexpr ((std::is_same_v<ResourceTypes, RealResource> || ...)) {
        rg.def(
            "update_reduced_costs",
            [](ResourceGraphType& rg,
               py::array_t<double, py::array::c_style | py::array::forcecast>
                   duals_arr,
               size_t cost_index) {
                // Buffer access while GIL is held — just a pointer read (O(1)).
                // Copy via fast memcpy into a vector, then release the GIL for
                // the actual reduced-cost computation across all arcs.
                auto buf = duals_arr.request();
                std::vector<double> duals_vec(static_cast<const double*>(buf.ptr),
                                              static_cast<const double*>(buf.ptr) + buf.size);
                ActiveCall::run_interruptible(
                    [&] { rg.template update_reduced_costs<RealResource>(duals_vec, cost_index); });
            },
            py::arg("duals"),
            py::arg("cost_index") = 0);
    }
}

// ─── Helper: build the full block for a set of resource types ─────────────────

// constructible: whether Python may construct the graph class (py::init); the base of a total-cost
// class is not, since only the total-cost class makes a total-cost graph.
template <typename ResourceGraphType, typename CompositionType, typename CostResourceType,
          typename... ResourceTypes>
void bind_resource_graph_block(py::module_& m, const char* rg_name, const char* graph_name,
                               const char* node_name, const char* arc_name,
                               bool constructible = true) {
    py::class_<Node<CompositionType>>(m, node_name)
        .def_readonly("id", &Node<CompositionType>::id)
        .def_readonly("source", &Node<CompositionType>::source)
        .def_readonly("sink", &Node<CompositionType>::sink)
        .def("__str__", &Node<CompositionType>::to_string)
        .def("__repr__", &Node<CompositionType>::to_string);

    py::class_<Arc<CompositionType>>(m, arc_name)
        .def_readonly("id", &Arc<CompositionType>::id)
        .def(
            "origin",
            [](const Arc<CompositionType>& a) -> Node<CompositionType>* { return a.origin; },
            py::return_value_policy::reference)
        .def(
            "destination",
            [](const Arc<CompositionType>& a) -> Node<CompositionType>* { return a.destination; },
            py::return_value_policy::reference)
        .def_readwrite("cost", &Arc<CompositionType>::cost)
        .def_readwrite("rows", &Arc<CompositionType>::rows)
        .def("__str__", &Arc<CompositionType>::to_string)
        .def("__repr__", &Arc<CompositionType>::to_string);

    {
        py::class_<Graph<CompositionType>> g(m, graph_name);
        bind_graph_methods(g);
    }

    py::class_<ResourceGraphType, Graph<CompositionType>> rg(m, rg_name);
    bind_rg_methods<ResourceGraphType, CompositionType, CostResourceType, ResourceTypes...>(rg);
    if (constructible) {
        rg.def(py::init<>());
    }
    bind_resource_graph_impl<ResourceGraphType, CompositionType, ResourceTypes...>(rg);
}

// ─── Helper: bind a mixed-resource graph ─────────────────────────────────────

template <typename CostResourceType, typename... ResourceTypes>
void bind_mixed_rg(py::module_& m, const char* name) {
    using CompositionType = ResourceTypeComposition<ResourceTypes...>;
    using ResourceGraphType = ResourceGraph<ResourceTypes...>;
    std::string rg = std::string("_") + name + "_resource_graph";
    std::string g = std::string("_") + name + "_graph";
    std::string n = std::string("_") + name + "_node";
    std::string a = std::string("_") + name + "_arc";
    bind_resource_graph_block<ResourceGraphType,
                              CompositionType,
                              CostResourceType,
                              ResourceTypes...>(m, rg.c_str(), g.c_str(), n.c_str(), a.c_str());
}

// ─── Auto class-name builder and binder ──────────────────────────────────────

template <typename... ResourceTypes>
std::string auto_mix_name() {
    std::vector<const char*> names = {py_type_name<ResourceTypes>()...};
    std::string s;
    for (size_t i = 0; i < names.size(); ++i) {
        if (i > 0) {
            s += '_';
        }
        s += names[i];
    }
    return s;
}

template <typename... ResourceTypes>
void bind_auto_rg(py::module_& m) {
    using CostResourceType = typename SelectCostResourceType<ResourceTypes...>::type;
    bind_mixed_rg<CostResourceType, ResourceTypes...>(m, auto_mix_name<ResourceTypes...>().c_str());
}

#define BIND_MIX(...) bind_auto_rg<__VA_ARGS__>(m)

// ─── Total-cost graphs: the graphs of soft constraints ───────────────────────
// _tc_<types>_resource_graph, a TotalCostResourceGraph<ResourceTypes...>, whose cost counts every
// component's (the penalties); and its base, _tc_<types>_resource_graph_base, the plain
// ResourceGraph<ResourceTypes...> its clone() returns (the clone keeps the total-cost functions:
// they are in the resource factory it copies). Python constructs the first only.
//
// Each penalised type gets two registrars, which call the C++ shortcuts: the shortcuts decide hard
// or soft and pick the functions, and their check of the graph's type passes, since they are
// called on TotalCostResourceGraph itself.
//   _add_penalized_range_<type>(minimum, below, maximum, above, min_at)
//   _add_penalized_window_<type>(windows, late, default_max)
// A penalty argument is a Penalty_<value> handle, or None for the hard side. With the
// finite_state type, one more registrar registers a builder's machine (the presets' builders):
//   _add_finite_state(machine, corrected_dominance, letters_left, sources)

template <typename ResourceType, typename ClassType>
void bind_penalized_registrars(ClassType& tc) {
    using GraphType = typename ClassType::type;
    using V = std::decay_t<decltype(std::declval<ResourceType>().get_value())>;
    using Side = std::optional<PyPenalty<V>>;
    using Windows = std::map<size_t, std::pair<V, V>>;
    const std::string name = py_type_name<ResourceType>();
    tc.def(("_add_penalized_range_" + name).c_str(),
           [](GraphType& g,
              V minimum,
              const Side& below,
              V maximum,
              const Side& above,
              const std::set<size_t>& min_at) {
               add_penalized_range_resource<ResourceType>(g,
                                                          {.min = minimum,
                                                           .below = penalty_or_hard(below),
                                                           .max = maximum,
                                                           .above = penalty_or_hard(above)},
                                                          min_at);
           },
           py::arg("minimum"),
           py::arg("below"),
           py::arg("maximum"),
           py::arg("above"),
           py::arg("min_at"));
    tc.def(("_add_penalized_window_" + name).c_str(),
           [](GraphType& g, Windows windows, const Side& late, std::optional<V> default_max) {
               add_penalized_window_resource<ResourceType>(
                   g,
                   std::move(windows),
                   penalty_or_hard(late),
                   default_max.value_or(std::numeric_limits<V>::max() / 2));
           },
           py::arg("windows"),
           py::arg("late"),
           py::arg("default_max") = std::nullopt);
}

template <typename... ResourceTypes>
void bind_total_cost_rg(py::module_& m) {
    using CompositionType = ResourceTypeComposition<ResourceTypes...>;
    using BaseType = ResourceGraph<ResourceTypes...>;
    using GraphType = TotalCostResourceGraph<ResourceTypes...>;
    using CostResourceType = typename SelectCostResourceType<ResourceTypes...>::type;
    const std::string name = "_tc_" + auto_mix_name<ResourceTypes...>();
    bind_resource_graph_block<BaseType, CompositionType, CostResourceType, ResourceTypes...>(
        m,
        (name + "_resource_graph_base").c_str(),
        (name + "_graph").c_str(),
        (name + "_node").c_str(),
        (name + "_arc").c_str(),
        /*constructible=*/false);
    py::class_<GraphType, BaseType> tc(m, (name + "_resource_graph").c_str());
    tc.def(py::init<>());
    (
        [&] {
            if constexpr (CarriesPenalty<ResourceTypes> &&
                          !std::is_same_v<ResourceTypes, FiniteStateResource>) {
                bind_penalized_registrars<ResourceTypes>(tc);
            }
        }(),
        ...);
    if constexpr ((std::is_same_v<ResourceTypes, FiniteStateResource> || ...)) {
        tc.def(
            "_add_finite_state",
            [](GraphType& g,
               const PyFiniteStateMachine& machine,
               bool corrected_dominance,
               std::map<size_t, int>
                   letters_left,
               std::set<size_t>
                   sources) {
                add_finite_state_resource(g,
                                          machine.machine,
                                          {.corrected_dominance = corrected_dominance,
                                           .letters_left = std::move(letters_left),
                                           .sources = std::move(sources)});
            },
            py::arg("machine"),
            py::arg("corrected_dominance"),
            py::arg("letters_left"),
            py::arg("sources"));
    }
}

// ─── Forward declarations for sub-init functions ─────────────────────────────
void init_graph_mix2(py::module_& /*m*/);
void init_graph_mix3(py::module_& /*m*/);
void init_graph_total_cost(py::module_& /*m*/);
