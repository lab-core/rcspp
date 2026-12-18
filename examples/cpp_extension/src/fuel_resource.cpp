// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

// Example 2: a resource of an existing type (real) whose four functions are all new: the fuel
// a vehicle uses. In Python:
//
//     graph.add_real_resource(FuelExtension(2.0), FuelFeasibility(10.0), FuelCost(1.5),
//                             FuelDominance())

#include <rcspp/extension.hpp>

using rcspp::RealResource;

// Extension: the fuel used grows by factor times the arc's value.
class FuelExtension
    : public rcspp::Clonable<FuelExtension, rcspp::ExtensionFunction<RealResource>> {
    public:
        explicit FuelExtension(double factor) : factor_(factor) {}

        void extend(const RealResource& resource, const RealResource& arc,
                    RealResource* result) override {
            result->set_value(resource.get_value() + (factor_ * arc.get_value()));
        }

    private:
        double factor_;
};

// Feasibility: the fuel used stays within the tank.
class FuelFeasibility
    : public rcspp::Clonable<FuelFeasibility, rcspp::FeasibilityFunction<RealResource>> {
    public:
        explicit FuelFeasibility(double tank) : tank_(tank) {}

        auto is_feasible(const RealResource& resource) -> bool override {
            return resource.get_value() <= tank_;
        }

    private:
        double tank_;
};

// Cost: each unit of fuel costs a price.
class FuelCost : public rcspp::Clonable<FuelCost, rcspp::CostFunction<RealResource>> {
    public:
        explicit FuelCost(double price) : price_(price) {}

        auto get_cost(const RealResource& resource) const -> double override {
            return price_ * resource.get_value();
        }

    private:
        double price_;
};

// Dominance: less fuel used is better.
class FuelDominance
    : public rcspp::Clonable<FuelDominance, rcspp::DominanceFunction<RealResource>> {
    public:
        FuelDominance() = default;

        auto check_dominance(const RealResource& lhs, const RealResource& rhs) -> bool override {
            return lhs.get_value() <= rhs.get_value();
        }

        auto fast_check_dominance(const RealResource& lhs, const RealResource& rhs, double delta)
            -> bool override {
            return lhs.get_value() <= rhs.get_value() + delta;
        }
};

RCSPP_REGISTER_FUNCTION(FuelExtension, double);
RCSPP_REGISTER_FUNCTION(FuelFeasibility, double);
RCSPP_REGISTER_FUNCTION(FuelCost, double);
RCSPP_REGISTER_FUNCTION(FuelDominance);  // no constructor arguments
