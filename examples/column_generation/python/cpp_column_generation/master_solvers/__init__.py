#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Master solvers over a model the user built with their LP solver's Python package."""

# Built with USE_COLUMN_GENERATION_EXAMPLE_HIGHS only.
try:
    from .highspy_master_solver import HighspyMasterSolver
except ImportError:  # pragma: no cover
    pass

# With gurobipy installed only.
try:
    from .gurobipy_master_solver import GurobipyMasterSolver
except ImportError:  # pragma: no cover
    pass

__all__ = ["GurobipyMasterSolver", "HighspyMasterSolver"]
