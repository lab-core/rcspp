#  Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
#  and contributors.
#  SPDX-License-Identifier: MIT
"""The registry that C++ extensions add their resource types to
(rcspp.graph._register_extension).

A fake module stands for an extension: it reuses rcspp's own real + int classes under the names
an extension would give them.
"""

import types

import pytest

import rcspp._core as _ext
from rcspp import _resource_types, graph, resource
from rcspp.graph import ResourceGraph
from rcspp.resource import (
    AdditionExtensionFunction,
    MinMaxFeasibilityFunction,
    TrivialCostFunction,
    TrivialFeasibilityFunction,
    ValueCostFunction,
    ValueDominanceFunction,
)


class _FakeIntGraph(_ext.graph._real_int_resource_graph):
    """The real + int graph, with the method name an extension's real + fake_int graph
    has."""

    def add_fake_int_resource(self, *functions):
        return self.add_int_resource(*functions)


@pytest.fixture
def fake_extension():
    """A module with a fake_int type, restored to the built-in registry afterwards."""
    module = types.ModuleType("fake_extension")
    module._real_fake_int_resource_graph = _FakeIntGraph
    for name in ("AdditionExtensionFunction", "MinMaxFeasibilityFunction", "TrivialCostFunction"):
        setattr(module, f"{name}_fake_int", getattr(_ext.resource, f"{name}_int"))

    module.ValueDominanceFunction_fake_int = _ext.resource.ValueDominanceFunction_int

    saved = (
        list(_resource_types.ALL),
        dict(_resource_types._ORDER),
        dict(graph._RG_CLASS),
        list(graph._TYPE_NAMES),
        list(resource._FUNCTION_MODULES),
    )
    yield module

    _resource_types.ALL[:] = saved[0]
    _resource_types._ORDER.clear()
    _resource_types._ORDER.update(saved[1])
    graph._RG_CLASS.clear()
    graph._RG_CLASS.update(saved[2])
    graph._TYPE_NAMES = saved[3]
    resource._FUNCTION_MODULES[:] = saved[4]
    if hasattr(ResourceGraph, "add_fake_int_resource"):
        delattr(ResourceGraph, "add_fake_int_resource")


def test_a_registered_type_is_solved_with_the_module_graph_class(fake_extension):
    graph._register_extension(fake_extension, ["fake_int"])

    rg = ResourceGraph()
    rg.add_real_resource(
        AdditionExtensionFunction(),
        TrivialFeasibilityFunction(),
        ValueCostFunction(),
        ValueDominanceFunction(),
    )
    rg.add_fake_int_resource(
        AdditionExtensionFunction(),
        MinMaxFeasibilityFunction(0, 5),
        TrivialCostFunction(),
        ValueDominanceFunction(),
    )
    for node_id in range(4):
        rg.add_node(node_id, source=(node_id == 0), sink=(node_id == 3))

    for cost, weight, origin, destination in [
        (1.0, 4, 0, 1),
        (1.0, 4, 1, 3),
        (2.0, 1, 0, 2),
        (2.0, 1, 2, 3),
    ]:
        rg.add_arc((cost, weight), origin, destination, cost=cost)

    result = rg.solve(algorithm="simple")

    assert result.solutions[0].cost == pytest.approx(4.0)
    assert isinstance(rg._graph, _FakeIntGraph)


def test_a_built_in_type_name_cannot_be_registered(fake_extension):
    with pytest.raises(ValueError):
        graph._register_extension(fake_extension, ["int"])


def test_a_function_missing_for_a_type_is_a_type_error():
    with pytest.raises(TypeError):
        resource._get_fn("NoSuchFunction", "real")
