// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace rcspp::parts {

/// @brief How one extension of a label along an arc ended.
enum class ExtensionOutcome : std::uint8_t {
    Masked,       ///< the arc mask rules the arc out (a hard arc); no label was drawn
    Unreachable,  ///< the look-ahead ruled the arc out; no label was drawn
    Infeasible,   ///< the extended label failed its feasibility test and was released
    /// the admission rule rejected the extended label (dominated, or over the k-best limit),
    /// which was released
    Rejected,
    /// the extended label was kept: stored, and pushed to the schedule. Later it is extended in
    /// turn or, at an end node, recorded as a path (when it is taken, or when the search ends,
    /// as the retention says). A child filter may still drop it right after
    /// (@c parts::DepthFirstSchedule::place_children).
    Accepted,
};

}  // namespace rcspp::parts
