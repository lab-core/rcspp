// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <span>
#include <stdexcept>
#include <string_view>

#include "rcspp/column_generation/types.hpp"

namespace rcspp::column_generation {

/// @brief Adapter to an external LP/MIP solver holding one master LP.
///
/// Every master solver presents the master as a **minimization**: one wrapping a maximizing
/// model negates its costs and duals. Duals follow one convention: `π_i = ∂objective/∂rhs_i`,
/// so a `≥` row has `π ≥ 0`, a `≤` row `π ≤ 0` and an `=` row a free sign.
///
/// Rows are numbered `0 … number_of_rows() − 1`. Columns are named by the @c ColumnId the master
/// assigns; the master solver maps ids to its own indices. The loop calls these methods a few times
/// per iteration, never inside pricing.
class MasterSolver {
    public:
        MasterSolver() = default;
        MasterSolver(const MasterSolver&) = delete;
        MasterSolver& operator=(const MasterSolver&) = delete;
        MasterSolver(MasterSolver&&) = delete;
        MasterSolver& operator=(MasterSolver&&) = delete;
        virtual ~MasterSolver() = default;

        /// @brief Number of rows of the master.
        [[nodiscard]] virtual size_t number_of_rows() const = 0;

        /// @brief Bounds `lower ≤ a·x ≤ upper` of every row.
        ///
        /// @param lower Receives the lower bounds; size @c number_of_rows().
        /// @param upper Receives the upper bounds; size @c number_of_rows().
        virtual void row_bounds(std::span<double> lower, std::span<double> upper) const = 0;

        /// @brief Appends rows. Optional: only master solvers that set @c Capabilities::add_rows
        ///        override it; a master solver wrapping a user's model, whose rows exist, does not.
        ///
        /// New rows get the next row numbers. A master solver may refuse rows its solver cannot
        /// hold, e.g. ranges: the batch then adds nothing.
        /// @throws std::logic_error Unless overridden.
        /// @throws std::invalid_argument For a row the solver cannot hold.
        virtual void add_rows(const RowBatch& /*rows*/) {
            throw std::logic_error("MasterSolver::add_rows: this master solver cannot add rows");
        }

        /// @brief Appends columns.
        ///
        /// A batch the solver cannot hold is refused as a whole and adds nothing.
        /// @param columns The columns to add, with their ids.
        /// @throws std::invalid_argument For an id already used, or a number the solver refuses.
        /// @throws std::out_of_range     For a column entering a row that does not exist.
        virtual void add_columns(const ColumnBatch& columns) = 0;

        /// @brief Solves the LP relaxation; integer variables are relaxed in place.
        ///
        /// @param params Time limit, threads and log options.
        /// @return The solver's status.
        virtual SolverStatus solve_relaxation(const RelaxationParams& params) = 0;

        /// @brief Objective value of the last solve (minimization).
        ///
        /// This and the other accessors of a solution read the last solve, which must have
        /// returned @c SolverStatus::Optimal; after another status a master solver may throw.
        [[nodiscard]] virtual double objective() const = 0;

        /// @brief Duals of the last LP solve, normalized as described above.
        ///
        /// @param out Receives one dual per row; size @c number_of_rows().
        virtual void duals(std::span<double> out) const = 0;

        /// @brief Values of the given columns in the last solve.
        ///
        /// @param ids The columns to read.
        /// @param out Receives one value per id.
        virtual void primal(std::span<const ColumnId> ids, std::span<double> out) const = 0;

        /// @brief Restores integrality, makes the generated columns of @p params' type, solves.
        ///
        /// @param params Time limit, gap and column type.
        /// @return The solver's status.
        virtual SolverStatus solve_integer(const IntegerParams& params) = 0;

        /// @brief Farkas ray of an infeasible LP, when @c Capabilities::farkas is set.
        ///
        /// @return @c false when the master solver gives no ray (the default).
        [[nodiscard]] virtual bool farkas(std::span<double> /*out*/) const { return false; }

        /// @brief Sets a solver-specific option by name.
        ///
        /// @param name  The solver's own option name.
        /// @param value The value.
        /// @throws std::invalid_argument When the solver refuses the name or the value.
        virtual void set_option(std::string_view name, const OptionValue& value) = 0;

        /// @brief What this master solver supports.
        [[nodiscard]] virtual Capabilities capabilities() const = 0;

        /// @brief The LP solver's own tolerance on reduced costs (e.g. Gurobi's `OptimalityTol`):
        ///        a column whose reduced cost is above minus this is priced out for the solver.
        ///
        /// The loop never asks pricers for less (see @c Tolerances). 0 by default.
        [[nodiscard]] virtual double dual_tolerance() const { return 0.0; }

        /// @brief The largest absolute cost among the variables the master did not add: the
        ///        user's own, e.g. starting columns built in the model. 0 when there are none (the
        ///        default).
        ///
        /// With the pricers' @c Pricer::cost_scale, it sets the scale of the automatic artificial
        /// cost and of relative tolerances.
        [[nodiscard]] virtual double largest_user_cost() const { return 0.0; }

        /// @brief Puts back what the LP solves of a run changed in the user's model (relaxed
        ///        variable types, solver options…). @c ColumnGeneration::run calls it when the run
        ///        ends, however it ends.
        ///
        /// During a run the model is in the master solver's hands: what it holds between two
        /// solves must not be relied on. Optional: a master solver that changes nothing keeps this
        /// default, which does nothing.
        virtual void restore_user_model() {}
};

}  // namespace rcspp::column_generation
