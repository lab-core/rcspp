#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The blocks of a complete run, one dataclass each.

A block is built from its table once every source of a run is merged
(:meth:`RunOptions.complete`): :meth:`from_table` checks the table, fills in the defaults
and refuses anything unknown. A field is None only where the run leaves it to the layer
(``column_generation.timeout_s``) or where it does not apply (``cost_factor`` on a
``single-customer`` start). :meth:`to_table` gives the block back as TOML holds it.
"""

from __future__ import annotations

import copy
from dataclasses import dataclass, fields, replace
from typing import Any, ClassVar, Self, cast


class OptionsError(Exception):
    """Options that cannot make a run: unknown names, wrong values, a missing option."""


# MARK: Values


def string(value: Any, where: str) -> str | None:
    if value is not None and not isinstance(value, str):
        raise OptionsError(f"{where}: {value!r} is not a string")

    return value


def boolean(value: Any, where: str) -> bool | None:
    if value is not None and not isinstance(value, bool):
        raise OptionsError(f"{where}: {value!r} is not true or false")

    return value


def integer(value: Any, where: str) -> int | None:
    if value is not None and (not isinstance(value, int) or isinstance(value, bool)):
        raise OptionsError(f"{where}: {value!r} is not a whole number")

    return value


def number(value: Any, where: str) -> float | None:
    if value is None:
        return None

    if not isinstance(value, int | float) or isinstance(value, bool):
        raise OptionsError(f"{where}: {value!r} is not a number")

    return float(value)


def table(value: Any, where: str) -> dict[str, Any]:
    if not isinstance(value, dict):
        raise OptionsError(f"{where}: {value!r} is not a table")

    return copy.deepcopy(cast(dict[str, Any], value))


def kind(given: dict[str, Any], choices: tuple[str, ...], block: str, where: str) -> str:
    """A typed block's ``type``, one of `choices`."""
    value = given.get("type")

    if value not in choices:
        raise OptionsError(f"{where}: {block} needs a type, one of {', '.join(choices)}")

    return value


def only_keys(given: dict[str, Any], keys: tuple[str, ...], block: str, where: str) -> None:
    for name in given:
        if name not in keys:
            raise OptionsError(f"{where}: {name!r} is not a parameter of {block}")


def merge_tables(lower: Any, upper: Any) -> Any:
    """`upper` over `lower`: tables merge key by key unless `upper` names another
    ``type``; anything else replaces."""
    if not isinstance(lower, dict) or not isinstance(upper, dict):
        return copy.deepcopy(upper)

    below, above = cast(dict[str, Any], lower), cast(dict[str, Any], upper)

    if "type" in above and above["type"] != below.get("type"):
        return copy.deepcopy(above)

    merged = copy.deepcopy(below)

    for name, value in above.items():
        merged[name] = merge_tables(below.get(name), value)

    return merged


# MARK: Blocks


@dataclass(frozen=True)
class Block:
    """What every block shares: writing it back as a table."""

    def to_table(self) -> dict[str, Any]:
        """The fields set, as a TOML table."""
        return {
            item.name: copy.deepcopy(getattr(self, item.name))
            for item in fields(self)
            if getattr(self, item.name) is not None
        }


@dataclass(frozen=True)
class Instance(Block):
    """The problem: ``solomon``, a Solomon VRPTW file of the tree's ``instances/``.

    `vehicles` adds the master row "at most that many routes", the pricer's convexity row:
    the bound the column generation's lower bound needs. None: no such row, any number of
    routes. As many vehicles as customers or more leaves the LP value as it is, though not
    always the iterations: the row can be tight at a degenerate LP.
    """

    type: str
    name: str
    vehicles: int | None = None

    TYPES: ClassVar = ("solomon",)

    @classmethod
    def from_table(cls, given: dict[str, Any], where: str) -> Self:
        only_keys(given, ("type", "name", "vehicles"), "instance", where)
        name = string(given.get("name"), where)
        vehicles = integer(given.get("vehicles"), where)

        if name is None:
            raise OptionsError(f"{where}: instance.name is missing")

        if vehicles is not None and vehicles < 1:
            raise OptionsError(f"{where}: instance.vehicles must be 1 or more")

        return cls(kind(given, cls.TYPES, "instance", where), name, vehicles)


#: The solver parameters every master solve sets from the layer's own, by solver (Gurobi's
#: names in lower case: it ignores their case); where a run option sets them instead.
SET_BY_EVERY_SOLVE = {
    "highs": {
        "threads": "column_generation.threads",
        "time_limit": "column_generation.timeout_s",
        "output_flag": None,
        "solve_relaxation": None,
        "mip_rel_gap": "integer.relative_gap",
    },
    "gurobi": {
        "threads": "column_generation.threads",
        "timelimit": "column_generation.timeout_s",
        "outputflag": None,
        "mipgap": "integer.relative_gap",
    },
}


@dataclass(frozen=True)
class Master(Block):
    """The master solver; `parameters` go to the solver as they are, except those every
    solve sets (:data:`SET_BY_EVERY_SOLVE`), which are refused."""

    type: str
    parameters: dict[str, Any]

    TYPES: ClassVar = ("highspy", "gurobipy", "highs", "gurobi")

    @classmethod
    def from_table(cls, given: dict[str, Any], where: str) -> Self:
        only_keys(given, ("type", "parameters"), "master", where)
        master = kind(given, cls.TYPES, "master", where)
        parameters = table(given.get("parameters", {}), where)
        gurobi = master in ("gurobipy", "gurobi")
        set_by_every_solve = SET_BY_EVERY_SOLVE["gurobi" if gurobi else "highs"]

        for name in parameters:
            key = name.lower() if gurobi else name

            if key in set_by_every_solve:
                option = set_by_every_solve[key]
                instead = f": use {option}" if option else ""
                raise OptionsError(
                    f"{where}: master.parameters.{name} is set by every solve, from the layer's "
                    f"own parameters{instead}"
                )

        return cls(master, parameters)


@dataclass(frozen=True)
class Pricing(Block):
    """The pricing, in one of two forms.

    `stages`: the graph pricer's stages, in order;
    each is ``algorithm`` and any field of ``rcspp.graph.AlgorithmParams``. Or a pricing
    schedule: `elements`, its elements' tables by name, and `schedule`, the root's name
    (``rcspp.column_generation.schedule_from_tables``); the package layer only.
    `preprocess`: whether each search reduces the graph first; None for the layer's
    default (on).
    """

    stages: list[dict[str, Any]] | None = None
    preprocess: bool | None = None
    schedule: str | None = None
    elements: dict[str, dict[str, Any]] | None = None

    #: The keys of each form: a table that gives one form's replaces the other's.
    FORMS: ClassVar = (("stages",), ("schedule", "elements"))

    @classmethod
    def from_table(cls, given: dict[str, Any], where: str) -> Self:
        only_keys(given, ("stages", "preprocess", "schedule", "elements"), "pricing", where)
        preprocess = boolean(given.get("preprocess"), where)
        stages = given.get("stages")
        schedule = string(given.get("schedule"), where)
        elements = given.get("elements")

        if stages is not None and (schedule is not None or elements is not None):
            raise OptionsError(f"{where}: give pricing.stages or pricing.schedule, not both")

        if schedule is not None or elements is not None:
            if schedule is None or elements is None:
                raise OptionsError(f"{where}: pricing.schedule and pricing.elements go together")

            elements = cast(dict[str, dict[str, Any]], copy.deepcopy(table(elements, where)))
            check_schedule(schedule, elements, f"{where}: pricing")
            return cls(None, preprocess, schedule, elements)

        if stages is None:
            raise OptionsError(f"{where}: pricing.stages (or pricing.schedule) is missing")

        if not isinstance(stages, list) or not stages:
            raise OptionsError(f"{where}: stages must be a non-empty list of tables")

        items = cast(list[Any], stages)

        for index, stage in enumerate(items):
            if not isinstance(stage, dict):
                raise OptionsError(f"{where}: stages[{index}] is not a table")

            make_algorithm_params(cast(dict[str, Any], stage), f"{where}: stages[{index}]")

        return cls(cast(list[dict[str, Any]], copy.deepcopy(items)), preprocess)

    @classmethod
    def under(cls, lower: Any, upper: dict[str, Any]) -> Any:
        """`lower` without the keys of the form `upper` does not give, when `upper`
        gives the other: what `upper` merges into."""
        if not isinstance(lower, dict):
            return lower

        below = cast(dict[str, Any], lower)

        for form in cls.FORMS:
            if any(key in upper for key in form):
                below = {
                    key: value
                    for key, value in below.items()
                    if not any(key in other for other in cls.FORMS if other != form)
                }

        return below


def check_schedule(schedule: str, elements: dict[str, dict[str, Any]], where: str) -> Any:
    """The pricing schedule the tables give, read by the package, its searches checked
    as stages are.

    Raises:
        OptionsError: For tables the package refuses, or a search no layer can run.
    """
    from rcspp._core.graph import AlgorithmParams, SearchDirection
    from rcspp.column_generation import PricingSearch, schedule_from_tables

    try:
        root = schedule_from_tables(elements, schedule)
    except (TypeError, ValueError) as error:
        raise OptionsError(f"{where}: {error}") from None

    elements_left: list[Any] = [root]

    while elements_left:
        element = elements_left.pop()
        elements_left += element.children

        if not isinstance(element, PricingSearch) or element.algorithm not in ("greedy", "tabu"):
            continue

        # Each would fail at every pricing call, not at the start, as for a stage.
        params = element.params if element.params is not None else AlgorithmParams()

        if (
            element.algorithm == "tabu"
            and params.max_iterations >= AlgorithmParams().max_iterations
        ):
            raise OptionsError(f"{where}: a tabu search needs a finite params.max_iterations")

        direction = element.direction if element.direction is not None else params.direction

        if direction in ("bidirectional", SearchDirection.Bidirectional):
            raise OptionsError(
                f"{where}: a {element.algorithm} search does not search bidirectionally"
            )

    return root


@dataclass(frozen=True)
class Start(Block):
    """The columns before the first master solve.

    ``artificial``: one costly artificial column per row (big-M), from the layer; each costs
    `cost_factor` times the largest arc cost (at least 1). It has no default here: the
    presets' ``artificial`` gives 1e4, the package's own factor. ``single-customer``: one
    route per customer, from the instance; no `cost_factor`.
    """

    type: str
    cost_factor: float | None = None

    TYPES: ClassVar = ("artificial", "single-customer")

    @classmethod
    def from_table(cls, given: dict[str, Any], where: str) -> Self:
        only_keys(given, ("type", "cost_factor"), "start", where)
        start = kind(given, cls.TYPES, "start", where)
        cost_factor = number(given.get("cost_factor"), where)

        if start == "artificial":
            if cost_factor is None:
                raise OptionsError(f"{where}: start.cost_factor is missing")

            return cls(start, cost_factor)

        if cost_factor is not None:
            raise OptionsError(f"{where}: start {start} has no cost_factor")

        return cls(start)


@dataclass(frozen=True)
class Graph(Block):
    """The routes pricing searches.

    `relaxation`: ``none`` (None too: routes may visit a customer again), ``ng``
    (ng-routes: no return to a customer the route still remembers, each customer's
    `ng_size` nearest remembered) or ``elementary`` (no customer twice).
    """

    relaxation: str | None = None
    ng_size: int | None = None

    RELAXATIONS: ClassVar = ("none", "ng", "elementary")

    @classmethod
    def from_table(cls, given: dict[str, Any], where: str) -> Self:
        only_keys(given, ("relaxation", "ng_size"), "graph", where)
        relaxation = string(given.get("relaxation"), where)
        ng_size = integer(given.get("ng_size"), where)

        if relaxation is not None and relaxation not in cls.RELAXATIONS:
            raise OptionsError(
                f"{where}: relaxation {relaxation!r} is not one of {', '.join(cls.RELAXATIONS)}"
            )

        if relaxation == "ng" and ng_size is None:
            raise OptionsError(f"{where}: relaxation ng needs graph.ng_size")

        if relaxation != "ng" and ng_size is not None:
            raise OptionsError(f"{where}: graph.ng_size is for relaxation ng only")

        # A neighbourhood of the customer alone forgets it as soon as the route leaves it.
        if ng_size is not None and ng_size < 2:
            raise OptionsError(
                f"{where}: graph.ng_size must be at least 2 (1 gives the routes of "
                'relaxation = "none")'
            )

        return cls(relaxation, ng_size)


@dataclass(frozen=True)
class ColumnGeneration(Block):
    """The layer's own parameters, None for the layer's default.

    `tolerances` is a table with a ``type``, or a name alone, read as the type. `threads`
    goes to every master solve; 0 lets the solver choose. `absolute_gap`, `relative_gap`,
    `cutoff` and `integer_objective` stop the run early on its lower bound. `log_frequency`
    prints a line every that many iterations into the run's output; 0 prints none.
    `debug_checks` lists the checks of the master solver and the pricers the run makes, kept
    in the order of ``DEBUG_CHECKS`` whatever order the table gives; None (or an empty list)
    makes none.
    """

    max_iterations: int | None = None
    timeout_s: float | None = None
    tolerances: dict[str, Any] | None = None
    threads: int | None = None
    absolute_gap: float | None = None
    relative_gap: float | None = None
    cutoff: float | None = None
    integer_objective: bool | None = None
    log_frequency: int | None = None
    debug_checks: tuple[str, ...] | None = None

    #: The checks ``debug_checks`` may list: the fields of ``DebugChecks`` in each layer.
    DEBUG_CHECKS: ClassVar = (
        "pricer_reduced_costs",
        "dual_signs",
        "master_reduced_costs",
        "objective",
    )

    @classmethod
    def from_table(cls, given: dict[str, Any], where: str) -> Self:
        names = (
            "max_iterations",
            "timeout_s",
            "tolerances",
            "threads",
            "absolute_gap",
            "relative_gap",
            "cutoff",
            "integer_objective",
            "log_frequency",
            "debug_checks",
        )
        only_keys(given, names, "column_generation", where)
        max_iterations = integer(given.get("max_iterations"), where)
        timeout_s = number(given.get("timeout_s"), where)
        threads = integer(given.get("threads"), where)
        absolute_gap = number(given.get("absolute_gap"), where)
        relative_gap = number(given.get("relative_gap"), where)
        cutoff = number(given.get("cutoff"), where)
        integer_objective = boolean(given.get("integer_objective"), where)
        log_frequency = integer(given.get("log_frequency"), where)

        if max_iterations is not None and max_iterations < 0:
            raise OptionsError(f"{where}: column_generation.max_iterations must be 0 or more")

        # Written "not >= 0" so that nan is refused too; inf is no limit.
        if timeout_s is not None and not timeout_s >= 0:
            raise OptionsError(f"{where}: column_generation.timeout_s must be 0 or more")

        if threads is not None and threads < 0:
            raise OptionsError(f"{where}: column_generation.threads must be 0 or more")

        if log_frequency is not None and log_frequency < 0:
            raise OptionsError(f"{where}: column_generation.log_frequency must be 0 or more")

        for name, gap in (("absolute_gap", absolute_gap), ("relative_gap", relative_gap)):
            if gap is not None and not gap >= 0:
                raise OptionsError(f"{where}: column_generation.{name} must be 0 or more")

        # Any cost, inf included (no cutoff); not nan.
        if cutoff is not None and cutoff != cutoff:
            raise OptionsError(f"{where}: column_generation.cutoff must be a number")

        tolerances = given.get("tolerances")

        if isinstance(tolerances, str):
            tolerances = {"type": tolerances}

        if tolerances is not None:
            tolerances = table(tolerances, where)
            check_tolerances(tolerances, where)

        return cls(
            max_iterations,
            timeout_s,
            tolerances,
            threads,
            absolute_gap,
            relative_gap,
            cutoff,
            integer_objective,
            log_frequency,
            cls.read_debug_checks(given.get("debug_checks"), where),
        )

    @classmethod
    def read_debug_checks(cls, listed: Any, where: str) -> tuple[str, ...] | None:
        """The checks a run lists, in the order of ``DEBUG_CHECKS``; None when it lists
        none, so that a run without checks keeps its name."""
        if listed is None:
            return None

        if not isinstance(listed, list):
            raise OptionsError(f"{where}: column_generation.debug_checks is a list of check names")

        for check in cast(list[Any], listed):
            if check not in cls.DEBUG_CHECKS:
                raise OptionsError(
                    f"{where}: column_generation.debug_checks: {check!r} is not one of "
                    f"{', '.join(cls.DEBUG_CHECKS)}"
                )

        checks = tuple(check for check in cls.DEBUG_CHECKS if check in listed)
        return checks or None

    def to_table(self) -> dict[str, Any]:
        table = super().to_table()

        if self.debug_checks is not None:
            table["debug_checks"] = list(self.debug_checks)

        return table

    def debug_check_switches(self) -> dict[str, bool]:
        """The checks listed, as the keyword arguments of a layer's ``DebugChecks``."""
        return {check: True for check in self.debug_checks or ()}


@dataclass(frozen=True)
class Integer(Block):
    """The integer master over the generated columns, solved once column generation is
    over: a feasible solution and an upper bound, not the integer optimum (no branching).

    `solve` and `column_type` are None for the instance type's own (:meth:`for_instance`);
    `relative_gap` None for the layer's; `threads` None for ``column_generation.threads``.
    `timeout_s` is always finite: with many columns the integer solve can take far longer
    than the LP.
    """

    solve: bool | None = None
    timeout_s: float = 60.0
    relative_gap: float | None = None
    column_type: str | None = None
    threads: int | None = None

    COLUMN_TYPES: ClassVar = ("integer", "binary")

    @classmethod
    def from_table(cls, given: dict[str, Any], where: str) -> Self:
        names = ("solve", "timeout_s", "relative_gap", "column_type", "threads")
        only_keys(given, names, "integer", where)
        timeout_s = number(given.get("timeout_s"), where)
        relative_gap = number(given.get("relative_gap"), where)
        column_type = string(given.get("column_type"), where)
        threads = integer(given.get("threads"), where)

        if timeout_s is not None and not 0 < timeout_s < float("inf"):
            raise OptionsError(f"{where}: integer.timeout_s must be a positive, finite number")

        if relative_gap is not None and not relative_gap >= 0:
            raise OptionsError(f"{where}: integer.relative_gap must be 0 or more")

        if column_type is not None and column_type not in cls.COLUMN_TYPES:
            raise OptionsError(
                f"{where}: integer.column_type {column_type!r} is not one of "
                f"{', '.join(cls.COLUMN_TYPES)}"
            )

        if threads is not None and threads < 0:
            raise OptionsError(f"{where}: integer.threads must be 0 or more")

        return cls(
            boolean(given.get("solve"), where),
            cls.timeout_s if timeout_s is None else timeout_s,
            relative_gap,
            column_type,
            threads,
        )

    def for_instance(self, defaults: dict[str, Any]) -> Integer:
        """This block with the instance type's `defaults` (``solve``, ``column_type``)
        where it leaves them out."""
        return replace(
            self,
            solve=defaults["solve"] if self.solve is None else self.solve,
            column_type=defaults["column_type"] if self.column_type is None else self.column_type,
        )


@dataclass(frozen=True)
class Statistics(Block):
    """What a run measures besides its totals: one parameter per collector, and the groups
    ``iterations.jsonl`` records at each iteration (none: no file), kept in the order of
    ``ITERATION_GROUPS`` whatever order the table gives."""

    process: bool = True
    solution: bool = True
    iterations: tuple[str, ...] = ()

    #: The groups ``iterations`` may list (``iterations.GROUPS``).
    ITERATION_GROUPS: ClassVar = ("times", "pricers", "search", "duals", "master_values", "columns")

    @classmethod
    def from_table(cls, given: dict[str, Any], where: str) -> Self:
        only_keys(given, ("process", "solution", "iterations"), "statistics", where)
        process = boolean(given.get("process"), where)
        solution = boolean(given.get("solution"), where)
        listed = given.get("iterations", [])

        if not isinstance(listed, list):
            raise OptionsError(f"{where}: statistics.iterations is a list of group names")

        for group in cast(list[Any], listed):
            if group not in cls.ITERATION_GROUPS:
                raise OptionsError(
                    f"{where}: statistics.iterations: {group!r} is not one of "
                    f"{', '.join(cls.ITERATION_GROUPS)}"
                )

        # The engine's counts are part of each pricer's record.
        if "search" in listed and "pricers" not in listed:
            raise OptionsError(f"{where}: statistics.iterations: search needs pricers")

        return cls(
            True if process is None else process,
            True if solution is None else solution,
            tuple(group for group in cls.ITERATION_GROUPS if group in listed),
        )

    def to_table(self) -> dict[str, Any]:
        table = super().to_table()
        table["iterations"] = list(self.iterations)
        return table


@dataclass(frozen=True)
class Replay(Block):
    """Prices the duals another run recorded instead of running column generation: the
    run's pricer, called once per dual vector of a dual file (``analysis.py duals``), with
    no master.

    `duals` is the dual file's path, absolute or from the current folder. `first` and `last`
    are the source's iterations to start and end at, `every` keeps one in that many from
    `first`; all of them by default.
    """

    duals: str
    first: int | None = None
    last: int | None = None
    every: int | None = None

    #: The blocks a replay ignores: it has no master, no start and no integer solve.
    IGNORED: ClassVar = ("master", "start", "integer")
    #: The ``column_generation`` options a replay uses; it refuses the others, the master's.
    COLUMN_GENERATION: ClassVar = ("tolerances", "timeout_s")
    #: The iteration groups a replay cannot record: they come from a master.
    REFUSED_GROUPS: ClassVar = ("duals", "master_values")

    @classmethod
    def from_table(cls, given: dict[str, Any], where: str) -> Self:
        only_keys(given, ("duals", "first", "last", "every"), "replay", where)
        duals = string(given.get("duals"), where)
        first = integer(given.get("first"), where)
        last = integer(given.get("last"), where)
        every = integer(given.get("every"), where)

        if not duals:
            raise OptionsError(f"{where}: replay.duals, the dual file, is missing")

        for name, value in (("first", first), ("last", last), ("every", every)):
            if value is not None and value < 1:
                raise OptionsError(f"{where}: replay.{name} must be 1 or more")

        if first is not None and last is not None and last < first:
            raise OptionsError(f"{where}: replay.last must not come before replay.first")

        return cls(duals, first, last, every)

    def selects(self, iteration: int) -> bool:
        """Whether the replay prices the source's `iteration`."""
        first = 1 if self.first is None else self.first

        if iteration < first or (self.last is not None and iteration > self.last):
            return False

        return (iteration - first) % (self.every or 1) == 0


#: The block of each option.
BLOCKS: dict[str, Any] = {
    "instance": Instance,
    "master": Master,
    "pricing": Pricing,
    "start": Start,
    "graph": Graph,
    "column_generation": ColumnGeneration,
    "integer": Integer,
    "statistics": Statistics,
    "replay": Replay,
}

#: The options a run may leave out: without them, it does without what they do.
OPTIONAL_BLOCKS = ("replay",)


# MARK: Checks with rcspp

# The graph's real resources, in the order the instance adds them: a bucket key names one.
BUCKET_RESOURCES = ("cost", "time", "load")


def bucket_resource(value: Any, where: str) -> int:
    """The position of the resource a bucket key names."""
    if value not in BUCKET_RESOURCES:
        raise OptionsError(f"{where}: {value!r} is not one of {', '.join(BUCKET_RESOURCES)}")

    return BUCKET_RESOURCES.index(value)


def make_algorithm_params(stage: dict[str, Any], where: str = "stage") -> tuple[str, Any]:
    """The algorithm's name and the ``AlgorithmParams`` of a pricing stage;
    ``direction`` by name, a set as a list. A stage with ``bucket_width``,
    ``bucket_resource`` or ``sort_resource`` keeps its labels in buckets
    (``BucketAlgorithmParams``), the resources by name.

    Raises:
        OptionsError: For an unknown algorithm or field, or a value the field refuses.
    """
    from rcspp._core.graph import AlgorithmParams, SearchDirection
    from rcspp.graph import ALGORITHMS, BucketAlgorithmParams

    algorithm = stage.get("algorithm")

    if algorithm not in ALGORITHMS:
        raise OptionsError(
            f"{where}: algorithm {algorithm!r} is not one of {', '.join(ALGORITHMS)}"
        )

    stage = dict(stage)
    buckets = {
        name: stage.pop(name)
        for name in ("bucket_width", "bucket_resource", "sort_resource")
        if name in stage
    }
    params: Any = AlgorithmParams()

    if buckets:
        # The heuristics keep their own path and never read the label container.
        if algorithm in ("greedy", "tabu"):
            raise OptionsError(f"{where}: a {algorithm} stage keeps no label buckets")

        width = integer(buckets.get("bucket_width", 100), f"{where}: bucket_width")
        assert width is not None

        if width < 1:
            raise OptionsError(f"{where}: bucket_width must be at least 1")

        params = BucketAlgorithmParams(
            width,
            bucket_resource(buckets.get("bucket_resource", "cost"), f"{where}: bucket_resource"),
            bucket_resource(buckets.get("sort_resource", "cost"), f"{where}: sort_resource"),
        )

    settable = {
        name
        for name, member in vars(AlgorithmParams).items()
        if isinstance(member, property) and member.fset is not None
    }

    for name, value in stage.items():
        if name == "algorithm":
            continue

        if name not in settable:
            raise OptionsError(f"{where}: {name!r} is not a field of AlgorithmParams")

        if name == "direction" and isinstance(value, str):
            directions = {
                member.name.lower(): member for member in SearchDirection.__members__.values()
            }

            if value not in directions:
                raise OptionsError(
                    f"{where}: direction {value!r} is not one of {', '.join(directions)}"
                )

            value = directions[value]

        if isinstance(value, list) and isinstance(getattr(params, name), set):
            value = set(cast(list[Any], value))

        try:
            setattr(params, name, value)
        except (TypeError, ValueError) as error:
            raise OptionsError(f"{where}: {name} = {value!r} is refused ({error})") from None

    # Each would fail at every pricing call, not at the start: the engine's tabu search
    # refuses the default iterations, and the heuristics search forward or backward, not
    # bidirectionally.
    if algorithm == "tabu" and params.max_iterations >= AlgorithmParams().max_iterations:
        raise OptionsError(f"{where}: a tabu stage needs a finite max_iterations")

    if algorithm in ("greedy", "tabu") and params.direction == SearchDirection.Bidirectional:
        raise OptionsError(f"{where}: a {algorithm} stage does not search bidirectionally")

    return algorithm, params


def check_tolerances(tolerances: dict[str, Any], where: str) -> None:
    """Raises OptionsError unless the package's registry builds these tolerances."""
    from rcspp.column_generation import registry

    names = registry.tolerance_names()
    name = tolerances.get("type")

    if name not in names:
        raise OptionsError(f"{where}: tolerances {name!r} is not one of {', '.join(names)}")

    parameters = {name: value for name, value in tolerances.items() if name != "type"}

    try:
        registry.make_tolerances(name, **parameters)
    except (TypeError, ValueError) as error:
        raise OptionsError(f"{where}: {error}") from None
