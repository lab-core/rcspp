// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// What every algorithm returns, asserted across all of them at once, and the path evaluator that
// checks it.
//
// Its own translation unit because it drives every algorithm family at once; see the note at the
// top of test_main.cpp.

#include "test_path_semantics.hpp"

#include <gtest/gtest.h>

#include "test_path_evaluator.hpp"
