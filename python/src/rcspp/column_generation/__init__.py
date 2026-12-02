#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Column generation: a master problem, its pricers and the loop that runs them, in Python.

Pricing runs rcspp's C++ search; the master's LP is solved through ``highspy`` or ``gurobipy``.
A :class:`HighspyMasterSolver` and a :class:`GurobipyMasterSolver` work on the user's ``highspy``
or ``gurobipy`` model itself; each imports its LP solver's package when it is used, so that
importing this package does not load it. The API is written for Python: abstract base classes,
properties and frozen option records. It has the classes and calls of the C++ column generation
example (``examples/column_generation``), and imports nothing of it.

A master solver or a pricer written in Python is a subclass of :class:`MasterSolver` or
:class:`Pricer`. A :class:`GraphPricer` prices a :class:`~rcspp.graph.ResourceGraph`, and a
:class:`ColumnGeneration` loop runs a :class:`MasterProblem` over its pricers and master
solver. Tolerances and initializations can also be given by name
(:mod:`rcspp.column_generation.registry`). A pricing schedule (:class:`PricingSequence` of
:class:`PricingSearch` and :class:`PricingDelegate` leaves, :mod:`.pricing_schedule`) says how a
pricing call runs; :func:`explain` checks it, :func:`parameters` lists its numbers for a tuner,
:func:`schedule_from_tables` reads it from a file's tables.
"""

from . import registry
from .column_generation_loop import (
    ColumnGeneration,
    ColumnGenerationResult,
    ColumnGenerationStatus,
    explain,
)
from .convergence import ConvergenceAction, ConvergenceContext
from .debug_checks import DebugCheckError, DebugChecks
from .graph_pricer import GraphPricer
from .master_initialization import ArtificialColumns, MasterInitialization, NoInitialization
from .master_problem import (
    ColumnTag,
    ConvexityRow,
    MasterColumn,
    MasterProblem,
    PricerEntry,
    RowRange,
)
from .master_solver import MasterSolver
from .master_solver_self_test import (
    DEFAULT_SELF_TEST_TOLERANCE,
    MasterSolverSelfTestReport,
    master_solver_self_test,
)
from .master_solvers import GurobipyMasterSolver, HighspyMasterSolver
from .params import ColumnGenerationParams
from .pricer import (
    Pricer,
    PricingChanges,
    PricingRequest,
    PricingResult,
    PricingSearchInfo,
    PricingStatus,
)
from .pricing_checks import (
    Exactness,
    PricingScheduleReport,
    PricingScheduleWarning,
    ScheduleNote,
)
from .pricing_parameters import Parameter, ParameterKind, parameters, with_parameters
from .pricing_rules import (
    ChildColumns,
    Deduplicated,
    FoundColumns,
    KeepAll,
    MergeRule,
    StopRule,
    WaitForAll,
)
from .pricing_schedule import (
    PricingDelegate,
    PricingElement,
    PricingLimits,
    PricingSearch,
    PricingSequence,
    SearchFunction,
    StageRequest,
)
from .pricing_tables import schedule_from_tables, schedule_to_tables
from .registry import (
    algorithm_names,
    initialization_names,
    make_initialization,
    make_merge_rule,
    make_stop_rule,
    make_tolerances,
    merge_rule_names,
    register_initialization,
    register_merge_rule,
    register_stop_rule,
    register_tolerances,
    stop_rule_names,
    tolerance_names,
)
from .statistics import IterationInfo, PricerIterationInfo, Statistics, StatisticsParams
from .tolerances import (
    DEFAULT_FEASIBILITY_TOLERANCE,
    DEFAULT_OPTIMALITY_GAP,
    DEFAULT_REDUCED_COST_TOLERANCE,
    AbsoluteTolerances,
    RelativeTolerances,
    ToleranceContext,
    Tolerances,
)
from .types import (
    DEFAULT_RELATIVE_GAP,
    Capabilities,
    ColumnBatch,
    ColumnType,
    IntegerParams,
    RelaxationParams,
    RowBatch,
    RowSense,
    SolverStatus,
)

__all__ = [
    "AbsoluteTolerances",
    "ArtificialColumns",
    "Capabilities",
    "ChildColumns",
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
    "DebugCheckError",
    "DebugChecks",
    "Deduplicated",
    "Exactness",
    "FoundColumns",
    "GraphPricer",
    "GurobipyMasterSolver",
    "HighspyMasterSolver",
    "IntegerParams",
    "IterationInfo",
    "KeepAll",
    "MasterColumn",
    "MasterInitialization",
    "MasterProblem",
    "MasterSolver",
    "MasterSolverSelfTestReport",
    "MergeRule",
    "NoInitialization",
    "Parameter",
    "ParameterKind",
    "Pricer",
    "PricerEntry",
    "PricerIterationInfo",
    "PricingChanges",
    "PricingDelegate",
    "PricingElement",
    "PricingLimits",
    "PricingRequest",
    "PricingResult",
    "PricingScheduleReport",
    "PricingScheduleWarning",
    "PricingSearch",
    "PricingSearchInfo",
    "PricingSequence",
    "PricingStatus",
    "RelativeTolerances",
    "RelaxationParams",
    "RowBatch",
    "RowRange",
    "RowSense",
    "ScheduleNote",
    "SearchFunction",
    "SolverStatus",
    "StageRequest",
    "Statistics",
    "StatisticsParams",
    "StopRule",
    "ToleranceContext",
    "Tolerances",
    "WaitForAll",
    "DEFAULT_FEASIBILITY_TOLERANCE",
    "DEFAULT_OPTIMALITY_GAP",
    "DEFAULT_REDUCED_COST_TOLERANCE",
    "DEFAULT_RELATIVE_GAP",
    "DEFAULT_SELF_TEST_TOLERANCE",
    "master_solver_self_test",
    "algorithm_names",
    "explain",
    "initialization_names",
    "make_initialization",
    "make_merge_rule",
    "make_stop_rule",
    "make_tolerances",
    "merge_rule_names",
    "parameters",
    "register_initialization",
    "register_merge_rule",
    "register_stop_rule",
    "register_tolerances",
    "registry",
    "schedule_from_tables",
    "schedule_to_tables",
    "stop_rule_names",
    "tolerance_names",
    "with_parameters",
]
