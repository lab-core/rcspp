// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

// ArcEndpointsExtensionForm and DirectionalExtensionForm, tested as forms rather than through their
// users.
//
// A Side names two nodes, the one left and the one arrived at. The test double keeps both visible
// in its output, so a transposed make_side fails loudly.

#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <set>

#include "rcspp/rcspp.hpp"
#include "util/test_arc.hpp"

using namespace rcspp;  // NOLINT(google-build-using-namespace)

namespace arc_endpoints_extension_form_test {

// N_k = {100 + k} and the node left is {k}, so each half of a Side names its own node.
//
// `apply` narrows then unions -- the opposite of the real ng formula -- so both halves of the Side
// survive into the output. This tests the form's plumbing, not ng semantics.
class LabelledEndpoints
    : public Clonable<
          LabelledEndpoints,
          ArcEndpointsExtensionForm<SetResource<int>, ExtensionFunction<SetResource<int>>>,
          ExtensionFunction<SetResource<int>>> {
    protected:
        using Side = typename ArcEndpointsExtensionForm<SetResource<int>,
                                                        ExtensionFunction<SetResource<int>>>::Side;

        void apply(const SetResource<int>& resource, SetResource<int>* extended_resource,
                   const Side& side) const final {
            auto narrowed = resource.get_intersection(side.arrival_neighborhood->get_value());
            extended_resource->set_value(side.node_left->get_union(narrowed));
        }

        [[nodiscard]] Side make_side(size_t node_left_id, size_t node_arrived_id) const final {
            // A Side points at sets that outlive it; the double keeps them per node, as the real
            // functions do.
            auto& node_left = (*sets_)[static_cast<int>(node_left_id)];
            node_left.set_value(std::set<int>{static_cast<int>(node_left_id)});
            auto& arrival = (*sets_)[100 + static_cast<int>(node_arrived_id)];
            arrival.set_value(std::set<int>{100 + static_cast<int>(node_arrived_id)});
            return {.node_left = &node_left, .arrival_neighborhood = &arrival};
        }

    private:
        // std::map never moves its elements, so the pointers a Side holds stay valid; shared by
        // every clone, as a real function's per-node sets are.
        std::shared_ptr<std::map<int, SetResource<int>>> sets_ =
            std::make_shared<std::map<int, SetResource<int>>>();
};

}  // namespace arc_endpoints_extension_form_test

// Forward leaves the origin and arrives at the destination; backward is the mirror.
TEST(ArcEndpointsExtensionForm, ForwardLeavesTheOriginAndArrivesAtTheDestination) {
    arc_endpoints_extension_form_test::LabelledEndpoints proto;
    test_util::TestArc<SetResource<int>> fixture(/*origin_id=*/2, /*destination_id=*/7);
    auto fn = proto.create(fixture.arc);

    SetResource<int> in;
    in.set_value(std::set<int>{102, 107});
    const SetResource<int> ignored_arc_value;
    SetResource<int> out;

    // leaves 2, arrives at 7: ({102,107} n N_7={107}) u {2}
    fn->extend(in, ignored_arc_value, &out);
    EXPECT_EQ(out.get_value(), (std::set<int>{2, 107}));

    // leaves 7, arrives at 2: ({102,107} n N_2={102}) u {7}
    fn->extend_back(in, ignored_arc_value, &out);
    EXPECT_EQ(out.get_value(), (std::set<int>{7, 102}));
}

// The form ignores the arc's extender value in both directions: a value that would be visible if
// honoured is passed and must not appear.
TEST(ArcEndpointsExtensionForm, IgnoresTheArcValueInBothDirections) {
    arc_endpoints_extension_form_test::LabelledEndpoints proto;
    test_util::TestArc<SetResource<int>> fixture(/*origin_id=*/2, /*destination_id=*/7);
    auto fn = proto.create(fixture.arc);

    SetResource<int> in;
    in.set_value(std::set<int>{102, 107});
    SetResource<int> misleading;
    misleading.set_value(std::set<int>{42});
    SetResource<int> out;

    fn->extend(in, misleading, &out);
    EXPECT_EQ(out.get_value(), (std::set<int>{2, 107}));  // no 42

    fn->extend_back(in, misleading, &out);
    EXPECT_EQ(out.get_value(), (std::set<int>{7, 102}));  // no 42
}

// A marker declares a kind without finalising extend, so a marker-based class still writes its
// own.
TEST(DirectionalExtensionForm, DeclaresWithoutFinalisingExtend) {
    static_assert(DirectionalExtensionForm<ExtensionFunction<RealResource>,
                                           DirectionalResourceKind::Accumulate>::kind ==
                  DirectionalResourceKind::Accumulate);
    static_assert(DirectionalExtensionForm<ExtensionFunction<SetResource<int>>,
                                           DirectionalResourceKind::ArcValue>::kind ==
                  DirectionalResourceKind::ArcValue);

    // The declaration survives the trip through the form.
    EXPECT_EQ(UnionExtensionFunction<SetResource<int>>{}.directional_resource_kind(),
              DirectionalResourceKind::ArcValue);
    EXPECT_EQ(AdditionExtensionFunction<RealResource>{}.directional_resource_kind(),
              DirectionalResourceKind::Accumulate);
}

// The marker and the form declare different container kinds. A marker-declared container takes
// the arc's value, identical in both directions, so backward its memory includes its own node;
// only ArcEndpointsExtensionForm swaps the endpoint.
TEST(ArcEndpointsExtensionForm, DeclaresADifferentKindFromTheMarker) {
    static_assert(
        ArcEndpointsExtensionForm<SetResource<int>, ExtensionFunction<SetResource<int>>>::kind ==
        DirectionalResourceKind::ArcEndpoints);
    static_assert(
        ArcEndpointsExtensionForm<SetResource<int>, ExtensionFunction<SetResource<int>>>::kind !=
        DirectionalExtensionForm<ExtensionFunction<SetResource<int>>,
                                 DirectionalResourceKind::ArcValue>::kind);

    EXPECT_EQ(arc_endpoints_extension_form_test::LabelledEndpoints{}.directional_resource_kind(),
              DirectionalResourceKind::ArcEndpoints);
}
