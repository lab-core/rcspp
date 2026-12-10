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
    SubsetDominanceFunction,
    TrivialCostFunction,
    TrivialFeasibilityFunction,
    UnionExtensionFunction,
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
    for name in ("fake_int", "alpha", "zeta"):
        if hasattr(ResourceGraph, f"add_{name}_resource"):
            delattr(ResourceGraph, f"add_{name}_resource")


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


def test_a_graph_class_with_its_types_out_of_order_is_refused(fake_extension):
    # ResourceGraph<FakeInt, RealResource>: real must come first.
    fake_extension._fake_int_real_resource_graph = _FakeIntGraph

    with pytest.raises(ValueError, match="real, fake_int"):
        graph._register_extension(fake_extension, ["fake_int"])


def test_a_refused_extension_leaves_the_registry_as_it_was(fake_extension):
    fake_extension._fake_int_real_resource_graph = _FakeIntGraph
    types_before = list(_resource_types.ALL)
    classes_before = dict(graph._RG_CLASS)

    with pytest.raises(ValueError):
        graph._register_extension(fake_extension, ["fake_int"])

    assert _resource_types.ALL == types_before
    assert "fake_int" not in _resource_types._ORDER
    assert graph._RG_CLASS == classes_before
    assert not hasattr(ResourceGraph, "add_fake_int_resource")
    assert fake_extension not in resource._FUNCTION_MODULES

    # The same import, once the class is right, is not met by "already registered".
    del fake_extension._fake_int_real_resource_graph
    graph._register_extension(fake_extension, ["fake_int"])

    assert hasattr(ResourceGraph, "add_fake_int_resource")


def test_a_name_twice_in_one_extension_leaves_the_registry_as_it_was(fake_extension):
    types_before = list(_resource_types.ALL)

    with pytest.raises(ValueError, match="already registered"):
        graph._register_extension(fake_extension, ["alpha", "alpha"])

    assert _resource_types.ALL == types_before
    assert not hasattr(ResourceGraph, "add_alpha_resource")


def test_a_model_uses_the_smallest_graph_class_that_has_all_its_types(fake_extension):
    # An extension that lists only real + int + fake_int, as a fake class of three types.
    del fake_extension._real_fake_int_resource_graph
    fake_extension._real_int_fake_int_resource_graph = _FakeIntGraph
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
    rg._ensure_graph()

    assert rg._graph_canonical == ("real", "int", "fake_int")


def test_a_combination_with_no_graph_class_says_to_list_it_in_the_extension(fake_extension):
    # The extension has real + fake_int only: no class has int_set too, and rcspp's own classes
    # cannot hold fake_int.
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
    rg.add_int_set_resource(
        UnionExtensionFunction(),
        TrivialFeasibilityFunction(),
        TrivialCostFunction(),
        SubsetDominanceFunction(),
    )

    with pytest.raises(ValueError, match="RCSPP_REGISTER_GRAPH") as error:
        rg._ensure_graph()

    assert "('real', 'int_set', 'fake_int')" in str(error.value)


def test_the_types_of_an_extension_are_added_in_alphabetical_order(fake_extension):
    # The C++ registrations of two types in two source files run in an unspecified order.
    graph._register_extension(fake_extension, ["zeta", "alpha"])

    assert _resource_types.ALL[-2:] == ["alpha", "zeta"]
    assert _resource_types.canonical("zeta", "real", "alpha") == ("real", "alpha", "zeta")


def test_a_built_in_type_name_cannot_be_registered(fake_extension):
    with pytest.raises(ValueError):
        graph._register_extension(fake_extension, ["int"])


def test_a_function_missing_for_a_type_is_a_type_error():
    with pytest.raises(TypeError):
        resource._get_fn("NoSuchFunction", "real")
