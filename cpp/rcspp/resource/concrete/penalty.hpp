// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rcspp {

template <typename V>
    requires std::is_arithmetic_v<V>
class Penalty;

/// @brief A penalty shared, read-only, by the rules and functions that use it.
///
/// @tparam V The arithmetic type of the value and of the excess.
template <typename V>
using SharedPenalty = std::shared_ptr<const Penalty<V>>;

/// @brief What a violation of a bound costs, as a function `f` of the **excess** `e` (how far past
///        the bound a value is), and the largest excess allowed (its **limit**): beyond it, a
///        value is infeasible.
///
/// An abstract class: a shape is a class derived from it. rcspp has three, each made by its
/// @c make, which returns the simplest class that represents the function (so that two equal
/// functions are always of the same class):
///
/// | Made by                                          | an excess `e` costs            |
/// |--------------------------------------------------|--------------------------------|
/// | `Penalty<V>::hard()`                             | refused when `e > 0`           |
/// | `LinearPenalty<V>::make(10.0)`                   | `10 e`                         |
/// | `LinearPenalty<V>::make(10.0, 30)`               | `10 e`, refused beyond 30      |
/// | `PiecewiseLinearPenalty<V>::make({{2, 1}, {3}})` | `2 e` up to 1, then 3 per unit |
/// | `QuadraticPenalty<V>::make(2.0, 1.0, 4)`         | `2 e² + e`, refused beyond 4   |
///
/// (A @c PiecewiseLinearPenalty::Piece is `{.slope, .up_to}`; only the last may leave `up_to` out.)
///
/// One object describes a hard side and a soft one, so that switching a constraint between hard
/// and soft changes this object only. The limit is an excess, not a value: with an upper bound of
/// 5, `LinearPenalty<int>::make(10.0, 2)` refuses values above 7. A penalty does not know its
/// bound, which may differ from node to node.
///
/// **The contract.** The rules and functions that read a penalty (@c PenaltyBounds, the
/// finite-state builders, @c PenaltyExtensionFunction, @c JoinedPenaltyCostFunction) ask it only
/// @ref cost, @ref limit, @ref constant_rate_from and whether two are equal, and they are correct
/// for any shape whose `f` is:
/// 1. **zero at 0 and non-decreasing**: a penalty is a cost, so a path's penalty never decreases
///    (the preprocessing and @c ShortestPathReduction rely on it);
/// 2. **convex**: a label with a smaller value never pays more than another for the same
///    continuation, which keeps the dominances sound, and the join of two halves never owes less
///    than 0 (`f(a + b) >= f(a) + f(b)`);
/// 3. **allowed on `[0, limit]`** and nowhere beyond, which @ref allows and the rule's hard bounds
///    read from @ref limit alone.
///
/// A finite-state builder also needs a limit or a @ref constant_rate_from: a machine has finitely
/// many states only if, past some count, a longer count changes nothing.
///
/// The base class enforces what it can: @ref cost is 0 for an excess of at most 0 and stops
/// growing at the limit, so a shape only computes `f` on `(0, limit]` (@ref cost_of_excess).
/// rcspp's shapes check their own parameters; @ref check_penalty checks any shape on the
/// integers, and the rules call it.
///
/// @tparam V The arithmetic type of the value and of the excess (@c int, @c double...).
template <typename V>
    requires std::is_arithmetic_v<V>
class Penalty {
    public:
        virtual ~Penalty() = default;
        Penalty(const Penalty&) = delete;
        Penalty(Penalty&&) = delete;
        auto operator=(const Penalty&) -> Penalty& = delete;
        auto operator=(Penalty&&) -> Penalty& = delete;

        /// @brief No excess allowed: the bound is hard.
        ///
        /// @return The hard penalty, one instance shared by all.
        [[nodiscard]] static auto hard() -> SharedPenalty<V>;

        /// @brief The cost of an excess of @p excess: 0 when it is at most 0.
        ///
        /// Beyond the limit, a value is infeasible and the feasibility function on
        /// `PenaltyBounds::hard_bounds()` rejects it; this returns the cost at the limit then,
        /// so that a label about to be rejected never carries an infinite cost.
        ///
        /// @param excess How far past the bound the value is; computed as a real number, so that
        ///               an integer value near its largest cannot overflow.
        /// @return The cost.
        [[nodiscard]] auto cost(double excess) const -> double {
            if (limit_.has_value()) {
                excess = std::min(excess, static_cast<double>(*limit_));
            }
            if (!(excess > 0.0)) {
                return 0.0;
            }
            return cost_of_excess(excess);
        }

        /// @brief Whether an excess of @p excess is allowed.
        ///
        /// @param excess How far past the bound the value is.
        /// @return @c true unless the excess is beyond the limit.
        [[nodiscard]] auto allows(double excess) const -> bool {
            return !limit_.has_value() || excess <= static_cast<double>(*limit_);
        }

        /// @brief The largest excess allowed, or none.
        [[nodiscard]] auto limit() const -> std::optional<V> { return limit_; }

        /// @brief Whether no excess is allowed: the side is a hard bound.
        [[nodiscard]] auto is_hard() const -> bool { return limit_.has_value() && *limit_ == V{}; }

        /// @brief The excess from which each further unit costs the same, or none when the cost
        ///        per unit keeps changing. A finite-state builder merges the counts past it.
        [[nodiscard]] virtual auto constant_rate_from() const -> std::optional<V> = 0;

        /// @brief Two penalties are equal when they have the same limit and the same shape.
        friend auto operator==(const Penalty& lhs, const Penalty& rhs) -> bool {
            return &lhs == &rhs || (lhs.limit_ == rhs.limit_ && lhs.equals(rhs));
        }

    protected:
        /// @brief A penalty with the limit @p limit.
        ///
        /// @param limit The largest excess allowed; none for no limit.
        /// @throws std::invalid_argument when the limit is negative or NaN.
        explicit Penalty(std::optional<V> limit) : limit_(limit) {
            if (!limit_.has_value()) {
                return;
            }
            if constexpr (std::is_floating_point_v<V>) {
                if (std::isnan(*limit_)) {
                    throw std::invalid_argument("Penalty: the limit is NaN");
                }
            }
            if (*limit_ < V{}) {
                throw std::invalid_argument("Penalty: the limit is negative");
            }
        }

        /// @brief `f(excess)`, for an excess in `(0, limit]`.
        [[nodiscard]] virtual auto cost_of_excess(double excess) const -> double = 0;

        /// @brief Whether @p other, whose limit is this one's, has the same shape: of the same
        ///        class, with the same parameters.
        [[nodiscard]] virtual auto equals(const Penalty& other) const -> bool = 0;

    private:
        std::optional<V> limit_;
};

namespace detail {

/// @brief The hard penalty: no excess allowed. Made only by @c Penalty::hard().
template <typename V>
    requires std::is_arithmetic_v<V>
class HardPenalty final : public Penalty<V> {
    public:
        HardPenalty() : Penalty<V>(V{}) {}

        [[nodiscard]] auto constant_rate_from() const -> std::optional<V> override { return V{}; }

    protected:
        [[nodiscard]] auto cost_of_excess(double /*excess*/) const -> double override {
            return 0.0;
        }

        [[nodiscard]] auto equals(const Penalty<V>& other) const -> bool override {
            return dynamic_cast<const HardPenalty*>(&other) != nullptr;
        }
};

/// @brief Throws unless @p slope is finite and at least 0.
inline void check_slope(double slope, const char* who) {
    if (!std::isfinite(slope) || slope < 0.0) {
        throw std::invalid_argument(std::string(who) +
                                    ": a cost per unit must be finite and at least 0");
    }
}

}  // namespace detail

template <typename V>
    requires std::is_arithmetic_v<V>
auto Penalty<V>::hard() -> SharedPenalty<V> {
    static const SharedPenalty<V> instance = std::make_shared<const detail::HardPenalty<V>>();
    return instance;
}

/// @brief Each unit of excess costs the same, @c slope, up to an optional limit.
///
/// @tparam V The arithmetic type of the value and of the excess.
template <typename V>
    requires std::is_arithmetic_v<V>
class LinearPenalty final : public Penalty<V> {
    public:
        /// @brief Each unit of excess costs @p slope, up to @p up_to.
        ///
        /// @param slope The cost per unit; finite and at least 0.
        /// @param up_to The largest excess allowed; none (the default) for no limit. 0 makes the
        ///              hard penalty, @c Penalty::hard().
        /// @return The penalty.
        /// @throws std::invalid_argument when the slope is negative or not finite, or @p up_to is
        ///         negative or NaN.
        [[nodiscard]] static auto make(double slope, std::optional<V> up_to = std::nullopt)
            -> SharedPenalty<V> {
            detail::check_slope(slope, "LinearPenalty");
            if (up_to.has_value() && *up_to == V{}) {
                return Penalty<V>::hard();
            }
            return std::shared_ptr<const LinearPenalty>(new LinearPenalty(slope, up_to));
        }

        /// @brief The cost per unit.
        [[nodiscard]] auto slope() const -> double { return slope_; }

        [[nodiscard]] auto constant_rate_from() const -> std::optional<V> override { return V{}; }

    protected:
        [[nodiscard]] auto cost_of_excess(double excess) const -> double override {
            return slope_ * excess;
        }

        [[nodiscard]] auto equals(const Penalty<V>& other) const -> bool override {
            const auto* linear = dynamic_cast<const LinearPenalty*>(&other);
            return linear != nullptr && linear->slope_ == slope_;
        }

    private:
        double slope_;

        LinearPenalty(double slope, std::optional<V> up_to) : Penalty<V>(up_to), slope_(slope) {}
};

/// @brief A convex piecewise-linear penalty: a slope per piece, each piece given by where it
///        ends.
///
/// @tparam V The arithmetic type of the value and of the excess.
template <typename V>
    requires std::is_arithmetic_v<V>
class PiecewiseLinearPenalty final : public Penalty<V> {
    public:
        /// @brief A piece: each unit of excess costs @c slope, from where the previous piece ends
        ///        (0 for the first) up to @c up_to.
        struct Piece {
                double slope;                 ///< the cost per unit on the piece
                std::optional<V> up_to = {};  ///< where it ends; none for the last: no limit
        };

        /// @brief A penalty given by its pieces, as an instance file would list them: the last
        ///        piece's end is the limit.
        ///
        /// Pieces of equal slopes next to each other are merged; what is left of a single piece is
        /// a @c LinearPenalty (or the hard penalty, when it ends at 0).
        ///
        /// @param pieces The pieces, in order.
        /// @return The penalty.
        /// @throws std::invalid_argument when there is no piece, a piece other than the last has no
        ///         end, the ends do not increase from above 0, or a slope is negative, not finite,
        ///         or smaller than the previous one (the penalty must be convex).
        [[nodiscard]] static auto make(std::vector<Piece> pieces) -> SharedPenalty<V> {
            check(pieces);
            std::vector<Piece> merged;
            for (const auto& piece : pieces) {
                if (!merged.empty() && merged.back().slope == piece.slope) {
                    merged.back().up_to = piece.up_to;
                } else {
                    merged.push_back(piece);
                }
            }
            if (merged.size() == 1) {
                return LinearPenalty<V>::make(merged.front().slope, merged.front().up_to);
            }
            return std::shared_ptr<const PiecewiseLinearPenalty>(
                new PiecewiseLinearPenalty(std::move(merged)));
        }

        /// @brief The pieces, in order (at least two, of increasing slopes).
        [[nodiscard]] auto pieces() const -> const std::vector<Piece>& { return pieces_; }

        /// @brief Where the last piece starts: the previous piece's end.
        [[nodiscard]] auto constant_rate_from() const -> std::optional<V> override {
            return pieces_[pieces_.size() - 2].up_to;
        }

    protected:
        [[nodiscard]] auto cost_of_excess(double excess) const -> double override {
            double total = 0.0;
            double start = 0.0;
            for (const auto& piece : pieces_) {
                const double end = piece.up_to.has_value()
                                       ? static_cast<double>(*piece.up_to)
                                       : std::numeric_limits<double>::infinity();
                if (piece.slope != 0.0) {
                    total += piece.slope * (std::min(excess, end) - start);
                }
                if (excess <= end) {
                    break;
                }
                start = end;
            }
            return total;
        }

        [[nodiscard]] auto equals(const Penalty<V>& other) const -> bool override {
            const auto* piecewise = dynamic_cast<const PiecewiseLinearPenalty*>(&other);
            if (piecewise == nullptr || piecewise->pieces_.size() != pieces_.size()) {
                return false;
            }
            for (size_t i = 0; i < pieces_.size(); ++i) {
                if (piecewise->pieces_[i].slope != pieces_[i].slope ||
                    piecewise->pieces_[i].up_to != pieces_[i].up_to) {
                    return false;
                }
            }
            return true;
        }

    private:
        std::vector<Piece> pieces_;

        explicit PiecewiseLinearPenalty(std::vector<Piece> pieces)
            : Penalty<V>(pieces.back().up_to), pieces_(std::move(pieces)) {}

        static void check(const std::vector<Piece>& pieces) {
            if (pieces.empty()) {
                throw std::invalid_argument("PiecewiseLinearPenalty: at least one piece is needed");
            }
            for (size_t i = 0; i < pieces.size(); ++i) {
                const auto& piece = pieces[i];
                detail::check_slope(piece.slope, "PiecewiseLinearPenalty");
                if (i > 0 && piece.slope < pieces[i - 1].slope) {
                    throw std::invalid_argument(
                        "PiecewiseLinearPenalty: the slopes must not decrease (the penalty must "
                        "be convex)");
                }
                if (!piece.up_to.has_value()) {
                    if (i + 1 < pieces.size()) {
                        throw std::invalid_argument(
                            "PiecewiseLinearPenalty: only the last piece may have no end");
                    }
                    continue;
                }
                const V end = *piece.up_to;
                if constexpr (std::is_floating_point_v<V>) {
                    if (!std::isfinite(end)) {
                        throw std::invalid_argument(
                            "PiecewiseLinearPenalty: a piece ends at a non-finite excess");
                    }
                }
                // A single piece may end at 0 (a hard penalty); otherwise the first ends above 0.
                bool increasing = false;
                if (i > 0) {
                    increasing = end > *pieces[i - 1].up_to;
                } else if (pieces.size() == 1) {
                    increasing = end >= V{};
                } else {
                    increasing = end > V{};
                }
                if (!increasing) {
                    throw std::invalid_argument(
                        "PiecewiseLinearPenalty: the pieces must end at increasing excesses, "
                        "above 0");
                }
            }
        }
};

/// @brief A quadratic penalty, `a e² + b e`, up to an optional limit.
///
/// The cost per unit keeps growing, so it has no @ref constant_rate_from: a finite-state builder
/// needs a limit to use it.
///
/// @tparam V The arithmetic type of the value and of the excess.
template <typename V>
    requires std::is_arithmetic_v<V>
class QuadraticPenalty final : public Penalty<V> {
    public:
        /// @brief The penalty `a e² + b e`, up to @p up_to.
        ///
        /// @param a     The quadratic coefficient; finite and at least 0. With 0, the penalty is a
        ///              @c LinearPenalty.
        /// @param b     The linear coefficient; finite and at least 0.
        /// @param up_to The largest excess allowed; none (the default) for no limit. 0 makes the
        ///              hard penalty.
        /// @return The penalty.
        /// @throws std::invalid_argument when a coefficient is negative or not finite, or @p up_to
        ///         is negative or NaN.
        [[nodiscard]] static auto make(double a, double b = 0.0,
                                       std::optional<V> up_to = std::nullopt) -> SharedPenalty<V> {
            detail::check_slope(a, "QuadraticPenalty");
            detail::check_slope(b, "QuadraticPenalty");
            if (a == 0.0 || (up_to.has_value() && *up_to == V{})) {
                return LinearPenalty<V>::make(b, up_to);
            }
            return std::shared_ptr<const QuadraticPenalty>(new QuadraticPenalty(a, b, up_to));
        }

        /// @brief The quadratic coefficient.
        [[nodiscard]] auto a() const -> double { return a_; }

        /// @brief The linear coefficient.
        [[nodiscard]] auto b() const -> double { return b_; }

        [[nodiscard]] auto constant_rate_from() const -> std::optional<V> override {
            return std::nullopt;
        }

    protected:
        [[nodiscard]] auto cost_of_excess(double excess) const -> double override {
            return (a_ * excess + b_) * excess;
        }

        [[nodiscard]] auto equals(const Penalty<V>& other) const -> bool override {
            const auto* quadratic = dynamic_cast<const QuadraticPenalty*>(&other);
            return quadratic != nullptr && quadratic->a_ == a_ && quadratic->b_ == b_;
        }

    private:
        double a_;
        double b_;

        QuadraticPenalty(double a, double b, std::optional<V> up_to)
            : Penalty<V>(up_to), a_(a), b_(b) {}
};

/// @brief How far @ref check_penalty checks a shape on the integers.
inline constexpr std::int64_t kPenaltyCheckSpan = 4096;

/// @brief Throws unless @p penalty is set and, for an integer value, keeps the contract on the
///        integers: non-decreasing and convex (its increments do not decrease), from 0 up to its
///        limit or @ref kPenaltyCheckSpan, whichever comes first. A real-valued shape is not
///        checked: rcspp's check their own parameters, and a shape of one's own must keep the
///        contract (@ref Penalty).
///
/// @tparam V The value type.
/// @param penalty The penalty.
/// @param who     Who checks, for the message.
/// @throws std::invalid_argument when the penalty is null, or breaks the contract.
template <typename V>
void check_penalty(const SharedPenalty<V>& penalty, const std::string& who) {
    if (penalty == nullptr) {
        throw std::invalid_argument(who + ": a penalty must not be null");
    }
    if constexpr (std::is_integral_v<V>) {
        std::int64_t last = kPenaltyCheckSpan;
        if (penalty->limit().has_value()) {
            last = std::min<std::int64_t>(static_cast<std::int64_t>(*penalty->limit()), last);
        }
        double previous = 0.0;
        double previous_step = 0.0;
        for (std::int64_t excess = 1; excess <= last; ++excess) {
            const double cost = penalty->cost(static_cast<double>(excess));
            const double step = cost - previous;
            const double tolerance = 1e-9 * std::max(1.0, std::abs(cost));
            if (!std::isfinite(cost) || step < -tolerance) {
                throw std::invalid_argument(who + ": a penalty must not decrease (an excess of " +
                                            std::to_string(excess) + " costs less than one less)");
            }
            if (step < previous_step - tolerance) {
                throw std::invalid_argument(
                    who + ": a penalty must be convex (the unit of excess " + "up to " +
                    std::to_string(excess) + " costs less than the unit before it)");
            }
            previous = cost;
            previous_step = step;
        }
    }
}

/// @brief @ref check_penalty on each distinct penalty of @p penalties.
///
/// @tparam V The value type.
/// @param penalties The penalties.
/// @param who       Who checks, for the message.
template <typename V>
void check_penalties(const std::vector<const SharedPenalty<V>*>& penalties,
                     const std::string& who) {
    std::unordered_set<const Penalty<V>*> checked;
    for (const auto* penalty : penalties) {
        if (*penalty == nullptr || checked.insert(penalty->get()).second) {
            check_penalty(*penalty, who);
        }
    }
}

}  // namespace rcspp
