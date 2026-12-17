// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <list>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "rcspp/algorithm/direction.hpp"
#include "rcspp/algorithm/dominance_mask.hpp"
#include "rcspp/algorithm/labelling/parts/stored_label.hpp"
#include "rcspp/label/dominance_keys.hpp"
#include "rcspp/label/label.hpp"
#include "rcspp/label/label_dominance.hpp"
#include "rcspp/utils/spare_nodes.hpp"
#include "rcspp/utils/utils.hpp"

namespace rcspp {

/// @brief The order in which a @c LabelList keeps a node's labels.
enum class LabelOrder : std::uint8_t {
    /// In the order they were stored; every dominance scan covers every label. The default.
    Storing,
    /// By cost, labels of equal cost in the order they were stored, which lets dominance skip
    /// the pairs the costs rule out when the model's dominance function declares a cost order.
    Cost,
};

/// @brief Flat list of non-dominated labels for a single node.
///
/// Used as the default label container in dominance algorithms. Dominance is checked here, so a
/// backward search must use a backward container; a forward one would discard the better labels.
///
/// **In storing order** (@c LabelOrder::Storing, the default), the labels are kept in a
/// @c std::list in the order they were stored. Every add / erase / dominance check is O(N) in the
/// number of stored labels. @ref add_label returns the label's position in the list, valid until
/// the label is erased.
///
/// **In cost order** (@c LabelOrder::Cost), the labels are kept in a vector of (cost, label)
/// entries sorted by cost, labels of equal cost in the order they were stored: 16 bytes a label.
/// With dominance keys, a second vector beside it holds each label's keys: 8 bytes more for each
/// of the @c kMaxDominanceKeys key slots (16 by default).
/// When the model's dominance function promises that a dominance implies an order on the costs
/// (@c DominanceFunction::cost_order_tolerance, @c eps), a label is only tested against the stored
/// labels that can dominate it, those costing at most its cost + @c eps, and only removes those it
/// can dominate, from its cost − @c eps on: each scan covers one end of the vector, and reads the
/// costs from it rather than from the labels. The search for a dominating label starts at the
/// labels of nearest cost (@ref is_dominated). Without the promise both scans cover every label,
/// as in storing order (in another order, so a scan that finds a dominating label may stop after
/// another number of tests).
/// - The bounds are one ulp wider than cost ± @c eps, so that rounding them never skips a pair the
///   promise allows.
/// - Exact: a skipped pair could only have removed a label, so every node keeps the labels it
///   keeps in storing order, and the search extends the same labels; only the order the labels
///   are kept in differs. A wrong promise keeps labels dominance would have removed: an exact
///   search is slower, never wrong; one that caps the labels a node keeps
///   (@c AdmissionRule::KBest) or the labels it extends (a per-node quota) may keep or extend
///   others. Built with @c RCSPP_VERIFY_COST_ORDER (@c kVerifyCostOrder), the list also tests the
///   pairs it skips, and throws @c std::logic_error, naming the dominance function, on one that
///   is a dominance.
/// - The promise is read once per solve, from the first label stored after @ref clear (a
///   search's containers are new or cleared at each solve), forward or backward as @p Direction
///   says.
/// - A label is stored at no list position: @ref add_label returns none, and a stored label is
///   erased by the label (@c erase_label with the stored label, which @c parts::KeepAtNodes
///   passes). @ref get_labels builds the list from the vector, cheapest first, when the labels
///   changed since it last did, reusing its nodes: a reference to it stays valid, but an iterator
///   into it may point at another label after the container changes. Two threads must not read
///   one container at once. The join reads the labels in that order instead of sorting them
///   (@ref orders_by_cost), and the solutions at an end node are recorded cheapest first.
/// - A NaN cost is a model error; infinite costs sort last.
///
/// **Dominance keys** (in cost order only). The model may name up to @c kMaxDominanceKeys
/// components (@ref LabelList(LabelOrder, std::vector<size_t>)), numbered as
/// @c dominance_ignored_components numbers them. The list keeps a copy of each one's value in the
/// label's entry, and refuses, without reading the stored label, a pair that a key component's own
/// dominance function refuses; only the pairs every key lets through are compared further. The
/// model states no rule: the key is the component's dominance function, so any rule works, and a
/// key can be useless but never wrong. It is exact whenever the composition's dominance needs every
/// component's (@c DominanceFunction::requires_component_dominance, which
/// @c CompositionDominanceFunction declares); otherwise the keys refuse nothing. See
/// @c detail::DominanceKeys for how a key calls its function, and what a pair the keys let through
/// is then compared on. A key component's value must fit in 8 bytes (@c
/// detail::kFitsInDominanceKey), as a @c NumericalResource's does; a set or bitset cannot be a key.
/// A good key is a component that refuses most pairs, such as the time.
///
/// The list keeps the node of every label it removes, for the labels it adds next
/// (@c detail::SpareNodes); @ref clear empties it the same way. A list kept from solve to solve
/// (@c parts::KeepAtNodes) then allocates a node only when it holds more labels than it ever did;
/// in cost order, the vector keeps its capacity as well.
///
/// @tparam ResourceType The resource type carried by labels.
/// @tparam Direction    The direction policy supplying the dominance order.
template <class ResourceType, class Direction = ForwardDirection>
class LabelList {
        using LabelPosition = std::list<Label<ResourceType>*>::iterator;

    public:
        /// @param order The order the labels are kept in (@ref LabelOrder).
        explicit LabelList(LabelOrder order = LabelOrder::Storing) : order_(order) {}

        /// @brief A list in cost order that keeps the values of the components @p key_components
        ///        beside each label's cost, and refuses the pairs one of their dominance functions
        ///        refuses (see "Dominance keys" above).
        ///
        /// @param order          @c LabelOrder::Cost when @p key_components is not empty.
        /// @param key_components At most @c kMaxDominanceKeys component numbers, each once, tested
        /// in
        ///                       this order. Checked against the model when the first label is
        ///                       stored.
        /// @throws std::invalid_argument on keys in storing order, too many keys, or a component
        ///         named twice; when a label is stored, on a key naming a component the model does
        ///         not have, or one whose value does not fit in a key.
        LabelList(LabelOrder order, std::vector<size_t> key_components)
            : order_(order), keys_(std::move(key_components)) {
            if (keys_.size() > 0 && order != LabelOrder::Cost) {
                throw std::invalid_argument(
                    "LabelList: dominance keys need the cost order (LabelOrder::Cost)");
            }
        }
        virtual ~LabelList() = default;

        /// @brief Returns an empty container with the same configuration.
        ///
        /// Inside the class, `LabelList` names this exact instantiation, so the copy keeps
        /// @c Direction.
        [[nodiscard]] LabelList copy() const { return LabelList(order_, dominance_keys()); }

        /// @brief Returns an empty list that compares labels in direction @p TargetDirection, in
        ///        the same order and with the same dominance keys (in cost order, it reads that
        ///        direction's promise, and binds the keys to that direction's functions).
        ///
        /// A search in another direction keeps its labels in this copy (see
        /// @c detail::make_directed_container).
        ///
        /// @tparam TargetDirection The direction policy of the copy.
        template <class TargetDirection>
        [[nodiscard]] LabelList<ResourceType, TargetDirection> with_direction() const {
            return LabelList<ResourceType, TargetDirection>(order_, dominance_keys());
        }

        /// @brief The order the labels are kept in.
        [[nodiscard]] LabelOrder order() const { return order_; }

        /// @brief The dominance keys' component numbers, in the order they are tested.
        [[nodiscard]] const std::vector<size_t>& dominance_keys() const {
            return keys_.components();
        }

        /// @brief Whether the labels are kept, and read, in cost order: the join then reads them
        ///        as they are instead of sorting them.
        [[nodiscard]] bool orders_by_cost() const { return order_ == LabelOrder::Cost; }

        /// @brief The stored labels: in storing order, the list itself; in cost order, a list
        ///        built from the labels, cheapest first, when they changed since it last was.
        [[nodiscard]] const std::list<Label<ResourceType>*>& get_labels() const {
            if (list_stale_) {
                rebuild_list();
            }
            return labels_;
        }

        /// @brief The number of stored labels, without building the list.
        [[nodiscard]] size_t size() const {
            return order_ == LabelOrder::Cost ? entries_.size() : labels_.size();
        }

        /// @brief Stores @p label: in storing order, at the end, returning its position; in cost
        ///        order, at its cost, after the labels of equal cost, returning no position (the
        ///        first label stored after @ref clear reads the dominance function's promise).
        virtual LabelPosition add_label(Label<ResourceType>* label) {
            if (order_ == LabelOrder::Cost) {
                store_by_cost(label);
                return {};
            }
            return spare_.push_back(&labels_, label);
        }

        /// @brief Removes the label at position @p pos. In cost order a label has no position
        ///        (erase it by the stored label); a position into the list @ref get_labels built
        ///        erases the label it holds.
        virtual void erase_label(const LabelPosition& pos) {
            if (order_ == LabelOrder::Cost) {
                erase_by_cost(*pos);
                return;
            }
            spare_.erase(&labels_, pos);
        }

        /// @brief Removes the stored label @p stored names: in storing order, at its position
        ///        (through @ref erase_label, so a derived container erases it its own way); in
        ///        cost order, found by its cost, then among the labels of that cost. The label must
        ///        be stored here: a stored label's cost never changes, so it is found at its cost.
        ///
        /// @param stored The label and its position (@c parts::KeepAtNodes passes the stored
        ///               label).
        void erase_label(const parts::StoredLabel<ResourceType>& stored) {
            if (order_ == LabelOrder::Cost) {
                erase_by_cost(stored.label);
                return;
            }
            erase_label(stored.position);
        }

        /// @brief Removes every label, keeping the list's nodes (and in cost order the vector's
        ///        capacity) for the labels to come: the list is then as @ref copy would make it.
        ///        In cost order, the next label stored reads the promise and binds the dominance
        ///        keys again. Virtual, as
        ///        @ref add_label is: a derived container clears what it adds, also when cleared
        ///        through a @c LabelList.
        virtual void clear() {
            spare_.take_all(&labels_);
            entries_.clear();
            key_slots_.clear();
            tolerance_read_ = false;
            tolerance_.reset();
            keys_.unbind();
            list_stale_ = false;
        }

        /// @brief Logs all stored labels at TRACE level, in the container's order.
        virtual void print_labels() const {
            if (LOG_TRACE_ACTIVE()) {
                for (auto label_ptr : get_labels()) {
                    LOG_TRACE("  ", label_ptr, ": ", label_ptr->get_resource().to_string(), "\n");
                }
            }
        }

        /// @brief Marks and removes all labels dominated by @p label; in cost order with a
        ///        promise, only those costing at least its cost − @c eps are tested.
        /// @return Number of labels removed.
        virtual size_t remove_dominated_labels(const Label<ResourceType>& label) {
            if (order_ == LabelOrder::Cost) {
                return remove_dominated_by_cost(label);
            }
            return remove_dominated_labels_with(
                label,
                [](const Label<ResourceType>& lhs, const Label<ResourceType>& rhs) {
                    return dominates(lhs, rhs);
                });
        }

        /// @brief Marks and removes all labels @p label dominates over the components @p mask
        ///        leaves in. A mask may leave out the cost, which the promise is about, so every
        ///        stored label is tested, also in cost order.
        /// @return Number of labels removed.
        virtual size_t remove_dominated_labels(const Label<ResourceType>& label,
                                               const DominanceMask& mask) {
            const auto dominates_masked = [&mask](const Label<ResourceType>& lhs,
                                                  const Label<ResourceType>& rhs) {
                return dominates(lhs, rhs, mask);
            };
            if (order_ == LabelOrder::Cost) {
                return remove_entries_from(
                    entries_.begin(),
                    label,
                    [&dominates_masked](const Label<ResourceType>& lhs, const Entry& entry) {
                        return dominates_masked(lhs, *entry.label);
                    });
            }
            return remove_dominated_labels_with(label, dominates_masked);
        }

        /// @brief Returns true if any stored label dominates @p label.
        ///
        /// In cost order with a promise, only the labels costing at most its cost + @c eps are
        /// tested, from the costliest of them down to the cheapest: a dominating label usually
        /// costs about as much as the label it dominates, so it is met after a few tests (from the
        /// cheapest up, the scan would first meet cheap labels that rarely dominate it). Without a
        /// promise, the labels costing more than @p label are tested last, from the cheapest of
        /// them up. The result is the same in any order.
        [[nodiscard]] virtual bool is_dominated(const Label<ResourceType>& label) const {
            if (order_ == LabelOrder::Cost) {
                return is_dominated_by_cost(label);
            }
            return is_dominated_with(
                label,
                [](const Label<ResourceType>& lhs, const Label<ResourceType>& rhs) {
                    return dominates(lhs, rhs);
                });
        }

        /// @brief Returns true if any stored label dominates @p label over the components
        ///        @p mask leaves in. A mask may leave out the cost, so every stored label is
        ///        tested, also in cost order.
        [[nodiscard]] virtual bool is_dominated(const Label<ResourceType>& label,
                                                const DominanceMask& mask) const {
            if (order_ == LabelOrder::Cost) {
                return std::ranges::any_of(entries_, [&label, &mask](const Entry& entry) {
                    return entry.label != &label && dominates(*entry.label, label, mask);
                });
            }
            return is_dominated_with(
                label,
                [&mask](const Label<ResourceType>& lhs, const Label<ResourceType>& rhs) {
                    return dominates(lhs, rhs, mask);
                });
        }

        /// @brief Removes the costliest label if it costs more than @p cost, and marks it
        ///        dominated. The k-best admission rule uses it to make room for a cheaper label.
        ///
        /// Of labels of equal cost, the last in the container's order (the last stored) is removed.
        /// It is marked dominated, as an evicted label is, so that a schedule still holding it
        /// releases it when it comes up instead of extending it.
        ///
        /// @return Whether a label was removed.
        bool remove_costliest_above(double cost) {
            if (order_ == LabelOrder::Cost) {
                if (entries_.empty() || entries_.back().cost <= cost) {
                    return false;
                }
                entries_.back().label->dominated = true;
                entries_.pop_back();
                if (keys_.active()) {
                    key_slots_.pop_back();
                }
                list_stale_ = true;
                return true;
            }
            auto costliest = labels_.end();
            for (auto it = labels_.begin(); it != labels_.end(); ++it) {
                if (costliest == labels_.end() || (*it)->get_cost() >= (*costliest)->get_cost()) {
                    costliest = it;
                }
            }
            if (costliest == labels_.end() || (*costliest)->get_cost() <= cost) {
                return false;
            }
            (*costliest)->dominated = true;
            erase_label(costliest);
            return true;
        }

    protected:
        /// @brief Direction-aware dominance: forward uses `operator<=`, backward uses
        ///        `back_dominates`.
        ///
        /// @param lhs The candidate dominating label.
        /// @param rhs The label being tested.
        /// @return `true` when @p lhs dominates @p rhs in this container's direction.
        [[nodiscard]] static bool dominates(const Label<ResourceType>& lhs,
                                            const Label<ResourceType>& rhs) {
            return detail::label_dominates<Direction>(lhs, rhs);
        }

        /// @brief Dominance over the components @p mask leaves in.
        ///
        /// Each component left in is compared by its own rule, in this container's direction
        /// (`<=` forward, `back_dominates` backward), as `CompositionDominanceFunction` does. The
        /// components left out are skipped. This holds whatever dominance function the model
        /// gives the composition. A resource that is not a composition counts as one component,
        /// number 0: if the mask leaves it out, @p lhs always dominates.
        ///
        /// @param lhs  The candidate dominating label.
        /// @param rhs  The label being tested.
        /// @param mask The components left out.
        /// @return `true` when every component left in of @p lhs dominates that of @p rhs.
        [[nodiscard]] static bool dominates(const Label<ResourceType>& lhs,
                                            const Label<ResourceType>& rhs,
                                            const DominanceMask& mask) {
            return detail::label_dominates<Direction>(lhs, rhs, mask);
        }

        /// @brief @ref remove_dominated_labels in storing order, with @p dominates the test.
        template <typename DominatesCallable>
        size_t remove_dominated_labels_with(const Label<ResourceType>& label,
                                            const DominatesCallable& dominates) {
            size_t removed = 0;
            for (auto non_dominated_label_it = labels_.begin();
                 non_dominated_label_it != labels_.end();) {
                if (&label != *non_dominated_label_it &&
                    dominates(label, *(*non_dominated_label_it))) {
                    (*non_dominated_label_it)->dominated = true;
                    non_dominated_label_it = spare_.erase(&labels_, non_dominated_label_it);
                    ++removed;
                } else {
                    ++non_dominated_label_it;
                }
            }
            return removed;
        }

        /// @brief @ref is_dominated in storing order, with @p dominates the test.
        template <typename DominatesCallable>
        [[nodiscard]] bool is_dominated_with(const Label<ResourceType>& label,
                                             const DominatesCallable& dominates) const {
            for (const auto non_dominated_label_ptr : labels_) {
                if (&label == non_dominated_label_ptr) {
                    continue;
                }
                if (dominates(*non_dominated_label_ptr, label)) {
                    return true;
                }
            }
            return false;
        }

        /// @brief Inserts @p label before @p pos, in a node the list kept if it has one: for a
        ///        derived container that orders its labels itself.
        LabelPosition insert_label(LabelPosition pos, Label<ResourceType>* label) {
            return spare_.insert(&labels_, pos, label);
        }

        /// @brief Removes the label at @p pos and keeps its node for the next insertion.
        /// @return The position after it.
        LabelPosition remove_label(LabelPosition pos) { return spare_.erase(&labels_, pos); }

        /// The labels. A derived container that inserts here itself must also erase here itself
        /// (as @c LabelBuckets does), or use @ref insert_label and @ref remove_label: the nodes
        /// that @ref erase_label and @ref remove_dominated_labels keep are taken back only by
        /// @ref add_label and @ref insert_label, and would otherwise pile up. A derived container
        /// keeps the storing order. In cost order the list is built by @ref get_labels (so it is
        /// @c mutable), and the labels are in @c entries_.
        mutable std::list<Label<ResourceType>*> labels_;

    private:
        using Keys = detail::DominanceKeys<ResourceType, Direction>;

        /// One label stored in cost order, and its cost, read when it was stored. Its dominance
        /// keys, when they are active, are at the same position in @c key_slots_.
        struct Entry {
                double cost;
                Label<ResourceType>* label;
        };

        /// @brief The dominance keys of @p entry, an element of @c entries_ (the keys are active).
        [[nodiscard]] const typename Keys::Slots& slots_of(const Entry& entry) const {
            return key_slots_[static_cast<size_t>(&entry - entries_.data())];
        }

        /// @brief Stores @p label in the vector at its cost, after the labels of equal cost.
        void store_by_cost(Label<ResourceType>* label) {
            const double cost = label->get_cost();
            assert(!std::isnan(cost) &&
                   "a label's cost is NaN: the model's cost function is wrong");
            if (!tolerance_read_) {
                read_tolerance(*label);
            }
            if (keys_.size() > 0 && !keys_.bound()) {
                keys_.bind(*label);
            }
            const auto at =
                entries_.insert(std::ranges::upper_bound(entries_, cost, {}, &Entry::cost),
                                Entry{.cost = cost, .label = label});
            if (keys_.active()) {
                key_slots_.insert(key_slots_.begin() + (at - entries_.begin()), keys_.read(*label));
            }
            list_stale_ = true;
        }

        /// @brief Removes @p label from the vector, found at its cost, then among the labels of
        ///        that cost.
        void erase_by_cost(const Label<ResourceType>* label) {
            const auto [first, last] =
                std::ranges::equal_range(entries_, label->get_cost(), {}, &Entry::cost);
            const auto it = std::find_if(first, last, [label](const Entry& entry) {
                return entry.label == label;
            });
            assert(it != last && "erase_label: the label is not stored in this container");
            if (it != last) {
                if (keys_.active()) {
                    key_slots_.erase(key_slots_.begin() + (it - entries_.begin()));
                }
                entries_.erase(it);
                list_stale_ = true;
            }
        }

        /// @brief @ref remove_dominated_labels in cost order: with a promise, from the first label
        ///        costing at least @p label's cost − @c eps.
        size_t remove_dominated_by_cost(const Label<ResourceType>& label) {
            auto first = entries_.begin();
            if (tolerance_.has_value()) {
                // One ulp wider than cost - eps, so that rounding the bound never skips a label
                // the promise allows.
                const double low = std::nextafter(label.get_cost() - *tolerance_,
                                                  -std::numeric_limits<double>::infinity());
                first = std::ranges::lower_bound(entries_, low, {}, &Entry::cost);
                if constexpr (kVerifyCostOrder) {
                    for (auto it = entries_.begin(); it != first; ++it) {
                        if (it->label != &label && dominates(label, *it->label)) {
                            throw_broken_promise(label, *it->label);
                        }
                    }
                }
            }
            if (!keys_.active()) {
                return remove_entries_from(first,
                                           label,
                                           [](const Label<ResourceType>& lhs, const Entry& entry) {
                                               return dominates(lhs, *entry.label);
                                           });
            }
            // The label's keys on the left: it is the candidate dominating label.
            const typename Keys::Slots own = keys_.read(label);
            return keys_.with_test([&](const auto& test) {
                return remove_entries_from(
                    first,
                    label,
                    [&](const Label<ResourceType>& lhs, const Entry& entry) {
                        return keys_allow(test, lhs, own, *entry.label, slots_of(entry)) &&
                               keys_.dominates_after_keys(lhs, *entry.label);
                    });
            });
        }

        /// @brief @ref is_dominated in cost order (see there).
        [[nodiscard]] bool is_dominated_by_cost(const Label<ResourceType>& label) const {
            if (!keys_.active()) {
                return is_dominated_by_cost_with(label, [&label](const Entry& entry) {
                    return entry.label != &label && dominates(*entry.label, label);
                });
            }
            // The label's keys on the right: it is the label tested.
            const typename Keys::Slots own = keys_.read(label);
            return keys_.with_test([&](const auto& test) {
                return is_dominated_by_cost_with(label, [&](const Entry& entry) {
                    return entry.label != &label &&
                           keys_allow(test, *entry.label, slots_of(entry), label, own) &&
                           keys_.dominates_after_keys(*entry.label, label);
                });
            });
        }

        /// @brief Whether every dominance key lets @p lhs, whose keys are @p lhs_keys, dominate
        ///        @p rhs, whose keys are @p rhs_keys, @p test being the scan's key test. Under
        ///        @c RCSPP_VERIFY_COST_ORDER, a refused pair is compared in full.
        template <typename KeyTest>
        [[nodiscard]] bool keys_allow(const KeyTest& test, const Label<ResourceType>& lhs,
                                      const typename Keys::Slots& lhs_keys,
                                      const Label<ResourceType>& rhs,
                                      const typename Keys::Slots& rhs_keys) const {
            for (size_t k = 0; k < keys_.size(); ++k) {
                if (!test(k, lhs_keys[k], rhs_keys[k])) {
                    if constexpr (kVerifyCostOrder) {
                        if (dominates(lhs, rhs)) {
                            throw_refused_dominance(k);
                        }
                    }
                    return false;
                }
            }
            return true;
        }

        /// @brief @ref is_dominated_by_cost with @p dominates_label the test of one entry.
        template <typename DominatesEntry>
        [[nodiscard]] bool is_dominated_by_cost_with(const Label<ResourceType>& label,
                                                     const DominatesEntry& dominates_label) const {
            // One ulp wider than cost + eps, so that rounding the bound never skips a label the
            // promise allows.
            const double high = tolerance_.has_value()
                                    ? std::nextafter(label.get_cost() + *tolerance_,
                                                     std::numeric_limits<double>::infinity())
                                    : label.get_cost();
            const auto split = std::ranges::upper_bound(entries_, high, {}, &Entry::cost);
            for (auto it = split; it != entries_.begin();) {
                --it;
                if (dominates_label(*it)) {
                    return true;
                }
            }
            if (tolerance_.has_value()) {
                if constexpr (kVerifyCostOrder) {
                    for (auto it = split; it != entries_.end(); ++it) {
                        if (dominates_label(*it)) {
                            throw_broken_promise(*it->label, label);
                        }
                    }
                }
                return false;
            }
            return std::any_of(split, entries_.end(), dominates_label);
        }

        /// @brief Removes, from @p first on, the stored labels @p dominates (called with
        ///        @p label and an entry) says @p label dominates, marking them, in one stable pass
        ///        over the vector.
        template <typename DominatesCallable>
        size_t remove_entries_from(typename std::vector<Entry>::iterator first,
                                   const Label<ResourceType>& label,
                                   const DominatesCallable& dominates) {
            // The keys, when active, move with their entries.
            const bool with_keys = keys_.active();
            auto out = first;
            size_t removed = 0;
            for (auto in = first; in != entries_.end(); ++in) {
                if (in->label != &label && dominates(label, *in)) {
                    in->label->dominated = true;
                    ++removed;
                } else {
                    if (out != in) {
                        *out = *in;
                        if (with_keys) {
                            key_slots_[out - entries_.begin()] = key_slots_[in - entries_.begin()];
                        }
                    }
                    ++out;
                }
            }
            if (with_keys) {
                key_slots_.erase(key_slots_.begin() + (out - entries_.begin()), key_slots_.end());
            }
            entries_.erase(out, entries_.end());
            if (removed > 0) {
                list_stale_ = true;
            }
            return removed;
        }

        /// @brief Rewrites the list from the vector, cheapest first, in the nodes it has: the
        ///        surplus nodes are kept for later, the missing ones taken from those kept.
        void rebuild_list() const {
            auto node = labels_.begin();
            auto entry = entries_.begin();
            for (; node != labels_.end() && entry != entries_.end(); ++node, ++entry) {
                *node = entry->label;
            }
            while (node != labels_.end()) {
                node = spare_.erase(&labels_, node);
            }
            for (; entry != entries_.end(); ++entry) {
                spare_.push_back(&labels_, entry->label);
            }
            list_stale_ = false;
        }

        /// @brief Reads the dominance function's promise, in this container's direction, off
        ///        @p label's resource; a resource that is not a composition promises nothing.
        void read_tolerance(const Label<ResourceType>& label) {
            if constexpr (requires { label.get_resource().cost_order_tolerance(); }) {
                const auto& resource = label.get_resource();
                const std::optional<double> tolerance = Direction::backward
                                                            ? resource.back_cost_order_tolerance()
                                                            : resource.cost_order_tolerance();
                if (tolerance.has_value() && !(*tolerance >= 0.0)) {
                    throw std::invalid_argument(
                        resource.cost_order_source(Direction::backward) +
                        " gives a cost-order tolerance of " + number(*tolerance) +
                        ": a tolerance must be >= 0, or none (std::nullopt)");
                }
                tolerance_ = tolerance;
            }
            tolerance_read_ = true;
        }

        /// @brief @p value as a message shows it: six significant digits, an exponent when
        ///        needed (`1e-09`, not `0.000000`).
        [[nodiscard]] static std::string number(double value) {
            std::ostringstream out;
            out << value;
            return out.str();
        }

        /// @brief Throws: @p dominating dominates @p dominated although the promise said their
        ///        costs rule it out.
        [[noreturn]] void throw_broken_promise(const Label<ResourceType>& dominating,
                                               const Label<ResourceType>& dominated) const {
            std::string source = "the model's dominance function";
            if constexpr (requires { dominating.get_resource().cost_order_source(true); }) {
                source = dominating.get_resource().cost_order_source(Direction::backward);
            }
            throw std::logic_error(
                source + " gives a cost-order tolerance of " + number(*tolerance_) +
                ", but a label of cost " + number(dominating.get_cost()) +
                " dominates one of cost " + number(dominated.get_cost()) + " (" +
                (Direction::backward ? "check_back_dominance" : "check_dominance") +
                "): a dominance must reject a pair whose first label costs more than the "
                "second's cost + the tolerance");
        }

        /// @brief Throws: dominance key @p k refused a pair that dominates, which means the
        ///        composition's dominance does not need every component's although it says so.
        [[noreturn]] void throw_refused_dominance(size_t k) const {
            throw std::logic_error(
                "LabelList: dominance key component " + std::to_string(keys_.components()[k]) +
                " refused a pair that dominates" + (Direction::backward ? " backward" : "") +
                ": the composition's dominance function says it needs every component's "
                "dominance (requires_component_dominance), but it accepted a pair that "
                "component's dominance function refuses");
        }

        mutable detail::SpareNodes<Label<ResourceType>*>
            spare_;                   ///< the nodes the list no longer uses
        LabelOrder order_;            ///< the order the labels are kept in
        std::vector<Entry> entries_;  ///< in cost order: the labels, by cost, then storing order
        std::vector<typename Keys::Slots>
            key_slots_;  ///< in cost order with active keys: each entry's keys, at its position
        std::optional<double>
            tolerance_;                ///< in cost order: the promise read for this solve, if any
        bool tolerance_read_ = false;  ///< in cost order: whether a label was stored since clear
        mutable bool list_stale_ = false;  ///< in cost order: the list must be built again
        Keys keys_;                        ///< in cost order: the dominance keys, if any
};

}  // namespace rcspp
