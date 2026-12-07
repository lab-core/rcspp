// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <memory>
#include <set>
#include <stdexcept>
#include <utility>

#include "rcspp/general/clonable.hpp"
#include "rcspp/resource/concrete/finite_state_machine.hpp"
#include "rcspp/resource/concrete/finite_state_resource.hpp"
#include "rcspp/resource/concrete/finite_state_reversal.hpp"
#include "rcspp/resource/functions/feasibility/feasibility_function.hpp"

namespace rcspp {

/// @brief A label is feasible while its machine's state is not dead (a forbidden move sends it to
///        @c FiniteStateMachine::kDead).
///
/// **The graph preprocessing** gets no test from it (@ref is_feasible_for_reduction accepts every
/// state): the preprocessing tests each arc from the states one arc from the nodes before it, and
/// a path may reach the arc in any other state, which the letter may not kill.
///
/// **Backward**, with the machine's @c FiniteStateReversal and the graph's sources: a backward
/// label holds the set of forward states that may read the rest of its path (with penalties, what
/// it owes from each; a state that may not read it owes infinity). It is feasible while the set is
/// not empty, and at a source while it holds state 0, where every forward path starts: a backward
/// label there is a finished path. A forward and a backward label join when the forward state is
/// in the backward set (@c JoinRule::Custom, an exact test). Without a reversal, no join rule
/// (@c JoinRule::Unspecified): a bidirectional solve refuses the resource.
///
/// The sources must be the graph's: a source left out accepts a backward path the machine rejects,
/// and a node listed that is not one loses paths through it.
class LiveStateFeasibilityFunction
    : public Clonable<LiveStateFeasibilityFunction, FeasibilityFunction<FiniteStateResource>> {
    public:
        /// @brief Forward only.
        LiveStateFeasibilityFunction() = default;

        /// @brief Read backward by @p reversal, @p sources being the graph's sources.
        ///
        /// @param reversal The machine's backward states; must not be null.
        /// @param sources  The graph's sources; must not be empty.
        /// @throws std::invalid_argument when @p reversal is null or @p sources is empty.
        LiveStateFeasibilityFunction(SharedFiniteStateReversal reversal, std::set<size_t> sources)
            : reversal_(std::move(reversal)),
              sources_(std::make_shared<const std::set<size_t>>(std::move(sources))) {
            if (reversal_ == nullptr) {
                throw std::invalid_argument(
                    "LiveStateFeasibilityFunction: the reversal must not be null");
            }
            if (sources_->empty()) {
                throw std::invalid_argument(
                    "LiveStateFeasibilityFunction: a backward reading needs the graph's sources");
            }
        }

        /// @brief Whether the state is not dead.
        ///
        /// @param resource The label's state.
        /// @return `true` unless the state is @c FiniteStateMachine::kDead.
        [[nodiscard]] auto is_feasible(const FiniteStateResource& resource) -> bool override {
            return resource.get_value() != FiniteStateMachine::kDead;
        }

        /// @brief The graph preprocessing's test: `true`. Whether a letter kills a state depends
        ///        on the state, and the states the preprocessing tests are not those of every
        ///        path, so testing them there would remove arcs that feasible paths take.
        ///
        /// @return `true`.
        [[nodiscard]] auto is_feasible_for_reduction(const FiniteStateResource& /*resource*/)
            -> bool override {
            return true;
        }

        /// @brief Whether a backward label's set is not empty, and holds state 0 at a source.
        ///
        /// @param resource The backward label's state (a backward state of the reversal).
        [[nodiscard]] auto is_back_feasible(const FiniteStateResource& resource) -> bool override {
            if (reversal_ == nullptr) {
                return is_feasible(resource);
            }
            if (resource.get_value() == FiniteStateMachine::kDead) {
                return false;
            }
            return !at_source_ || reversal_->contains(resource.get_value(), 0);
        }

        /// @brief Whether the forward state is in the backward set: the path the two labels form
        ///        reads the machine without dying.
        ///
        /// @param resource      The forward label's state.
        /// @param back_resource The backward label's state.
        [[nodiscard]] auto can_be_joined(const FiniteStateResource& resource,
                                         const FiniteStateResource& back_resource)
            -> bool override {
            return reversal_ != nullptr &&
                   reversal_->contains(back_resource.get_value(), resource.get_value());
        }

        /// @brief @c Custom with a reversal, @c Unspecified without.
        [[nodiscard]] auto join_rule() const -> JoinRule override {
            return reversal_ != nullptr ? JoinRule::Custom : JoinRule::Unspecified;
        }

        /// @brief The machine's backward states; null when read forward only.
        [[nodiscard]] auto reversal() const -> const SharedFiniteStateReversal& {
            return reversal_;
        }

    protected:
        /// @brief Whether this node is a source.
        void preprocess(size_t node_id) override {
            at_source_ = sources_ != nullptr && sources_->contains(node_id);
        }

    private:
        SharedFiniteStateReversal reversal_;
        std::shared_ptr<const std::set<size_t>> sources_;
        bool at_source_ = false;
};

}  // namespace rcspp
