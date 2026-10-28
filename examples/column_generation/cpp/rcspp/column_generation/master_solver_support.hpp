// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// What every master solver needs whatever its solver: which solver column holds each column id,
// and which bounds a row can hold. Written once, so that master solvers cannot drift apart.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "rcspp/column_generation/types.hpp"

namespace rcspp::column_generation {

/// @brief Whether a row `lower ≤ a·x ≤ upper` can have these bounds: numbers, with
///        `lower < +∞`, `upper > −∞` and `lower ≤ upper`.
[[nodiscard]] inline bool row_bounds_can_be_held(double lower, double upper) {
    constexpr double infinity = std::numeric_limits<double>::infinity();
    return !std::isnan(lower) && !std::isnan(upper) && lower != infinity && upper != -infinity &&
           lower <= upper;
}

/// @brief The solver column of every column a master solver received, by id.
///
/// @tparam SolverColumn How the solver names a column: an object (Gurobi's @c GRBVar) or an
///                      index (a HiGHS column).
template <typename SolverColumn>
class SolverColumns {
    public:
        /// @brief Checks a batch before anything of it is added, so that a refused batch adds
        ///        nothing.
        ///
        /// @param batch The columns to add.
        /// @param rows  The number of rows of the master solver.
        /// @throws std::invalid_argument When an id is already used, or used twice in the batch,
        ///                               or when a cost or a coefficient is not finite, or the
        ///                               bounds are not ones a column can hold (the rule of
        ///                               @c row_bounds_can_be_held).
        /// @throws std::out_of_range When a column enters a row that does not exist.
        void check(const ColumnBatch& batch, size_t rows) const {
            std::unordered_set<ColumnId> batch_ids;
            for (const ColumnId id : batch.ids) {
                if (positions_.contains(id) || !batch_ids.insert(id).second) {
                    throw std::invalid_argument("add_columns: a column id is already used");
                }
            }
            for (const std::uint32_t row : batch.row_indices) {
                if (row >= rows) {
                    throw std::out_of_range(
                        "add_columns: a column enters a row that does not exist");
                }
            }

            // A NaN or an infinite cost would poison the LP without an error.
            const auto finite = [](double value) { return std::isfinite(value); };
            if (!std::ranges::all_of(batch.cost, finite) ||
                !std::ranges::all_of(batch.values, finite)) {
                throw std::invalid_argument(
                    "add_columns: a column has a cost or a coefficient that is not finite");
            }
            for (size_t column = 0; column < batch.size(); ++column) {
                if (!row_bounds_can_be_held(batch.lower[column], batch.upper[column])) {
                    throw std::invalid_argument(
                        "add_columns: a column has bounds that no column can hold");
                }
            }
        }

        /// @brief Records that the solver holds column @p id as @p column.
        void add(ColumnId id, SolverColumn column) {
            positions_.emplace(id, columns_.size());
            columns_.push_back(std::move(column));
        }

        /// @brief The solver column of column @p id.
        /// @throws std::out_of_range For an id never added.
        [[nodiscard]] const SolverColumn& at(ColumnId id) const {
            const auto found = positions_.find(id);
            if (found == positions_.end()) {
                throw std::out_of_range("no column has this id");
            }
            return columns_[found->second];
        }

        /// @brief Every solver column, in the order they were added.
        [[nodiscard]] std::span<const SolverColumn> all() const { return columns_; }

    private:
        std::vector<SolverColumn> columns_;
        std::unordered_map<ColumnId, size_t> positions_;
};

}  // namespace rcspp::column_generation
