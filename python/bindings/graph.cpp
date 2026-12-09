// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#include <algorithm>
#include <csignal>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// graph_impl.hpp defines PYBIND11_USE_SMART_HOLDER_AS_DEFAULT before the pybind11 includes.
#include "graph_impl.hpp"

// ─── SIGINT state ─────────────────────────────────────────────────────────────
// Declared extern in graph_impl.hpp; defined here (one TU owns the storage).
std::atomic<bool> g_py_interrupted{false};
std::atomic<int> g_active_calls{0};

#ifndef _WIN32
static struct sigaction g_old_sigint_sa = {};
#else
// POSIX sigaction is unavailable on Windows; store the handler returned by signal().
static void (*g_old_sigint_handler)(int) = SIG_DFL;
#endif

static void py_sigint_handler(int sig) {
    ActiveCall::mark_interrupted();
    // Forward to Python's handler only when no C++ call is active; otherwise
    // the binding raises KeyboardInterrupt itself after re-acquiring the GIL.
    if (!ActiveCall::any_active()) {
#ifndef _WIN32
        auto* h = g_old_sigint_sa.sa_handler;
        if (h != nullptr && h != SIG_DFL && h != SIG_IGN) {
            h(sig);
        }
#else
        if (g_old_sigint_handler != SIG_DFL && g_old_sigint_handler != SIG_IGN &&
            g_old_sigint_handler != SIG_ERR) {
            g_old_sigint_handler(sig);
        }
#endif
    }
}

// Called from Python between long-running steps (e.g. CG iterations) to raise
// KeyboardInterrupt if a SIGINT was received since the last solve() call.
// Also processes any pending Python signals via PyErr_CheckSignals.
void py_check_interrupted() {
    ActiveCall::check_if_throw_error();
    if (PyErr_CheckSignals() != 0) {
        throw py::error_already_set();
    }
}

// Called once from PYBIND11_MODULE (main thread) to install the handler.
void init_sigint_handler() {
#ifndef _WIN32
    struct sigaction new_sa = {};  // NOLINT
    new_sa.sa_handler = py_sigint_handler;
    sigemptyset(&new_sa.sa_mask);
    new_sa.sa_flags = 0;  // no SA_RESTART — let the signal interrupt blocking calls
    sigaction(SIGINT, &new_sa, &g_old_sigint_sa);
#else
    g_old_sigint_handler = signal(SIGINT, py_sigint_handler);
#endif
}

// ─── Concrete type aliases ────────────────────────────────────────────────────

using RealRC = ResourceTypeComposition<RealResource>;
using RealGraph = Graph<RealRC>;
using RealRG = ResourceGraph<RealResource>;

// --- Column arrays ------------------------------------------------------------
// A solve's paths below a threshold, as the arrays a master takes, built in one call: no Python
// object per path. The columns are laid out one after the other, and every "starts" array says
// where each column's share of its "ids" array begins (compressed sparse column form): column j's
// entries are row_indices[column_starts[j]:column_starts[j + 1]] with the coefficients
// row_coefficients[column_starts[j]:column_starts[j + 1]], and each starts array holds one entry
// per column plus one, from 0, ending at the length of the array it cuts.
//
// A ColumnArrays cannot be pickled (no py::pickle): its arrays are held by capsules and the object
// is checked and made read-only at construction. A pricer that runs its searches in worker
// processes sends back the arrays (numpy arrays pickle) and builds the ColumnArrays in the parent
// process, whose constructor checks them again. To support pickling later, make __setstate__ call
// make_column_arrays, so the checks and the read-only flags come back too.

struct ColumnArrays {
        // One entry per column.
        py::array_t<double> column_costs;   // the column's cost in the master (Column.cost)
        py::array_t<double> reduced_costs;  // the path's reduced cost (Solution.cost)

        // The columns' rows. column_starts cuts row_indices and row_coefficients, which have one
        // entry per row a column has (not per master row).
        py::array_t<int64_t> column_starts;
        py::array_t<int64_t> row_indices;
        py::array_t<double> row_coefficients;

        // The columns' paths, when they have one (all starts 0 and no ids otherwise).
        // path_arc_starts cuts path_arc_ids, the arcs of column j in order; path_node_starts cuts
        // path_node_ids, its nodes in order.
        py::array_t<int64_t> path_arc_starts;
        py::array_t<int64_t> path_arc_ids;
        py::array_t<int64_t> path_node_starts;
        py::array_t<int64_t> path_node_ids;

        // The lowest reduced cost, or the threshold when no path is below it.
        double best_reduced_cost = 0.0;

        // Whether no path is cheaper than the best column (SolveResult.proven).
        bool proven = false;
};

// A vector handed to numpy without a copy: the array owns it, and frees it with itself. The array
// is read-only, so that no one undoes the checks it passed; numpy will not make it writable again,
// its memory being held by a capsule, not by an array.
template <typename T>
static py::array_t<T> to_numpy(std::vector<T>&& values) {
    auto owned = std::make_unique<std::vector<T>>(std::move(values));

    // An empty vector may have no memory, and pybind11 then copies into an array numpy owns and
    // lets anyone make writable: one value's room keeps the memory the capsule's.
    owned->reserve(1);
    const auto size = static_cast<py::ssize_t>(owned->size());
    const T* data = owned->data();
    py::capsule owner(owned.get(),
                      [](void* vector) { delete static_cast<std::vector<T>*>(vector); });
    owned.release();  // the capsule frees it from now on
    py::array_t<T> array(size, data, owner);
    array.attr("setflags")(py::arg("write") = false);
    return array;
}

// Appends one column's entries in row order, a row listed twice given the sum of its entries.
static void append_entries(std::vector<std::pair<int64_t, double>>& entries,
                           std::vector<int64_t>& row_indices, std::vector<double>& values) {
    // A graph's column is usually in order already: checked first, sorted only when not.
    const auto by_row = [](const auto& left, const auto& right) {
        return left.first < right.first;
    };

    if (!std::is_sorted(entries.begin(), entries.end(), by_row)) {
        std::sort(entries.begin(), entries.end(), by_row);
    }
    const size_t first_entry = row_indices.size();

    for (const auto& [index, value] : entries) {
        if (row_indices.size() > first_entry && row_indices.back() == index) {
            values.back() += value;
        } else {
            row_indices.push_back(index);
            values.push_back(value);
        }
    }
}

// Holds the GIL for the whole conversion, so other Python threads wait on a large solve. It could
// be released while the vectors are built, but only if nothing changes the result meanwhile:
// SolveResult.solutions is writable from Python (def_readwrite), and to_numpy needs the GIL back.
// Left as it is until a pricer is seen waiting on it.
static ColumnArrays column_arrays(const SolveResult& result, double threshold) {
    std::vector<double> column_costs;
    std::vector<double> reduced_costs;
    std::vector<int64_t> column_starts{0};
    std::vector<int64_t> row_indices;
    std::vector<double> row_coefficients;
    std::vector<int64_t> path_arc_starts{0};
    std::vector<int64_t> path_arc_ids;
    std::vector<int64_t> path_node_starts{0};
    std::vector<int64_t> path_node_ids;
    std::vector<std::pair<int64_t, double>> entries;
    double best = threshold;

    // Sizes first, so that no array grows by copies.
    size_t kept = 0;
    size_t kept_entries = 0;
    size_t kept_arcs = 0;
    size_t kept_nodes = 0;

    for (const Solution& solution : result.solutions) {
        if (solution.cost < threshold) {
            ++kept;
            kept_entries += solution.column.rows.size();
            kept_arcs += solution.path_arc_ids.size();
            kept_nodes += solution.path_node_ids.size();
        }
    }

    column_costs.reserve(kept);
    reduced_costs.reserve(kept);
    column_starts.reserve(kept + 1);
    path_arc_starts.reserve(kept + 1);
    path_node_starts.reserve(kept + 1);
    row_indices.reserve(kept_entries);
    row_coefficients.reserve(kept_entries);
    path_arc_ids.reserve(kept_arcs);
    path_node_ids.reserve(kept_nodes);

    for (const Solution& solution : result.solutions) {
        best = std::min(best, solution.cost);

        if (!(solution.cost < threshold)) {
            continue;
        }

        entries.clear();

        for (const Row& row : solution.column.rows) {
            entries.emplace_back(static_cast<int64_t>(row.index),
                                 static_cast<double>(row.coefficient));
        }
        append_entries(entries, row_indices, row_coefficients);
        column_starts.push_back(static_cast<int64_t>(row_indices.size()));
        column_costs.push_back(solution.column.cost);
        reduced_costs.push_back(solution.cost);
        path_arc_ids.insert(path_arc_ids.end(),
                            solution.path_arc_ids.begin(),
                            solution.path_arc_ids.end());
        path_arc_starts.push_back(static_cast<int64_t>(path_arc_ids.size()));
        path_node_ids.insert(path_node_ids.end(),
                             solution.path_node_ids.begin(),
                             solution.path_node_ids.end());
        path_node_starts.push_back(static_cast<int64_t>(path_node_ids.size()));
    }

    return ColumnArrays{to_numpy(std::move(column_costs)),
                        to_numpy(std::move(reduced_costs)),
                        to_numpy(std::move(column_starts)),
                        to_numpy(std::move(row_indices)),
                        to_numpy(std::move(row_coefficients)),
                        to_numpy(std::move(path_arc_starts)),
                        to_numpy(std::move(path_arc_ids)),
                        to_numpy(std::move(path_node_starts)),
                        to_numpy(std::move(path_node_ids)),
                        best,
                        result.proven};
}

// One-dimensional numbers from Python (anything numpy reads as an array, a list too), copied;
// integers only when integral is set. An empty list is accepted whatever its dtype (numpy makes it
// float64).
template <typename T>
static std::vector<T> copy_numbers(const py::object& given, const char* name, bool integral) {
    const auto array = py::array::ensure(given);

    if (!array) {
        throw py::value_error(std::string("ColumnArrays: ") + name + " must be an array");
    }
    if (array.ndim() != 1) {
        throw py::value_error(std::string("ColumnArrays: ") + name + " must be one-dimensional");
    }
    const char kind = array.dtype().kind();
    const bool integer_kind = kind == 'i' || kind == 'u';

    if (array.size() > 0 && !(integer_kind || (!integral && kind == 'f'))) {
        throw py::value_error(std::string("ColumnArrays: ") + name + " must hold " +
                              (integral ? "integers" : "numbers"));
    }
    const auto converted = py::array_t<T, py::array::c_style | py::array::forcecast>::ensure(array);

    if (!converted) {
        throw py::value_error(std::string("ColumnArrays: ") + name + " cannot be read");
    }
    return std::vector<T>(converted.data(), converted.data() + converted.size());
}

// Checks one cut by column: one start per column plus one, from 0, never falling, ending at the
// length of what it cuts.
static void check_starts(const std::vector<int64_t>& starts, size_t columns, size_t length,
                         const char* name) {
    const std::string prefix = std::string("ColumnArrays: ") + name;

    if (starts.size() != columns + 1) {
        throw py::value_error(prefix + " must hold one entry per column plus one (" +
                              std::to_string(columns + 1) + "), not " +
                              std::to_string(starts.size()));
    }
    if (starts.front() != 0 || !std::is_sorted(starts.begin(), starts.end()) ||
        starts.back() != static_cast<int64_t>(length)) {
        throw py::value_error(prefix + " must start at 0, never fall, and end at " +
                              std::to_string(length));
    }
}

static void check_not_negative(const std::vector<int64_t>& ids, const char* name) {
    if (std::any_of(ids.begin(), ids.end(), [](int64_t id) { return id < 0; })) {
        throw py::value_error(std::string("ColumnArrays: ") + name + " must not be negative");
    }
}

// One cut by column of ids given by Python, or, with neither array, no ids for any column.
static void read_ids(const std::optional<py::object>& starts_in,
                     const std::optional<py::object>& ids_in, size_t columns,
                     const char* starts_name, const char* ids_name, std::vector<int64_t>& starts,
                     std::vector<int64_t>& ids) {
    if (starts_in.has_value() != ids_in.has_value()) {
        throw py::value_error(std::string("ColumnArrays: ") + starts_name + " and " + ids_name +
                              " go together");
    }
    if (!starts_in) {
        starts.assign(columns + 1, 0);
        ids.clear();
        return;
    }
    starts = copy_numbers<int64_t>(*starts_in, starts_name, true);
    ids = copy_numbers<int64_t>(*ids_in, ids_name, true);
    check_starts(starts, columns, ids.size(), starts_name);
    check_not_negative(ids, ids_name);
}

// Columns a Python pricer built, checked and copied, their rows put in the same order as
// column_arrays puts them.
static ColumnArrays make_column_arrays(const py::object& column_costs_in,
                                       const py::object& reduced_costs_in,
                                       const py::object& column_starts_in,
                                       const py::object& row_indices_in,
                                       const py::object& row_coefficients_in,
                                       const std::optional<py::object>& path_arc_starts_in,
                                       const std::optional<py::object>& path_arc_ids_in,
                                       const std::optional<py::object>& path_node_starts_in,
                                       const std::optional<py::object>& path_node_ids_in,
                                       std::optional<double> best_reduced_cost, bool proven) {
    auto column_costs = copy_numbers<double>(column_costs_in, "column_costs", false);
    auto reduced_costs = copy_numbers<double>(reduced_costs_in, "reduced_costs", false);
    const auto given_column_starts = copy_numbers<int64_t>(column_starts_in, "column_starts", true);
    const auto given_rows = copy_numbers<int64_t>(row_indices_in, "row_indices", true);
    const auto given_row_coefficients =
        copy_numbers<double>(row_coefficients_in, "row_coefficients", false);
    const size_t columns = column_costs.size();

    if (reduced_costs.size() != columns) {
        throw py::value_error("ColumnArrays: reduced_costs must hold one entry per column (" +
                              std::to_string(columns) + "), not " +
                              std::to_string(reduced_costs.size()));
    }
    if (given_row_coefficients.size() != given_rows.size()) {
        throw py::value_error("ColumnArrays: row_coefficients must hold one entry per row index (" +
                              std::to_string(given_rows.size()) + "), not " +
                              std::to_string(given_row_coefficients.size()));
    }
    check_starts(given_column_starts, columns, given_rows.size(), "column_starts");
    check_not_negative(given_rows, "row_indices");

    std::vector<int64_t> path_arc_starts;
    std::vector<int64_t> path_arc_ids;
    std::vector<int64_t> path_node_starts;
    std::vector<int64_t> path_node_ids;
    read_ids(path_arc_starts_in,
             path_arc_ids_in,
             columns,
             "path_arc_starts",
             "path_arc_ids",
             path_arc_starts,
             path_arc_ids);
    read_ids(path_node_starts_in,
             path_node_ids_in,
             columns,
             "path_node_starts",
             "path_node_ids",
             path_node_starts,
             path_node_ids);

    std::vector<int64_t> column_starts{0};
    std::vector<int64_t> row_indices;
    std::vector<double> row_coefficients;
    std::vector<std::pair<int64_t, double>> entries;
    column_starts.reserve(columns + 1);
    row_indices.reserve(given_rows.size());
    row_coefficients.reserve(given_row_coefficients.size());

    for (size_t column = 0; column < columns; ++column) {
        entries.clear();

        for (auto entry = given_column_starts[column]; entry < given_column_starts[column + 1];
             ++entry) {
            entries.emplace_back(given_rows[entry], given_row_coefficients[entry]);
        }
        append_entries(entries, row_indices, row_coefficients);
        column_starts.push_back(static_cast<int64_t>(row_indices.size()));
    }

    // Without a best given, the best of the columns; +inf when there is none.
    const double best = best_reduced_cost.value_or(
        reduced_costs.empty() ? std::numeric_limits<double>::infinity()
                              : *std::min_element(reduced_costs.begin(), reduced_costs.end()));

    return ColumnArrays{to_numpy(std::move(column_costs)),
                        to_numpy(std::move(reduced_costs)),
                        to_numpy(std::move(column_starts)),
                        to_numpy(std::move(row_indices)),
                        to_numpy(std::move(row_coefficients)),
                        to_numpy(std::move(path_arc_starts)),
                        to_numpy(std::move(path_arc_ids)),
                        to_numpy(std::move(path_node_starts)),
                        to_numpy(std::move(path_node_ids)),
                        best,
                        proven};
}

// ─── init_graph ───────────────────────────────────────────────────────────────

void init_graph(py::module_& m) {
    // Declared first, and defined below: SolveResult and Graph return them, and pybind11 writes
    // a signature with the Python name of a type only once that type is bound.
    py::class_<Solution> solution_class(m, "Solution");
    py::class_<Node<RealRC>> node_class(m, "Node");
    py::class_<Arc<RealRC>> arc_class(m, "Arc");

    m.def("check_interrupted",
          &py_check_interrupted,
          "Raise KeyboardInterrupt if a SIGINT was received since the last solve.");

    // ── Algorithm enum ────────────────────────────────────────────────────────

    py::enum_<SolverAlgorithm>(
        m,
        "Algorithm",
        "The algorithm ResourceGraph.solve runs; solve also accepts its name in snake_case. "
        "Simple, Pushing, Pulling and AStar are the exact labelling algorithms, and search in "
        "every direction. Simple takes labels first in, first out. Pushing goes node by node, in "
        "sweep order. Pulling visits node by node, pulling labels from the neighbours. AStar takes "
        "first the label with the lowest cost plus a lower bound on the cost still to pay. Greedy, "
        "BoundGuidedGreedy and Tabu are heuristics, which search forward or backward. Greedy dives "
        "depth first, cheapest child first; with no max_iterations, it tries every path. "
        "BoundGuidedGreedy is Greedy's dive with the children taken by cost plus that lower bound; "
        "use it with prune_by_threshold. Tabu repeats Greedy's dive in episodes, each stopping at "
        "its first path, whose arcs are then tabu for the next episodes. Its max_iterations counts "
        "episodes and must be set: with no limit, Tabu runs nothing. DominanceDive is Greedy's "
        "order with dominance: it keeps the labels at their nodes and compares them there, so it "
        "reads admission_rule. With no max_iterations and the exact rule it finds the optimum, in "
        "every direction; under a budget, it returns the paths it found so far. DominanceTabu is "
        "Tabu with the same dominance, within each episode, and DominanceImprovingTabu is "
        "ImprovingTabu (the C++ strategy, with a tenure that adapts) with it; they search forward "
        "or backward, and their max_iterations counts episodes and must be set.")
        .value("Simple", SolverAlgorithm::Simple)
        .value("Pushing", SolverAlgorithm::Pushing)
        .value("Pulling", SolverAlgorithm::Pulling)
        .value("Greedy", SolverAlgorithm::Greedy)
        .value("Tabu", SolverAlgorithm::Tabu)
        .value("AStar", SolverAlgorithm::AStar)
        .value("BoundGuidedGreedy", SolverAlgorithm::BoundGuidedGreedy)
        .value("DominanceDive", SolverAlgorithm::DominanceDive)
        .value("DominanceTabu", SolverAlgorithm::DominanceTabu)
        .value("DominanceImprovingTabu", SolverAlgorithm::DominanceImprovingTabu);

    // ── SearchDirection enum ──────────────────────────────────────────────────

    py::enum_<SearchDirection>(m,
                               "SearchDirection",
                               "Which way a search runs: Forward from the sources, Backward from "
                               "the sinks, or Bidirectional (both at once, joined in the middle). "
                               "The exact labelling algorithms (simple, pushing, pulling, astar) "
                               "and dominance_dive search in all three; the heuristics (greedy, "
                               "bound_guided_greedy, tabu, dominance_tabu, "
                               "dominance_improving_tabu) search Forward or Backward.")
        .value("Forward", SearchDirection::Forward)
        .value("Backward", SearchDirection::Backward)
        .value("Bidirectional", SearchDirection::Bidirectional);

    // ── AdmissionRule enum ────────────────────────────────────────────────────

    py::enum_<parts::AdmissionRule>(
        m,
        "AdmissionRule",
        "The rule that decides whether a new label is kept at its node: Exact (dominance, the "
        "default), Relaxed (dominance over the resources not in dominance_ignored_components) or "
        "KBest (dominance, then at most max_admitted_labels_per_node labels at each node, the "
        "cheapest). Relaxed "
        "and KBest are heuristics: a solve with either is not proven, unless the rule is at its "
        "limit (Relaxed with no resource left out, KBest with max_admitted_labels_per_node at its "
        "default).")
        .value("Exact", parts::AdmissionRule::Exact)
        .value("Relaxed", parts::AdmissionRule::Relaxed)
        .value("KBest", parts::AdmissionRule::KBest);

    // ── LabelContainer enum ───────────────────────────────────────────────────

    py::enum_<LabelContainer>(
        m,
        "LabelContainer",
        "Where a search keeps the labels at each node (AlgorithmParams.label_container): List "
        "(LabelList, the default: in the order they were stored) or CostOrdered "
        "(LabelList in cost order: sorted by cost). Both find the same paths and keep the same "
        "labels. CostOrdered skips the dominance tests the costs rule out when the graph's "
        "dominance implies an order on the costs, which the default component-wise dominance "
        "does; otherwise it tests every label, as List does, but in cost order. Solutions of "
        "equal cost may come in another order. BucketAlgorithmParams use their own container.")
        .value("List", LabelContainer::List)
        .value("CostOrdered", LabelContainer::CostOrdered);

    // ── AlgorithmStatus enum ──────────────────────────────────────────────────

    py::enum_<AlgorithmStatus>(m, "AlgorithmStatus")
        .value("Complete", AlgorithmStatus::Complete)
        .value("Timeout", AlgorithmStatus::Timeout)
        .value("MaxSolutions", AlgorithmStatus::MaxSolutions)
        .value("Truncated", AlgorithmStatus::Truncated)
        .value("Interrupted", AlgorithmStatus::Interrupted)
        .value("MemoryLimit", AlgorithmStatus::MemoryLimit);

    // ── BidirectionalStats ────────────────────────────────────────────────────

    py::class_<BidirectionalStats>(m,
                                   "BidirectionalStats",
                                   "What a bidirectional solve reports: whether the half-way point "
                                   "was in force, why it was off if it was, and how many paths the "
                                   "join produced. Read it from SolveResult.bidirectional.")
        .def_readonly("half_way_used",
                      &BidirectionalStats::half_way_used,
                      "Whether the half-way point was in force. When it is off (see "
                      "half_way_off_reason), both searches run in full and the solve is slower "
                      "than a forward one, so check this rather than assume it.")
        .def_readonly("half_way_off_reason",
                      &BidirectionalStats::half_way_off_reason,
                      "Why the half-way point was off for this solve; empty when it was in force.")
        .def_readonly("number_of_joined_paths",
                      &BidirectionalStats::number_of_joined_paths,
                      "How many distinct complete paths came only from the join, that is, paths "
                      "neither search completed on its own. Zero means every solution came from "
                      "the forward search reaching a sink or the backward one reaching a source.")
        .def("__repr__", [](const BidirectionalStats& s) {
            return "BidirectionalStats(half_way_used=" +
                   std::string(s.half_way_used ? "True" : "False") +
                   ", joined=" + std::to_string(s.number_of_joined_paths) + ")";
        });

    // ── SolveResult ───────────────────────────────────────────────────────────

    py::class_<ColumnArrays>(
        m,
        "ColumnArrays",
        "A solve's paths below a threshold as arrays (SolveResult.column_arrays), the columns one "
        "after the other in compressed sparse column form. Every *_starts array has one entry per "
        "column plus one, from 0, and cuts the array it goes with: column j's rows are "
        "row_indices[column_starts[j]:column_starts[j + 1]] with the coefficients "
        "row_coefficients[column_starts[j]:column_starts[j + 1]], its arcs "
        "path_arc_ids[path_arc_starts[j]:path_arc_starts[j + 1]] and its nodes "
        "path_node_ids[path_node_starts[j]:path_node_starts[j + 1]]. The arrays are read-only. A "
        "ColumnArrays cannot be pickled: send its arrays and build it again with the "
        "constructor.")
        .def(py::init(&make_column_arrays),
             py::arg("column_costs"),
             py::arg("reduced_costs"),
             py::arg("column_starts"),
             py::arg("row_indices"),
             py::arg("row_coefficients"),
             py::kw_only(),
             py::arg("path_arc_starts") = py::none(),
             py::arg("path_arc_ids") = py::none(),
             py::arg("path_node_starts") = py::none(),
             py::arg("path_node_ids") = py::none(),
             py::arg("best_reduced_cost") = py::none(),
             py::arg("proven") = false,
             "Columns built in Python, as SolveResult.column_arrays gives them: one cost and one "
             "reduced cost per column, its rows row_indices[column_starts[j]:column_starts[j + 1]] "
             "with the matching row_coefficients. The paths are optional: path_arc_starts with "
             "path_arc_ids, path_node_starts with path_node_ids, each pair given together; "
             "without them, no column has a path. Every array is checked and copied, and each "
             "column's rows put in order, a row listed twice given the sum of its entries. "
             "best_reduced_cost defaults to the lowest of reduced_costs (+inf without columns); "
             "proven says whether no path is cheaper than the best of these columns or, without "
             "columns, whether no path is below the threshold asked for. Raises ValueError on "
             "arrays that do not fit together.")
        .def_readonly("column_costs",
                      &ColumnArrays::column_costs,
                      "Each column's cost in the master (Column.cost), one entry per column.")
        .def_readonly("reduced_costs",
                      &ColumnArrays::reduced_costs,
                      "Each column's reduced cost (Solution.cost), one entry per column.")
        .def_readonly("column_starts",
                      &ColumnArrays::column_starts,
                      "Where each column's rows begin in row_indices and row_coefficients: one "
                      "entry per column plus one, from 0, ending at the length of row_indices.")
        .def_readonly("row_indices",
                      &ColumnArrays::row_indices,
                      "The master rows of every column, one after the other, each column's in "
                      "increasing order and without repeats; cut by column_starts.")
        .def_readonly("row_coefficients",
                      &ColumnArrays::row_coefficients,
                      "The coefficient of each entry of row_indices.")
        .def_readonly("path_arc_starts",
                      &ColumnArrays::path_arc_starts,
                      "Where each column's arcs begin in path_arc_ids: one entry per column plus "
                      "one, from 0. All 0 when the columns have no path.")
        .def_readonly("path_arc_ids",
                      &ColumnArrays::path_arc_ids,
                      "The arc ids of every column's path, in path order, one column after the "
                      "other; cut by path_arc_starts.")
        .def_readonly("path_node_starts",
                      &ColumnArrays::path_node_starts,
                      "Where each column's nodes begin in path_node_ids: one entry per column plus "
                      "one, from 0. All 0 when the columns have no path.")
        .def_readonly("path_node_ids",
                      &ColumnArrays::path_node_ids,
                      "The node ids of every column's path, in path order, one column after the "
                      "other; cut by path_node_starts.")
        .def_readonly("best_reduced_cost",
                      &ColumnArrays::best_reduced_cost,
                      "The lowest reduced cost. From SolveResult.column_arrays(threshold), that of "
                      "the columns, or the threshold when no path is below it. From the "
                      "constructor, the value given, by default the lowest of reduced_costs, or "
                      "+inf without columns.")
        .def_readonly(
            "proven",
            &ColumnArrays::proven,
            "Whether no path is cheaper than the best column. Without columns, whether no "
            "path is below the threshold, for a solve whose upper bound is at least the "
            "threshold. It does not say that every path below the threshold is here: a "
            "search drops the paths others dominate. From SolveResult.column_arrays, the "
            "solve's SolveResult.proven; from the constructor, the value given.")
        .def("__len__", [](const ColumnArrays& arrays) { return arrays.column_costs.size(); });

    py::class_<SolveResult>(m, "SolveResult")
        .def(py::init<>())
        .def("column_arrays",
             &column_arrays,
             py::arg("threshold"),
             "The paths whose reduced cost (Solution.cost) is below threshold, as the columns of a "
             "ColumnArrays, built in one call. Each column's rows are in order, and a row listed "
             "twice gets the sum of its entries.")
        .def_readwrite("solutions", &SolveResult::solutions)
        .def_readwrite("status", &SolveResult::status)
        .def_readonly("bidirectional",
                      &SolveResult::bidirectional,
                      "Statistics of a bidirectional solve (a BidirectionalStats): whether the "
                      "half-way point was in force, and what the join produced. None unless the "
                      "search ran bidirectionally.")
        .def_readonly("memory_pressure_triggered",
                      &SolveResult::memory_pressure_triggered,
                      "Whether memory pressure dropped labels during this solve. If so, the result "
                      "may not be optimal, even when status is 'complete': 'complete' then means "
                      "only that the labels that were kept were all processed. Reported by every "
                      "algorithm.")
        .def_readonly("proven",
                      &SolveResult::proven,
                      "Whether the result is a proof of optimality: no path is cheaper than the "
                      "cheapest one returned. When none is returned, no path costs less than the "
                      "upper bound (no path exists, with no upper bound). It requires status "
                      "'complete', an exact admission rule, no memory-pressure trim, no tabu arc, "
                      "and, with prune_by_incumbent, a valid completion bound (an additive cost "
                      "whose arcs each add their share). A tabu solve is therefore a proof only "
                      "when its first episode found no path. proof_lost_by says why the result "
                      "is not a proof.")
        .def_readonly("proof_lost_by",
                      &SolveResult::proof_lost_by,
                      "Why the result is not a proof; empty when it is. When the search did not "
                      "finish: the status's name ('truncated', 'timeout', 'max_solutions', "
                      "'interrupted', 'memory_limit'). Otherwise, the first loss: "
                      "'relaxed_admission' (admission_rule), 'heuristic_driver' (a tabu search "
                      "made an arc tabu), 'incumbent_prune' (prune_by_incumbent with no valid "
                      "completion bound) or 'memory_pressure'. ('arcs_masked' comes only from "
                      "the C++ arc masks.)")
        .def_readonly("number_of_extended_labels",
                      &SolveResult::number_of_extended_labels,
                      "How many labels this solve extended (each extension that drew a label), a "
                      "measure of work that does not depend on the machine. Every algorithm "
                      "counts, in every direction; a bidirectional solve adds its two searches, "
                      "not the join's pairs.")
        .def("status_string", &SolveResult::status_string)
        // Sequence protocol — lets existing code treat SolveResult like list[Solution].
        .def("__len__", [](const SolveResult& r) { return r.solutions.size(); })
        .def(
            "__iter__",
            [](const SolveResult& r) {
                return py::make_iterator(r.solutions.begin(), r.solutions.end());
            },
            py::keep_alive<0, 1>())
        .def(
            "__getitem__",
            [](const SolveResult& r, py::ssize_t i) -> const Solution& {
                if (i < 0) {
                    i += static_cast<py::ssize_t>(r.solutions.size());
                }
                if (i < 0 || static_cast<size_t>(i) >= r.solutions.size()) {
                    throw py::index_error("index out of range");
                }
                return r.solutions[static_cast<size_t>(i)];
            },
            py::return_value_policy::reference_internal)
        .def("__bool__", [](const SolveResult& r) { return !r.solutions.empty(); })
        .def("__repr__", [](const SolveResult& r) {
            std::string text = "SolveResult(status=" + r.status_string() +
                               ", solutions=" + std::to_string(r.solutions.size()) +
                               ", proven=" + (r.proven ? "True" : "False");
            if (r.bidirectional) {
                text += ", half_way_used=" +
                        std::string(r.bidirectional->half_way_used ? "True" : "False") +
                        ", joined=" + std::to_string(r.bidirectional->number_of_joined_paths);
            }
            // Shown only when set, so it stands out.
            if (r.memory_pressure_triggered) {
                text += ", memory_pressure_triggered=True";
            }
            return text + ")";
        });

    // ── Solver ────────────────────────────────────────────────────────────────
    // Bound before the graphs, whose _make_solver returns it.

    py::class_<PySolver>(m,
                         "_Solver",
                         "The C++ side of rcspp.graph.Solver: an algorithm kept for one graph.")
        .def(
            "solve",
            [](PySolver& solver,
               double upper_bound,
               bool preprocess,
               size_t cost_index,
               std::optional<double>
                   timeout_s,
               std::optional<size_t>
                   max_solutions) {
                const SolveLimitParams limits{.timeout_s = timeout_s,
                                              .max_solutions = max_solutions};
                return ActiveCall::run_interruptible(
                    [&] { return solver.solve(upper_bound, preprocess, cost_index, limits); });
            },
            py::arg("upper_bound"),
            py::arg("preprocess"),
            py::arg("cost_index"),
            py::arg("timeout_s") = py::none(),
            py::arg("max_solutions") = py::none())
        .def_property_readonly("number_of_extended_labels", &PySolver::number_of_extended_labels)
        .def_property_readonly("number_of_retained_labels", &PySolver::number_of_retained_labels)
        .def_property_readonly("number_of_created_labels", &PySolver::number_of_created_labels);

    // ── Shared scalar types ───────────────────────────────────────────────────

    py::class_<Row>(m, "Row")
        .def(py::init<>())
        .def(py::init([](size_t index, long double coefficient) {
                 return Row{.index = index, .coefficient = coefficient};
             }),
             py::arg("index"),
             py::arg("coefficient"))
        .def_readwrite("index", &Row::index)
        .def_readwrite("coefficient", &Row::coefficient);

    // copy.copy and copy.deepcopy copy the C++ struct, every field included, also those Python
    // does not see (should_stop). The params hold no Python object, so the deep copy ignores memo.
    py::class_<PyAlgorithmParams>(m, "AlgorithmParams")
        .def(py::init<>())
        .def(
            "__copy__",
            [](const PyAlgorithmParams& params) { return params; },
            "A copy of every field, independent of these params.")
        .def(
            "__deepcopy__",
            [](const PyAlgorithmParams& params, const py::dict& /*memo*/) { return params; },
            py::arg("memo"),
            "A copy of every field, independent of these params: the same as __copy__.")
        .def("check", &PyAlgorithmParams::check)
        .def("could_be_non_optimal", &PyAlgorithmParams::could_be_non_optimal)
        .def_readwrite("max_solutions", &PyAlgorithmParams::max_solutions)
        .def_readwrite("return_dominated_solutions", &PyAlgorithmParams::return_dominated_solutions)
        .def_readwrite("prune_by_incumbent",
                       &PyAlgorithmParams::prune_by_incumbent,
                       "Whether a search drops a label that cannot lead to a path cheaper than the "
                       "incumbent (default False). The incumbent is the cheapest path found so "
                       "far, or the upper bound until one is found. A label is dropped when its "
                       "cost plus its completion bound is at or above the incumbent. The prune "
                       "never drops the cheapest path when the completion bound is valid, which "
                       "needs an additive cost whose arcs each add their share, whatever the "
                       "label; the solve tests this when it starts. Otherwise the cost alone is "
                       "compared, which may drop the cheapest path, and result.proven is False "
                       "('incumbent_prune').")
        .def_readwrite("prune_by_threshold",
                       &PyAlgorithmParams::prune_by_threshold,
                       "Whether a search drops a label that cannot lead to a path cheaper than the "
                       "solve's upper_bound (default False). A label is dropped when its cost plus "
                       "a lower bound on the cost still to pay from its node is at or above "
                       "upper_bound. The paths returned are the same; fewer labels are extended. "
                       "With no upper_bound, only labels that cannot reach an end node are "
                       "dropped. Every algorithm reads it, in every direction; bound_guided_greedy "
                       "is meant to be used with it. The cost must be additive: every resource the "
                       "cost reads uses TrivialCostFunction, or ValueCostFunction under an "
                       "AdditionExtensionFunction with no min_value. Each arc must also add its "
                       "share whatever the label, which the solve tests. If either fails, solve() "
                       "raises ValueError when it starts.")
        .def_readwrite("max_extended_labels_per_node",
                       &PyAlgorithmParams::max_extended_labels_per_node)
        .def_readwrite("max_phases", &PyAlgorithmParams::max_phases)
        .def_readwrite("max_iterations",
                       &PyAlgorithmParams::max_iterations,
                       "The most iterations of one main loop (default: no limit). For simple, "
                       "pushing, astar, greedy, bound_guided_greedy and dominance_dive, an "
                       "iteration is one label taken; for pulling, one node visited. The count "
                       "starts again at each phase. For tabu and dominance_tabu, an iteration is "
                       "one episode (a dive to a path), and max_iterations must be set: with no "
                       "limit, or with 0, they run no episode. For dominance_improving_tabu, it "
                       "counts the episodes after a first dive, which runs alone with 0. A solve "
                       "it stops with labels still waiting ends 'truncated'.")
        .def_readwrite("timeout_s",
                       &PyAlgorithmParams::timeout_s,
                       "Wall-clock timeout in seconds; solve() returns early when elapsed >= "
                       "timeout_s (default: inf).")
        .def_readwrite("tolerance",
                       &PyAlgorithmParams::tolerance,
                       "Numerical tolerance for cost comparisons (default 1e-9).")
        .def_readwrite("release_after_solve",
                       &PyAlgorithmParams::release_after_solve,
                       "If true (default), release label memory after solve(). A Solver "
                       "(ResourceGraph.solver) ignores it: it keeps its labels for its next "
                       "solve, as many as max_retained_labels.")
        .def_readwrite("max_retained_labels",
                       &PyAlgorithmParams::max_retained_labels,
                       "The most labels a Solver (ResourceGraph.solver) keeps after a solve: a "
                       "solve that ends with more releases them all. Default: no bound; 0 "
                       "releases them after every solve.")
        .def_readwrite("tabu_tenure",
                       &PyAlgorithmParams::tabu_tenure,
                       "The tabu searches' base tenure: an arc made tabu stays tabu for the next "
                       "tabu_tenure - 1 episodes, plus an adaptive extra (default 5).")
        .def_readwrite("tabu_exempt_node_ids",
                       &PyAlgorithmParams::tabu_exempt_node_ids,
                       "Nodes whose arcs tabu never makes tabu: an arc that starts or ends at one "
                       "of them stays usable (default: none). Assign the whole set: the value "
                       "read is a copy, so add() on it changes nothing.")
        .def_readwrite("tabu_random_noise",
                       &PyAlgorithmParams::tabu_random_noise,
                       "Whether each tabu tenure is moved at random by -1, 0 or +1 when an arc is "
                       "made tabu (default True). The draws come from seed.")
        .def_readwrite("seed",
                       &PyAlgorithmParams::seed,
                       "Seed of the random generator behind tabu_random_noise (default 0).")
        // ── Memory-limit parameters ──────────────────────────────────────
        .def_readwrite("max_memory_gb",
                       &PyAlgorithmParams::max_memory_gb,
                       "Hard cap on process RSS in GiB (0 = unlimited). "
                       "The solver stops early and returns whatever solutions have been found.")
        .def_readwrite("limit_to_available_ram",
                       &PyAlgorithmParams::limit_to_available_ram,
                       "Derive limit from currently-available system RAM.")
        .def_readwrite("limit_to_total_ram",
                       &PyAlgorithmParams::limit_to_total_ram,
                       "Derive limit from total physical RAM.")
        .def_readwrite("memory_limit_fraction",
                       &PyAlgorithmParams::memory_limit_fraction,
                       "Fraction of RAM to use as limit (default 0.9).")
        .def_readwrite("memory_check_interval",
                       &PyAlgorithmParams::memory_check_interval,
                       "Main-loop iterations between RSS checks (default 50 000).")
        .def_readwrite("memory_pressure_fraction",
                       &PyAlgorithmParams::memory_pressure_fraction,
                       "RSS/limit fraction that triggers queue pruning (default 0.8).")
        .def_readwrite("memory_pressure_max_labels_per_node",
                       &PyAlgorithmParams::memory_pressure_max_labels_per_node,
                       "Max labels per node when under memory pressure (default 200).")
        .def_readwrite("direction",
                       &PyAlgorithmParams::direction,
                       "Which way the search runs: SearchDirection.Forward (default), Backward or "
                       "Bidirectional. The exact labelling algorithms (simple, pushing, pulling, "
                       "astar) search in each; the heuristics (greedy, bound_guided_greedy, tabu) "
                       "search Forward or Backward, and raise ValueError for Bidirectional. "
                       "ResourceGraph.solve's `direction` argument overrides it for that call "
                       "only.")
        .def_readwrite("label_container",
                       &PyAlgorithmParams::label_container,
                       "Where the search keeps the labels at each node: LabelContainer.List (the "
                       "default) or CostOrdered, which skips the dominance tests the costs rule "
                       "out when the dominance implies an order on the costs, as the default "
                       "component-wise dominance does. The same paths either way. "
                       "BucketAlgorithmParams keep LabelBuckets, and solve() raises ValueError for "
                       "another choice there.")
        // -- Bidirectional parameters ------------------------------------
        .def_readwrite("critical_resource_index",
                       &PyAlgorithmParams::critical_resource_index,
                       "Which resource is the bidirectional clock, given as its index among the "
                       "resources of the cost's type (e.g. 1 for the second 'real' resource). The "
                       "clock must never decrease along an arc and must be a time window or a "
                       "capacity, not a plain sum and never the cost. If it is not, the half-way "
                       "point turns itself off: the answer stays correct, but the solve is slower. "
                       "Used only by a bidirectional search (default 0).")
        .def_readwrite("half_way_point",
                       &PyAlgorithmParams::half_way_point,
                       "The clock value H where the two searches meet (the clock is chosen by "
                       "critical_resource_index). The forward search drops labels whose clock is "
                       "above H, the backward search drops those below H, and the join combines "
                       "the rest. Set H to about half the clock's largest value. 0 (the default) "
                       "turns this bound off; it does not choose one. Both searches then run in "
                       "full, which is correct but slower than a forward solve. "
                       "result.bidirectional.half_way_used says whether it was in force.")
        .def_readwrite("join_after_early_stop",
                       &PyAlgorithmParams::join_after_early_stop,
                       "Bidirectional only: whether the join still runs after a timeout or the "
                       "memory limit (default True). An interrupt always skips it.")
        // -- Admission parameters ----------------------------------------
        .def_readwrite("admission_rule",
                       &PyAlgorithmParams::admission_rule,
                       "Whether a new label is kept at its node: AdmissionRule.Exact (dominance, "
                       "the default), Relaxed or KBest. Relaxed and KBest drop labels exact "
                       "dominance keeps: every path returned is feasible and correctly priced, but "
                       "the optimum may be missed, and result.proven is False (unless the rule is "
                       "at its limit: nothing left out, no limit on k). Read by the exact "
                       "labelling algorithms (simple, pushing, pulling, astar) and by "
                       "dominance_dive, dominance_tabu and dominance_improving_tabu, in every "
                       "direction they search; the other heuristics (greedy, bound_guided_greedy, "
                       "tabu) keep every label and ignore it, and solve() then logs a warning. "
                       "solve() still raises ValueError for a rule that cannot be honoured (a k of "
                       "0, a resource the graph does not have).")
        // A frozenset, not a set: pybind11 returns a copy of a std::set, so .add() on a set read
        // here would change only the copy. On a frozenset it raises AttributeError.
        .def_property(
            "dominance_ignored_components",
            [](const PyAlgorithmParams& p) {
                return py::frozenset(py::cast(p.dominance_ignored_components));
            },
            [](PyAlgorithmParams& p, std::set<size_t> components) {
                p.dominance_ignored_components = std::move(components);
            },
            "The resources that admission_rule Relaxed leaves out of dominance, given by their "
            "position in the order they were registered (0 is the first, the cost's with the "
            "default cost_index). Two labels that differ only in these resources compare as "
            "equal there. Assign the whole set: the value read is a frozenset, a copy, with no "
            "add(). solve() raises ValueError for a position the graph does not have, whatever "
            "the rule. Leaving out the bidirectional clock turns the half-way point off. Note "
            "that messages from the search number resources another way, the C++ way (by type, "
            "then by registration order within a type): 'component N' in "
            "result.bidirectional.half_way_off_reason and in the model checks' messages uses "
            "that numbering, not this one.")
        .def_readwrite("max_admitted_labels_per_node",
                       &PyAlgorithmParams::max_admitted_labels_per_node,
                       "KBest: the most labels each node keeps, at least 1 (a KBest solve with 0 "
                       "raises ValueError): at a full node, a new label takes the place of the "
                       "costliest when it costs less, and is dropped otherwise. It holds at the "
                       "sinks too (the sources, backward), so a solve returns at most this many "
                       "paths for each. The default, 1073741823 (no limit), keeps every label "
                       "dominance keeps.");

    // Its own copies: the base class's would return only the AlgorithmParams part.
    py::class_<PyBucketAlgorithmParams, PyAlgorithmParams>(m, "BucketAlgorithmParams")
        .def(py::init<>())
        .def(
            "__copy__",
            [](const PyBucketAlgorithmParams& params) { return params; },
            "A copy of every field, the bucket fields included, independent of these params.")
        .def(
            "__deepcopy__",
            [](const PyBucketAlgorithmParams& params, const py::dict& /*memo*/) { return params; },
            py::arg("memo"),
            "A copy of every field, independent of these params: the same as __copy__.")
        .def_readwrite("bucket_width", &PyBucketAlgorithmParams::bucket_width)
        .def_readwrite("bucket_resource_index", &PyBucketAlgorithmParams::bucket_resource_index)
        .def_readwrite("sort_resource_index", &PyBucketAlgorithmParams::sort_resource_index)
        .def_readwrite("bucket_resource_type", &PyBucketAlgorithmParams::bucket_resource_type);

    py::class_<Column>(m, "Column")
        .def(py::init<>())
        .def_readwrite("cost", &Column::cost)
        .def_readwrite("rows", &Column::rows)
        // to_arrays(): extract the LP cost and row (index, coefficient) data as numpy
        // arrays in one C++ call. Lets the Python pricing pool bulk-read a column without
        // the per-Row pybind attribute overhead that dominates add()/update().
        .def(
            "to_arrays",
            [](const Column& col) -> py::tuple {
                const size_t nr = col.rows.size();
                auto idx = py::array_t<int64_t>(static_cast<py::ssize_t>(nr));
                auto coef = py::array_t<double>(static_cast<py::ssize_t>(nr));
                auto ip = idx.mutable_unchecked<1>();
                auto cp = coef.mutable_unchecked<1>();
                for (size_t i = 0; i < nr; ++i) {
                    ip(static_cast<py::ssize_t>(i)) = static_cast<int64_t>(col.rows[i].index);
                    cp(static_cast<py::ssize_t>(i)) = static_cast<double>(col.rows[i].coefficient);
                }
                return py::make_tuple(col.cost, idx, coef);
            },
            "Return (cost, row_indices, row_coefficients) as numpy arrays "
            "(int64 indices, float64 coefficients) — avoids per-Row Python overhead.");

    solution_class.def(py::init<>())
        .def_readwrite("cost", &Solution::cost)
        .def_readwrite("path_node_ids", &Solution::path_node_ids)
        // path_arc_ids is exposed via a property whose setter recomputes the content hash, so a
        // Solution built the idiomatic Python way (default ctor + attribute assignment) gets the
        // same hash as one built via the value constructor. A plain def_readwrite would leave
        // hash_ stale (the empty-path hash), collapsing SolutionPool's hash_index_ into one bucket.
        .def_property(
            "path_arc_ids",
            [](const Solution& s) -> const std::vector<size_t>& { return s.path_arc_ids; },
            [](Solution& s, std::vector<size_t> v) {
                s.path_arc_ids = std::move(v);
                s.rehash();
            })
        .def_readwrite("column", &Solution::column)
        .def("get_hash", &Solution::get_hash)
        .def(
            "to_arrays",
            [](const Solution& sol) -> py::tuple {
                // nodes: int64 array
                const auto& nids = sol.path_node_ids;
                auto nodes = py::array_t<int64_t>(static_cast<py::ssize_t>(nids.size()));
                auto nptr = nodes.mutable_unchecked<1>();
                py::ssize_t k = 0;
                for (size_t n : nids) {
                    nptr(k++) = static_cast<int64_t>(n);
                }
                // rows: separate int64 (index) and float64 (coefficient) arrays
                const auto& rows = sol.column.rows;
                size_t nr = rows.size();
                auto ridx = py::array_t<int64_t>(static_cast<py::ssize_t>(nr));
                auto rcoeff = py::array_t<double>(static_cast<py::ssize_t>(nr));
                auto rip = ridx.mutable_unchecked<1>();
                auto rcp = rcoeff.mutable_unchecked<1>();
                for (size_t i = 0; i < nr; ++i) {
                    rip(static_cast<py::ssize_t>(i)) = static_cast<int64_t>(rows[i].index);
                    rcp(static_cast<py::ssize_t>(i)) = static_cast<double>(rows[i].coefficient);
                }
                return py::make_tuple(sol.cost, nodes, ridx, rcoeff);
            },
            "Return (cost, node_ids, row_indices, row_coefficients) as numpy arrays. "
            "Avoids per-Row Python object overhead during column extraction.");

    // ══════════════════════════════════════════════════════════════════════════
    // RealResource — primary bindings with full Node/Arc/Graph public exposure
    // ══════════════════════════════════════════════════════════════════════════

    {
        py::class_<RealGraph> g(m, "Graph");
        bind_graph_methods(g);
        g.def(py::init<>())
            .def("add_node",
                 &RealGraph::add_node,
                 py::arg("node_id"),
                 py::arg("source") = false,
                 py::arg("sink") = false,
                 py::return_value_policy::reference)
            .def("add_arc",
                 py::overload_cast<size_t, size_t, double, std::vector<Row>>(&RealGraph::add_arc),
                 py::arg("origin_node_id"),
                 py::arg("destination_node_id"),
                 py::arg("cost") = 0.0,
                 py::arg("rows") = std::vector<Row>{},
                 py::return_value_policy::reference);
    }

    node_class.def(py::init<size_t, bool, bool>())
        .def_readonly("id", &Node<RealRC>::id)
        .def("pos", &Node<RealRC>::pos)
        .def_readonly("source", &Node<RealRC>::source)
        .def_readonly("sink", &Node<RealRC>::sink)
        .def_readwrite("in_arcs", &Node<RealRC>::in_arcs)
        .def_readwrite("out_arcs", &Node<RealRC>::out_arcs)
        .def("__str__", &Node<RealRC>::to_string)
        .def("__repr__", &Node<RealRC>::to_string);

    arc_class.def_readonly("id", &Arc<RealRC>::id)
        .def(
            "origin",
            [](const Arc<RealRC>& a) -> Node<RealRC>* { return a.origin; },
            py::return_value_policy::reference)
        .def(
            "destination",
            [](const Arc<RealRC>& a) -> Node<RealRC>* { return a.destination; },
            py::return_value_policy::reference)
        .def_readwrite("cost", &Arc<RealRC>::cost)
        .def_readwrite("rows", &Arc<RealRC>::rows)
        .def("__str__", &Arc<RealRC>::to_string)
        .def("__repr__", &Arc<RealRC>::to_string);

    // ── Real resource graph — explicit block to avoid re-registering Node/Arc/Graph
    {
        py::class_<RealRG, RealGraph> rg(m, "_real_resource_graph");
        bind_rg_methods<RealRG, RealRC, RealResource, RealResource>(rg);
        rg.def(py::init<>());
        bind_resource_graph_impl<RealRG, RealRC, RealResource>(rg);
    }

    // ══════════════════════════════════════════════════════════════════════════
    // Mixed-resource graphs — split across graph_mix2.cpp and graph_mix3.cpp
    // for faster parallel compilation.
    // ══════════════════════════════════════════════════════════════════════════
    init_graph_mix2(m);
    init_graph_mix3(m);
    init_graph_total_cost(m);
}
