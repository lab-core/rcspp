#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Column generation: a master problem, its pricers and the loop that runs them.

The loop runs in C++. A :class:`GraphPricer` prices a :class:`~rcspp.graph.ResourceGraph`
in C++, and a :class:`HighsMasterSolver` (when rcspp is built with HiGHS) solves the master
in C++, so a run over them never calls Python. A :class:`HighspyMasterSolver` is one over a
copy of the user's ``highspy`` model. A :class:`GurobipyMasterSolver` works on the user's
``gurobipy`` model itself, from Python; gurobipy is imported when it is first used.

A master solver, a pricer, tolerances or an initialization written in Python is a subclass
of :class:`MasterSolver`, :class:`Pricer`, :class:`Tolerances` or
:class:`MasterInitialization`, called by the loop with the GIL held.
:func:`master_solver_self_test` checks a master solver, e.g. one written in Python, against
an LP whose answers are known. Arrays crossing the boundary (duals, column values, the
arrays of a :class:`ColumnBatch`) are numpy copies, so a Python object may keep them after
the call.

Tolerances and initializations can also be given by name
(:mod:`cpp_column_generation.registry`).
"""

from typing import TYPE_CHECKING, Any

from rcspp._core.cpp_column_generation import (
    AbsoluteTolerances,
    ArtificialColumns,
    Capabilities,
    ColumnBatch,
    ColumnGeneration,
    ColumnGenerationResult,
    ColumnGenerationStatus,
    ColumnTag,
    ColumnType,
    ConvergenceAction,
    ConvergenceContext,
    ConvexityRow,
    IntegerParams,
    IterationInfo,
    MasterColumn,
    MasterInitialization,
    MasterProblem,
    MasterSolver,
    MasterSolverSelfTestReport,
    NoInitialization,
    Pricer,
    PricingChanges,
    PricingRequest,
    PricingResult,
    PricingStatus,
    RelativeTolerances,
    RelaxationParams,
    RowBatch,
    RowRange,
    RowSense,
    SolverStatus,
    Statistics,
    StatisticsParams,
    ToleranceContext,
    Tolerances,
    default_feasibility_tolerance,
    default_optimality_gap,
    default_reduced_cost_tolerance,
    default_relative_gap,
    default_self_test_tolerance,
    master_solver_self_test,
)

from . import master_solvers, registry
from .graph_pricer import GraphPricer, PricingStage
from .params import ColumnGenerationParams
from .registry import (
    algorithm_names,
    initialization_names,
    make_initialization,
    make_tolerances,
    register_initialization,
    register_tolerances,
    tolerance_names,
)

# Built with USE_COLUMN_GENERATION_EXAMPLE_HIGHS only.
try:
    from rcspp._core.cpp_column_generation import HighsMasterSolver

    from .master_solvers import HighspyMasterSolver
except ImportError:  # pragma: no cover
    pass

if TYPE_CHECKING:
    from .master_solvers import GurobipyMasterSolver


def __getattr__(name: str) -> Any:
    """GurobipyMasterSolver, imported with gurobipy when it is first used (see
    :mod:`cpp_column_generation.master_solvers`)."""
    if name == "GurobipyMasterSolver":
        return master_solvers.GurobipyMasterSolver
    raise AttributeError(f"module {__name__!r} has no attribute {name!r}")


__all__ = [
    "AbsoluteTolerances",
    "ArtificialColumns",
    "Capabilities",
    "ColumnBatch",
    "ColumnGeneration",
    "ColumnGenerationParams",
    "ColumnGenerationResult",
    "ColumnGenerationStatus",
    "ColumnTag",
    "ColumnType",
    "ConvergenceAction",
    "ConvergenceContext",
    "ConvexityRow",
    "GraphPricer",
    "GurobipyMasterSolver",
    "HighsMasterSolver",
    "HighspyMasterSolver",
    "IntegerParams",
    "IterationInfo",
    "MasterColumn",
    "MasterInitialization",
    "MasterProblem",
    "MasterSolverSelfTestReport",
    "MasterSolver",
    "NoInitialization",
    "Pricer",
    "PricingChanges",
    "PricingRequest",
    "PricingResult",
    "PricingStage",
    "PricingStatus",
    "RelativeTolerances",
    "RelaxationParams",
    "RowBatch",
    "RowRange",
    "RowSense",
    "SolverStatus",
    "Statistics",
    "StatisticsParams",
    "ToleranceContext",
    "Tolerances",
    "default_feasibility_tolerance",
    "default_optimality_gap",
    "default_reduced_cost_tolerance",
    "default_relative_gap",
    "default_self_test_tolerance",
    "master_solver_self_test",
    "algorithm_names",
    "initialization_names",
    "make_initialization",
    "make_tolerances",
    "register_initialization",
    "register_tolerances",
    "registry",
    "tolerance_names",
]
