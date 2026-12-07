// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// Resource types and their function objects. See test_main.cpp for how the suite is split.

#include <gtest/gtest.h>

#include "resource/concrete/functions/extension/test_capacity_extension_function.hpp"
#include "resource/concrete/functions/extension/test_directional_resource_kind_declared.hpp"
#include "resource/concrete/functions/extension/test_ng_path_extension_function.hpp"
#include "resource/concrete/functions/extension/test_time_window_extension_function.hpp"
#include "resource/concrete/functions/feasibility/test_intersection_feasibility_function.hpp"
#include "resource/test_arc_endpoints_extension_form.hpp"
#include "resource/test_back_start.hpp"
#include "resource/test_backward_dominance.hpp"
#include "resource/test_composition_apply.hpp"
#include "resource/test_cost_cache.hpp"
#include "resource/test_finite_state.hpp"
#include "resource/test_finite_state_builders.hpp"     // after test_finite_state.hpp
#include "resource/test_finite_state_corrections.hpp"  // after the two above
#include "resource/test_finite_state_reversal.hpp"     // after test_finite_state.hpp
#include "resource/test_join_cost.hpp"                 // after test_finite_state_reversal.hpp
#include "resource/test_join_rules.hpp"
#include "resource/test_node_bounds.hpp"
#include "resource/test_penalized_resource.hpp"
#include "resource/test_penalty.hpp"
#include "resource/test_soft_range_backward.hpp"  // after test_penalty.hpp, test_join_cost.hpp
#include "resource/test_threshold_extension_form.hpp"
#include "test_backward_api.hpp"
#include "test_backward_checks.hpp"
#include "test_container_resources.hpp"
#include "test_model_checks.hpp"
#include "test_resource_base.hpp"
