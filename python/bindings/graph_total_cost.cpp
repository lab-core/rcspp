// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// The total-cost graph: the one graph of soft constraints, over every type Python registers.
// Compiled as a separate translation unit so that it builds in parallel with the other graphs.

#include "graph_impl.hpp"

void init_graph_total_cost(py::module_& m) {
    // clang-format off

    // Every type: rcspp.ResourceGraph picks the smallest class that holds a model's types, so a
    // model with a penalised type gets this one, and a model without keeps today's.
    bind_total_cost_rg<RealResource, IntResource, PenalizedRealResource, PenalizedIntResource,
                       FiniteStateResource, RealSetResource, IntSetResource,
                       UIntBitsetResource>(m);

    // clang-format on
}
