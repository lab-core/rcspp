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
:class:`ColumnGeneration` loop runs its pricers over a master solver. A pricer returns its
columns as a :class:`ColumnArrays`.
"""

from __future__ import annotations

from .._core.graph import ColumnArrays
from .column_generation_loop import (
    ColumnGeneration,
    ColumnGenerationResult,
    ColumnGenerationStatus,
    GeneratedColumns,
    MasterColumn,
)
from .graph_pricer import GraphPricer, PricingStage, StageFunction, StageRequest, Stages
from .master_solver import MasterSolver, SolverStatus
from .master_solvers import GurobipyMasterSolver, HighspyMasterSolver
from .params import ColumnGenerationParams
from .pricer import (
    Pricer,
    PricingRequest,
    PricingResult,
    PricingStageInfo,
    PricingStatus,
)
from .statistics import IterationInfo, PricerInfo, Statistics

__all__ = [
    "ColumnArrays",
    "ColumnGeneration",
    "ColumnGenerationParams",
    "ColumnGenerationResult",
    "ColumnGenerationStatus",
    "GeneratedColumns",
    "GraphPricer",
    "GurobipyMasterSolver",
    "HighspyMasterSolver",
    "IterationInfo",
    "MasterColumn",
    "MasterSolver",
    "Pricer",
    "PricerInfo",
    "PricingRequest",
    "PricingResult",
    "PricingStage",
    "PricingStageInfo",
    "PricingStatus",
    "SolverStatus",
    "StageFunction",
    "StageRequest",
    "Stages",
    "Statistics",
]
