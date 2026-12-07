#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Each iteration of a run, as ``iterations.jsonl`` records it: one JSON object per
line, written and flushed as the run goes, so that a run killed half-way keeps the
iterations it did.

A line always has ``iteration``, ``objective``, ``lower_bound`` (null when unknown),
``new_columns``, ``total_columns`` and ``elapsed_seconds``; then the fields of each group the
run's ``statistics.iterations`` lists (:data:`GROUPS`). The package and the C++ example's
bindings give the same iteration objects, so both Python runners write their lines here;
``cpp_native/cpp_native_solver.cpp`` writes the same keys in C++. A replay writes a line per
pricing call (:func:`replay_record`), with the same keys.
"""

from __future__ import annotations

import json
import math
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path
from typing import Any, TextIO

from .options.blocks import Statistics
from .run_folder import ITERATIONS_FILE

#: The groups a run may record, in the order a line holds them.
GROUPS = Statistics.ITERATION_GROUPS


def statistics_switches(groups: Sequence[str]) -> dict[str, bool]:
    """The layer's ``StatisticsParams`` switches that `groups` need (``times`` needs
    none:

    the runners keep the timers on).
    """
    return {name: name in groups for name in GROUPS if name != "times"}


def finite(value: float) -> float | None:
    """A number as a line holds it: null when it is not finite."""
    return float(value) if math.isfinite(value) else None


def stage_record(stage: Any, search: bool) -> dict[str, Any]:
    """What one stage of a pricing call did; with the engine's counts when `search`."""
    record: dict[str, Any] = {
        "stage": stage.stage,
        "status": stage.status.name,
        "new_columns": stage.new_columns,
        "seconds": stage.seconds,
    }

    if search:
        bidirectional = stage.bidirectional
        record["extended_labels"] = stage.extended_labels
        record["bidirectional"] = (
            None
            if bidirectional is None
            else {
                "half_way_used": bidirectional.half_way_used,
                "half_way_off_reason": bidirectional.half_way_off_reason,
                "number_of_joined_paths": bidirectional.number_of_joined_paths,
            }
        )

    return record


def column_count(priced: Any) -> int:
    """The columns a pricing call returned: the package's ``PricingResult`` may hold them
    as arrays, the C++ example's as a list."""
    arrays = getattr(priced, "column_arrays", None)
    return len(priced.columns) if arrays is None else len(arrays)


def best_column_reduced_cost(priced: Any) -> float | None:
    """The lowest reduced cost of a pricing call's columns, without the convexity dual;
    None without a column."""
    arrays = getattr(priced, "column_arrays", None)

    if arrays is not None:
        return float(arrays.reduced_costs.min()) if len(arrays) > 0 else None

    return min((column.cost for column in priced.columns), default=None)


def pricer_record(
    priced: Any, convexity_dual: float, seconds: float, search: bool
) -> dict[str, Any]:
    """What a pricing call did, from its ``PricingResult``, as the loop's
    ``PricerIterationInfo`` gives it."""
    best = best_column_reduced_cost(priced)
    return {
        "status": priced.status.name,
        "new_columns": column_count(priced),
        "min_reduced_cost": None if best is None else best - convexity_dual,
        "seconds": seconds,
        "stages": [stage_record(stage, search) for stage in priced.search_details],
    }


def column_record(column_id: int | None, solution: Any) -> dict[str, Any]:
    """A column of the ``columns`` group: its id in the master (None in a replay, which
    has no master), cost, path and rows."""
    return {
        "id": column_id,
        "cost": solution.column.cost,
        "path": list(solution.path_node_ids),
        "rows": [[row.index, row.coefficient] for row in solution.column.rows],
    }


def column_records(priced: Any) -> list[dict[str, Any]]:
    """The ``columns`` group of a replay's call: one record per column, from a list or
    from arrays."""
    arrays = getattr(priced, "column_arrays", None)

    if arrays is None:
        return [column_record(None, column) for column in priced.columns]

    records: list[dict[str, Any]] = []

    for position in range(len(arrays)):
        begin, end = arrays.starts[position], arrays.starts[position + 1]
        node_begin, node_end = arrays.node_starts[position], arrays.node_starts[position + 1]
        records.append(
            {
                "id": None,
                "cost": float(arrays.costs[position]),
                "path": arrays.node_ids[node_begin:node_end].tolist(),
                "rows": [
                    [row, value]
                    for row, value in zip(
                        arrays.row_indices[begin:end].tolist(),
                        arrays.values[begin:end].tolist(),
                        strict=True,
                    )
                ],
            }
        )

    return records


def iteration_record(info: Any, groups: Sequence[str]) -> dict[str, Any]:
    """One line of ``iterations.jsonl``: the layer's ``IterationInfo`` with the groups
    the run records."""
    record: dict[str, Any] = {
        "iteration": info.iteration,
        "objective": info.objective,
        "lower_bound": finite(info.lower_bound),
        "new_columns": info.new_columns,
        "total_columns": info.total_columns,
        "elapsed_seconds": info.elapsed_seconds,
    }

    if "times" in groups:
        record["relaxation_seconds"] = info.relaxation_seconds
        record["pricing_seconds"] = info.pricing_seconds
        record["search_seconds"] = info.search_seconds
        record["column_add_seconds"] = info.column_add_seconds

    if "pricers" in groups:
        search = "search" in groups
        record["pricers"] = [
            {
                "status": pricer.status.name,
                "new_columns": pricer.new_columns,
                "min_reduced_cost": pricer.min_reduced_cost,
                "seconds": pricer.seconds,
                "stages": [stage_record(stage, search) for stage in pricer.search_details],
            }
            for pricer in info.pricers
        ]

    if "duals" in groups:
        record["duals"] = [float(dual) for dual in info.duals]

    if "master_values" in groups:
        ids, values = info.master_values
        record["master_values"] = [
            [int(column), float(value)] for column, value in zip(ids, values, strict=True)
        ]

    if "columns" in groups:
        record["added_columns"] = [
            column_record(column.id, column.solution) for column in info.added_columns
        ]

    return record


@dataclass(frozen=True)
class ReplayCall:
    """What a replay's line holds besides the pricer's answer: the source's iteration
    and LP value, the call's bound and times."""

    iteration: int
    objective: float
    lower_bound: float
    seconds: float
    elapsed_seconds: float


def replay_record(
    call: ReplayCall, priced: Any, convexity_dual: float, groups: Sequence[str]
) -> dict[str, Any]:
    """One line of a replay's ``iterations.jsonl``: a pricing call on the duals of the
    source's iteration, with the groups the run records.

    ``objective`` is the source's LP value; ``total_columns`` and ``relaxation_seconds``
    are null: no master holds the columns, none is solved.
    """
    record: dict[str, Any] = {
        "iteration": call.iteration,
        "objective": call.objective,
        "lower_bound": finite(call.lower_bound),
        "new_columns": column_count(priced),
        "total_columns": None,
        "elapsed_seconds": call.elapsed_seconds,
    }

    if "times" in groups:
        record["relaxation_seconds"] = None
        record["pricing_seconds"] = call.seconds

    if "pricers" in groups:
        search = "search" in groups
        record["pricers"] = [pricer_record(priced, convexity_dual, call.seconds, search)]

    if "columns" in groups:
        record["added_columns"] = column_records(priced)

    return record


class IterationFile:
    """``iterations.jsonl`` of a run: its hook is passed to the loop when the loop is
    built, before the run's folder exists; it writes once :meth:`open` has opened the
    file."""

    def __init__(self, groups: Sequence[str]) -> None:
        self.groups = tuple(groups)
        self.file: TextIO | None = None

    def open(self, folder: Path) -> None:
        """Opens the file in the run's `folder`."""
        self.file = (folder / ITERATIONS_FILE).open("w", encoding="utf-8", newline="\n")

    def write(self, info: Any) -> None:
        """Writes the line of an iteration, and flushes it."""
        self.write_line(iteration_record(info, self.groups))

    def write_line(self, record: dict[str, Any]) -> None:
        """Writes a line already made, and flushes it."""
        if self.file is None:
            return

        self.file.write(json.dumps(record) + "\n")
        self.file.flush()

    def close(self) -> None:
        if self.file is not None:
            self.file.close()
            self.file = None
