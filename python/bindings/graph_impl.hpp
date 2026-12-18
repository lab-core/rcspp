// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// The graph binding helpers are installed with the headers, for extensions that add a resource
// type; rcspp's own bindings use them from there.
#include "rcspp/python/graph_bindings.hpp"

// ─── Forward declarations for sub-init functions ─────────────────────────────
void init_graph_mix2(py::module_& /*m*/);
void init_graph_mix3(py::module_& /*m*/);
