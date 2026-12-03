#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Replays checked against their dual file's source and against each other:

    python analysis.py replay results/my_replays
    python analysis.py replay results/my_replays:R201_25 --reference package-highspy-simple

The replays are grouped by dual file (its digest, which ``result.json`` records) and aligned
on the source's iterations. A call is exact when its pricer proved its answer (the
``pricers`` group: status ``Optimal``, ``Infeasible`` or ``NotApplicable``).

Against the source, when the replay's tolerances are the source's: where the source proved
that no column exists, a replay whose relaxation is the same or tighter finds none; where
the source found columns, an exact call whose relaxation is the same or looser finds one at
least. Across replays of the same tolerances, call by call: a tighter or equal relaxation
finds no column where an exact call of a looser or equal one found none; two exact calls of
uncapped runs (no stage sets ``max_solutions``, which keeps the first paths, not the best)
that both found columns have the same best reduced cost with the same relaxation, and the
tighter relaxation's is not the lower. Paths are never compared: ties.

The relaxations are ordered by the paths they allow: none, then ng with fewer neighbours,
then ng with more, then elementary (the benchmark's nearest-neighbour sets are nested).
"""

from __future__ import annotations

import argparse
import hashlib
import math
import sys
from collections.abc import Mapping, Sequence
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING, Any

from column_generation_benchmark.dual_file import DualFile, DualFileError, read_dual_file
from column_generation_benchmark.folder import (
    FolderError,
    aligned_table,
    csv_text,
    measure,
    text,
)
from column_generation_benchmark.run_folder import REPLAYED, write_atomically

from ..core import analysis_folder, command_line
from ..core.command_line import CommandError
from ..core.selection import SelectionError, benchmark_name, select
from ..core.tables import read_iterations

if TYPE_CHECKING:
    from column_generation_benchmark.folder import Cell, Folder, Round

NAME = "replay"
HELP = "Replays checked against their dual file's source and each other, with their times."

#: A pricer's statuses that prove its answer.
PROVING = ("Optimal", "Infeasible", "NotApplicable")

#: How far two best reduced costs may be apart, relative and absolute.
REDUCED_COST_TOLERANCE = 1e-6

TEXT_FILE = "replay.md"
CALLS_FILE = "replay-calls.csv"
TIMES_FILE = "replay-times.csv"

CALL_COLUMNS = (
    "duals_file",
    "benchmark",
    "run",
    "round",
    "iteration",
    "source_new_columns",
    "source_proved",
    "new_columns",
    "exact",
    "min_reduced_cost",
    "lower_bound",
    "pricing_seconds",
)
TIME_COLUMNS = (
    "duals_file",
    "benchmark",
    "run",
    "rounds",
    "pricing_seconds",
    "min",
    "max",
    "ratio",
)

#: The exit code when a check flags a call.
FLAGGED = 1


@dataclass(frozen=True)
class Call:
    """A replay's pricing call on the duals of one of the source's iterations."""

    iteration: int
    new_columns: int
    #: Whether the pricer proved its answer; None without the ``pricers`` group.
    exact: bool | None
    min_reduced_cost: float | None
    lower_bound: float | None
    seconds: float | None


@dataclass
class Replay:
    """A replay run over its finished rounds, each round's calls by iteration."""

    benchmark: str
    cell: Cell
    rounds: list[tuple[Round, dict[int, Call]]]
    label: str = ""

    @property
    def run(self) -> str:
        return self.cell.run

    @property
    def options(self) -> dict[str, Any]:
        return self.cell.options

    @property
    def calls(self) -> dict[int, Call]:
        """The calls of its first finished round, for the comparisons across runs."""
        return self.rounds[0][1]


@dataclass
class Group:
    """The replays of one dual file, and the file when it could be read."""

    name: str
    digest: str
    replays: list[Replay] = field(default_factory=list[Replay])
    source: DualFile | None = None
    flags: list[str] = field(default_factory=list[str])


def add_arguments(parser: argparse.ArgumentParser) -> None:
    command_line.add_run_arguments(parser)
    parser.add_argument(
        "--reference",
        metavar="TEXT",
        help="the replay of each dual file whose name holds TEXT, the times' reference "
        "(default: each dual file's first replay)",
    )
    command_line.add_output_arguments(parser, figures=False)


def run(parsed: argparse.Namespace, arguments: Sequence[str]) -> int:
    """Checks the replays `parsed` names and writes the tables into an analysis folder;
    returns the exit code: 0, 1 when a check flags a call, 2 for a wrong argument."""
    warnings: list[str] = []

    try:
        folders = select(parsed.runs, parsed.where)
        groups = read_groups(folders, warnings)
        references = [reference_of(group, parsed.reference) for group in groups]
        folder = command_line.output_folder(parsed, NAME)
    except (
        SelectionError,
        FolderError,
        CommandError,
        ValueError,
        analysis_folder.AnalysisFolderError,
    ) as error:
        print(f"analysis.py {NAME}: {error}", file=sys.stderr)
        return 2

    for group in groups:
        group.flags = check_group(group, warnings)

    text_lines: list[str] = []
    calls: list[dict[str, Any]] = []
    times: list[dict[str, Any]] = []

    for group, reference in zip(groups, references, strict=True):
        found_times = time_rows(group, reference)
        text_lines += group_text(group, reference, found_times)
        calls += call_rows(group)
        times += found_times

    write_atomically(folder / TEXT_FILE, "\n".join(text_lines))
    write_atomically(folder / CALLS_FILE, csv_text(calls, CALL_COLUMNS))
    write_atomically(folder / TIMES_FILE, csv_text(times, TIME_COLUMNS))
    command_line.warn(NAME, warnings)
    analysis_folder.write_record(
        folder,
        NAME,
        arguments,
        command_line.options_of(parsed),
        folders,
        [TEXT_FILE, CALLS_FILE, TIMES_FILE],
        warnings,
    )
    print("\n".join(text_lines), end="")
    flagged = sum(len(group.flags) for group in groups)
    print(f"{flagged} flags; the tables in {folder}")
    return FLAGGED if flagged else 0


# MARK: Reading


def read_groups(folders: Sequence[Folder], warnings: list[str]) -> list[Group]:
    """The replays among the runs, by dual file, in the runs' order; the other runs and
    the rounds not finished left out with a warning.

    Raises:
        CommandError: When no run is a replay with a finished round.
        ValueError: When a round's ``iterations.jsonl`` cannot be read.
    """
    groups: dict[str, Group] = {}

    for folder in folders:
        for cell in folder.cells:
            if "replay" not in cell.options:
                warnings.append(f"{cell.run}: not a replay")
                continue

            rounds: list[tuple[Round, dict[int, Call]]] = []

            for item in cell.rounds:
                if not item.in_figures or (item.result or {}).get("status") != REPLAYED:
                    warnings.append(
                        f"{cell.run}: round {item.number} not finished ({item.outcome})"
                    )
                    continue

                rounds.append((item, calls_of(item)))

            if not rounds:
                continue

            result = rounds[0][0].result or {}
            digest = str(result.get("duals_digest"))
            name = str(result.get("duals_file"))
            group = groups.setdefault(digest, Group(name, digest))
            group.replays.append(Replay(benchmark_name(folder), cell, rounds))

    if not groups:
        raise CommandError("no replay with a finished round among the runs")

    for group in groups.values():
        group.source = read_source(group, warnings)
        set_labels(group.replays)

    return list(groups.values())


def calls_of(item: Round) -> dict[int, Call]:
    """A round's calls, by the source's iteration."""
    found: dict[int, Call] = {}

    for line in read_iterations(item):
        pricers: list[dict[str, Any]] | None = line.get("pricers")
        pricer = pricers[0] if pricers else None
        found[int(line["iteration"])] = Call(
            iteration=int(line["iteration"]),
            new_columns=int(line["new_columns"]),
            exact=None if pricer is None else pricer.get("status") in PROVING,
            min_reduced_cost=None if pricer is None else pricer.get("min_reduced_cost"),
            lower_bound=line.get("lower_bound"),
            # The times group's, else the pricer's own.
            seconds=line.get("pricing_seconds", None if pricer is None else pricer.get("seconds")),
        )

    return found


def read_source(group: Group, warnings: list[str]) -> DualFile | None:
    """The group's dual file, at the path its first replay's options give (from the
    current folder, as the runners read it) when its digest is the one the replays
    recorded; else None, with a warning."""
    block: Mapping[str, Any] = group.replays[0].options["replay"]
    path = Path(str(block["duals"]))
    unchecked = "the checks against the source are left out"

    if not path.is_file():
        warnings.append(f"{group.name}: no file {path} from {Path.cwd()}: {unchecked}")
        return None

    digest = hashlib.sha256(path.read_bytes()).hexdigest()[:12]

    if digest != group.digest:
        warnings.append(
            f"{group.name}: {path} has digest {digest}, the replays read {group.digest}: "
            f"{unchecked}"
        )
        return None

    try:
        return read_dual_file(path)
    except DualFileError as error:
        warnings.append(f"{group.name}: {error}: {unchecked}")
        return None


def set_labels(replays: Sequence[Replay]) -> None:
    """Each replay's label: the parts of its run's name (between dashes) that not every
    replay of its group has, else the whole name; with its benchmark folder when that
    leaves two alike."""
    names = [replay.run.split("-") for replay in replays]
    shared = set(names[0]).intersection(*names[1:]) if len(names) > 1 else set[str]()

    for replay, parts in zip(replays, names, strict=True):
        replay.label = "-".join(part for part in parts if part not in shared) or replay.run

    if len({replay.label for replay in replays}) < len(replays):
        for replay in replays:
            replay.label = f"{replay.benchmark}: {replay.label}"


def reference_of(group: Group, reference: str | None) -> Replay:
    """The group's replay whose name holds `reference`, else its first.

    Raises:
        CommandError: When `reference` names no replay of the group, or several.
    """
    if reference is None:
        return group.replays[0]

    found = [replay for replay in group.replays if reference in replay.run]

    if len(found) != 1:
        which = "no replay" if not found else f"{len(found)} replays"
        raise CommandError(
            f"--reference {reference}: {which} of {group.name} hold it in their name"
            + "".join(f"\n  {replay.run}" for replay in group.replays)
        )

    return found[0]


# MARK: Checks


def tightness(options: Mapping[str, Any]) -> float:
    """The relaxation's place in the order: the higher, the fewer paths it allows."""
    graph: Mapping[str, Any] = options.get("graph") or {}
    relaxation = graph.get("relaxation")

    if relaxation == "elementary":
        return math.inf

    if relaxation == "ng":
        return float(graph["ng_size"])

    return 0.0


def tolerances(options: Mapping[str, Any]) -> Any:
    settings: Mapping[str, Any] = options.get("column_generation") or {}
    return settings.get("tolerances")


def capped(options: Mapping[str, Any]) -> bool:
    """Whether a stage keeps its first paths only, not the best."""
    pricing: Mapping[str, Any] = options.get("pricing") or {}
    stages: list[Mapping[str, Any]] = pricing.get("stages") or []
    return any("max_solutions" in stage for stage in stages)


def check_group(group: Group, warnings: list[str]) -> list[str]:
    """The flags of a group's replays: against the source, then across replays."""
    flags: list[str] = []

    for replay in group.replays:
        if any(call.exact is None for _, calls in replay.rounds for call in calls.values()):
            warnings.append(
                f"{replay.run}: no pricers group, its calls without a column are not checked"
            )

        if group.source is not None:
            flags += source_flags(replay, group.source, warnings)

    for index, first in enumerate(group.replays):
        for other_index, second in enumerate(group.replays):
            if index != other_index and tolerances(first.options) == tolerances(second.options):
                flags += pair_flags(first, second, once=index < other_index)

    return flags


def source_flags(replay: Replay, source: DualFile, warnings: list[str]) -> list[str]:
    """Each round's calls against the source's iterations."""
    source_options: Mapping[str, Any] = source.source.get("options") or {}

    if tolerances(replay.options) != tolerances(source_options):
        warnings.append(f"{replay.run}: other tolerances than the source's, not checked against it")
        return []

    tighter = tightness(replay.options) >= tightness(source_options)
    looser = tightness(replay.options) <= tightness(source_options)
    iterations = {item.iteration: item for item in source.iterations}
    flags: list[str] = []

    for item, calls in replay.rounds:
        for call in calls.values():
            known = iterations.get(call.iteration)
            where = f"{replay.run}, round {item.number}, iteration {call.iteration}"

            if known is None:
                flags.append(f"{where}: the source has no such iteration")
            elif known.proved and tighter and call.new_columns > 0:
                flags.append(
                    f"{where}: the source proved that no column exists, the replay found "
                    f"{call.new_columns}"
                )
            elif known.new_columns > 0 and looser and call.exact and call.new_columns == 0:
                flags.append(
                    f"{where}: the source found {known.new_columns} columns, the replay "
                    "proved that none exists"
                )

    return flags


def pair_flags(first: Replay, second: Replay, once: bool) -> list[str]:
    """`first` against `second`, call by call, when `first`'s relaxation is the same as
    `second`'s or tighter; each pair is seen in both orders, the flags of a symmetric
    check given `once`."""
    tight, loose = tightness(first.options), tightness(second.options)

    if tight < loose:
        return []

    same = tight == loose
    uncapped = not capped(first.options) and not capped(second.options)
    flags: list[str] = []

    for iteration, call in first.calls.items():
        other = second.calls.get(iteration)

        if other is None:
            continue

        where = f"iteration {iteration}: {first.run} and {second.run}"

        if call.new_columns > 0 and other.exact and other.new_columns == 0:
            relaxation = "the same relaxation" if same else "a looser relaxation"
            flags.append(
                f"{where}: the first found {call.new_columns} columns, the second, with "
                f"{relaxation}, proved that none exists"
            )
            continue

        best, other_best = call.min_reduced_cost, other.min_reduced_cost

        if not (uncapped and call.exact and other.exact):
            continue

        if best is None or other_best is None:
            continue

        close = math.isclose(
            best, other_best, rel_tol=REDUCED_COST_TOLERANCE, abs_tol=REDUCED_COST_TOLERANCE
        )

        if same and not close and once:
            flags.append(
                f"{where}: the same relaxation, best reduced costs {text(best)} and "
                f"{text(other_best)}"
            )
        elif not same and not close and best < other_best:
            flags.append(
                f"{where}: the first's relaxation is tighter, its best reduced cost "
                f"{text(best)} is lower than {text(other_best)}"
            )

    return flags


# MARK: Tables


def time_rows(group: Group, reference: Replay) -> list[dict[str, Any]]:
    """Each replay's pricing time over its finished rounds, and its ratio to the
    reference's."""
    figures = {
        replay.run: measure((item.result or {}).get("pricing_seconds") for item, _ in replay.rounds)
        for replay in group.replays
    }
    base = figures[reference.run].median
    rows: list[dict[str, Any]] = []

    for replay in group.replays:
        found = figures[replay.run]
        ratio = None if found.median is None or not base else found.median / base
        rows.append(
            {
                "duals_file": group.name,
                "benchmark": replay.benchmark,
                "run": replay.run,
                "rounds": len(replay.rounds),
                "pricing_seconds": found.median,
                "min": found.min,
                "max": found.max,
                "ratio": ratio,
            }
        )

    return rows


def call_rows(group: Group) -> list[dict[str, Any]]:
    """Each call of each finished round, with the source's iteration when known."""
    iterations = (
        {} if group.source is None else {item.iteration: item for item in group.source.iterations}
    )
    rows: list[dict[str, Any]] = []

    for replay in group.replays:
        for item, calls in replay.rounds:
            for call in calls.values():
                known = iterations.get(call.iteration)
                rows.append(
                    {
                        "duals_file": group.name,
                        "benchmark": replay.benchmark,
                        "run": replay.run,
                        "round": item.number,
                        "iteration": call.iteration,
                        "source_new_columns": None if known is None else known.new_columns,
                        "source_proved": None if known is None else known.proved,
                        "new_columns": call.new_columns,
                        "exact": call.exact,
                        "min_reduced_cost": call.min_reduced_cost,
                        "lower_bound": call.lower_bound,
                        "pricing_seconds": call.seconds,
                    }
                )

    return rows


def call_text(call: Call | None) -> str:
    """A call in the table: its columns, ``unproved`` for an answer without a column that
    proves nothing."""
    if call is None:
        return "-"

    if call.new_columns == 0 and call.exact is False:
        return "0 unproved"

    return str(call.new_columns)


def group_text(group: Group, reference: Replay, times: Sequence[dict[str, Any]]) -> list[str]:
    """A group's section: the flags, the columns per iteration, the times."""
    lines = [f"## {group.name} ({group.digest})", ""]

    if group.flags:
        lines += [f"- {flag}" for flag in group.flags]
    else:
        lines.append("No flag.")

    lines += [
        "",
        "Pricing seconds (the median over the rounds), their ratio to "
        f"{reference.label}'s, and the columns found at each iteration:",
        "",
    ]
    iterations = sorted({number for replay in group.replays for number in replay.calls})
    header = ["replay", "rounds", "pricing_seconds", "ratio", *map(str, iterations)]
    rows: list[list[str]] = []

    if group.source is not None:
        source = {item.iteration: item for item in group.source.iterations}
        row = ["source", "-", "-", "-"]

        for number in iterations:
            known = source.get(number)
            proved = known is not None and known.proved
            row.append(
                "-" if known is None else f"{known.new_columns}{' proved' if proved else ''}"
            )

        rows.append(row)

    for replay, found in zip(group.replays, times, strict=True):
        ratio = found["ratio"]
        rows.append(
            [
                replay.label,
                str(found["rounds"]),
                text(found["pricing_seconds"]),
                "-" if ratio is None else f"{ratio:.2f}",
                *(call_text(replay.calls.get(number)) for number in iterations),
            ]
        )

    lines += aligned_table(header, rows)
    return [*lines, ""]
