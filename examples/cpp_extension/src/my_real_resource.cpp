// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// A resource function written in C++ and used from Python with rcspp's graphs.

#include <rcspp/extension.hpp>

// Extends a real resource by factor times the arc's value.
class MyRealResource
    : public rcspp::Clonable<MyRealResource, rcspp::ExtensionFunction<rcspp::RealResource>> {
    public:
        explicit MyRealResource(double factor) : factor_(factor) {}

        void extend(const rcspp::RealResource& resource, const rcspp::RealResource& arc,
                    rcspp::RealResource* result) override {
            result->set_value(resource.get_value() + (factor_ * arc.get_value()));
        }

    private:
        double factor_;
};

RCSPP_REGISTER_FUNCTION(MyRealResource, double);  // the constructor's argument types
