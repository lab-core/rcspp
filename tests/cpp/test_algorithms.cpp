// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// The forward labelling algorithms and the VRP subproblem. See test_main.cpp for how the suite is
// split; the bidirectional family is in test_bidirectional_algorithms.cpp.

#include <gtest/gtest.h>

#include "test_dive_algorithms.hpp"
#include "test_dominance_algorithms.hpp"
#include "test_equivalence.hpp"
#include "test_golden_labelling.hpp"
#include "test_label_buckets.hpp"
#include "test_label_recycling.hpp"
#include "test_rcspp.hpp"
#include "test_search_direction.hpp"
#include "test_search_memory.hpp"
#include "test_solve_limit_params.hpp"
#include "test_solve_status.hpp"
