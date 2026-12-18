// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// Example 1: one new function for an existing resource type. A real resource can use it as its
// extension function, with rcspp's built-in feasibility, cost and dominance functions.

#include <rcspp/extension.hpp>

// Extends a real resource by factor times the arc's value.
class ScaledAdditionExtensionFunction
    : public rcspp::Clonable<ScaledAdditionExtensionFunction,
                             rcspp::ExtensionFunction<rcspp::RealResource>> {
    public:
        explicit ScaledAdditionExtensionFunction(double factor) : factor_(factor) {}

        void extend(const rcspp::RealResource& resource, const rcspp::RealResource& arc,
                    rcspp::RealResource* result) override {
            result->set_value(resource.get_value() + (factor_ * arc.get_value()));
        }

        // A sum along the path: a backward or bidirectional solve may use it, and the default
        // extend_back (the same formula as extend) is correct. Without this, those solves refuse
        // the resource.
        [[nodiscard]] rcspp::DirectionalResourceKind directional_resource_kind() const override {
            return rcspp::DirectionalResourceKind::Accumulate;
        }

    private:
        double factor_;
};

RCSPP_REGISTER_FUNCTION(ScaledAdditionExtensionFunction, double);  // the constructor's arguments
