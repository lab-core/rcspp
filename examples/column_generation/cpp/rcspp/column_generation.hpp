// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

/// @file column_generation.hpp
/// @brief Umbrella header of the column generation example (rcspp::column_generation,
///        USE_COLUMN_GENERATION_EXAMPLE).
///
/// The column generation example is not part of the library, so rcspp.hpp does not include it. This
/// header pulls in all of it but its master solvers, which have headers and libraries of their own:
/// rcspp/column_generation/highs/highs_master_solver.hpp (rcspp::column_generation_highs) and
/// rcspp/column_generation/gurobi/gurobi_master_solver.hpp (rcspp::column_generation_gurobi).
///
/// @code
/// #include "rcspp/column_generation.hpp"
/// @endcode

#pragma once

#include "rcspp/column_generation/column_generation.hpp"
#include "rcspp/column_generation/debug_checks.hpp"
#include "rcspp/column_generation/graph_pricer.hpp"
#include "rcspp/column_generation/master_initialization.hpp"
#include "rcspp/column_generation/master_problem.hpp"
#include "rcspp/column_generation/master_solver.hpp"
#include "rcspp/column_generation/master_solver_self_test.hpp"
#include "rcspp/column_generation/master_solver_support.hpp"
#include "rcspp/column_generation/pricer.hpp"
#include "rcspp/column_generation/pricing_strategy.hpp"
#include "rcspp/column_generation/statistics.hpp"
#include "rcspp/column_generation/tolerances.hpp"
#include "rcspp/column_generation/types.hpp"
