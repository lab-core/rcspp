#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The replay command, on benchmark folders written by hand: each check against the
source and across replays, the calls it leaves out, the tables, the reference, and the
runs it cannot read."""

from __future__ import annotations

import hashlib
from pathlib import Path
from typing import Any

import analysis
import pytest
from benchmark_folders import (
    iteration_line,
    metadata,
    read_csv,
    round_folder,
    write_benchmark,
    write_iterations,
    write_round,
)
from column_generation_benchmark.dual_file import DualFile, DualIteration, write_dual_file

#: The source's iterations: columns found at 1 and 2, none at 3, which it proved.
SOURCE_COLUMNS = (10, 4, 0)

#: Where a replay found columns, its best reduced cost by default.
BEST = -5.0


def source_options(**changes: Any) -> dict[str, Any]:
    found: dict[str, Any] = {
        "layer": "package",
        "instance": {"type": "solomon", "name": "C101_25"},
        "master": {"type": "highspy", "parameters": {}},
        "pricing": {"stages": [{"algorithm": "simple"}]},
        "start": {"type": "artificial", "cost_factor": 10000.0},
        "graph": {},
    }
    found.update(changes)
    return found


def write_source(path: Path, columns: tuple[int, ...] = SOURCE_COLUMNS, **changes: Any) -> str:
    """A dual file at `path`; its digest, as a replay records it."""
    iterations = tuple(
        DualIteration(
            iteration=number,
            objective=100.0 - number,
            new_columns=count,
            proved=count == 0 and number == len(columns),
            duals=(0.0, 1.0),
        )
        for number, count in enumerate(columns, start=1)
    )
    write_dual_file(
        path,
        DualFile(
            instance={"type": "solomon", "name": "C101_25", "digest": "0" * 12},
            rows=2,
            convexity_rows=(),
            source={"run": "source", "options": source_options(**changes)},
            iterations=iterations,
        ),
    )
    return hashlib.sha256(path.read_bytes()).hexdigest()[:12]


def call(
    iteration: int,
    new_columns: int,
    status: str = "Optimal",
    best: float | None = BEST,
    pricers: bool = True,
) -> dict[str, Any]:
    """A replay's line: `new_columns` found, with a pricer of `status`."""
    line = iteration_line(iteration, new_columns=new_columns, total_columns=None)

    if pricers:
        line["pricers"] = [
            {
                "status": status,
                "new_columns": new_columns,
                "min_reduced_cost": best if new_columns else None,
                "seconds": 0.01,
                "stages": [],
            }
        ]

    return line


def agreeing(columns: tuple[int, ...] = SOURCE_COLUMNS) -> list[dict[str, Any]]:
    """The calls of a replay that finds what the source found."""
    return [call(number, count) for number, count in enumerate(columns, start=1)]


def replay_options(
    duals: Path, layer: str = "package", graph: dict[str, Any] | None = None, **changes: Any
) -> dict[str, Any]:
    found: dict[str, Any] = {
        "layer": layer,
        "instance": {"type": "solomon", "name": "C101_25"},
        "pricing": {"stages": [{"algorithm": "simple"}]},
        "graph": graph or {},
        "replay": {"duals": str(duals)},
    }
    found.update(changes)
    return found


def replay_result(digest: str, seconds: float = 0.1, **changes: Any) -> dict[str, Any]:
    found: dict[str, Any] = {
        "status": "Replayed",
        "proven": True,
        "objective": 97.0,
        "lower_bound": 97.0,
        "iterations": 3,
        "proved_iterations": 1,
        "columns": 14,
        "pricing_seconds": seconds,
        "solve_seconds": seconds,
        "duals_file": "source.duals.json",
        "duals_digest": digest,
    }
    found.update(changes)
    return found


def write_replays(
    path: Path, replays: dict[str, tuple[dict[str, Any], dict[str, Any], Any]]
) -> None:
    """A benchmark of replays: by name, their options, their result, and their lines (a
    list per round, or one list for one round)."""
    rounds_of = {
        name: lines if lines and isinstance(lines[0], list) else [lines]
        for name, (_, _, lines) in replays.items()
    }
    write_benchmark(
        path,
        {name: found for name, (found, _, _) in replays.items()},
        rounds=max(len(rounds) for rounds in rounds_of.values()),
    )

    for name, (found, result, _) in replays.items():
        for number, lines in enumerate(rounds_of[name], start=1):
            folder = round_folder(path, name, number)
            write_round(folder, result, metadata(), found)
            write_iterations(folder, lines)


def check(tmp_path: Path, *arguments: str) -> int:
    output = tmp_path / "analysis"
    return analysis.main(["replay", *arguments, "--output-folder", str(output), "--overwrite"])


def read_text(tmp_path: Path) -> str:
    return (tmp_path / "analysis" / "replay.md").read_text(encoding="utf-8")


@pytest.fixture
def source(tmp_path: Path) -> tuple[Path, str]:
    """The dual file, and its digest."""
    path = tmp_path / "source.duals.json"
    return path, write_source(path)


def two_replays(
    tmp_path: Path,
    source: tuple[Path, str],
    first: list[dict[str, Any]],
    second: list[dict[str, Any]],
    first_changes: dict[str, Any] | None = None,
    second_changes: dict[str, Any] | None = None,
) -> Path:
    path, digest = source
    folder = tmp_path / "replays"
    write_replays(
        folder,
        {
            "C101_25-package-simple": (
                replay_options(path, **(first_changes or {})),
                replay_result(digest),
                first,
            ),
            "C101_25-cpp-native-simple": (
                replay_options(path, layer="cpp-native", **(second_changes or {})),
                replay_result(digest, seconds=0.05),
                second,
            ),
        },
    )
    return folder


# MARK: Agreement


def test_replays_that_agree_flag_nothing(tmp_path: Path, source: tuple[Path, str]):
    folder = two_replays(tmp_path, source, agreeing(), agreeing())

    assert check(tmp_path, str(folder)) == 0
    found = read_text(tmp_path)
    assert "No flag." in found
    assert "0 proved" in found
    output = tmp_path / "analysis"
    assert {path.name for path in output.iterdir()} == {
        "replay.md",
        "replay-calls.csv",
        "replay-times.csv",
        "analysis.json",
        "command.txt",
    }


def test_the_calls_table_has_a_row_per_call_with_the_source(
    tmp_path: Path, source: tuple[Path, str]
):
    folder = two_replays(tmp_path, source, agreeing(), agreeing())
    check(tmp_path, str(folder))

    rows = read_csv(tmp_path / "analysis" / "replay-calls.csv")
    assert len(rows) == 6
    first = rows[0]
    assert first["run"] == "C101_25-package-simple"
    assert (first["iteration"], first["source_new_columns"], first["new_columns"]) == (
        "1",
        "10",
        "10",
    )
    assert first["exact"] == "True"
    assert float(first["min_reduced_cost"]) == BEST
    assert rows[2]["source_proved"] == "True"


def test_times_are_given_as_a_ratio_to_the_first_replay(tmp_path: Path, source: tuple[Path, str]):
    folder = two_replays(tmp_path, source, agreeing(), agreeing())
    check(tmp_path, str(folder))

    rows = read_csv(tmp_path / "analysis" / "replay-times.csv")
    assert [(row["run"], float(row["ratio"])) for row in rows] == [
        ("C101_25-package-simple", 1.0),
        ("C101_25-cpp-native-simple", 0.5),
    ]


def test_reference_names_the_replay_the_times_are_against(tmp_path: Path, source: tuple[Path, str]):
    folder = two_replays(tmp_path, source, agreeing(), agreeing())
    check(tmp_path, str(folder), "--reference", "cpp-native")

    rows = read_csv(tmp_path / "analysis" / "replay-times.csv")
    assert [float(row["ratio"]) for row in rows] == [2.0, 1.0]


@pytest.mark.parametrize("reference", ["gurobi", "simple"])
def test_a_reference_that_names_no_single_replay_is_refused(
    tmp_path: Path, source: tuple[Path, str], reference: str, capsys: pytest.CaptureFixture[str]
):
    folder = two_replays(tmp_path, source, agreeing(), agreeing())

    assert check(tmp_path, str(folder), "--reference", reference) == 2
    assert f"--reference {reference}" in capsys.readouterr().err


def test_rounds_give_the_median_time(tmp_path: Path, source: tuple[Path, str]):
    path, digest = source
    folder = tmp_path / "replays"
    write_replays(
        folder,
        {"C101_25-package-simple": (replay_options(path), replay_result(digest), [agreeing()] * 3)},
    )
    check(tmp_path, str(folder))

    rows = read_csv(tmp_path / "analysis" / "replay-times.csv")
    assert rows[0]["rounds"] == "3"
    assert len(read_csv(tmp_path / "analysis" / "replay-calls.csv")) == 9


# MARK: Against the source


def test_a_column_where_the_source_proved_none_is_flagged(tmp_path: Path, source: tuple[Path, str]):
    wrong = [call(1, 10), call(2, 4), call(3, 2)]
    folder = two_replays(tmp_path, source, agreeing(), wrong)

    assert check(tmp_path, str(folder)) == 1
    found = read_text(tmp_path)
    assert (
        "C101_25-cpp-native-simple, round 1, iteration 3: the source proved that no column "
        "exists, the replay found 2" in found
    )


def test_no_column_where_the_source_found_some_is_flagged_when_exact(
    tmp_path: Path, source: tuple[Path, str]
):
    wrong = [call(1, 10), call(2, 0), call(3, 0)]
    folder = two_replays(tmp_path, source, agreeing(), wrong)

    assert check(tmp_path, str(folder)) == 1
    assert "iteration 2: the source found 4 columns, the replay proved that none exists" in (
        read_text(tmp_path)
    )


def test_a_call_that_proves_nothing_is_not_flagged(tmp_path: Path, source: tuple[Path, str]):
    """A heuristic, or a search stopped by its time limit, may find nothing."""
    stopped = [call(1, 10), call(2, 0, status="SolverLimit"), call(3, 0)]
    folder = two_replays(tmp_path, source, stopped, agreeing())

    assert check(tmp_path, str(folder)) == 0
    assert "0 unproved" in read_text(tmp_path)


def test_a_tighter_relaxation_may_find_none_where_the_source_found_some(
    tmp_path: Path, source: tuple[Path, str]
):
    elementary = [call(1, 10), call(2, 0), call(3, 0)]
    folder = two_replays(
        tmp_path,
        source,
        agreeing(),
        elementary,
        second_changes={"graph": {"relaxation": "elementary"}},
    )

    assert check(tmp_path, str(folder)) == 0


def test_a_looser_relaxation_may_find_columns_where_the_source_proved_none(
    tmp_path: Path, source: tuple[Path, str]
):
    path, digest = source
    write_source(path, graph={"relaxation": "ng", "ng_size": 8})
    digest = hashlib.sha256(path.read_bytes()).hexdigest()[:12]
    looser = [call(1, 10), call(2, 4), call(3, 2)]
    folder = tmp_path / "replays"
    write_replays(
        folder,
        {"C101_25-package-simple": (replay_options(path), replay_result(digest), looser)},
    )

    assert check(tmp_path, str(folder)) == 0


def test_other_tolerances_than_the_source_s_are_not_checked_against_it(
    tmp_path: Path, source: tuple[Path, str], capsys: pytest.CaptureFixture[str]
):
    wrong = [call(1, 10), call(2, 4), call(3, 2)]
    tolerances = {"column_generation": {"tolerances": {"type": "absolute", "reduced_cost": 1.0}}}
    folder = two_replays(tmp_path, source, agreeing(), wrong, second_changes=tolerances)

    assert check(tmp_path, str(folder)) == 0
    assert "other tolerances than the source's" in capsys.readouterr().err


@pytest.mark.parametrize("how", ["missing", "changed"])
def test_a_source_that_cannot_be_read_leaves_its_checks_out(
    tmp_path: Path, source: tuple[Path, str], how: str, capsys: pytest.CaptureFixture[str]
):
    path, _ = source
    wrong = [call(1, 10), call(2, 4), call(3, 2)]
    folder = two_replays(tmp_path, source, wrong, wrong)

    if how == "missing":
        path.unlink()
    else:
        write_source(path, columns=(1, 1, 1))

    assert check(tmp_path, str(folder)) == 0
    assert "the checks against the source are left out" in capsys.readouterr().err
    assert "| source" not in read_text(tmp_path)


# MARK: Across replays


def test_replays_that_disagree_on_a_column_are_flagged(tmp_path: Path, source: tuple[Path, str]):
    """Without the source, the replays are checked against each other alone."""
    path, _ = source
    found = [call(1, 10), call(2, 4), call(3, 1)]
    none = [call(1, 10), call(2, 4), call(3, 0)]
    folder = two_replays(tmp_path, source, found, none)
    path.unlink()

    assert check(tmp_path, str(folder)) == 1
    assert (
        "iteration 3: C101_25-package-simple and C101_25-cpp-native-simple: the first found 1 "
        "columns, the second, with the same relaxation, proved that none exists"
    ) in read_text(tmp_path)


def test_a_tighter_relaxation_that_finds_a_column_a_looser_one_proved_absent_is_flagged(
    tmp_path: Path, source: tuple[Path, str]
):
    path, _ = source
    tighter = [call(1, 10), call(2, 4), call(3, 1)]
    looser = [call(1, 10), call(2, 4), call(3, 0)]
    folder = two_replays(
        tmp_path,
        source,
        tighter,
        looser,
        first_changes={"graph": {"relaxation": "ng", "ng_size": 8}},
        second_changes={"graph": {"relaxation": "ng", "ng_size": 4}},
    )
    path.unlink()

    assert check(tmp_path, str(folder)) == 1
    assert "with a looser relaxation, proved that none exists" in read_text(tmp_path)


def test_best_reduced_costs_that_differ_with_the_same_relaxation_are_flagged_once(
    tmp_path: Path, source: tuple[Path, str]
):
    other = [call(1, 10, best=-6.0), call(2, 4), call(3, 0)]
    folder = two_replays(tmp_path, source, agreeing(), other)

    assert check(tmp_path, str(folder)) == 1
    found = read_text(tmp_path)
    assert found.count("best reduced costs") == 1
    assert "iteration 1: C101_25-package-simple and C101_25-cpp-native-simple: the same " in found


def test_best_reduced_costs_within_the_tolerance_agree(tmp_path: Path, source: tuple[Path, str]):
    other = [call(1, 10, best=BEST * (1 + 1e-9)), call(2, 4), call(3, 0)]
    folder = two_replays(tmp_path, source, agreeing(), other)

    assert check(tmp_path, str(folder)) == 0


def test_a_capped_run_s_best_reduced_cost_is_not_compared(tmp_path: Path, source: tuple[Path, str]):
    other = [call(1, 10, best=-6.0), call(2, 4), call(3, 0)]
    capped = {"pricing": {"stages": [{"algorithm": "simple", "max_solutions": 10}]}}
    folder = two_replays(tmp_path, source, agreeing(), other, second_changes=capped)

    assert check(tmp_path, str(folder)) == 0


@pytest.mark.parametrize(("tight_best", "flagged"), [(-6.0, True), (-4.0, False)])
def test_a_tighter_relaxation_never_has_a_lower_best_reduced_cost(
    tmp_path: Path, source: tuple[Path, str], tight_best: float, flagged: bool
):
    elementary = [call(1, 10, best=tight_best), call(2, 4), call(3, 0)]
    folder = two_replays(
        tmp_path,
        source,
        agreeing(),
        elementary,
        second_changes={"graph": {"relaxation": "elementary"}},
    )

    assert check(tmp_path, str(folder)) == (1 if flagged else 0)
    assert ("its best reduced cost -6 is lower than -5" in read_text(tmp_path)) == flagged


def test_replays_of_other_tolerances_are_not_compared(tmp_path: Path, source: tuple[Path, str]):
    path, _ = source
    other = [call(1, 10, best=-6.0), call(2, 4), call(3, 1)]
    tolerances = {"column_generation": {"tolerances": {"type": "absolute", "reduced_cost": 1.0}}}
    folder = two_replays(tmp_path, source, agreeing(), other, second_changes=tolerances)
    path.unlink()

    assert check(tmp_path, str(folder)) == 0


def test_without_the_pricers_group_calls_without_a_column_are_not_checked(
    tmp_path: Path, source: tuple[Path, str], capsys: pytest.CaptureFixture[str]
):
    bare = [call(1, 10, pricers=False), call(2, 0, pricers=False), call(3, 0, pricers=False)]
    folder = two_replays(tmp_path, source, agreeing(), bare)

    assert check(tmp_path, str(folder)) == 0
    assert "no pricers group" in capsys.readouterr().err


# MARK: Runs


def test_dual_files_make_a_section_each(tmp_path: Path):
    first, second = tmp_path / "a.duals.json", tmp_path / "b.duals.json"
    first_digest = write_source(first)
    second_digest = write_source(second, columns=(3, 0))
    folder = tmp_path / "replays"
    write_replays(
        folder,
        {
            "C101_25-a": (
                replay_options(first),
                replay_result(first_digest, duals_file="a.duals.json"),
                agreeing(),
            ),
            "C101_25-b": (
                replay_options(second),
                replay_result(second_digest, duals_file="b.duals.json"),
                agreeing((3, 0)),
            ),
        },
    )

    assert check(tmp_path, str(folder)) == 0
    found = read_text(tmp_path)
    assert f"## a.duals.json ({first_digest})" in found
    assert f"## b.duals.json ({second_digest})" in found


def test_runs_that_are_not_replays_are_left_out(
    tmp_path: Path, source: tuple[Path, str], capsys: pytest.CaptureFixture[str]
):
    path, digest = source
    folder = tmp_path / "replays"
    write_replays(
        folder,
        {
            "C101_25-replay": (replay_options(path), replay_result(digest), agreeing()),
            "C101_25-loop": (source_options(), {"status": "Optimal"}, agreeing()),
        },
    )

    assert check(tmp_path, str(folder)) == 0
    assert "C101_25-loop: not a replay" in capsys.readouterr().err


def test_no_replay_is_an_error(tmp_path: Path, capsys: pytest.CaptureFixture[str]):
    folder = tmp_path / "replays"
    write_replays(folder, {"C101_25-loop": (source_options(), {"status": "Optimal"}, agreeing())})

    assert check(tmp_path, str(folder)) == 2
    assert "no replay with a finished round" in capsys.readouterr().err
