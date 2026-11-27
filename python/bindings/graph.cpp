// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// graph_impl.hpp defines PYBIND11_USE_SMART_HOLDER_AS_DEFAULT before the pybind11 includes.
#include <csignal>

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

    py::class_<SolveResult>(m, "SolveResult")
        .def(py::init<>())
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

    py::class_<PyAlgorithmParams>(m, "AlgorithmParams")
        .def(py::init<>())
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

    py::class_<PyBucketAlgorithmParams, PyAlgorithmParams>(m, "BucketAlgorithmParams")
        .def(py::init<>())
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
}
