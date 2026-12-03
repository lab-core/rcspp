#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""A dual file: the duals a column generation run priced, iteration after iteration, with
what a replay needs to know about where they came from.

``analysis.py duals`` writes one from a run that recorded the ``duals`` group; a replay
reads it. One JSON object:

- ``format``: the format's version, :data:`FORMAT`;
- ``instance``: the run's instance block (``type``, ``name``) and ``digest``, a digest of
  what the instance is made of (:meth:`Instance.digest`);
- ``rows``: the number of master rows, the length of every dual vector;
- ``convexity_rows``: the indices of the pricers' convexity rows (none when the run set no
  fleet size: the benchmark then adds no such row);
- ``source``: the run: its name, round and folder, its options as ``run.toml`` holds them,
  its status and outcome, and its ``metadata.json``'s source tree, machine and versions;
- ``iterations``: per iteration, ``iteration``, ``objective`` (the LP value),
  ``new_columns`` (the columns pricing found), ``proved`` (pricing proved that no improving
  column exists) and ``duals``.
"""

import json
import math
from collections.abc import Mapping, Sequence
from dataclasses import dataclass
from pathlib import Path
from typing import Any, cast

from . import run_folder

#: The version of the format this code writes and reads.
FORMAT = 1

#: The end of a dual file's name.
SUFFIX = ".duals.json"


class DualFileError(Exception):
    """A dual file that cannot be read, or that does not hold what a dual file holds."""


@dataclass(frozen=True)
class DualIteration:
    """One iteration of the source run."""

    iteration: int
    objective: float
    new_columns: int
    proved: bool
    duals: tuple[float, ...]


@dataclass(frozen=True)
class DualFile:
    instance: dict[str, Any]
    rows: int
    convexity_rows: tuple[int, ...]
    source: dict[str, Any]
    iterations: tuple[DualIteration, ...]


def write_dual_file(path: Path, dual_file: DualFile) -> None:
    run_folder.write_json(
        path,
        {
            "format": FORMAT,
            "instance": dual_file.instance,
            "rows": dual_file.rows,
            "convexity_rows": list(dual_file.convexity_rows),
            "source": dual_file.source,
            "iterations": [
                {
                    "iteration": item.iteration,
                    "objective": item.objective,
                    "new_columns": item.new_columns,
                    "proved": item.proved,
                    "duals": list(item.duals),
                }
                for item in dual_file.iterations
            ],
        },
    )


def read_dual_file(path: Path) -> DualFile:
    """The dual file at `path`, checked.

    Raises:
        DualFileError: When it cannot be read, is of another format, lacks a field, or
            holds a dual vector of another length than its rows or a number that is not
            finite.
    """
    try:
        # Any JSON value may be in the file.
        read: Any = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise DualFileError(f"{path}: {error}") from None

    if not isinstance(read, dict):
        raise DualFileError(f"{path}: not a JSON object")

    found = cast(dict[str, Any], read)

    if found.get("format") != FORMAT:
        raise DualFileError(f"{path}: format {found.get('format')!r}, this code reads {FORMAT}")

    try:
        instance = dict(found["instance"])
        rows = int(found["rows"])
        convexity_rows = tuple(int(row) for row in found["convexity_rows"])
        source = dict(found["source"])
        iterations = tuple(read_iteration(item) for item in found["iterations"])
    except (KeyError, TypeError, ValueError) as error:
        raise DualFileError(f"{path}: not a dual file ({type(error).__name__}: {error})") from None

    for name in ("type", "name", "digest"):
        if name not in instance:
            raise DualFileError(f"{path}: the instance has no {name}")

    if any(not 0 <= row < rows for row in convexity_rows):
        raise DualFileError(f"{path}: a convexity row is not one of the {rows} rows")

    if not iterations:
        raise DualFileError(f"{path}: no iteration")

    for item in iterations:
        if len(item.duals) != rows:
            raise DualFileError(
                f"{path}: iteration {item.iteration} has {len(item.duals)} duals, not {rows}"
            )

        if not all(math.isfinite(dual) for dual in item.duals):
            raise DualFileError(f"{path}: iteration {item.iteration} has a dual that is not finite")

    return DualFile(instance, rows, convexity_rows, source, iterations)


def read_iteration(item: Mapping[str, Any]) -> DualIteration:
    proved = item["proved"]

    if not isinstance(proved, bool):
        raise TypeError(f"proved is {proved!r}, not true or false")

    return DualIteration(
        iteration=int(item["iteration"]),
        objective=float(item["objective"]),
        new_columns=int(item["new_columns"]),
        proved=proved,
        duals=tuple(float(dual) for dual in item["duals"]),
    )


def dual_iterations(
    lines: Sequence[Mapping[str, Any]], status: str | None
) -> tuple[DualIteration, ...]:
    """The iterations of a run's ``iterations.jsonl`` `lines`, given the run's `status`:
    only the last iteration of an ``Optimal`` run proved, when it found no column (every
    earlier one found columns, or the loop would have stopped).

    Raises:
        DualFileError: When a line has no duals.
    """
    found: list[DualIteration] = []

    for position, line in enumerate(lines):
        duals = line.get("duals")

        if duals is None:
            raise DualFileError(f"iteration {line.get('iteration')} recorded no duals")

        last = position == len(lines) - 1
        found.append(
            DualIteration(
                iteration=int(line["iteration"]),
                objective=float(line["objective"]),
                new_columns=int(line["new_columns"]),
                proved=last and status == "Optimal" and int(line["new_columns"]) == 0,
                duals=tuple(float(dual) for dual in duals),
            )
        )

    return tuple(found)
