// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <vector>

#include "rcspp/algorithm/algorithm.hpp"
#include "rcspp/algorithm/labelling/context.hpp"
#include "rcspp/algorithm/labelling/parts/stored_label.hpp"

namespace rcspp::parts {

/// @brief The tabu searches' child filter: it drops the children reached along a tabu arc,
///        unless every child was.
///
/// A tabu arc is a soft arc of the search's arc mask (@c SearchContext::arc_mask): the tabu
/// drivers make an arc soft while it is tabu. Any soft arc counts, including one the caller's
/// mask made soft, since the drivers copy the caller's mask into theirs.
///
/// A dropped child is released, not stored aside: no later episode gets it back. When every
/// child was reached along a tabu arc, all are kept, so that the dive can go on. (Tabu search
/// calls this an aspiration rule: the tabu is lifted when obeying it would block the search.)
/// The children kept stay in their order.
struct TabuChildFilter {
        /// @brief Moves the children reached along a soft arc of @c context.arc_mask from
        ///        @p children to @p rejected, unless every child was; with no mask, or one with
        ///        no arc masked, drops none.
        template <typename ResourceType>
        void select(std::vector<StoredLabel<ResourceType>>& children,
                    std::vector<StoredLabel<ResourceType>>& rejected,
                    const SearchContext<ResourceType>& context) const {
            const ArcMask* mask = context.arc_mask;
            if (mask == nullptr || mask->empty()) {
                return;
            }
            // The arc a child was extended along: its in-arc forward, its out-arc backward.
            const auto is_tabu = [mask](const StoredLabel<ResourceType>& child) {
                const auto* arc = child.label->get_in_arc() != nullptr ? child.label->get_in_arc()
                                                                       : child.label->get_out_arc();
                return mask->is_soft(arc->id);
            };
            if (std::ranges::all_of(children, is_tabu)) {
                return;
            }
            const auto tabu = std::ranges::stable_partition(
                children,
                [&is_tabu](const StoredLabel<ResourceType>& child) { return !is_tabu(child); });
            rejected.insert(rejected.end(), tabu.begin(), tabu.end());
            children.erase(tabu.begin(), tabu.end());
        }
};

}  // namespace rcspp::parts
