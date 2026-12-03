#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""Replays: a run's pricer on the duals another run recorded, on every layer.

A replay of a run's own duals with its own stages finds the run's columns at every
iteration, on each layer; the committed dual file replays alike on every layer; a replay
records its own result, runs again from its ``run.toml``, prices the iterations it keeps,
prices with the loop's threshold, and refuses a dual file that is not its instance's. The
``cpp-bindings`` and ``cpp-native`` layers skip when the build has not the example or the
program.
"""

import dataclasses
import hashlib
import json
import tempfile
from collections.abc import Callable
from pathlib import Path
from typing import Any

import analysis
import cpp_native_runner
import pytest
from column_generation_benchmark import replay, run_folder, source_tree
from column_generation_benchmark.dual_file import SUFFIX, DualFile, read_dual_file
from column_generation_benchmark.options import OptionsError
from test_benchmark_runners import RUNNERS, has_cpp_native, has_example, run_layer

#: A dual file of C101_25 (26 rows, no fleet): the package's exact run over highspy from
#: the artificial start, 16 iterations, the last one proved.
DUAL_FILE = (
    Path(__file__).resolve().parent / "data" / "C101_25-package-highspy-exact-artificial.duals.json"
)

#: Every layer, each with its master over HiGHS for the source runs.
MASTERS = {"package": "highspy", "cpp-bindings": "highs", "cpp-native": "highs"}

#: The iteration groups a replay can record.
GROUPS = '["times", "pricers", "search", "columns"]'


@pytest.fixture(params=list(MASTERS))
def layer(request: pytest.FixtureRequest, build: Path) -> str:
    """Each layer the build can run."""
    if request.param == "cpp-bindings" and not has_example():
        pytest.skip("the build has no column generation example")

    if request.param == "cpp-native" and not has_cpp_native(build):
        pytest.skip("the build has no cpp-native program")

    return request.param


def main_of(layer: str) -> Callable[[list[str]], int]:
    return cpp_native_runner.main if layer == "cpp-native" else RUNNERS[layer].main


def replay_run(layer: str, build: Path, folder: Path, *arguments: str) -> dict[str, Any]:
    """The result of a replay of the committed dual file on C101_25, unless `arguments`
    name another file."""
    flags = ["--instance", "C101_25", "--replay.duals", str(DUAL_FILE), *arguments]
    return run_layer(layer, build, folder, *flags)


def lines(folder: Path) -> list[dict[str, Any]]:
    text = (folder / run_folder.ITERATIONS_FILE).read_text(encoding="utf-8")
    return [json.loads(line) for line in text.splitlines()]


def paths(line: dict[str, Any]) -> list[tuple[int, ...]]:
    """The paths of an iteration's columns, sorted: pricers may return ties in any
    order."""
    return sorted(tuple(column["path"]) for column in line["added_columns"])


def dual_file_of(folder: Path, output: Path) -> Path:
    """The dual file ``analysis.py duals`` writes from the run in `folder`."""
    assert analysis.main(["duals", str(folder), "--output-folder", str(output)]) == 0
    (found,) = output.glob(f"*{SUFFIX}")
    return found


def changed_dual_file(tmp_path: Path, change: Callable[[dict[str, Any]], None]) -> Path:
    """A copy of the committed dual file, changed by `change`."""
    content = json.loads(DUAL_FILE.read_text(encoding="utf-8"))
    change(content)
    path = tmp_path / f"changed{SUFFIX}"
    path.write_text(json.dumps(content), encoding="utf-8")
    return path


# MARK: Faithful


@pytest.mark.parametrize(
    "options",
    [(), ("--instance.vehicles", "25", "--graph", '{ relaxation = "ng", ng_size = 8 }')],
    ids=["plain", "fleet-ng"],
)
def test_a_replay_of_a_runs_duals_finds_its_columns(
    layer: str, build: Path, tmp_path: Path, options: tuple[str, ...]
):
    """The run's own duals, stages and graph on its own layer: the same columns at every
    iteration, the same bound, the run's columns in all."""
    source = tmp_path / "source"
    common = ("--instance", "C101_25", *options)
    recorded = run_layer(
        layer,
        build,
        source,
        *common,
        *("--master", MASTERS[layer], "--statistics.iterations", '["duals", "columns"]'),
    )
    duals = dual_file_of(source, tmp_path / "duals")
    replayed = run_layer(
        layer,
        build,
        tmp_path / "replay",
        *common,
        *("--replay.duals", str(duals), "--statistics.iterations", '["columns"]'),
    )
    expected, found = lines(source), lines(tmp_path / "replay")

    assert [line["iteration"] for line in found] == [line["iteration"] for line in expected]

    for before, after in zip(expected, found, strict=True):
        assert paths(after) == paths(before), f"iteration {before['iteration']}"
        assert after["objective"] == before["objective"]

        if before["lower_bound"] is None:
            assert after["lower_bound"] is None
        else:
            assert after["lower_bound"] == pytest.approx(before["lower_bound"], rel=1e-9)

    assert recorded["status"] == "Optimal"
    assert (replayed["status"], replayed["proven"]) == ("Replayed", True)
    assert replayed["columns"] == recorded["columns"]
    assert replayed["iterations"] == recorded["iterations"]


def test_every_layer_replays_the_committed_file_alike(build: Path, tmp_path: Path):
    """The same columns, bounds and keys on every layer the build has, each iteration
    finding columns where the source did, and none where it proved."""
    layers = ["package"]

    if has_example():
        layers.append("cpp-bindings")

    if has_cpp_native(build):
        layers.append("cpp-native")

    found: dict[str, list[dict[str, Any]]] = {}

    for layer in layers:
        replay_run(layer, build, tmp_path / layer, "--statistics.iterations", GROUPS)
        found[layer] = lines(tmp_path / layer)

    source = read_dual_file(DUAL_FILE).iterations
    first = found["package"]

    for line, iteration in zip(first, source, strict=True):
        assert line["iteration"] == iteration.iteration
        assert (line["new_columns"] > 0) == (iteration.new_columns > 0)
        assert iteration.proved == (line["new_columns"] == 0)

    for layer, other in found.items():
        for line, mine in zip(first, other, strict=True):
            assert mine.keys() == line.keys(), layer
            assert mine["pricers"][0].keys() == line["pricers"][0].keys(), layer
            assert paths(mine) == paths(line), (layer, line["iteration"])
            assert mine["lower_bound"] == line["lower_bound"], (layer, line["iteration"])


# MARK: What a replay records


def test_a_replay_records_its_own_result(layer: str, build: Path, tmp_path: Path):
    folder = tmp_path / "replay"
    result = replay_run(layer, build, folder, "--statistics.iterations", GROUPS)
    source = read_dual_file(DUAL_FILE).iterations
    digest = hashlib.sha256(DUAL_FILE.read_bytes()).hexdigest()[:12]

    assert result["status"] == run_folder.REPLAYED
    # Only the last call finds no column: it alone proves there is none.
    assert (result["proven"], result["iterations"], result["proved_iterations"]) == (True, 16, 1)
    assert result["columns"] == sum(iteration.new_columns for iteration in source)
    assert result["objective"] == source[-1].objective
    assert (result["duals_file"], result["duals_digest"]) == (DUAL_FILE.name, digest)
    assert result["pricing_seconds"] <= result["solve_seconds"]

    for name in ("artificial_columns", "master_seconds", "lp_solved_again_seconds"):
        assert result[name] is None, name

    for name in ("integer_status", "integer_objective", "integer_seconds", "gap"):
        assert result[name] is None, name

    assert not (folder / run_folder.SOLUTION_FILE).exists()
    run_file = (folder / run_folder.RUN_FILE).read_text(encoding="utf-8")

    for block in ("[master]", "[start]", "[integer]"):
        assert block not in run_file

    for line in lines(folder):
        assert (line["total_columns"], line["relaxation_seconds"]) == (None, None)
        assert all(column["id"] is None for column in line["added_columns"])
        (pricer,) = line["pricers"]
        assert pricer["new_columns"] == line["new_columns"]
        assert all("extended_labels" in stage for stage in pricer["stages"])


def test_a_replay_runs_again_from_its_run_file(layer: str, build: Path, tmp_path: Path):
    first = tmp_path / "first"
    replay_run(layer, build, first, "--statistics.iterations", '["columns"]')
    again = tmp_path / "again"
    run_layer(layer, build, again, "--file", str(first / run_folder.RUN_FILE))

    assert [paths(line) for line in lines(again)] == [paths(line) for line in lines(first)]


def test_a_replay_prices_the_iterations_it_keeps(layer: str, build: Path, tmp_path: Path):
    folder = tmp_path / "replay"
    keep = ("--replay.first", "3", "--replay.last", "12", "--replay.every", "4")
    result = replay_run(layer, build, folder, *keep, "--statistics.iterations", '["times"]')
    source = {iteration.iteration: iteration for iteration in read_dual_file(DUAL_FILE).iterations}

    assert [line["iteration"] for line in lines(folder)] == [3, 7, 11]
    assert result["iterations"] == 3
    assert result["objective"] == source[11].objective
    # The last call kept found columns: it proved nothing.
    assert result["proven"] is False


def test_a_replay_prices_below_the_tolerance(layer: str, build: Path, tmp_path: Path):
    """A larger reduced-cost tolerance than the source master's keeps only the columns
    below it."""
    groups = ("--statistics.iterations", '["pricers"]')
    default = replay_run(layer, build, tmp_path / "default", *groups)
    tolerance = '{ type = "absolute", reduced_cost = 1.0 }'
    loose = replay_run(
        layer, build, tmp_path / "loose", *groups, "--column_generation.tolerances", tolerance
    )

    assert 0 < loose["columns"] < default["columns"]

    for line in lines(tmp_path / "loose"):
        best = line["pricers"][0]["min_reduced_cost"]
        assert best is None or best < -1.0


# MARK: Refusals


def other_vehicles(content: dict[str, Any]) -> None:
    """The file as if its source had 5 vehicles: one more row, a convexity row."""
    content["instance"]["vehicles"] = 5
    content["rows"] += 1
    content["convexity_rows"] = [content["rows"] - 1]

    for iteration in content["iterations"]:
        iteration["duals"].append(0.0)


def other_format(content: dict[str, Any]) -> None:
    content["format"] = 2


def no_iterations(content: dict[str, Any]) -> None:
    del content["iterations"]


@pytest.mark.parametrize(
    ("arguments", "change", "message"),
    [
        (("--instance", "C102_25"), None, "has digest"),
        (("--instance.vehicles", "25"), None, "the run's master has 27"),
        (("--instance.vehicles", "25"), other_vehicles, "has vehicles 5, the run's 25"),
        (("--replay.first", "17"), None, "keep none of the file's iterations"),
        ((), other_format, "format 2"),
        ((), no_iterations, "not a dual file"),
    ],
)
def test_a_replay_refuses_a_dual_file_that_is_not_its_instances(
    layer: str,
    build: Path,
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
    arguments: tuple[str, ...],
    change: Callable[[dict[str, Any]], None] | None,
    message: str,
):
    """Before its folder is started: the runner exits with 2, the folder stays empty."""
    duals = DUAL_FILE if change is None else changed_dual_file(tmp_path, change)
    folder = tmp_path / "replay"
    flags = ["--build", str(build), "--output", str(folder), "--instance", "C101_25"]
    flags += ["--replay.duals", str(duals), *arguments]

    assert main_of(layer)(flags) == 2
    assert message in capsys.readouterr().err
    assert not folder.exists()


def test_a_missing_dual_file_is_refused(
    layer: str, build: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
):
    missing = tmp_path / f"missing{SUFFIX}"
    flags = ["--build", str(build), "--output", str(tmp_path / "replay"), "--instance", "C101_25"]

    assert main_of(layer)([*flags, "--replay.duals", str(missing)]) == 2
    assert missing.name in capsys.readouterr().err


# MARK: The threshold


def with_master(master: dict[str, Any]) -> DualFile:
    """The committed dual file as if its source ran over `master`."""
    dual_file = read_dual_file(DUAL_FILE)
    options = {**dual_file.source["options"], "master": master}
    return dataclasses.replace(dual_file, source={**dual_file.source, "options": options})


@pytest.mark.parametrize(
    ("master", "tolerance"),
    [
        ({"type": "highspy"}, 1e-7),
        ({"type": "highs", "parameters": {}}, 1e-7),
        ({"type": "highspy", "parameters": {"dual_feasibility_tolerance": 1e-5}}, 1e-5),
        ({"type": "gurobipy", "parameters": {"OptimalityTol": 1e-4}}, 1e-4),
        ({"type": "gurobi", "parameters": {"optimalitytol": 1e-3}}, 1e-3),
    ],
)
def test_the_source_masters_dual_tolerance_comes_from_its_parameters_or_default(
    master: dict[str, Any], tolerance: float
):
    assert replay.source_dual_tolerance(with_master(master)) == tolerance


def test_the_threshold_tolerance_is_never_below_the_source_masters():
    dual_file = with_master({"type": "highspy"})

    assert replay.reduced_cost_tolerance(1e-9, dual_file) == 1e-7
    assert replay.reduced_cost_tolerance(1e-3, dual_file) == 1e-3


def test_a_source_master_the_benchmark_does_not_know_is_refused():
    with pytest.raises(OptionsError, match="no master the benchmark knows"):
        replay.source_dual_tolerance(with_master({"type": "soplex"}))


# MARK: The cpp-native program


@pytest.fixture
def program(build: Path) -> Path:
    if not has_cpp_native(build):
        pytest.skip("the build has no cpp-native program")

    return source_tree.cpp_native_program(build)


def program_flags(duals: Path) -> list[str]:
    instance = source_tree.TREE / "instances" / "C101_25.txt"
    return ["--instance", str(instance), "--replay", str(duals), "--check"]


def plain_duals(tmp_path: Path, rows: int = 26) -> Path:
    """A replay file of the program: one iteration, its LP value and `rows` duals."""
    path = tmp_path / "duals.txt"
    path.write_text("1 100.0 " + " ".join(["0"] * rows) + "\n", encoding="utf-8")
    return path


@pytest.mark.parametrize(
    "flags",
    [
        ["--master", "highs"],
        ["--start", "artificial"],
        ["--integer"],
        ["--solution"],
        ["--threads", "1"],
        ["--max-iterations", "3"],
        ["--debug-checks", "dual_signs"],
        ["--iterations", "duals"],
        ["--iterations", "master_values"],
    ],
)
def test_the_program_refuses_a_masters_flags_in_a_replay(
    program: Path, tmp_path: Path, flags: list[str]
):
    code, found, errors = cpp_native_runner.execute(
        program, [*program_flags(plain_duals(tmp_path)), *flags]
    )

    assert (code, found) == (2, None)
    assert "a replay has no master" in errors


def test_the_program_checks_the_replays_rows(program: Path, tmp_path: Path):
    code, _, errors = cpp_native_runner.execute(
        program, program_flags(plain_duals(tmp_path, rows=25))
    )

    assert code == 2
    assert "25 duals, but the master has 26 rows" in errors
    assert cpp_native_runner.execute(program, program_flags(plain_duals(tmp_path)))[0] == 0


def test_the_program_takes_the_replays_own_flags_only_with_a_replay(program: Path):
    instance = source_tree.TREE / "instances" / "C101_25.txt"
    flags = ["--instance", str(instance), "--master", "highs", "--check"]
    code, _, errors = cpp_native_runner.execute(program, [*flags, "--replay-cost-scale", "2"])

    assert code == 2
    assert "come with --replay" in errors


def test_the_runner_removes_the_programs_duals(build: Path, tmp_path: Path):
    if not has_cpp_native(build):
        pytest.skip("the build has no cpp-native program")

    def leftovers() -> set[Path]:
        return set(Path(tempfile.gettempdir()).glob("rcspp-replay-*"))

    before = leftovers()
    replay_run("cpp-native", build, tmp_path / "replay")
    flags = ["--build", str(build), "--output", str(tmp_path / "checked"), "--check", "build"]
    flags += ["--instance", "C101_25", "--replay.duals", str(DUAL_FILE)]

    assert cpp_native_runner.main(flags) == 0
    assert leftovers() == before
