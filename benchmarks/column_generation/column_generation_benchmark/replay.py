#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""A replay: a run's pricer called once per dual vector another run recorded, instead of
column generation (the run's ``[replay]`` block).

It answers what a pricing setup does on given duals: the same duals for every setup and
every layer, with no master and no tie-breaking between runs. A call gets the request the
loop would have sent: the threshold the convexity dual minus the reduced-cost tolerance, the
run's ``timeout_s``. The columns found are counted, then dropped.

The package's and the C++ example's bindings' runners build their pricer, then call
:func:`read_source` and :func:`replay`; :func:`reduced_cost_tolerance` gives the tolerance
from the layer's own. The cpp-native layer's program makes the same calls in C++, from the
iterations its runner gives it; :func:`replay_result` shapes both results.
"""

from __future__ import annotations

import hashlib
import math
import time
from collections.abc import Callable, Mapping
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np
import numpy.typing as npt

from .dual_file import DualFile, DualFileError, DualIteration, read_dual_file
from .instances import Instance
from .iterations import (
    IterationFile,
    ReplayCall,
    best_column_reduced_cost,
    column_count,
    replay_record,
)
from .options import OptionsError, Run
from .run_folder import REPLAYED

#: The masters over HiGHS, and over Gurobi, whatever the layer.
HIGHS = ("highspy", "highs")
GUROBI = ("gurobipy", "gurobi")

#: A pricing call: the duals, the threshold, the time limit, whether to give the stages'
#: details; the layer's ``PricingResult``.
Price = Callable[[npt.NDArray[np.float64], float, float, bool], Any]


@dataclass(frozen=True)
class ReplaySource:
    """The dual file a replay prices, and the iterations its ``[replay]`` block
    keeps."""

    path: Path
    dual_file: DualFile
    #: The first 12 hexadecimal digits of the file's SHA-256.
    digest: str
    iterations: tuple[DualIteration, ...]


def read_source(run: Run, instance: Instance) -> ReplaySource:
    """The dual file of a replay, checked against the run's instance, and the iterations
    the run prices.

    Raises:
        DualFileError: When the file cannot be read, or its instance or rows are not the
            run's.
        OptionsError: When the run keeps none of its iterations.
    """
    assert run.replay is not None
    path = Path(run.replay.duals)
    dual_file = read_dual_file(path)
    source = dual_file.instance
    digest = instance.digest()

    if source["digest"] != digest:
        raise DualFileError(
            f"{path}: its instance {source['name']} has digest {source['digest']}; the run's "
            f"instance {run.instance.name} has {digest}"
        )

    # The benchmark adds the convexity row only with a fleet size.
    vehicles = run.instance.vehicles
    rows = len(instance.row_bounds()[0]) + (0 if vehicles is None else 1)

    if dual_file.rows != rows:
        raise DualFileError(
            f"{path}: duals for {dual_file.rows} master rows; the run's master has {rows} "
            "(instance.vehicles adds one)"
        )

    # The paths the convexity row allows make the lower bound.
    if source.get("vehicles") != vehicles:
        raise DualFileError(
            f"{path}: its instance has vehicles {source.get('vehicles')}, the run's {vehicles}"
        )

    replay = run.replay
    iterations = tuple(item for item in dual_file.iterations if replay.selects(item.iteration))

    if not iterations:
        numbers = [item.iteration for item in dual_file.iterations]
        raise OptionsError(
            f"replay: first, last and every keep none of the file's iterations "
            f"({numbers[0]} to {numbers[-1]})"
        )

    file_digest = hashlib.sha256(path.read_bytes()).hexdigest()[:12]
    return ReplaySource(path, dual_file, file_digest, iterations)


def source_dual_tolerance(dual_file: DualFile) -> float:
    """The dual tolerance of the source's master solver: the loop's threshold is never
    tighter than it, or a column the LP solver leaves out would come back forever.

    The source's master parameters set it, else the solver's default.

    Raises:
        OptionsError: For a source over Gurobi that does not set it, when gurobipy cannot
            give its default.
    """
    options: Mapping[str, Any] = dual_file.source.get("options") or {}
    master: Mapping[str, Any] = options.get("master") or {}
    kind = master.get("type")
    parameters: Mapping[str, Any] = master.get("parameters") or {}

    if kind in HIGHS:
        if "dual_feasibility_tolerance" in parameters:
            return float(parameters["dual_feasibility_tolerance"])

        import highspy

        return float(highspy.Highs().getOptionValue("dual_feasibility_tolerance")[1])

    if kind in GUROBI:
        # Gurobi ignores the case of its parameters' names.
        for name, value in parameters.items():
            if name.lower() == "optimalitytol":
                return float(value)

        needs = (
            "replay: the dual file's source ran over Gurobi; its dual tolerance, Gurobi's "
            "default OptimalityTol, needs gurobipy and a licence"
        )

        try:
            import gurobipy
        except ImportError:
            raise OptionsError(f"{needs}: gurobipy is not installed") from None

        try:
            with gurobipy.Env(params={"OutputFlag": 0}) as environment:
                with gurobipy.Model(env=environment) as model:
                    tolerance: float = model.Params.OptimalityTol
                    return tolerance
        except gurobipy.GurobiError as error:
            raise OptionsError(f"{needs} ({error})") from None

    raise OptionsError(f"replay: the dual file's source has no master the benchmark knows: {kind}")


def cost_scale(instance: Instance, dual_file: DualFile, pricer_scale: float) -> float:
    """The cost scale of the source's tolerances, as the loop computes it: at least 1,
    the pricer's, and the costs of the source's starting columns (artificial ones
    apart)."""
    options: Mapping[str, Any] = dual_file.source.get("options") or {}
    start_block: Mapping[str, Any] = options.get("start") or {}
    start: str | None = start_block.get("type")
    scale = max(1.0, pricer_scale)

    if start is not None and start != "artificial":
        for solution in instance.starting_columns(start):
            scale = max(scale, abs(solution.column.cost))

    return scale


def reduced_cost_tolerance(run_tolerance: float, dual_file: DualFile) -> float:
    """The loop's reduced-cost tolerance: the run's tolerances' (`run_tolerance`, at the
    source's :func:`cost_scale`), never below the source's master's
    (:func:`source_dual_tolerance`)."""
    return max(run_tolerance, source_dual_tolerance(dual_file))


def proved(priced: Any) -> bool:
    """Whether a pricing call's answer is exact, as the loop decides it: an exact stage
    that finished, or nothing to price.

    Without a column, it proves that no improving column exists.
    """
    status = priced.status.name

    if status == "NotApplicable":
        return True

    return bool(priced.exact_stage) and status in ("Optimal", "Infeasible")


def call_bound(objective: float, priced: Any, convexity_dual: float, paths_allowed: float) -> float:
    """The Lagrangian bound of a call, as the loop builds it: the source's LP value,
    plus the paths the convexity row allows times the call's best reduced cost when it
    is negative; ``-inf`` when unknown."""
    best_column = best_column_reduced_cost(priced)

    if proved(priced) and best_column is None:
        return objective

    best = priced.min_reduced_cost_bound

    if best_column is not None and best > -math.inf:
        best = min(best, best_column)

    best -= convexity_dual

    if best < 0.0 and paths_allowed > 0.0:
        return objective + paths_allowed * best

    return objective


def replay(
    run: Run,
    source: ReplaySource,
    price: Price,
    tolerance: float,
    iterations: IterationFile,
) -> dict[str, Any]:
    """Prices each iteration of `source`, writing its line to `iterations`; the replay's
    fields of ``result.json``.

    Each call has the run's whole ``timeout_s``: a call does not depend on which others the
    run makes. Its threshold is the convexity dual minus `tolerance`
    (:func:`reduced_cost_tolerance`).
    """
    convexity_rows = source.dual_file.convexity_rows
    convexity = convexity_rows[0] if convexity_rows else None
    vehicles = run.instance.vehicles
    paths_allowed = math.inf if vehicles is None else float(vehicles)
    timeout_s = run.column_generation.timeout_s
    timeout_s = math.inf if timeout_s is None else timeout_s
    groups = iterations.groups
    details = "pricers" in groups
    started = time.perf_counter()
    pricing_seconds = 0.0
    lower_bound = -math.inf
    columns = proved_calls = 0
    last_proved = False

    for item in source.iterations:
        duals = np.array(item.duals, dtype=np.float64)
        convexity_dual = 0.0 if convexity is None else item.duals[convexity]
        call_started = time.perf_counter()
        priced = price(duals, convexity_dual - tolerance, timeout_s, details)
        seconds = time.perf_counter() - call_started
        bound = call_bound(item.objective, priced, convexity_dual, paths_allowed)
        # As the loop converges: a call that proved its answer, and found no column.
        last_proved = proved(priced) and column_count(priced) == 0
        call = ReplayCall(
            iteration=item.iteration,
            objective=item.objective,
            lower_bound=bound,
            seconds=seconds,
            elapsed_seconds=time.perf_counter() - started,
        )
        iterations.write_line(replay_record(call, priced, convexity_dual, groups))
        pricing_seconds += seconds
        lower_bound = max(lower_bound, bound)
        columns += column_count(priced)
        proved_calls += last_proved

    solve_seconds = time.perf_counter() - started
    return replay_result(
        source,
        proven=last_proved,
        lower_bound=None if math.isinf(lower_bound) else lower_bound,
        proved_iterations=proved_calls,
        columns=columns,
        pricing_seconds=pricing_seconds,
        solve_seconds=solve_seconds,
    )


def replay_result(
    source: ReplaySource,
    *,
    proven: bool,
    lower_bound: float | None,
    proved_iterations: int,
    columns: int,
    pricing_seconds: float,
    solve_seconds: float,
) -> dict[str, Any]:
    """A replay's fields of ``result.json``, from what its calls gave: ``objective`` is
    the source's LP value at the last call, the master's fields are null."""
    return {
        "status": REPLAYED,
        "proven": proven,
        "objective": source.iterations[-1].objective,
        "lower_bound": lower_bound,
        "iterations": len(source.iterations),
        "proved_iterations": proved_iterations,
        "columns": columns,
        "artificial_columns": None,
        "master_seconds": None,
        "pricing_seconds": pricing_seconds,
        "other_seconds": solve_seconds - pricing_seconds,
        "search_seconds": None,
        "column_add_seconds": None,
        "overhead_seconds": None,
        "solve_seconds": solve_seconds,
        "lp_solved_again_seconds": None,
        "duals_file": source.path.name,
        "duals_digest": source.digest,
    }
