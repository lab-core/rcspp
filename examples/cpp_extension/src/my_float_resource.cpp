// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// Example 3: a new resource type, one that rcspp does not bind: values are floats.

#include <rcspp/extension.hpp>

using MyFloatResource = rcspp::NumericalResource<float>;

// In Python: ResourceGraph.add_my_float_resource, and the built-in functions for it
// (AdditionExtensionFunction(), MinMaxFeasibilityFunction(...), ...). It also binds the graph of
// real + my_float.
RCSPP_REGISTER_RESOURCE_TYPE(MyFloatResource, "my_float");

// One more graph, for the models that also have an int resource: real + int + my_float. The
// built-in types come first, in rcspp's order (real, int, real_set, int_set, bitset), then the
// extension's types.
RCSPP_REGISTER_GRAPH(rcspp::RealResource, rcspp::IntResource, MyFloatResource);
