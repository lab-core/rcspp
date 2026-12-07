// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "rcspp/resource/concrete/penalty.hpp"
#include "rcspp/resource/functions/node_bounds.hpp"

namespace rcspp {

/// @brief The lower side of a bound that is waited for: a value below it is lifted to it, at no
///        cost, as a vehicle that arrives before a time window opens waits.
///
/// Written `Below::wait()` where a lower side is expected (@ref LowerSide).
struct Below {
        /// @brief The waiting lower side.
        [[nodiscard]] static constexpr auto wait() -> Below { return {}; }
};

/// @brief What happens below a lower bound: the value waits for it (@c Below::wait()), or the
///        shortfall is charged by a @ref Penalty, or refused (@c Penalty::hard()).
///
/// Built implicitly from either, so that a rule reads `.below = Below::wait()` or
/// `.below = LinearPenalty<double>::make(5.0)`; a shape of one's own converts too
/// (`std::make_shared<const MyPenalty>(...)`).
///
/// @tparam V The value type.
template <typename V>
class LowerSide {
    public:
        /// @brief The value waits for the bound.
        LowerSide(Below /*wait*/) : waits_(true), penalty_(Penalty<V>::hard()) {}  // NOLINT

        /// @brief A shortfall costs @p penalty (refused when it is hard). A null penalty is
        ///        refused by the rule (@c PenaltyBounds).
        ///
        /// @tparam P A penalty class: @c Penalty<V> or one derived from it, const or not.
        /// @param penalty The cost of a shortfall.
        template <typename P>
            requires std::derived_from<std::remove_const_t<P>, Penalty<V>>
        LowerSide(std::shared_ptr<P> penalty) : penalty_(std::move(penalty)) {}  // NOLINT

        /// @brief Whether the value waits for the bound.
        [[nodiscard]] auto waits() const -> bool { return waits_; }

        /// @brief The cost of a shortfall; hard when the value waits (it never falls short).
        [[nodiscard]] auto penalty() const -> const Penalty<V>& { return *penalty_; }

        /// @brief The cost of a shortfall, as shared.
        [[nodiscard]] auto shared_penalty() const -> const SharedPenalty<V>& { return penalty_; }

        /// @brief Whether a shortfall is charged rather than waited for or refused.
        [[nodiscard]] auto charges() const -> bool { return !waits_ && !penalty_->is_hard(); }

    private:
        bool waits_ = false;
        SharedPenalty<V> penalty_;
};

/// @brief How often an upper side's excess is charged.
enum class Charge {
    /// At every node, for the excess there: each late arrival at a time window is its own
    /// violation.
    EachVisit,
    /// Once, for the largest excess along the path: a total that only grows exceeds one
    /// capacity, and seeing that again at the next nodes is the same violation. Paid as the excess
    /// grows; needs one upper bound and one upper penalty wherever the upper side charges, hard
    /// per-node upper bounds no larger than the default's hard limit, and no waiting lower side.
    Worst,
};

/// @brief The two sides of a node's bound: what happens below and above it.
///
/// @tparam V The value type.
template <typename V>
struct PenaltySides {
        LowerSide<V> below = Penalty<V>::hard();      ///< below the lower bound
        SharedPenalty<V> above = Penalty<V>::hard();  ///< above the upper bound
};

/// @brief A rule's sides and charging mode, as @ref make_penalty_bounds takes them.
///
/// @tparam V The value type.
template <typename V>
struct PenaltyOptions {
        LowerSide<V> below = Penalty<V>::hard();         ///< below the lower bound, by default
        SharedPenalty<V> above = Penalty<V>::hard();     ///< above the upper bound, by default
        Charge charge = Charge::EachVisit;               ///< how often an upper excess is charged
        std::map<size_t, PenaltySides<V>> by_node = {};  ///< sides of their own at some nodes
};

/// @brief The rule of a bounded value, defined once for its hard and soft forms: per-node bounds
///        `[lower, upper]`, what each side does on a violation, and how often it is charged.
///
/// - **Below the lower bound:** the value waits for it (a time window's opening), or the shortfall
///   is charged (a @ref Penalty, such as @c LinearPenalty), or refused (@c Penalty::hard()). A
///   lower side is charged, or checked, at each node where its bound applies.
/// - **Above the upper bound:** the excess is charged or refused, at each node (@c
///   Charge::EachVisit) or once for the largest (@c Charge::Worst).
///
/// The functions of a bounded resource are built from it: the extension charges what it says
/// (@c PenaltyExtensionFunction), today's feasibility functions refuse what is beyond its hard
/// limits (@ref hard_bounds), and @c MinMaxDominanceFunction reads the minimums a value must still
/// meet (@ref requirement_bounds). When no side charges, the shortcuts register today's hard
/// functions instead (@c add_penalized_resource).
///
/// A soft range reads backward (@ref reads_backward): each half of a path pays the growth of its
/// own excess, and the join what the two halves' totals owe together
/// (@c JoinedPenaltyCostFunction).
///
/// Shared by the functions it builds (@ref SharedPenaltyBounds), as @ref SharedNodeBounds is.
///
/// @tparam V The value type.
template <typename V>
    requires std::is_arithmetic_v<V>
class PenaltyBounds {
    public:
        /// @brief A rule on @p bounds.
        ///
        /// @param bounds  The bounds: their defaults, and per-node bounds.
        /// @param options The sides, by default and per node, and the charging mode.
        /// @throws std::invalid_argument when @p bounds is null, a penalty is null or breaks the
        ///         contract (@c check_penalty), a lower bound is above its upper bound, or a
        ///         @c Charge::Worst rule has a waiting lower side, an upper side that
        ///         charges with another bound or penalty than the default's, or a hard upper bound
        ///         beyond the default upper bound plus the default limit.
        PenaltyBounds(SharedNodeBounds<V> bounds, PenaltyOptions<V> options)
            : bounds_(std::move(bounds)),
              default_sides_{std::move(options.below), std::move(options.above)},
              sides_by_node_(std::move(options.by_node)),
              charge_(options.charge) {
            if (bounds_ == nullptr) {
                throw std::invalid_argument("PenaltyBounds: the bounds must not be null");
            }
            check_sides();
            check_bound(bounds_->default_lower(), bounds_->default_upper(), "the default bounds");
            for (const auto& [node_id, bound] : bounds_->by_node()) {
                check_bound(bound.first,
                            bound.second,
                            "the bounds of node " + std::to_string(node_id));
            }
            if (charge_ == Charge::Worst) {
                check_worst();
            }
            build_derived_bounds();
            build_backward_reading();
        }

        /// @brief The bounds, as given.
        [[nodiscard]] auto bounds() const -> const SharedNodeBounds<V>& { return bounds_; }

        /// @brief The lower bound at @p node_id.
        [[nodiscard]] auto lower(size_t node_id) const -> V { return bounds_->lower(node_id); }

        /// @brief The upper bound at @p node_id.
        [[nodiscard]] auto upper(size_t node_id) const -> V { return bounds_->upper(node_id); }

        /// @brief The sides at @p node_id: its own, or the defaults.
        [[nodiscard]] auto sides(size_t node_id) const -> const PenaltySides<V>& {
            const auto it = sides_by_node_.find(node_id);
            return it != sides_by_node_.end() ? it->second : default_sides_;
        }

        /// @brief The default sides.
        [[nodiscard]] auto default_sides() const -> const PenaltySides<V>& {
            return default_sides_;
        }

        /// @brief How often an upper excess is charged.
        [[nodiscard]] auto charge_mode() const -> Charge { return charge_; }

        /// @brief The hard limits: what is beyond them is infeasible. Below, the lower bound minus
        ///        the lower side's limit (the lower bound itself for a waiting side, nothing for a
        ///        charging side without a limit); above, the upper bound plus the upper side's
        ///        limit. Given to today's feasibility functions.
        [[nodiscard]] auto hard_bounds() const -> const SharedNodeBounds<V>& {
            return hard_bounds_;
        }

        /// @brief The minimums a value must still meet, for @c MinMaxDominanceFunction: the lower
        ///        bounds of the sides that charge or refuse; nothing where the side waits (a lifted
        ///        value meets its bound).
        [[nodiscard]] auto requirement_bounds() const -> const SharedNodeBounds<V>& {
            return requirement_bounds_;
        }

        /// @brief Whether some side charges: the rule is soft somewhere.
        [[nodiscard]] auto can_charge() const -> bool { return can_charge_; }

        /// @brief Whether every lower side waits.
        [[nodiscard]] auto all_wait() const -> bool { return all_wait_; }

        /// @brief Whether no lower side waits.
        [[nodiscard]] auto none_waits() const -> bool { return none_waits_; }

        /// @brief Whether some lower side has a hard minimum above 0: a value below it is refused.
        ///
        /// Such a minimum needs @c MinMaxDominanceFunction rather than @c ValueDominanceFunction
        /// (a smaller value is the one less able to reach it), and makes the model forward only:
        /// a backward label cannot check a floor.
        [[nodiscard]] auto has_hard_minimum() const -> bool { return has_hard_minimum_; }

        /// @brief Whether a backward or bidirectional search can read the rule: a soft range.
        ///
        /// That is a total that only grows (@c Charge::Worst), with:
        /// - the default upper bound and upper side at every node (no per-node upper bound, hard or
        ///   not: a backward label does not know the total a prefix reached);
        /// - at most one minimum above 0, the same with the same lower side at every node that has
        ///   one, and charged, not refused (@ref has_hard_minimum): **those nodes must be the
        ///   sinks**, as a backward label pays no shortfall and the join charges it as at a sink;
        /// - a default lower bound of at most 0, so that no other node charges a total of at
        ///   least 0.
        ///
        /// Each half of a path then pays the growth of its own excess over the upper bound, and the
        /// join what the two totals owe together on top: the excess of their sum, less the halves'
        /// own, and the shortfall of the sum under the minimum (@c JoinedPenaltyCostFunction).
        /// That the minimum applies at the sinks only is not checked here (the rule does not know
        /// the graph): @c JoinCheck compares, on arcs into a sink, the forward cost of a path with
        /// the join of its halves, and @c BackwardExtensionCheck with its backward cost.
        [[nodiscard]] auto reads_backward() const -> bool { return join_bounds_ != nullptr; }

        /// @brief The minimum a backward reading charges at the join, if any (@ref reads_backward).
        [[nodiscard]] auto sink_minimum() const -> std::optional<V> { return sink_minimum_; }

        /// @brief What a shortfall under @ref sink_minimum costs; hard when there is none.
        [[nodiscard]] auto sink_shortfall() const -> const Penalty<V>& { return *sink_shortfall_; }

        /// @brief For a backward reading (@ref reads_backward), the hard limits of a total of at
        ///        least 0, as one window for every node: `[0, upper + the upper side's limit]`.
        ///        What a feasibility function needs to join two halves by their sum
        ///        (@c MinMaxFeasibilityFunction). Null for a rule that does not read backward.
        [[nodiscard]] auto join_bounds() const -> const SharedNodeBounds<V>& {
            return join_bounds_;
        }

    private:
        SharedNodeBounds<V> bounds_;
        PenaltySides<V> default_sides_;
        std::map<size_t, PenaltySides<V>> sides_by_node_;
        Charge charge_;
        SharedNodeBounds<V> hard_bounds_;
        SharedNodeBounds<V> requirement_bounds_;
        bool can_charge_ = false;
        bool all_wait_ = true;
        bool none_waits_ = true;
        bool has_hard_minimum_ = false;
        SharedNodeBounds<V> join_bounds_;  ///< null unless the rule reads backward
        std::optional<V> sink_minimum_;
        SharedPenalty<V> sink_shortfall_ = Penalty<V>::hard();

        static void check_bound(V lower, V upper, const std::string& what) {
            if constexpr (std::is_floating_point_v<V>) {
                if (std::isnan(lower) || std::isnan(upper)) {
                    throw std::invalid_argument("PenaltyBounds: " + what + " hold a NaN");
                }
            }
            if (lower > upper) {
                throw std::invalid_argument("PenaltyBounds: in " + what +
                                            ", the lower bound is above the upper bound");
            }
        }

        /// @brief Throws unless every side's penalty is set and keeps the contract.
        void check_sides() const {
            std::vector<const SharedPenalty<V>*> penalties;
            auto add = [&penalties](const PenaltySides<V>& sides) {
                penalties.push_back(&sides.below.shared_penalty());
                penalties.push_back(&sides.above);
            };
            add(default_sides_);
            for (const auto& entry : sides_by_node_) {
                add(entry.second);
            }
            check_penalties<V>(penalties, "PenaltyBounds");
        }

        /// @brief The nodes with a bound or sides of their own.
        [[nodiscard]] auto nodes_of_their_own() const -> std::map<size_t, bool> {
            std::map<size_t, bool> nodes;
            for (const auto& entry : bounds_->by_node()) {
                nodes.emplace(entry.first, true);
            }
            for (const auto& entry : sides_by_node_) {
                nodes.emplace(entry.first, true);
            }
            return nodes;
        }

        void check_worst() const {
            const V upper = bounds_->default_upper();
            const Penalty<V>& above = *default_sides_.above;
            // The largest value the default upper side allows: past it, the default penalty stops
            // growing (its cost is flat beyond its limit), and the charges would not be convex.
            const V default_hard_upper = above.limit().has_value() ? plus(upper, *above.limit())
                                                                   : std::numeric_limits<V>::max();
            auto check_node = [&](const PenaltySides<V>& sides,
                                  V node_upper,
                                  const std::string& where) {
                if (sides.below.waits()) {
                    throw std::invalid_argument(
                        "PenaltyBounds: Charge::Worst is for a total that only grows; " + where +
                        " has a waiting lower side, which is a time window's (Charge::EachVisit)");
                }
                if (!sides.above->is_hard() && (node_upper != upper || !(*sides.above == above))) {
                    throw std::invalid_argument(
                        "PenaltyBounds: with Charge::Worst, an upper side that charges must have "
                        "the default upper bound and penalty; " +
                        where + " has others (per-node upper bounds may be hard)");
                }
                if (sides.above->is_hard() && node_upper > default_hard_upper) {
                    throw std::invalid_argument(
                        "PenaltyBounds: with Charge::Worst, a hard upper bound must not exceed the "
                        "default upper bound plus the default limit; " +
                        where + " allows more, where the default penalty no longer grows");
                }
            };
            check_node(default_sides_, upper, "the default");
            for (const auto& [node_id, unused] : nodes_of_their_own()) {
                check_node(sides(node_id),
                           bounds_->upper(node_id),
                           "node " + std::to_string(node_id));
            }
        }

        /// @brief `value - amount`, or the lowest value when that would underflow.
        static auto minus(V value, V amount) -> V {
            if (amount > V{} && value < std::numeric_limits<V>::lowest() + amount) {
                return std::numeric_limits<V>::lowest();
            }
            return static_cast<V>(value - amount);
        }

        /// @brief `value + amount`, or the largest value when that would overflow.
        static auto plus(V value, V amount) -> V {
            if (amount > V{} && value > std::numeric_limits<V>::max() - amount) {
                return std::numeric_limits<V>::max();
            }
            return static_cast<V>(value + amount);
        }

        void build_derived_bounds() {
            auto hard_of = [](const PenaltySides<V>& sides, V lower, V upper) {
                V hard_lower = std::numeric_limits<V>::lowest();
                if (sides.below.waits()) {
                    hard_lower = lower;
                } else if (sides.below.penalty().limit().has_value()) {
                    hard_lower = minus(lower, *sides.below.penalty().limit());
                }
                V hard_upper = std::numeric_limits<V>::max();
                if (sides.above->limit().has_value()) {
                    hard_upper = plus(upper, *sides.above->limit());
                }
                return std::pair<V, V>{hard_lower, hard_upper};
            };
            auto requirement_of = [](const PenaltySides<V>& sides, V lower, V upper) {
                return std::pair<V, V>{
                    sides.below.waits() ? std::numeric_limits<V>::lowest() : lower,
                    upper};
            };
            auto note = [this](const PenaltySides<V>& sides, V lower, V upper) {
                const bool waits = sides.below.waits();
                all_wait_ = all_wait_ && waits;
                none_waits_ = none_waits_ && !waits;
                can_charge_ = can_charge_ || sides.below.charges() || !sides.above->is_hard();
                if (!waits) {
                    // The smallest value the side accepts.
                    const auto& limit = sides.below.penalty().limit();
                    if (limit.has_value() && minus(lower, *limit) > V{}) {
                        has_hard_minimum_ = true;
                    }
                }
                static_cast<void>(upper);
            };

            const V default_lower = bounds_->default_lower();
            const V default_upper = bounds_->default_upper();
            const auto default_hard = hard_of(default_sides_, default_lower, default_upper);
            const auto default_requirement =
                requirement_of(default_sides_, default_lower, default_upper);
            note(default_sides_, default_lower, default_upper);

            std::map<size_t, std::pair<V, V>> hard_by_node;
            std::map<size_t, std::pair<V, V>> requirement_by_node;
            for (const auto& [node_id, unused] : nodes_of_their_own()) {
                const auto& node_sides = sides(node_id);
                const V lower = bounds_->lower(node_id);
                const V upper = bounds_->upper(node_id);
                hard_by_node.emplace(node_id, hard_of(node_sides, lower, upper));
                requirement_by_node.emplace(node_id, requirement_of(node_sides, lower, upper));
                note(node_sides, lower, upper);
            }
            hard_bounds_ =
                make_node_bounds(default_hard.first, default_hard.second, std::move(hard_by_node));
            requirement_bounds_ = make_node_bounds(default_requirement.first,
                                                   default_requirement.second,
                                                   std::move(requirement_by_node));
        }

        /// @brief Sets the backward reading when the rule is a soft range (@ref reads_backward).
        void build_backward_reading() {
            // A waiting side is refused under Charge::Worst; a hard minimum cannot be read
            // backward.
            if (charge_ != Charge::Worst || has_hard_minimum_ || bounds_->default_lower() > V{}) {
                return;
            }
            const V upper = bounds_->default_upper();
            const Penalty<V>& above = *default_sides_.above;
            std::optional<V> minimum;
            const SharedPenalty<V>* shortfall = nullptr;
            for (const auto& [node_id, unused] : nodes_of_their_own()) {
                const auto& node_sides = sides(node_id);
                if (bounds_->upper(node_id) != upper || !(*node_sides.above == above)) {
                    return;
                }
                const V lower = bounds_->lower(node_id);
                if (lower <= V{}) {
                    continue;  // a total of at least 0 meets it
                }
                if (!minimum.has_value()) {
                    minimum = lower;
                    shortfall = &node_sides.below.shared_penalty();
                } else if (lower != *minimum || !(node_sides.below.penalty() == **shortfall)) {
                    return;
                }
            }
            if (minimum.has_value()) {
                sink_minimum_ = minimum;
                sink_shortfall_ = *shortfall;
            }
            const V hard_upper = above.limit().has_value() ? plus(upper, *above.limit())
                                                           : std::numeric_limits<V>::max();
            join_bounds_ = make_node_bounds(V{}, hard_upper);
        }
};

/// @brief A rule shared by the functions built from it.
///
/// @tparam V The value type.
template <typename V>
using SharedPenaltyBounds = std::shared_ptr<const PenaltyBounds<V>>;

/// @brief Makes a shared rule on @p bounds.
///
/// @tparam V The value type, deduced from @p bounds.
/// @param bounds  The bounds.
/// @param options The sides and the charging mode.
/// @return The rule.
template <typename V>
[[nodiscard]] auto make_penalty_bounds(SharedNodeBounds<V> bounds,
                                       PenaltyOptions<std::type_identity_t<V>> options)
    -> SharedPenaltyBounds<V> {
    return std::make_shared<const PenaltyBounds<V>>(std::move(bounds), std::move(options));
}

/// @brief Makes a shared rule on per-node bounds, with defaults at the other nodes.
///
/// @tparam V The value type; never deduced, so that `int` bounds on a real value convert.
/// @param by_node       Per-node `{lower, upper}` pairs.
/// @param options       The sides and the charging mode.
/// @param default_lower The lower bound at the other nodes.
/// @param default_upper The upper bound at the other nodes.
/// @return The rule.
template <typename V>
[[nodiscard]] auto make_penalty_bounds(
    std::map<size_t, std::pair<std::type_identity_t<V>, std::type_identity_t<V>>> by_node,
    PenaltyOptions<std::type_identity_t<V>> options, std::type_identity_t<V> default_lower,
    std::type_identity_t<V> default_upper) -> SharedPenaltyBounds<V> {
    return make_penalty_bounds<V>(
        make_node_bounds<V>(default_lower, default_upper, std::move(by_node)),
        std::move(options));
}

}  // namespace rcspp
