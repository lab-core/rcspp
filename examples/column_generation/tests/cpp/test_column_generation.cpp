// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// The column generation layer, tested with a scripted master solver and scripted pricers (no LP
// solver) and small graphs.

#include <gtest/gtest.h>

#include "test_column_generation_bound.hpp"
#include "test_column_generation_debug_checks.hpp"
#include "test_column_generation_graph_pricer.hpp"
#include "test_column_generation_initialization.hpp"
#include "test_column_generation_interfaces.hpp"
#include "test_column_generation_loop.hpp"
#include "test_column_generation_master.hpp"
#include "test_column_generation_master_solver_support.hpp"
#include "test_column_generation_pricing_strategy.hpp"
#include "test_column_generation_self_test.hpp"
#include "test_column_generation_statistics.hpp"
#include "test_column_generation_tolerances.hpp"
