#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The duals of runs, each run's in a dual file that a replay reads:

    python analysis.py duals results/my_benchmark:R201_25
    python analysis.py duals results/my_benchmark --where master.type=highspy --round 2

A run gives its duals when it recorded the ``duals`` group (``statistics.iterations``). Each
run selected gives ``<run>.duals.json`` (:mod:`column_generation_benchmark.dual_file`), from
its first round that recorded them, or from ``--round``. A run killed at its timeout gives the
iterations it did, none of them proved. A run without duals is left out with a warning; none
at all is an error.
"""

from __future__ import annotations

import argparse
import sys
from collections.abc import Sequence
from typing import TYPE_CHECKING, Any

from column_generation_benchmark.dual_file import (
    SUFFIX,
    DualFile,
    DualFileError,
    dual_iterations,
    write_dual_file,
)
from column_generation_benchmark.folder import FolderError
from column_generation_benchmark.instances import InstanceError, make_instance

from ..core import analysis_folder, command_line
from ..core.command_line import CommandError
from ..core.selection import SelectionError, select
from ..core.tables import read_iterations

if TYPE_CHECKING:
    from column_generation_benchmark.folder import Cell, Folder, Round

NAME = "duals"
HELP = "The duals each run priced, in a dual file a replay reads."


def add_arguments(parser: argparse.ArgumentParser) -> None:
    command_line.add_run_arguments(parser)
    parser.add_argument(
        "--round",
        type=int,
        metavar="NUMBER",
        help="the round whose duals are taken (default: each run's first that recorded them)",
    )
    command_line.add_output_arguments(parser, figures=False)


def run(parsed: argparse.Namespace, arguments: Sequence[str]) -> int:
    """Writes the dual file of each run `parsed` names into an analysis folder; returns
    the exit code."""
    warnings: list[str] = []

    try:
        folders = select(parsed.runs, parsed.where)
        found = read_dual_files(folders, parsed.round, warnings)
        folder = command_line.output_folder(parsed, NAME)
    except (
        SelectionError,
        FolderError,
        CommandError,
        InstanceError,
        DualFileError,
        analysis_folder.AnalysisFolderError,
    ) as error:
        print(f"analysis.py {NAME}: {error}", file=sys.stderr)
        return 2

    outputs: list[str] = []

    for run_name, dual_file in found:
        name = run_name + SUFFIX
        write_dual_file(folder / name, dual_file)
        outputs.append(name)

    command_line.warn(NAME, warnings)
    analysis_folder.write_record(
        folder, NAME, arguments, command_line.options_of(parsed), folders, outputs, warnings
    )
    print(f"{len(outputs)} dual files in {folder}")
    return 0


def read_dual_files(
    folders: Sequence[Folder], round_number: int | None, warnings: list[str]
) -> list[tuple[str, DualFile]]:
    """Each run's name with its dual file; a run without duals left out with a warning.

    Raises:
        CommandError: When no run recorded duals.
        DualFileError: When a round recorded duals of another length than its master's
            rows.
    """
    found: list[tuple[str, DualFile]] = []

    for folder in folders:
        for cell in folder.cells:
            chosen = chosen_round(cell, round_number)

            if chosen is None:
                which = "any round" if round_number is None else f"round {round_number}"
                warnings.append(f"{cell.run}: no duals in {which} (statistics.iterations)")
                continue

            item, lines = chosen
            found.append((cell.run, dual_file_of(item, lines)))

    if not found:
        raise CommandError("no run recorded its duals: add duals to statistics.iterations")

    return found


def chosen_round(cell: Cell, round_number: int | None) -> tuple[Round, list[dict[str, Any]]] | None:
    """The round whose duals are taken, and its lines; ``None`` when there is none."""
    for item in cell.rounds:
        if round_number is not None and item.number not in (round_number, None):
            continue

        lines = read_iterations(item)

        if lines and all("duals" in line for line in lines):
            return item, lines

    return None


def dual_file_of(item: Round, lines: list[dict[str, Any]]) -> DualFile:
    """The dual file of a round, its master's rows checked against its instance's.

    Raises:
        DualFileError: When the duals do not have the instance's rows, plus one
            convexity row with a fleet size.
    """
    block = dict(item.options["instance"])
    instance = make_instance(block)
    instance_rows = len(instance.row_bounds()[0])
    # The benchmark adds a convexity row only with a fleet size, after the instance's rows.
    convexity_rows = () if block.get("vehicles") is None else (instance_rows,)
    rows = instance_rows + len(convexity_rows)
    status = (item.result or {}).get("status")
    iterations = dual_iterations(lines, status)

    for iteration in iterations:
        if len(iteration.duals) != rows:
            raise DualFileError(
                f"{item.run}: iteration {iteration.iteration} has {len(iteration.duals)} "
                f"duals, but the master has {rows} rows"
            )

    metadata = item.metadata
    source = {
        "run": item.run,
        "round": item.number,
        "folder": item.folder.resolve().as_posix(),
        "options": item.options,
        "status": status,
        "outcome": item.outcome,
        "source": metadata.get("source"),
        "machine": metadata.get("machine"),
        "versions": metadata.get("versions"),
    }
    return DualFile(
        instance={**block, "digest": instance.digest()},
        rows=rows,
        convexity_rows=convexity_rows,
        source=source,
        iterations=iterations,
    )
