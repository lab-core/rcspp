// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// Example 3: a new resource type, one that rcspp does not bind: values are floats.

#include <rcspp/extension.hpp>

using MyFloatResource = rcspp::NumericalResource<float>;

// In Python: ResourceGraph.add_my_float_resource, and the built-in functions for it
// (AdditionExtensionFunction(), MinMaxFeasibilityFunction(...), ...).
RCSPP_REGISTER_RESOURCE_TYPE(MyFloatResource, "my_float");
