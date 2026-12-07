#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The pure-Python column generation layer: its types and the contract of its master solver and
pricer."""

import ast
import math
import os
import subprocess
import sys
import textwrap
from dataclasses import FrozenInstanceError, replace
from typing import Any

import numpy as np
import pytest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python", "src")
)

import rcspp.column_generation as layer  # noqa: E402
from rcspp.column_generation.types import FloatArray, IntArray  # noqa: E402


def one_column(cost: float, row: int, reduced_cost: float) -> layer.ColumnArrays:
    """One column with a 1 in ``row``, as a pricer returns it."""
    return layer.ColumnArrays([cost], [reduced_cost], [0, 1], [row], [1.0])


# MARK: Enums, constants and options


def test_enum_values() -> None:
    assert list(layer.SolverStatus.__members__) == [
        "Optimal",
        "Infeasible",
        "Unbounded",
        "TimeLimit",
        "Other",
    ]
    assert list(layer.ColumnType.__members__) == ["Integer", "Binary"]
    assert list(layer.PricingStatus.__members__) == [
        "Optimal",
        "SolverLimit",
        "Infeasible",
        "NotApplicable",
        "Unknown",
    ]
    assert str(layer.SolverStatus.TimeLimit) == "SolverStatus.TimeLimit"


def test_option_defaults_and_attributes() -> None:
    assert layer.DEFAULT_RELATIVE_GAP == 1e-4

    integer = layer.IntegerParams()
    assert integer.timeout_s == math.inf and integer.relative_gap == layer.DEFAULT_RELATIVE_GAP
    assert integer.column_type == layer.ColumnType.Integer
    assert integer.threads == 0 and not integer.verbose
    assert layer.IntegerParams(column_type=layer.ColumnType.Binary).column_type == (
        layer.ColumnType.Binary
    )

    request = layer.PricingRequest()
    assert request.reduced_cost_threshold == 0.0 and request.timeout_s == math.inf


def test_the_option_records_are_frozen() -> None:
    # A default instance is shared by every call that takes it, so none may change.
    records: list[Any] = [
        layer.IntegerParams(),
        layer.PricingRequest(),
    ]

    for record in records:
        with pytest.raises(FrozenInstanceError):
            record.verbose = True

    integer = replace(layer.IntegerParams(), threads=4)
    assert integer.threads == 4 and layer.IntegerParams().threads == 0
    assert layer.IntegerParams(threads=2) == layer.IntegerParams(threads=2)


def test_a_pricing_result() -> None:
    result = layer.PricingResult()
    assert len(result.columns) == 0 and result.columns.starts.tolist() == [0]
    assert not result.proved and result.status == layer.PricingStatus.Unknown

    # Each result has its own empty columns.
    assert layer.PricingResult().columns is not result.columns

    result = layer.PricingResult(
        columns=one_column(5.0, 0, -1.0), status=layer.PricingStatus.Optimal
    )
    assert result.columns.costs.tolist() == [5.0] and len(result.columns) == 1


# MARK: The master solver


class Doubler(layer.MasterSolver):
    """A master solver written in Python: it implements the required methods only."""

    def __init__(self, rows: int = 0) -> None:
        super().__init__()
        self.rows = rows

    def add_columns(
        self, costs: FloatArray, starts: IntArray, row_indices: IntArray, values: FloatArray
    ) -> int:
        return 0

    def solve(self, timeout_s: float = math.inf) -> layer.SolverStatus:
        return layer.SolverStatus.Optimal

    def duals(self) -> FloatArray:
        return np.full(self.rows, 2.0)

    def objective(self) -> float:
        return 2.0


def test_a_class_missing_a_required_method_cannot_be_built() -> None:
    assert layer.MasterSolver.__abstractmethods__ == {
        "add_columns",
        "solve",
        "duals",
        "objective",
    }
    assert layer.Pricer.__abstractmethods__ == {"price"}

    class WithoutObjective(layer.MasterSolver):
        def duals(self) -> FloatArray:
            return np.zeros(0)

    with pytest.raises(TypeError, match="abstract"):
        WithoutObjective()  # type: ignore[abstract]  # pyright: ignore[reportAbstractUsage]

    with pytest.raises(TypeError, match="abstract"):
        layer.Pricer()  # type: ignore[abstract]  # pyright: ignore[reportAbstractUsage]


def test_the_optional_methods_have_defaults() -> None:
    solver = Doubler()
    assert solver.dual_tolerance() == 0.0
    solver.restore_user_model()

    with pytest.raises(NotImplementedError, match="^Doubler has no integer solve"):
        solver.solve_integer()


def test_a_python_master_solver() -> None:
    solver = Doubler(rows=2)
    assert (
        solver.add_columns(np.zeros(0), np.zeros(1, np.int64), np.zeros(0, np.int64), np.zeros(0))
        == 0
    )
    assert solver.solve() == layer.SolverStatus.Optimal
    assert solver.objective() == 2.0 and solver.duals().tolist() == [2.0, 2.0]


class Pricing(layer.Pricer):
    """A pricer written in Python."""

    def price(
        self,
        duals: Any,
        request: layer.PricingRequest = layer.PricingRequest(),
    ) -> layer.PricingResult:
        return layer.PricingResult(
            columns=one_column(5.0, 0, request.reduced_cost_threshold),
            status=layer.PricingStatus.Optimal,
        )


def test_a_python_pricer() -> None:
    pricer = Pricing()
    result = pricer.price(np.array([1.0]), layer.PricingRequest(reduced_cost_threshold=-1.0))
    assert result.status == layer.PricingStatus.Optimal
    assert result.columns.costs.tolist() == [5.0]
    assert result.columns.reduced_costs.tolist() == [-1.0]


# MARK: Importing


def test_importing_the_layer_loads_no_lp_solver_package() -> None:
    # A new process: this one may have loaded them already.
    # Telling a model apart imports neither package either.
    code = textwrap.dedent("""
        import sys
        import rcspp.column_generation as layer

        layer.HighspyMasterSolver

        try:
            layer.ColumnGeneration(object())
        except TypeError:
            pass

        print("gurobipy" in sys.modules, "highspy" in sys.modules)
        """)
    loaded = subprocess.run(
        [sys.executable, "-c", code],
        capture_output=True,
        text=True,
        check=True,
        env={**os.environ, "PYTHONPATH": os.pathsep.join(sys.path)},
    )
    assert loaded.stdout.strip() == "False False"


def test_a_master_solver_without_its_package_names_the_extra(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    monkeypatch.setitem(sys.modules, "highspy", None)  # as if it were not installed

    with pytest.raises(ImportError, match=r"pip install rcspp\[highspy\]"):
        layer.HighspyMasterSolver(object())  # type: ignore[arg-type]


def test_the_package_imports_nothing_of_the_example() -> None:
    root = os.path.dirname(layer.__file__)
    checked = 0

    for directory, _, files in os.walk(root):
        for file in files:
            if not file.endswith(".py"):
                continue

            with open(os.path.join(directory, file), encoding="utf-8") as source:
                tree = ast.parse(source.read())

            for node in ast.walk(tree):
                imported: list[str] = []

                if isinstance(node, ast.ImportFrom):
                    imported = [node.module or ""] + [alias.name for alias in node.names]
                elif isinstance(node, ast.Import):
                    imported = [alias.name for alias in node.names]

                for module in imported:
                    assert "cpp_column_generation" not in module.split("."), (file, module)
                    checked += 1

    assert checked > 0
