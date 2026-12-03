#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The duals command and the dual file, on benchmark folders written by hand: what a
dual file holds, which round it takes, the runs left out, and the files the reader
refuses."""

import json
from pathlib import Path
from typing import Any

import analysis
import pytest
from benchmark_folders import (
    RUN,
    iteration_line,
    metadata,
    options,
    result,
    round_folder,
    write_benchmark,
    write_iterations,
    write_round,
)
from column_generation_benchmark.dual_file import (
    FORMAT,
    DualFileError,
    read_dual_file,
    write_dual_file,
)
from column_generation_benchmark.instances import make_instance

#: C101_25's master rows: row 0, free, then a row per customer.
ROWS = 26


def duals_of(iteration: int, rows: int = ROWS) -> list[float]:
    return [float(iteration * 100 + row) for row in range(rows)]


def lines(count: int, rows: int = ROWS) -> list[dict[str, Any]]:
    """`count` iterations with duals, the last one finding no column."""
    return [
        iteration_line(
            number,
            new_columns=0 if number == count else 10,
            duals=duals_of(number, rows),
        )
        for number in range(1, count + 1)
    ]


def write_run(
    path: Path,
    rounds: list[list[dict[str, Any]] | None],
    run_options: dict[str, Any] | None = None,
    found: dict[str, Any] | None = None,
    name: str = RUN,
) -> None:
    """A run of the benchmark at `path`, a round per item of `rounds` (its lines, or
    ``None`` for no ``iterations.jsonl``)."""
    run_options = run_options or options()
    write_benchmark(path, {name: run_options}, rounds=len(rounds))

    for number, round_lines in enumerate(rounds, start=1):
        folder = round_folder(path, name, number)
        write_round(folder, found or result(), metadata(), run_options)

        if round_lines is not None:
            write_iterations(folder, round_lines)


def extract(tmp_path: Path, *arguments: str) -> int:
    output = tmp_path / "analysis"
    return analysis.main(["duals", *arguments, "--output-folder", str(output)])


def read_output(tmp_path: Path, name: str = RUN) -> dict[str, Any]:
    with open(tmp_path / "analysis" / f"{name}.duals.json", encoding="utf-8") as file:
        found: dict[str, Any] = json.load(file)
        return found


# MARK: The command


def test_a_run_gives_its_dual_file(tmp_path: Path):
    write_run(tmp_path / "benchmark", [lines(3)])

    assert extract(tmp_path, str(tmp_path / "benchmark")) == 0

    output = tmp_path / "analysis"
    assert sorted(path.name for path in output.iterdir()) == [
        f"{RUN}.duals.json",
        "analysis.json",
        "command.txt",
    ]
    found = read_dual_file(output / f"{RUN}.duals.json")
    digest = make_instance({"type": "solomon", "name": "C101_25"}).digest()
    assert found.instance == {"type": "solomon", "name": "C101_25", "digest": digest}
    assert found.rows == ROWS
    assert found.convexity_rows == ()
    assert [item.iteration for item in found.iterations] == [1, 2, 3]
    assert [item.new_columns for item in found.iterations] == [10, 10, 0]
    # Only the last iteration of an Optimal run proved.
    assert [item.proved for item in found.iterations] == [False, False, True]
    assert found.iterations[1].duals == tuple(duals_of(2))
    assert found.iterations[0].objective == 1000.0
    assert found.source["run"] == RUN
    assert found.source["round"] == 1
    assert found.source["status"] == "Optimal"
    assert found.source["outcome"] == "finished"
    assert found.source["options"]["pricing"] == {"stages": [{"algorithm": "simple"}]}
    assert found.source["source"]["commit"] == "a" * 40
    assert found.source["machine"]["label"] == "desk"
    assert read_output(tmp_path)["format"] == FORMAT


def test_a_fleet_size_adds_a_convexity_row_after_the_instances(tmp_path: Path):
    fleet = options()
    fleet["instance"]["vehicles"] = 25
    write_run(tmp_path / "benchmark", [lines(2, ROWS + 1)], fleet)

    assert extract(tmp_path, str(tmp_path / "benchmark")) == 0

    found = read_dual_file(tmp_path / "analysis" / f"{RUN}.duals.json")
    assert found.rows == ROWS + 1
    assert found.convexity_rows == (ROWS,)
    assert found.instance["vehicles"] == 25


@pytest.mark.parametrize(
    ("status", "last_columns"),
    [("timeout", 0), ("IterationLimit", 0), ("Optimal", 4)],
)
def test_no_iteration_proved_unless_the_run_ended_optimal_without_columns(
    tmp_path: Path, status: str, last_columns: int
):
    found = lines(3)
    found[-1]["new_columns"] = last_columns
    write_run(tmp_path / "benchmark", [found], found=result(status=status))

    assert extract(tmp_path, str(tmp_path / "benchmark")) == 0

    dual_file = read_dual_file(tmp_path / "analysis" / f"{RUN}.duals.json")
    assert not any(item.proved for item in dual_file.iterations)


def test_the_first_round_with_duals_by_default_and_the_round_asked_for(tmp_path: Path):
    write_run(tmp_path / "benchmark", [None, lines(2), lines(3)])

    assert extract(tmp_path, str(tmp_path / "benchmark")) == 0
    assert read_output(tmp_path)["source"]["round"] == 2

    assert (
        analysis.main(
            [
                "duals",
                str(tmp_path / "benchmark"),
                "--round",
                "3",
                "--output-folder",
                str(tmp_path / "analysis"),
                "--overwrite",
            ]
        )
        == 0
    )
    assert len(read_output(tmp_path)["iterations"]) == 3


def test_runs_without_duals_are_left_out_with_a_warning(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
):
    other = RUN.replace("C101_25", "C102_25")
    write_benchmark(tmp_path / "benchmark", {RUN: options(), other: options()}, rounds=1)
    write_round(round_folder(tmp_path / "benchmark", RUN, 1), result(), metadata(), options())
    write_iterations(round_folder(tmp_path / "benchmark", RUN, 1), lines(2))
    without = round_folder(tmp_path / "benchmark", other, 1)
    write_round(without, result(), metadata(), options())
    write_iterations(without, [iteration_line(1)])

    assert extract(tmp_path, str(tmp_path / "benchmark")) == 0

    assert (tmp_path / "analysis" / f"{RUN}.duals.json").is_file()
    assert not (tmp_path / "analysis" / f"{other}.duals.json").exists()
    assert f"{other}: no duals in any round" in capsys.readouterr().err


@pytest.mark.parametrize(
    ("round_lines", "message"),
    [
        ([iteration_line(1)], "no run recorded its duals"),
        (lines(2, ROWS - 1), f"has {ROWS - 1} duals, but the master has {ROWS} rows"),
    ],
)
def test_no_dual_file_is_an_error(
    tmp_path: Path, capsys: pytest.CaptureFixture[str], round_lines: Any, message: str
):
    write_run(tmp_path / "benchmark", [round_lines])

    assert extract(tmp_path, str(tmp_path / "benchmark")) == 2

    assert message in capsys.readouterr().err
    assert not (tmp_path / "analysis").exists()


def test_the_command_draws_nothing_so_takes_no_format(tmp_path: Path):
    write_run(tmp_path / "benchmark", [lines(2)])

    with pytest.raises(SystemExit):
        extract(tmp_path, str(tmp_path / "benchmark"), "--format", "png")


# MARK: The reader


def a_dual_file(**changes: Any) -> dict[str, Any]:
    found: dict[str, Any] = {
        "format": FORMAT,
        "instance": {"type": "solomon", "name": "C101_25", "digest": "0" * 12},
        "rows": 3,
        "convexity_rows": [2],
        "source": {"run": RUN},
        "iterations": [
            {"iteration": 1, "objective": 5.0, "new_columns": 0, "proved": True, "duals": [1, 2, 3]}
        ],
    }
    found.update(changes)
    return found


def write_file(tmp_path: Path, content: Any) -> Path:
    path = tmp_path / "C101_25.duals.json"
    path.write_text(json.dumps(content), encoding="utf-8")
    return path


def test_a_dual_file_reads_back_as_written(tmp_path: Path):
    path = tmp_path / "written.duals.json"
    found = read_dual_file(write_file(tmp_path, a_dual_file()))

    write_dual_file(path, found)

    assert read_dual_file(path) == found
    assert found.convexity_rows == (2,)
    assert found.iterations[0].duals == (1.0, 2.0, 3.0)


@pytest.mark.parametrize(
    ("content", "message"),
    [
        ([1, 2], "not a JSON object"),
        (a_dual_file(format=2), "format 2, this code reads 1"),
        ({k: v for k, v in a_dual_file().items() if k != "rows"}, "not a dual file (KeyError"),
        (
            a_dual_file(instance={"type": "solomon", "name": "C101_25"}),
            "the instance has no digest",
        ),
        (a_dual_file(convexity_rows=[3]), "a convexity row is not one of the 3 rows"),
        (a_dual_file(iterations=[]), "no iteration"),
        (
            a_dual_file(
                iterations=[
                    {
                        "iteration": 4,
                        "objective": 5,
                        "new_columns": 0,
                        "proved": False,
                        "duals": [1],
                    }
                ]
            ),
            "iteration 4 has 1 duals, not 3",
        ),
        (
            a_dual_file(
                iterations=[
                    {"iteration": 1, "objective": 5, "new_columns": 0, "proved": 1, "duals": [1]}
                ]
            ),
            "proved is 1, not true or false",
        ),
    ],
)
def test_a_file_that_is_not_a_dual_file_is_refused(tmp_path: Path, content: Any, message: str):
    with pytest.raises(DualFileError) as error:
        read_dual_file(write_file(tmp_path, content))

    assert message in str(error.value)


def test_a_dual_that_is_not_finite_is_refused(tmp_path: Path):
    path = write_file(tmp_path, a_dual_file())
    path.write_text(path.read_text(encoding="utf-8").replace("[1, 2, 3]", "[1, NaN, 3]"))

    with pytest.raises(DualFileError, match="a dual that is not finite"):
        read_dual_file(path)


def test_a_missing_file_is_refused(tmp_path: Path):
    with pytest.raises(DualFileError, match="No such file"):
        read_dual_file(tmp_path / "missing.duals.json")
