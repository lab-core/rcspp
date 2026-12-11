// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <list>
#include <memory>
#include <unordered_map>
#include <vector>

#include "rcspp/algorithm/direction.hpp"
#include "rcspp/algorithm/dominance_mask.hpp"
#include "rcspp/label/label.hpp"
#include "rcspp/label/label_list.hpp"

namespace rcspp {

/// @brief Bucket-partitioned label container with O(log B) lookup via binary search.
///
/// Labels are partitioned into buckets along the *bucket resource* axis; within
/// each bucket they are sorted by the *sort resource*.  This allows
/// - `remove_dominated_labels` to skip lower buckets entirely (a new label at
///   resource value v cannot dominate labels with bucket-resource < v - range),
/// - `is_dominated` to skip upper buckets (a stored label at resource value s
///   cannot dominate a new label with bucket-resource < s), and
/// - each bucket to apply an early-exit sort-resource check inside the inner loop.
///
/// ## Data structure choices
///
/// Bucket boundaries are stored in a `std::vector` for cache locality.  Binary
/// search (`find_first_not_after` / `find_first_before`) locates the relevant
/// bucket window in O(log B) instead of the O(B) linear scan a list would
/// require.
///
/// A hash map `begin_label_to_bucket_idx_` records, for each label that is
/// currently a bucket begin, its bucket index.  This makes `erase_label` O(1):
/// a single map lookup determines whether the erased label is a bucket boundary
/// and, if so, which bucket to update.  Without this map, `erase_label` would
/// need an O(B) `std::find_if` scan over all bucket begins.
///
/// ## Instrumentation
///
/// Both `remove_dominated_labels` and `is_dominated` accumulate counters for
/// total labels available and labels actually visited.  `print_labels` reports
/// both visit ratios so pruning efficiency can be compared symmetrically.
///
/// ## Adaptive bucket width
///
/// `bucket_width_` is fixed at construction.  `suggest_bucket_width(target_buckets)`
/// estimates the resource spread from the peak simultaneous bucket count and
/// returns a width calibrated for a chosen number of buckets.  Call it after a
/// warm-up phase and pass the result to the next `LabelBuckets` constructor to
/// improve bucket utilisation.
///
/// @tparam BucketResource Resource type used to partition labels into buckets.
/// @tparam SortResource   Resource type used to sort labels within a bucket.
/// @tparam ResourceType   Full composite resource type of the labels.
/// @tparam Direction      The direction policy supplying the dominance order.
///
/// @note A backward search with buckets keeps its labels in `with_direction<BackwardDirection>()`:
///       the same buckets, comparing backward (see @c detail::make_directed_container).
template <typename BucketResource, typename SortResource, typename ResourceType,
          typename Direction = ForwardDirection>
class LabelBuckets : public LabelList<ResourceType, Direction> {
        using LabelPosition = std::list<Label<ResourceType>*>::iterator;
        using BucketIdx = size_t;

        /// @brief The labels whose bucket resource lies in [lower_edge, lower_edge + range), in
        ///        sort-resource order, from @c begin to @c end in the list.
        ///
        /// The lower edge is a copy of the bucket resource of the label that opened the bucket,
        /// and it stays while the bucket lives. The first label is the first in sort-resource
        /// order, which may lie anywhere in the range: the edge never follows it. The skips of
        /// @ref is_dominated and @ref remove_dominated_labels rely on every label of a bucket
        /// lying in its range.
        template <class ComponentType>
        struct Bucket {
                Bucket(const LabelPosition& pos, const ComponentType& edge, double range)
                    : begin(pos),
                      end(std::next(pos)),
                      lower_edge(std::make_shared<const ComponentType>(edge)),
                      range(range) {}

                LabelPosition begin, end;
                /// Shared rather than held by value: a resource cannot be assigned, and the
                /// buckets' vector moves its elements by assignment.
                std::shared_ptr<const ComponentType> lower_edge;
                double range;

                /// @brief True when @p value is strictly before this bucket's range.
                [[nodiscard]] bool is_before_bucket(const ComponentType& value) const {
                    return !Direction::is_lower(*lower_edge, value);
                }

                /// @brief True when @p value is at or after the end of this bucket's range.
                [[nodiscard]] bool is_after_bucket(const ComponentType& value) const {
                    return Direction::is_lower(*lower_edge, value, -range);
                }

                /// @brief True when @p value falls within [lower_edge, lower_edge + range).
                [[nodiscard]] bool is_within_bucket(const ComponentType& value) const {
                    return !is_before_bucket(value) && !is_after_bucket(value);
                }

                void update_begin(const LabelPosition& new_begin) { begin = new_begin; }

                void update_end(const LabelPosition& new_end) { end = new_end; }
        };

    public:
        /// @brief Constructs a bucket container.
        ///
        /// @param bucket_width          Width of each bucket along the bucket resource axis.
        /// @param bucket_resource_index Index of the bucket resource in the composite resource.
        /// @param sort_resource_index   Index of the sort resource in the composite resource.
        LabelBuckets(size_t bucket_width, size_t bucket_resource_index, size_t sort_resource_index)
            : bucket_width_(bucket_width),
              bucket_resource_index_(bucket_resource_index),
              sort_resource_index_(sort_resource_index) {}

        /// @brief Returns an empty container with the same configuration.
        [[nodiscard]] LabelBuckets copy() const {
            return LabelBuckets(bucket_width_, bucket_resource_index_, sort_resource_index_);
        }

        /// @brief Removes every label and every bucket, and starts the statistics again: the
        ///        container is then as @ref copy makes it. It keeps its configuration.
        ///
        /// Unlike @c LabelList::clear, which it overrides, it frees the list's nodes: the buckets
        /// insert into the list directly, and would never reuse them.
        void clear() override {
            this->labels_.clear();
            buckets_.clear();
            begin_label_to_bucket_idx_.clear();
            num_rm_labels_ = 0;
            num_rm_visited_ = 0;
            num_dom_labels_ = 0;
            num_dom_visited_ = 0;
            max_live_buckets_ = 0;
        }

        /// @brief Returns an empty container with the same configuration that compares labels in
        ///        direction @p TargetDirection.
        ///
        /// A search in another direction keeps its labels in this copy (see
        /// @c detail::make_directed_container).
        ///
        /// @tparam TargetDirection The direction policy of the copy.
        template <class TargetDirection>
        [[nodiscard]] LabelBuckets<BucketResource, SortResource, ResourceType, TargetDirection>
        with_direction() const {
            return LabelBuckets<BucketResource, SortResource, ResourceType, TargetDirection>(
                bucket_width_,
                bucket_resource_index_,
                sort_resource_index_);
        }

        /// @brief Inserts @p label into the appropriate bucket (creating one if needed).
        ///
        /// The correct bucket is located in O(log B) via binary search; the label is
        /// then placed at its sorted position within the bucket in O(labels_per_bucket).
        ///
        /// @return Iterator to the newly inserted label.
        LabelPosition add_label(Label<ResourceType>* label) override {
            const auto& lbr = get_bucket_resource(*label);

            // O(log B): skip all "after" buckets whose range lies entirely below lbr.
            BucketIdx idx = find_first_not_after(lbr);

            while (idx < buckets_.size()) {
                if (buckets_[idx].is_before_bucket(lbr)) {
                    // lbr precedes this bucket's range — open a new bucket before it.
                    auto pos = this->labels_.insert(buckets_[idx].begin, label);
                    insert_bucket(idx, pos);
                    return pos;
                }
                // Within range: if the next bucket also claims lbr, prefer the later one.
                if (idx + 1 < buckets_.size() && !buckets_[idx + 1].is_before_bucket(lbr)) {
                    ++idx;
                    continue;
                }
                // Insert at the sort-resource-ordered position within this bucket.
                const auto& lsr = get_sort_resource(*label);
                auto it = buckets_[idx].begin;
                const auto bucket_end = buckets_[idx].end;
                while (it != bucket_end &&
                       Direction::template dominates<SortResource>(get_sort_resource(**it), lsr)) {
                    ++it;
                }
                auto pos = this->labels_.insert(it, label);
                if (it == buckets_[idx].begin) {
                    // The label comes first in sort order; the bucket keeps its lower edge.
                    update_bucket_begin(idx, pos);
                }
                return pos;
            }

            // lbr lies after all existing buckets — open a new one at the end.
            auto pos = this->labels_.insert(this->labels_.end(), label);
            insert_bucket(buckets_.size(), pos);
            return pos;
        }

        /// @brief Removes the label at @p pos in O(1).
        ///
        /// The `begin_label_to_bucket_idx_` map is consulted first: if the label is a
        /// bucket begin the bucket is updated or removed; otherwise only the label list
        /// is touched.
        void erase_label(const LabelPosition& pos) override {
            Label<ResourceType>* label = *pos;
            auto map_it = begin_label_to_bucket_idx_.find(label);

            auto it = this->labels_.erase(pos);  // pos is now invalid

            if (map_it == begin_label_to_bucket_idx_.end()) {
                return;  // Interior label: no bucket bookkeeping needed.
            }

            const BucketIdx idx = map_it->second;
            // Pass the captured pointer so helpers do not dereference the
            // now-invalid bucket begin iterator.
            if (it == buckets_[idx].end) {
                remove_bucket(idx, label);
            } else {
                update_bucket_begin(idx, it, label);
            }
        }

        /// @brief Marks and removes all labels dominated by @p label.
        ///
        /// Iterates upper buckets backward; stops as soon as a bucket is entirely
        /// "after" the new label (lower buckets cannot be dominated).  Within each
        /// bucket the sort-resource ordering provides an additional early exit.
        ///
        /// @return Number of labels removed.
        size_t remove_dominated_labels(const Label<ResourceType>& label) override {
            return remove_dominated_labels_with(
                label,
                [](const Label<ResourceType>& lhs, const Label<ResourceType>& rhs) {
                    return LabelBuckets::dominates(lhs, rhs);
                });
        }

        /// @brief Marks and removes all labels @p label dominates over the components @p mask
        ///        leaves in.
        ///
        /// It stops early in the same places as the exact test: it uses the bucket resource and
        /// the sort resource to skip the labels that cannot be dominated. If the mask leaves out
        /// the bucket or the sort resource, that shortcut may skip labels that @p label
        /// dominates over the components left in. Those labels are kept. So buckets drop fewer
        /// labels than a @c LabelList with the same mask, never more.
        ///
        /// @return Number of labels removed.
        size_t remove_dominated_labels(const Label<ResourceType>& label,
                                       const DominanceMask& mask) override {
            return remove_dominated_labels_with(
                label,
                [&mask](const Label<ResourceType>& lhs, const Label<ResourceType>& rhs) {
                    return LabelBuckets::dominates(lhs, rhs, mask);
                });
        }

        /// @brief Returns true if any stored label dominates @p label.
        ///
        /// Iterates lower buckets forward; stops at the first bucket that starts
        /// above the new label (upper buckets cannot dominate it).
        [[nodiscard]] bool is_dominated(const Label<ResourceType>& label) const override {
            return is_dominated_with(
                label,
                [](const Label<ResourceType>& lhs, const Label<ResourceType>& rhs) {
                    return LabelBuckets::dominates(lhs, rhs);
                });
        }

        /// @brief Returns true if any stored label dominates @p label over the components
        ///        @p mask leaves in.
        ///
        /// It stops early in the same places as the exact test. So, as in
        /// @ref remove_dominated_labels, if the mask leaves out the bucket or the sort resource,
        /// it may miss a label that dominates @p label, which is then kept.
        [[nodiscard]] bool is_dominated(const Label<ResourceType>& label,
                                        const DominanceMask& mask) const override {
            return is_dominated_with(
                label,
                [&mask](const Label<ResourceType>& lhs, const Label<ResourceType>& rhs) {
                    return LabelBuckets::dominates(lhs, rhs, mask);
                });
        }

        /// @brief Logs label list and bucket-efficiency statistics at TRACE level.
        void print_labels() const override {
            LabelList<ResourceType, Direction>::print_labels();
            const double rm_ratio =
                num_rm_labels_ == 0 ? 0.0 : static_cast<double>(num_rm_visited_) / num_rm_labels_;
            const double dom_ratio = num_dom_labels_ == 0
                                         ? 0.0
                                         : static_cast<double>(num_dom_visited_) / num_dom_labels_;
            LOG_TRACE("remove_dominated visit ratio: ", rm_ratio, "\n");
            LOG_TRACE("is_dominated     visit ratio: ", dom_ratio, "\n");
        }

        /// @brief Suggests a bucket width for a desired number of buckets.
        ///
        /// The estimate is derived from the peak simultaneous bucket count observed
        /// during the solve, which approximates the resource spread.  Call after a
        /// warm-up phase and pass the result to the next `LabelBuckets` constructor:
        ///
        /// ```cpp
        /// size_t better_width = container.suggest_bucket_width(50);
        /// auto next = LabelBuckets<BucketResource, SortResource, ResourceType>(
        ///     better_width, bucket_resource_index, sort_resource_index);
        /// ```
        ///
        /// @param target_buckets  Desired number of buckets in the next phase.
        /// @return Suggested bucket_width value (>= 1).
        [[nodiscard]] size_t suggest_bucket_width(size_t target_buckets) const {
            if (target_buckets == 0 || max_live_buckets_ == 0) {
                return bucket_width_;
            }
            const size_t estimated_span = max_live_buckets_ * bucket_width_;
            return std::max<size_t>(1, (estimated_span + target_buckets - 1) / target_buckets);
        }

    private:
        /// @brief @ref remove_dominated_labels, with @p dominates the test.
        template <typename DominatesCallable>
        size_t remove_dominated_labels_with(const Label<ResourceType>& label,
                                            const DominatesCallable& dominates) {
            if (buckets_.empty()) {
                return 0;
            }

            num_rm_labels_ += this->labels_.size();
            size_t removed = 0;
            const auto& lbr = get_bucket_resource(label);
            const auto& lsr = get_sort_resource(label);

            // O(log B): first bucket index potentially containing dominated labels.
            const BucketIdx first_idx = find_first_not_after(lbr);
            if (first_idx >= buckets_.size()) {
                return 0;
            }

            BucketIdx idx = buckets_.size();
            while (idx > first_idx) {
                --idx;

                auto label_it = buckets_[idx].end;
                bool reached_begin = false;
                while (!reached_begin) {
                    ++num_rm_visited_;
                    --label_it;
                    reached_begin = (label_it == buckets_[idx].begin);
                    auto* current = *label_it;
                    if (&label != current && dominates(label, *current)) {
                        current->dominated = true;
                        // Capture the begin pointer BEFORE erasing: the erase
                        // invalidates the stored bucket begin iterator.
                        Label<ResourceType>* begin_before_erase = reached_begin ? current : nullptr;
                        label_it = this->labels_.erase(label_it);
                        ++removed;
                        if (reached_begin) {
                            if (label_it == buckets_[idx].end) {
                                remove_bucket(idx, begin_before_erase);
                                break;  // Bucket gone; continue outer loop.
                            }
                            update_bucket_begin(idx, label_it, begin_before_erase);
                        }
                    } else if (!Direction::template dominates<SortResource>(
                                   lsr,
                                   get_sort_resource(*current))) {
                        // Sort-resource pruning: remaining labels cannot be dominated.
                        break;
                    }
                }
            }

            return removed;
        }

        /// @brief @ref is_dominated, with @p dominates the test.
        template <typename DominatesCallable>
        [[nodiscard]] bool is_dominated_with(const Label<ResourceType>& label,
                                             const DominatesCallable& dominates) const {
            if (buckets_.empty()) {
                return false;
            }

            num_dom_labels_ += this->labels_.size();
            const auto& lbr = get_bucket_resource(label);
            const auto& lsr = get_sort_resource(label);

            // O(log B): stop before the buckets whose lower edge exceeds lbr: all their labels do.
            const BucketIdx end_idx = find_first_before(lbr);

            for (BucketIdx idx = 0; idx < end_idx; ++idx) {
                const auto& bucket = buckets_[idx];
                for (auto it = bucket.begin; it != bucket.end; ++it) {
                    ++num_dom_visited_;
                    if (&label == *it) {
                        continue;
                    }
                    if (dominates(**it, label)) {
                        return true;
                    }
                    if (!Direction::template dominates<SortResource>(get_sort_resource(**it),
                                                                     lsr)) {
                        break;
                    }
                }
            }

            return false;
        }

        size_t bucket_width_;
        size_t bucket_resource_index_;
        size_t sort_resource_index_;
        std::vector<Bucket<Resource<BucketResource>>> buckets_;

        /// Maps each label that is currently a bucket begin to its bucket index.
        /// Maintained by insert_bucket / remove_bucket / update_bucket_begin so
        /// that erase_label can find the owning bucket in O(1).
        std::unordered_map<Label<ResourceType>*, size_t> begin_label_to_bucket_idx_;

        // remove_dominated_labels instrumentation.
        size_t num_rm_labels_{0};
        size_t num_rm_visited_{0};
        // is_dominated instrumentation (mutable: is_dominated is const).
        mutable size_t num_dom_labels_{0};
        mutable size_t num_dom_visited_{0};

        // Peak simultaneous bucket count; drives suggest_bucket_width().
        size_t max_live_buckets_{0};

        // ── Resource accessors ───────────────────────────────────────────────────

        [[nodiscard]] const Resource<BucketResource>& get_bucket_resource(
            const Label<ResourceType>& label) const {
            return get_resource<BucketResource>(label, bucket_resource_index_);
        }

        [[nodiscard]] const Resource<SortResource>& get_sort_resource(
            const Label<ResourceType>& label) const {
            return get_resource<SortResource>(label, sort_resource_index_);
        }

        template <class ComponentType>
        [[nodiscard]] static const Resource<ComponentType>& get_resource(
            const Label<ResourceType>& label, size_t resource_index) {
            return label.get_resource().template get_component<ComponentType>(resource_index);
        }

        // ── Binary search helpers ────────────────────────────────────────────────

        /// @brief Returns the first bucket index where `!is_after_bucket(v)`.
        ///
        /// `is_after_bucket(v)` is monotonically decreasing across the sorted
        /// bucket vector (true for low-index, false for high-index), so a standard
        /// lower-bound search locates the transition in O(log B).
        [[nodiscard]] BucketIdx find_first_not_after(const Resource<BucketResource>& v) const {
            BucketIdx lo = 0;
            BucketIdx hi = buckets_.size();
            while (lo < hi) {
                const BucketIdx mid = lo + ((hi - lo) / 2);
                if (buckets_[mid].is_after_bucket(v)) {
                    lo = mid + 1;
                } else {
                    hi = mid;
                }
            }
            return lo;
        }

        /// @brief Returns the first bucket index where `is_before_bucket(v)`.
        ///
        /// `is_before_bucket(v)` is monotonically increasing (false for low-index,
        /// true for high-index), so a standard lower-bound search applies.
        [[nodiscard]] BucketIdx find_first_before(const Resource<BucketResource>& v) const {
            BucketIdx lo = 0;
            BucketIdx hi = buckets_.size();
            while (lo < hi) {
                const BucketIdx mid = lo + ((hi - lo) / 2);
                if (buckets_[mid].is_before_bucket(v)) {
                    hi = mid;
                } else {
                    lo = mid + 1;
                }
            }
            return lo;
        }

        // ── Bucket maintenance ───────────────────────────────────────────────────

        /// @brief Inserts a new bucket at @p idx, shifting all later bucket indices. Its only label
        ///        is the one at @p begin, whose bucket resource becomes the bucket's lower edge.
        ///
        /// The `begin_label_to_bucket_idx_` map is updated (O(B)) before the vector
        /// insert so that all stored indices remain correct.
        void insert_bucket(BucketIdx idx, const LabelPosition& begin) {
            if (idx > 0) {
                buckets_[idx - 1].update_end(begin);
            }
            // Shift all map entries at index >= idx upward before the vector insert.
            for (auto& [lbl, bidx] : begin_label_to_bucket_idx_) {
                if (bidx >= idx) {
                    ++bidx;
                }
            }
            buckets_.emplace(buckets_.begin() + static_cast<std::ptrdiff_t>(idx),
                             begin,
                             get_bucket_resource(**begin),
                             bucket_width_);
            begin_label_to_bucket_idx_[*begin] = idx;

            if (buckets_.size() > max_live_buckets_) {
                max_live_buckets_ = buckets_.size();
            }
        }

        /// @brief Removes the bucket at @p idx, shifting all later bucket indices down.
        ///
        /// @param erased_begin  The label that WAS the bucket begin; pass when the
        ///                      corresponding list erase has already invalidated the
        ///                      stored iterator.  Pass nullptr when the iterator is
        ///                      still valid.
        void remove_bucket(BucketIdx idx, Label<ResourceType>* erased_begin = nullptr) {
            Label<ResourceType>* begin_label =
                (erased_begin != nullptr) ? erased_begin : *buckets_[idx].begin;
            begin_label_to_bucket_idx_.erase(begin_label);
            if (idx > 0) {
                buckets_[idx - 1].update_end(buckets_[idx].end);
            }
            buckets_.erase(buckets_.begin() + static_cast<std::ptrdiff_t>(idx));
            for (auto& [lbl, bidx] : begin_label_to_bucket_idx_) {
                if (bidx > idx) {
                    --bidx;
                }
            }
        }

        /// @brief Advances the begin of bucket @p idx to @p new_begin. The bucket keeps its lower
        ///        edge.
        ///
        /// @param erased_begin Old begin label when the old iterator has
        ///                     already been invalidated (see remove_bucket).
        ///                     Pass nullptr when the iterator is still valid.
        void update_bucket_begin(BucketIdx idx, const LabelPosition& new_begin,
                                 Label<ResourceType>* erased_begin = nullptr) {
            Label<ResourceType>* old_begin =
                (erased_begin != nullptr) ? erased_begin : *buckets_[idx].begin;
            begin_label_to_bucket_idx_.erase(old_begin);
            if (idx > 0) {
                buckets_[idx - 1].update_end(new_begin);
            }
            buckets_[idx].update_begin(new_begin);
            begin_label_to_bucket_idx_[*new_begin] = idx;
        }
};

}  // namespace rcspp
