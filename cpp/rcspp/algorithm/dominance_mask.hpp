// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <vector>

namespace rcspp {

/// @brief The components (resources of the model) that the @c Relaxed admission rule leaves out
///        of dominance. Dominance then compares labels over the other components only, so it
///        drops more labels.
///
/// Components are numbered as @c AlgorithmBaseParams::dominance_ignored_components numbers them,
/// and as the model checks' messages do: by type, in the order of the `ResourceGraph`'s template
/// parameters, then in registration order within a type. A component the mask was not sized for
/// is compared. An empty mask leaves nothing out, so dominance is exact.
class DominanceMask {
    public:
        DominanceMask() = default;

        /// @brief Every one of @p number_of_components components compared.
        explicit DominanceMask(size_t number_of_components)
            : ignored_(number_of_components, false) {}

        /// @brief Leaves component @p component out.
        ///
        /// @throws std::out_of_range when the mask was not sized for @p component.
        void ignore(size_t component) {
            if (!ignored_.at(component)) {
                ignored_[component] = true;
                ++number_of_ignored_components_;
            }
        }

        /// @brief Whether component @p component is left out.
        [[nodiscard]] bool ignores(size_t component) const {
            return component < ignored_.size() && ignored_[component];
        }

        /// @brief Whether nothing is left out.
        [[nodiscard]] bool empty() const { return number_of_ignored_components_ == 0; }

        /// @brief How many components are left out.
        [[nodiscard]] size_t number_of_ignored_components() const {
            return number_of_ignored_components_;
        }

    private:
        std::vector<bool> ignored_;
        size_t number_of_ignored_components_ = 0;
};

}  // namespace rcspp
