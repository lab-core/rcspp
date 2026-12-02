#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The runners: a run fills its folder, refuses one that holds a run, writes the LP solution,
solves the integer master and checks its routes, and runs the same again from its ``run.toml``
and from its ``command.txt``; every layer gives the same column generation. The
``cpp-bindings`` runner's tests skip when the build has no column generation example; the
``cpp-native`` runner's own tests are in ``test_benchmark_cpp_native.py``."""

import json
import math
import shlex
import subprocess  # nosec B404: the runner's own recorded command
import sys
from pathlib import Path
from typing import Any, cast

import cpp_bindings_runner
import cpp_native_runner
import package_runner
import pytest
from column_generation_benchmark import options, record, run_folder, runner, source_tree
from column_generation_benchmark.instances import SolomonInstance
from column_generation_benchmark.options.blocks import ColumnGeneration

#: The runner of each layer.
RUNNERS = {"package": package_runner, "cpp-bindings": cpp_bindings_runner}

#: What must come out the same when a run runs again on the same layer.
SAME = (
    "status",
    "objective",
    "iterations",
    "columns",
    "artificial_columns",
    "integer_status",
    "integer_objective",
    "solution_check",
)

#: What every layer gives the same: the column generation. The integer master's result can
#: differ, as its solver may take another of several optimal solutions.
SAME_COLUMN_GENERATION = SAME[:5]

#: The integer solve's fields of ``result.json``: null when it is off.
INTEGER_FIELDS = ("integer_status", "integer_objective", "integer_seconds", "gap", "solution_check")


def has_example() -> bool:
    try:
        source_tree.use_example()
    except source_tree.SourceTreeError:
        return False

    return True


def needs_example(layer: str) -> None:
    if layer == "cpp-bindings" and not has_example():
        pytest.skip("the build has no column generation example")


def has_gurobi() -> bool:
    """Whether gurobipy imports and has a licence."""
    try:
        import gurobipy
    except ImportError:
        return False

    try:
        gurobipy.Model().dispose()
    except gurobipy.GurobiError:
        return False

    return True


@pytest.fixture
def gurobi() -> None:
    if not has_gurobi():
        pytest.skip("gurobipy is not installed, or has no licence")


@pytest.fixture(params=list(RUNNERS))
def layer(request: pytest.FixtureRequest, build: Path) -> str:
    """Each layer whose runner the build can run."""
    needs_example(request.param)
    return request.param


def run(layer: str, build: Path, folder: Path, *arguments: str) -> dict[str, Any]:
    """The result of a run of `layer`'s runner into `folder`."""
    main = RUNNERS[layer].main
    assert main(["--build", str(build), "--output", str(folder), *arguments]) == 0
    result = run_folder.read_result(folder)
    assert result is not None
    return result


def has_cpp_native(build: Path, master: str = "highs") -> bool:
    """Whether the build has the cpp-native program, with `master`."""
    try:
        program = source_tree.cpp_native_program(build)
    except source_tree.SourceTreeError:
        return False

    flags = ["--instance", str(source_tree.TREE / "instances" / "C101_5.txt"), "--master", master]
    flags += ["--start", "single-customer", "--check"]
    code, _, _ = cpp_native_runner.execute(program, flags)
    return code == 0


def run_layer(layer: str, build: Path, folder: Path, *arguments: str) -> dict[str, Any]:
    """The result of a run of any layer's runner, ``cpp-native`` included, into
    `folder`."""
    main = cpp_native_runner.main if layer == "cpp-native" else RUNNERS[layer].main
    assert main(["--build", str(build), "--output", str(folder), *arguments]) == 0
    result = run_folder.read_result(folder)
    assert result is not None
    return result


def same(result: dict[str, Any], names: tuple[str, ...] = SAME) -> dict[str, Any]:
    return {name: result[name] for name in names}


def rerun_command(folder: Path) -> dict[str, Any]:
    """The result of the command a folder's ``command.txt`` holds, run again into the
    same folder (with ``--overwrite``, which it needs there)."""
    command = (folder / run_folder.COMMAND_FILE).read_text(encoding="utf-8").strip()
    command += " --overwrite"
    arguments = command if sys.platform == "win32" else shlex.split(command)
    subprocess.run(arguments, check=True, capture_output=True)  # nosec B603
    result = run_folder.read_result(folder)
    assert result is not None
    return result


# MARK: A run


def test_a_run_fills_its_folder(layer: str, build: Path, tmp_path: Path):
    result = run(layer, build, tmp_path, "--instance", "C101_5", "--machine", "test")

    assert run_folder.result_problems(result) == []
    assert result["status"] == "Optimal"
    assert result["iterations"] > 0 and result["columns"] > 0
    assert "process_peak_memory_bytes" in result

    metadata = run_folder.read_json(tmp_path / run_folder.METADATA_FILE)
    assert {"start", "end", "processor_seconds", *record.RECORD_GROUPS} <= set(metadata)
    assert metadata["processor_seconds"] > 0.0
    assert metadata["machine"]["label"] == "test"
    assert "highspy" in metadata["versions"]

    expected = options.expand_run({"instance": "C101_5", "layer": layer})
    assert run_folder.read_run_file(tmp_path) == expected.to_table()
    assert "--instance C101_5" in (tmp_path / run_folder.COMMAND_FILE).read_text()


def test_a_run_goes_to_the_results_folder_by_default(
    layer: str, build: Path, tmp_path: Path, monkeypatch: pytest.MonkeyPatch
):
    monkeypatch.setattr(runner, "RESULTS", tmp_path)

    assert RUNNERS[layer].main(["--build", str(build), "--instance", "C101_5"]) == 0
    assert run_folder.read_result(tmp_path / f"C101_5-{layer}-highspy-exact-artificial")


# HiGHS keeps the thread count of the first solve in a process: the tests' process has solved
# before, a runner's own process has not.
@pytest.mark.filterwarnings("ignore:HighspyMasterSolver. HiGHS keeps the thread count")
@pytest.mark.parametrize(
    "arguments",
    [
        ("--start", "single-customer"),
        ("--stage", "tabu:max_solutions=5,max_iterations=100", "--stage", "simple"),
        ("--column_generation.max_iterations", "3"),
        ("--column_generation.threads", "1"),
        ("--instance.vehicles", "5", "--column_generation.absolute_gap", "1e12"),
        ("--pricing.preprocess", "false"),
        (
            "--column_generation.tolerances",
            "relative",
            "--master.parameters",
            "{ simplex_strategy = 1 }",
        ),
    ],
)
def test_the_run_options_reach_the_layer(
    layer: str, build: Path, tmp_path: Path, arguments: tuple[str]
):
    result = run(layer, build, tmp_path, "--instance", "C101_5", *arguments)

    assert run_folder.result_problems(result) == []

    if "--column_generation.threads" in arguments:
        metadata = run_folder.read_json(tmp_path / run_folder.METADATA_FILE)
        assert metadata["benchmark"]["solver_threads"] == 1

    if "--column_generation.max_iterations" in arguments:
        assert (result["status"], result["iterations"]) == ("IterationLimit", 3)
    elif "--column_generation.absolute_gap" in arguments:
        # Any gap: the first iteration with columns and a bound stops the run.
        assert (result["status"], result["iterations"]) == ("AbsoluteGapLimit", 1)
        assert result["lower_bound"] <= result["objective"]
    else:
        assert result["status"] == "Optimal"
        assert result["lower_bound"] == result["objective"]


def test_a_stop_without_a_fleet_is_warned_of_and_changes_nothing(
    layer: str, build: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
):
    result = run(layer, build, tmp_path, "--instance", "C101_5", "--column_generation.cutoff", "0")

    assert "warning: column_generation.cutoff: without instance.vehicles" in capsys.readouterr().err
    assert result["status"] == "Optimal" and result["lower_bound"] == result["objective"]


def test_a_build_check_builds_without_writing(
    layer: str, build: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
):
    arguments = ["--build", str(build), "--instance", "C101_5", "--check", "build"]

    assert RUNNERS[layer].main(arguments) == 0
    assert capsys.readouterr().out.strip() == f"C101_5-{layer}-highspy-exact-artificial: built"
    assert list(tmp_path.iterdir()) == []


@pytest.mark.parametrize(
    ("arguments", "message"),
    [
        (["--instance", "MISSING"], "MISSING"),
        (["--instance", "C101_5", "--master.parameters", "{ nope = 1 }"], "highspy refuses"),
        (["--instance", "C101_5", "--stage", "simple:nope=1"], "nope"),
    ],
)
def test_wrong_options_stop_before_the_run(
    layer: str,
    build: Path,
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
    arguments: list[str],
    message: str,
):
    folder = tmp_path / "run"

    assert RUNNERS[layer].main(["--build", str(build), "--output", str(folder), *arguments]) == 2
    assert message in capsys.readouterr().err
    assert not folder.exists()


def test_a_run_of_another_layer_is_refused(
    layer: str, build: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
):
    other = next(name for name in RUNNERS if name != layer)
    arguments = ["--build", str(build), "--output", str(tmp_path / "run"), "--instance", "C101_5"]

    assert RUNNERS[layer].main([*arguments, "--layer", other]) == 2
    assert f"runs layer {layer}" in capsys.readouterr().err

    path = tmp_path / "options.toml"
    path.write_text(f'instance = "C101_5"\nlayer = "{other}"\n')

    assert RUNNERS[layer].main([*arguments, "--file", str(path)]) == 2
    assert f"runs layer {layer}" in capsys.readouterr().err


# MARK: Collisions


def test_a_folder_that_holds_a_run_is_refused(
    layer: str, build: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
):
    run_folder.write_json(tmp_path / run_folder.METADATA_FILE, {"exit_code": 1})
    arguments = ["--build", str(build), "--output", str(tmp_path), "--instance", "C101_5"]

    assert RUNNERS[layer].main(arguments) == 2
    assert "--overwrite" in capsys.readouterr().err
    assert [path.name for path in tmp_path.iterdir()] == [run_folder.METADATA_FILE]


def test_overwrite_removes_the_run_files_first(layer: str, build: Path, tmp_path: Path):
    run_folder.write_json(tmp_path / run_folder.METADATA_FILE, {"exit_code": 1})
    (tmp_path / run_folder.LOG_FILE).write_text("the old run's log")
    (tmp_path / "notes.txt").write_text("the user's")
    run(
        layer,
        build,
        tmp_path,
        *("--instance", "C101_5", "--statistics.process", "false", "--overwrite"),
    )

    assert "exit_code" not in run_folder.read_json(tmp_path / run_folder.METADATA_FILE)
    assert "process_peak_memory_bytes" not in (run_folder.read_result(tmp_path) or {})
    assert not (tmp_path / run_folder.LOG_FILE).exists()
    assert (tmp_path / "notes.txt").read_text() == "the user's"


@pytest.mark.parametrize("holds", ["benchmark.toml", "runs"])
def test_overwrite_refuses_a_benchmark_folder(
    layer: str, build: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str], holds: str
):
    # A benchmark folder has a metadata.json too: overwriting it would remove every run.
    run_folder.write_json(tmp_path / run_folder.METADATA_FILE, {"events": []})
    (tmp_path / "runs").mkdir()

    if holds == "benchmark.toml":
        (tmp_path / "runs").rmdir()
        (tmp_path / "benchmark.toml").write_text("")

    arguments = ["--build", str(build), "--output", str(tmp_path), "--instance", "C101_5"]

    assert RUNNERS[layer].main([*arguments, "--overwrite"]) == 2
    assert "is a benchmark folder" in capsys.readouterr().err
    assert (tmp_path / run_folder.METADATA_FILE).exists() and (tmp_path / holds).exists()


def test_an_error_after_the_folder_started_is_not_a_run_that_never_started(
    layer: str,
    build: Path,
    tmp_path: Path,
    monkeypatch: pytest.MonkeyPatch,
    capsys: pytest.CaptureFixture[str],
):
    def broken(loop: Any) -> dict[str, Any]:
        raise run_folder.RunFolderError("the disk is full")

    monkeypatch.setattr(RUNNERS[layer], "solve", broken)
    arguments = ["--build", str(build), "--output", str(tmp_path), "--instance", "C101_5"]

    # 2 says "not started"; this folder holds the run's start.
    assert RUNNERS[layer].main(arguments) == 1
    assert "stopped after its folder was started: the disk is full" in capsys.readouterr().err
    assert (tmp_path / run_folder.RUN_FILE).exists()


def test_a_folder_without_run_files_is_kept(layer: str, build: Path, tmp_path: Path):
    (tmp_path / "log.txt").write_text("a benchmark's log")
    run(layer, build, tmp_path, "--instance", "C101_5")

    assert (tmp_path / "log.txt").read_text() == "a benchmark's log"


# MARK: Solution


@pytest.mark.parametrize("start", ["artificial", "single-customer"])
def test_the_solution_covers_every_customer_once(
    layer: str, build: Path, tmp_path: Path, start: str
):
    result = run(layer, build, tmp_path, "--instance", "C101_10", "--start", start)
    lp = run_folder.read_json(tmp_path / run_folder.SOLUTION_FILE)["lp"]

    assert lp["objective"] == result["objective"]
    assert not lp["solved_again"] and result["lp_solved_again_seconds"] is None
    assert result["solution_columns"] == len(lp["columns"])
    assert lp["artificial_columns"] == []

    # Rows 1..10 are the customers, each covered exactly once; row 0 is free.
    covered = [0.0] * 11

    for column in lp["columns"]:
        assert column["path"][0] == 0 and column["path"][-1] == 11

        for index, coefficient in column["rows"]:
            covered[index] += coefficient * column["value"]

    assert covered[1:] == pytest.approx([1.0] * 10)
    assert sum(c["cost"] * c["value"] for c in lp["columns"]) == pytest.approx(lp["objective"])

    # Strong duality: the duals times the right-hand sides give the objective.
    assert len(lp["duals"]) == 11
    assert sum(lp["duals"][1:]) == pytest.approx(lp["objective"])


def test_every_debug_check_passes_in_every_layer(layer: str, build: Path, tmp_path: Path):
    # Both starts: the artificial columns' entries are checked with the rest.
    every_check = "[" + ", ".join(f'"{check}"' for check in ColumnGeneration.DEBUG_CHECKS) + "]"

    for start in ("artificial", "single-customer"):
        result = run(
            layer,
            build,
            tmp_path / start,
            *("--instance", "C101_10", "--start", start),
            *("--column_generation.debug_checks", every_check),
        )
        assert result["status"] == "Optimal"


def test_the_solution_can_be_left_out(layer: str, build: Path, tmp_path: Path):
    result = run(layer, build, tmp_path, "--instance", "C101_5", "--statistics.solution", "false")

    assert "solution_columns" not in result
    assert not (tmp_path / run_folder.SOLUTION_FILE).exists()


def test_artificial_columns_in_use_are_listed_apart(layer: str, build: Path, tmp_path: Path):
    # Artificial columns cheaper than any route: the LP keeps them.
    result = run(layer, build, tmp_path, "--instance", "C101_10", "--start.cost_factor", "1e-4")
    lp = run_folder.read_json(tmp_path / run_folder.SOLUTION_FILE)["lp"]

    assert result["status"] == "Infeasible"
    assert lp["artificial_columns"]
    assert all(set(column) == {"id", "value"} for column in lp["artificial_columns"])


def test_a_run_stopped_after_pricing_solves_the_lp_again(layer: str, build: Path, tmp_path: Path):
    # Pricing added columns after the last LP: the master solvers dropped its values.
    result = run(
        layer, build, tmp_path, "--instance", "C101_10", "--column_generation.max_iterations", "1"
    )
    lp = run_folder.read_json(tmp_path / run_folder.SOLUTION_FILE)["lp"]

    assert result["status"] == "IterationLimit"
    assert lp["solved_again"] and result["lp_solved_again_seconds"] >= 0
    assert result["solution_columns"] == len(lp["columns"])
    # Over more columns than the loop's last LP: never worse.
    assert lp["objective"] <= result["objective"] + 1e-9
    assert len(lp["duals"]) == 11
    # The loop's LP is no lower bound: no gap.
    assert result["integer_status"] == "Optimal" and result["gap"] is None


def test_a_run_stopped_by_its_time_limit_never_reads_an_unfinished_lp(
    layer: str, build: Path, tmp_path: Path
):
    # The limit can stop an LP solve: its values are not the last finished LP's.
    result = run(
        layer, build, tmp_path, "--instance", "C101_25", "--column_generation.timeout_s", "1e-9"
    )
    solution = run_folder.read_json(tmp_path / run_folder.SOLUTION_FILE)

    assert result["status"] == "TimeLimit"
    assert run_folder.result_problems(result) == []

    if solution["lp"] is None:
        assert solution["lp_missing"]
    else:
        assert solution["lp"]["solved_again"]


def test_an_integer_solve_stopped_by_its_time_limit_ends_cleanly(
    layer: str, build: Path, tmp_path: Path
):
    result = run(layer, build, tmp_path, "--instance", "C101_25", "--integer.timeout_s", "1e-9")

    assert run_folder.result_problems(result) == []
    assert result["integer_status"] in ("TimeLimit", "Optimal")
    assert result["solution_check"] in (None, "passed")


@pytest.mark.filterwarnings("ignore:HighspyMasterSolver. HiGHS keeps the thread count")
def test_integer_threads_apart_from_the_lp_threads_are_refused_on_highs(
    layer: str, build: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
):
    # HiGHS keeps the thread count of a process's first solve: the integer solve would not
    # get its own.
    arguments = ["--build", str(build), "--output", str(tmp_path / "apart"), "--instance", "C101_5"]
    threads = ("--column_generation.threads", "1", "--integer.threads", "2")

    assert RUNNERS[layer].main([*arguments, *threads]) == 2
    assert "HiGHS keeps the thread count" in capsys.readouterr().err

    run(
        layer,
        build,
        tmp_path / "same",
        "--instance",
        "C101_5",
        "--integer.threads",
        "1",
        *threads[:2],
    )
    metadata = run_folder.read_json(tmp_path / "same" / run_folder.METADATA_FILE)

    assert (metadata["benchmark"]["solver_threads"], metadata["benchmark"]["integer_threads"]) == (
        1,
        1,
    )


def test_a_run_without_an_lp_has_no_objective(layer: str, build: Path, tmp_path: Path):
    result = run(
        layer, build, tmp_path, "--instance", "C101_5", "--column_generation.max_iterations", "0"
    )
    solution = run_folder.read_json(tmp_path / run_folder.SOLUTION_FILE)

    assert (result["status"], result["iterations"], result["objective"]) == (
        "IterationLimit",
        0,
        None,
    )
    assert (solution["lp"], solution["lp_missing"]) == (None, "no master LP was solved")
    assert result["lp_solved_again_seconds"] is None

    # The start's artificial columns are all the master has: the integer solve takes them.
    assert solution["integer"]["artificial_columns"]
    assert solution["resolved"] is None
    assert solution["resolved_missing"] == "the integer solution uses artificial columns"
    assert result["solution_check"] is None


# MARK: Integer solve


@pytest.mark.parametrize("column_type", ["binary", "integer"])
def test_the_integer_solve_gives_routes_that_pass_the_check(
    layer: str, build: Path, tmp_path: Path, column_type: str
):
    arguments = ("--instance", "C101_10", "--integer.column_type", column_type)
    result = run(layer, build, tmp_path, *arguments)
    solution = run_folder.read_json(tmp_path / run_folder.SOLUTION_FILE)
    integer, resolved = solution["integer"], solution["resolved"]
    objective = result["integer_objective"]

    assert (result["integer_status"], integer["status"]) == ("Optimal", "Optimal")
    assert integer["objective"] == objective
    assert objective >= result["objective"] - 1e-6
    assert result["gap"] == pytest.approx((objective - result["objective"]) / objective)
    assert result["integer_seconds"] > 0
    assert integer["artificial_columns"] == []
    assert [round(column["value"]) for column in integer["columns"]] == [1] * len(
        resolved["routes"]
    )

    assert result["solution_check"] == "passed" and resolved["errors"] == []
    assert sorted(customer for route in resolved["routes"] for customer in route) == list(
        range(1, 11)
    )
    assert resolved["vehicles"] == len(resolved["routes"])
    assert resolved["distance"] == pytest.approx(objective)


def test_the_integer_solve_can_be_left_out(layer: str, build: Path, tmp_path: Path):
    result = run(layer, build, tmp_path, "--instance", "C101_10", "--integer.solve", "false")
    solution = run_folder.read_json(tmp_path / run_folder.SOLUTION_FILE)

    assert run_folder.result_problems(result) == []
    assert [result[name] for name in INTEGER_FIELDS] == [None] * len(INTEGER_FIELDS)
    assert (solution["integer"], solution["resolved"]) == (None, None)
    assert solution["resolved_missing"] == "no integer solve"


def test_the_check_runs_without_the_solution_file(layer: str, build: Path, tmp_path: Path):
    result = run(layer, build, tmp_path, "--instance", "C101_10", "--statistics.solution", "false")

    assert result["solution_check"] == "passed"
    assert not (tmp_path / run_folder.SOLUTION_FILE).exists()


def test_a_failed_check_is_an_error_status(
    layer: str,
    build: Path,
    tmp_path: Path,
    monkeypatch: pytest.MonkeyPatch,
    capsys: pytest.CaptureFixture[str],
):
    def broken(self: SolomonInstance, solution: dict[str, Any], objective: float) -> list[str]:
        return ["customer 3 is served 2 times"]

    monkeypatch.setattr(SolomonInstance, "check_solution", broken)
    arguments = ["--build", str(build), "--output", str(tmp_path), "--instance", "C101_10"]

    # The folder is written all the same: the run finished, its solution is wrong.
    assert RUNNERS[layer].main(arguments) == 1
    assert "fails the instance's check: customer 3 is served 2 times" in capsys.readouterr().err
    assert (run_folder.read_result(tmp_path) or {})["solution_check"] == "failed"
    resolved = run_folder.read_json(tmp_path / run_folder.SOLUTION_FILE)["resolved"]
    assert resolved["errors"] == ["customer 3 is served 2 times"]


def test_the_relative_gap_needs_a_proven_lp():
    assert runner.relative_gap("Optimal", 90.0, 100.0) == pytest.approx(0.1)
    assert runner.relative_gap("Optimal", 0.0, 0.0) == 0.0
    assert runner.relative_gap("Optimal", -1.0, 0.0) is None
    assert runner.relative_gap("TimeLimit", 90.0, 100.0) is None
    assert runner.relative_gap("Optimal", 90.0, None) is None


def test_an_integer_solve_without_a_solution_resolves_nothing():
    integer: dict[str, Any] = {"status": "TimeLimit", "seconds": 1.0, "objective": None}
    integer.update(columns=[], artificial_columns=[])
    fields, parts = runner.integer_results(
        SolomonInstance.__new__(SolomonInstance), {"status": "Optimal", "objective": 9.0}, integer
    )

    assert (fields["integer_status"], fields["gap"], fields["solution_check"]) == (
        "TimeLimit",
        None,
        None,
    )
    assert (parts["resolved"], parts["resolved_missing"]) == (None, "no integer solution")


class FakeColumn:
    """A column as ``describe_columns`` reads it: artificial, without a pricer."""

    def __init__(self, column_id: int, pricer: Any):
        self.id = column_id
        self.pricer = pricer


def test_a_column_at_a_value_near_zero_is_not_used(layer: str):
    if layer == "package":
        artificial = None
    else:
        from cpp_column_generation import MasterProblem

        artificial = MasterProblem.no_pricer

    columns = [FakeColumn(0, artificial), FakeColumn(1, artificial), FakeColumn(2, artificial)]
    used, found = RUNNERS[layer].describe_columns(columns, [1e-17, -1e-12, 0.5])  # type: ignore

    assert used == [] and found == [{"id": 2, "value": 0.5}]


# MARK: Gurobi


@pytest.mark.usefixtures("gurobi")
@pytest.mark.parametrize("limit", [(), ("--column_generation.max_iterations", "1")])
def test_a_gurobipy_run_fills_its_folder(
    layer: str, build: Path, tmp_path: Path, limit: tuple[str, ...]
):
    result = run(layer, build, tmp_path, "--instance", "C101_10", "--master", "gurobipy", *limit)
    lp = run_folder.read_json(tmp_path / run_folder.SOLUTION_FILE)["lp"]

    assert run_folder.result_problems(result) == []
    assert result["status"] == ("IterationLimit" if limit else "Optimal")
    assert lp["solved_again"] == bool(limit)
    assert (result["integer_status"], result["solution_check"]) == ("Optimal", "passed")
    assert "gurobipy" in run_folder.read_json(tmp_path / run_folder.METADATA_FILE)["versions"]


@pytest.mark.usefixtures("gurobi")
def test_gurobipy_parameters_are_set_alike_on_each_layer(
    layer: str, build: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
):
    # A whole number written as text: both layers' master solvers convert it.
    arguments = ("--instance", "C101_5", "--master", "gurobipy")
    result = run(layer, build, tmp_path, *arguments, "--master.parameters", "{ Method = '0' }")

    assert result["status"] == "Optimal"

    wrong = ["--build", str(build), "--output", str(tmp_path / "wrong"), *arguments]

    assert RUNNERS[layer].main([*wrong, "--master.parameters", "{ Nope = 1 }"]) == 2
    assert "gurobipy refuses Nope = 1" in capsys.readouterr().err


@pytest.mark.usefixtures("gurobi")
def test_a_gurobipy_model_holds_the_master_rows():
    from column_generation_benchmark.instances import InstanceError

    model = runner.gurobipy_model([1.0, -math.inf, 2.0], [1.0, 3.0, math.inf])
    model.update()
    senses = [(row.Sense, row.RHS) for row in model.getConstrs()]

    assert senses == [("=", 1.0), ("<", 3.0), (">", 2.0)]

    with pytest.raises(InstanceError, match="two different finite bounds"):
        runner.gurobipy_model([1.0], [2.0])


# MARK: Runs again


def test_a_run_from_the_command_line_runs_again(layer: str, build: Path, tmp_path: Path):
    first = run(
        layer, build, tmp_path / "first", "--instance", "C101_5", "--start", "single-customer"
    )
    again = run(layer, build, tmp_path / "again", "--file", str(tmp_path / "first" / "run.toml"))

    assert same(again) == same(first)
    assert same(rerun_command(tmp_path / "first")) == same(first)


def test_a_run_from_a_run_file_runs_again(layer: str, build: Path, tmp_path: Path):
    path = tmp_path / "options.toml"
    path.write_text(
        'instance = "C101_5"\n'
        'pricing = { stages = [{ algorithm = "tabu", max_solutions = 5, max_iterations = 100 }, '
        '{ algorithm = "simple" }] }\n'
        '"start.cost_factor" = 1e3\n'
    )
    first = run(
        layer,
        build,
        tmp_path / "first",
        *("--file", str(path), "--master.parameters", "{ simplex_strategy = 1 }"),
    )
    again = run(layer, build, tmp_path / "again", "--file", str(tmp_path / "first" / "run.toml"))

    assert run_folder.read_run_file(tmp_path / "again") == run_folder.read_run_file(
        tmp_path / "first"
    )
    assert same(again) == same(first)
    assert same(rerun_command(tmp_path / "first")) == same(first)


# MARK: The C++ example's masters


@pytest.fixture
def example(build: Path) -> None:
    needs_example("cpp-bindings")


@pytest.mark.usefixtures("example")
@pytest.mark.parametrize("master", ["highs", "highspy"])
def test_each_cpp_master_runs(build: Path, tmp_path: Path, master: str):
    result = run("cpp-bindings", build, tmp_path, "--instance", "C101_5", "--master", master)
    metadata = run_folder.read_json(tmp_path / run_folder.METADATA_FILE)

    assert result["status"] == "Optimal"
    assert run_folder.read_run_file(tmp_path)["master"]["type"] == master
    assert "highs" in metadata["versions"]


@pytest.mark.usefixtures("example")
def test_the_cpp_highs_master_takes_parameters(
    build: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
):
    arguments = ["--instance", "C101_5", "--master", "highs"]
    result = run(
        "cpp-bindings",
        build,
        tmp_path,
        *arguments,
        "--master.parameters",
        "{ simplex_strategy = 1 }",
    )

    assert result["status"] == "Optimal"

    wrong = ["--build", str(build), "--output", str(tmp_path / "wrong"), *arguments]

    assert cpp_bindings_runner.main([*wrong, "--master.parameters", "{ nope = 1 }"]) == 2
    assert "highs refuses nope = 1" in capsys.readouterr().err


# MARK: Drift


@pytest.mark.parametrize("start", ["artificial", "single-customer"])
def test_every_layer_gives_the_same_run(build: Path, tmp_path: Path, start: str):
    """Every runner the build has, over HiGHS, gives the same objective; runs over the
    same HiGHS build also give the same iterations and columns.

    The package solves its LPs with the highspy wheel, the example with the HiGHS built
    with it, even for its ``highspy`` master, which copies the model. Two builds can
    return duals a rounding error apart (1e-13 on a Linux CI runner), and on a degenerate
    LP that is enough for the pricer to keep other tied paths: the same LP value is then
    reached in other iterations.
    """
    runs = [("package", "highspy")]

    if has_example():
        runs += [("cpp-bindings", "highspy"), ("cpp-bindings", "highs")]

    if has_cpp_native(build):
        runs.append(("cpp-native", "highs"))

    results = {
        (layer, master): run_layer(
            layer,
            build,
            tmp_path / f"{layer}-{master}",
            *("--instance", "C101_25", "--master", master, "--start", start),
        )
        for layer, master in runs
    }
    first = results[runs[0]]

    for result in results.values():
        assert result["status"] == "Optimal"
        assert result["objective"] == pytest.approx(first["objective"], rel=1e-9)

    if not has_example():
        return

    # Both of the example's masters solve with its own HiGHS build, and so does its C++ program.
    highspy, highs = results["cpp-bindings", "highspy"], results["cpp-bindings", "highs"]

    assert (highspy["iterations"], highspy["columns"]) == (highs["iterations"], highs["columns"])

    if ("cpp-native", "highs") in results:
        native = results["cpp-native", "highs"]

        assert (native["iterations"], native["columns"]) == (highs["iterations"], highs["columns"])


def test_preprocessing_changes_no_lp(build: Path, tmp_path: Path):
    """Without preprocessing, each layer reaches the LP value it reaches with it."""
    runs = [("package", "highspy")]

    if has_example():
        runs.append(("cpp-bindings", "highs"))

    if has_cpp_native(build):
        runs.append(("cpp-native", "highs"))

    for layer, master in runs:
        objectives = [
            run_layer(
                layer,
                build,
                tmp_path / f"{layer}-{preprocess}",
                *("--instance", "C101_25", "--master", master),
                *("--pricing.preprocess", preprocess),
            )["objective"]
            for preprocess in ("true", "false")
        ]

        assert objectives[1] == pytest.approx(objectives[0], rel=1e-9)


@pytest.mark.parametrize(
    ("instance", "graphs"),
    [
        # Routes that return to a customer give a lower LP than ng-routes.
        ("RC201_12", ["{}", "{ relaxation = 'ng', ng_size = 8 }"]),
        # Elementary routes are ng-routes whose memory holds every customer (C101_10 has ten).
        ("C101_10", ["{ relaxation = 'ng', ng_size = 10 }", "{ relaxation = 'elementary' }"]),
    ],
)
def test_every_layer_gives_the_same_lp_per_relaxation(
    build: Path, tmp_path: Path, instance: str, graphs: list[str]
):
    runs = [("package", "highspy")]

    if has_example():
        runs.append(("cpp-bindings", "highs"))

    if has_cpp_native(build):
        runs.append(("cpp-native", "highs"))

    objectives = {
        (layer, graph): run_layer(
            layer,
            build,
            tmp_path / f"{layer}-{index}",
            *("--instance", instance, "--master", master, "--start", "single-customer"),
            *("--graph", graph, "--integer.solve", "false"),
        )["objective"]
        for layer, master in runs
        for index, graph in enumerate(graphs)
    }
    first, second = (objectives["package", graph] for graph in graphs)

    for (_, graph), objective in objectives.items():
        assert objective == pytest.approx(objectives["package", graph], rel=1e-9)

    if instance == "RC201_12":
        assert first < second - 1.0
    else:
        assert first == pytest.approx(second, rel=1e-9)


@pytest.mark.parametrize(
    ("stage", "graph"),
    [
        ("simple:bucket_width=10", "{}"),
        ("pulling:bucket_width=20,bucket_resource=time,sort_resource=load", "{}"),
        (
            "simple:bucket_resource=load,sort_resource=time",
            "{ relaxation = 'ng', ng_size = 8 }",
        ),
    ],
)
def test_every_layer_gives_the_lp_of_the_list_with_label_buckets(
    build: Path, tmp_path: Path, stage: str, graph: str
):
    """Buckets change how labels are kept, not the LP: each layer's equals the plain
    simple search's."""
    runs = [("package", "highspy")]

    if has_example():
        runs.append(("cpp-bindings", "highs"))

    if has_cpp_native(build):
        runs.append(("cpp-native", "highs"))

    objectives = {
        (layer, searched): run_layer(
            layer,
            build,
            tmp_path / f"{layer}-{index}",
            *("--instance", "C101_25", "--master", master, "--start", "single-customer"),
            *("--graph", graph, "--integer.solve", "false", "--stage", searched),
        )["objective"]
        for layer, master in runs
        for index, searched in enumerate(["simple", stage])
    }

    for objective in objectives.values():
        assert objective == pytest.approx(objectives["package", "simple"], rel=1e-9)


@pytest.mark.usefixtures("gurobi")
@pytest.mark.parametrize("start", ["artificial", "single-customer"])
def test_every_layer_gives_the_same_run_over_gurobi(build: Path, tmp_path: Path, start: str):
    """With one Gurobi library, gurobipy's from Python and the C++ API in the example's
    program give the same objective, iterations and columns."""
    runs = [("package", "gurobipy")]

    if has_example():
        runs.append(("cpp-bindings", "gurobipy"))

    if has_cpp_native(build, "gurobi"):
        runs.append(("cpp-native", "gurobi"))

    results = [
        run_layer(
            layer,
            build,
            tmp_path / f"{layer}-{master}",
            *("--instance", "C101_25", "--master", master, "--start", start),
        )
        for layer, master in runs
    ]

    for result in results:
        assert result["status"] == "Optimal"
        assert same(result, SAME_COLUMN_GENERATION) == same(results[0], SAME_COLUMN_GENERATION)


def test_every_layer_stops_on_the_same_bound(build: Path, tmp_path: Path):
    """With a fleet row, every layer stops at a relative gap of 30 % with a bound below
    the LP optimum; the layers over the example's HiGHS build stop at the same iteration
    with the same bound.

    The gap is wide so that the stop comes well before the last iteration whatever path
    the LP solver takes: 5 % was reached only at the last one on Linux.
    """
    runs = [("package", "highspy")]

    if has_example():
        runs += [("cpp-bindings", "highspy"), ("cpp-bindings", "highs")]

    if has_cpp_native(build):
        runs.append(("cpp-native", "highs"))

    gap = 0.3
    fleet = ("--instance", "C101_25", "--instance.vehicles", "25")
    optimal = run_layer("package", build, tmp_path / "optimal", *fleet)
    results = {
        (layer, master): run_layer(
            layer,
            build,
            tmp_path / f"{layer}-{master}",
            *fleet,
            *("--master", master, "--column_generation.relative_gap", str(gap)),
        )
        for layer, master in runs
    }

    assert optimal["status"] == "Optimal"

    for result in results.values():
        assert result["status"] == "RelativeGapLimit"
        assert result["iterations"] < optimal["iterations"]
        assert result["lower_bound"] <= optimal["objective"] + 1e-6 <= result["objective"] + 2e-6
        assert result["objective"] - result["lower_bound"] <= gap * result["objective"]

    if not has_example():
        return

    highs = results["cpp-bindings", "highs"]

    for result in results.values():
        if result is not results["package", "highspy"]:
            assert result["iterations"] == highs["iterations"]
            assert result["lower_bound"] == pytest.approx(highs["lower_bound"], rel=1e-9)


def test_a_package_run_runs_on_the_cpp_bindings(build: Path, tmp_path: Path):
    """A run file of one layer runs on another with ``--layer``, to the same result."""
    needs_example("cpp-bindings")
    first = run("package", build, tmp_path / "package", "--instance", "C101_10")
    again = run(
        "cpp-bindings",
        build,
        tmp_path / "cpp-bindings",
        *("--file", str(tmp_path / "package" / "run.toml"), "--layer", "cpp-bindings"),
    )

    assert run_folder.read_run_file(tmp_path / "cpp-bindings")["layer"] == "cpp-bindings"
    assert same(again, SAME_COLUMN_GENERATION) == same(first, SAME_COLUMN_GENERATION)


# MARK: Each iteration

#: Every group a run may record.
EVERY_GROUP = '["times", "pricers", "search", "duals", "master_values", "columns"]'


def iteration_lines(folder: Path) -> list[dict[str, Any]]:
    text = (folder / run_folder.ITERATIONS_FILE).read_text(encoding="utf-8")
    return [json.loads(line) for line in text.splitlines()]


def test_each_iteration_is_recorded_with_the_groups_listed(layer: str, build: Path, tmp_path: Path):
    result = run(
        layer, build, tmp_path, "--instance", "C101_5", "--statistics.iterations", EVERY_GROUP
    )
    lines = iteration_lines(tmp_path)

    assert [line["iteration"] for line in lines] == list(range(1, result["iterations"] + 1))
    first = lines[0]
    assert first["relaxation_seconds"] >= 0.0 and first["pricing_seconds"] >= 0.0
    (pricer,) = first["pricers"]
    assert pricer["status"] == "Optimal" and pricer["new_columns"] == first["new_columns"]
    (stage,) = pricer["stages"]
    assert stage["status"] == "Complete" and stage["extended_labels"] > 0
    assert stage["bidirectional"] is None
    # The leaf of the graph pricer's own sequence of stages; the C++ layers have no path yet.
    assert stage["path"] == ("sequence[0].search" if layer == "package" else None)
    assert len(first["duals"]) == 6
    assert all(value > 0.0 for _, value in first["master_values"])
    assert len(first["added_columns"]) == first["new_columns"]
    assert {"id", "cost", "path", "rows"} == set(first["added_columns"][0])
    # Without a fleet row the bound is unknown until the proof, which gives the LP value.
    assert first["lower_bound"] is None
    assert lines[-1]["new_columns"] == 0 and lines[-1]["lower_bound"] == lines[-1]["objective"]


def test_only_the_groups_listed_are_recorded(layer: str, build: Path, tmp_path: Path):
    run(layer, build, tmp_path, "--instance", "C101_5", "--statistics.iterations", '["duals"]')
    keys = set(iteration_lines(tmp_path)[0])

    assert keys == {
        "iteration",
        "objective",
        "lower_bound",
        "new_columns",
        "total_columns",
        "elapsed_seconds",
        "duals",
    }


def test_no_iterations_file_by_default(layer: str, build: Path, tmp_path: Path):
    run(layer, build, tmp_path, "--instance", "C101_5")
    assert not (tmp_path / run_folder.ITERATIONS_FILE).exists()


def test_a_pricing_schedule_runs_on_the_package_as_its_stages_do(build: Path, tmp_path: Path):
    tabu = '{ type = "search", algorithm = "tabu", params = { max_iterations = 20 } }'
    elements = f'{{ main = {{ type = "sequence", children = ["tabu", "exact"] }}, tabu = {tabu}, '
    elements += 'exact = { type = "search", algorithm = "simple" } }'
    common = ["--instance", "C101_5", "--statistics.iterations", '["pricers"]']
    scheduled = run(
        "package",
        build,
        tmp_path / "schedule",
        *common,
        "--pricing",
        f'{{ schedule = "main", elements = {elements} }}',
    )
    staged = run(
        "package",
        build,
        tmp_path / "stages",
        *common,
        *("--stage", "tabu:max_iterations=20", "--stage", "simple"),
    )

    # The same searches in the same order: the same run.
    assert same(scheduled) == same(staged)
    paths = {
        stage["path"]
        for line in iteration_lines(tmp_path / "schedule")
        for stage in line["pricers"][0]["stages"]
    }
    assert paths == {"sequence[0].search", "sequence[1].search"}


def test_the_log_goes_to_the_runs_output(layer: str, build: Path, tmp_path: Path):
    # In a process of its own: the C++ example writes its log through std::cout, which, in
    # this process, may still point where pytest's capture pointed when the library first
    # wrote, and miss this test's capture.
    arguments = [sys.executable, str(RUNNERS[layer].__file__), "--build", str(build)]
    arguments += ["--output", str(tmp_path), "--instance", "C101_5"]
    arguments += ["--column_generation.log_frequency", "1"]
    completed = subprocess.run(  # nosec B603: this interpreter, a runner of this tree
        arguments, check=True, capture_output=True, text=True, encoding="utf-8", errors="replace"
    )
    result = run_folder.read_result(tmp_path)
    assert result is not None
    text = completed.stdout + completed.stderr

    assert "iteration 1 " in text
    assert f"Optimal after {result['iterations']} iterations" in text


def test_every_layer_records_the_same_iterations(build: Path, tmp_path: Path):
    """Without their times, the lines of the layers over one HiGHS build are the same on
    C101_25 with a fleet row; across builds, the last line's LP and bound.

    The package solves with the highspy wheel, the example's layers with the HiGHS built
    with it: two builds can take other iterations to the same LP (see
    test_every_layer_gives_the_same_run).
    """
    layers = ["package"]

    if has_example():
        layers.append("cpp-bindings")

    if has_cpp_native(build):
        layers.append("cpp-native")

    times = {"elapsed_seconds", "relaxation_seconds", "pricing_seconds", "seconds"}

    def without_times(value: Any) -> Any:
        if isinstance(value, dict):
            table = cast(dict[str, Any], value)
            # A stage's path (text), the package's only until the C++ layers have a schedule;
            # a column's path (its nodes) stays.
            return {
                key: without_times(item)
                for key, item in table.items()
                if key not in times and not (key == "path" and not isinstance(item, list))
            }

        if isinstance(value, list):
            return [without_times(item) for item in cast(list[Any], value)]

        return pytest.approx(value, rel=1e-9) if isinstance(value, float) else value

    lines: dict[str, list[dict[str, Any]]] = {}

    for layer in layers:
        master = ("--master", "highs") if layer == "cpp-native" else ()
        run_layer(
            layer,
            build,
            tmp_path / layer,
            *("--instance", "C101_25", "--instance.vehicles", "25", *master),
            *("--statistics.iterations", EVERY_GROUP),
        )
        lines[layer] = iteration_lines(tmp_path / layer)

    # The example's layers solve with one HiGHS build: the same lines.
    for layer in layers[2:]:
        assert without_times(lines[layer]) == without_times(lines["cpp-bindings"]), layer

    for layer in layers[1:]:
        for name in ("objective", "lower_bound"):
            last = lines["package"][-1][name]
            assert lines[layer][-1][name] == pytest.approx(last, rel=1e-9), (layer, name)
