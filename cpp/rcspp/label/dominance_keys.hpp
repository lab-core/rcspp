// Copyright (c) 2025 Laboratory for Combinatorial Optimization in Real-time Environment
// and contributors.
// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

#include "rcspp/label/label.hpp"
#include "rcspp/label/label_dominance.hpp"
#include "rcspp/resource/composition/functions/dominance/composition_dominance_function.hpp"
#include "rcspp/resource/concrete/functions/dominance/value_dominance_function.hpp"
#include "rcspp/resource/functions/cost/cost_function.hpp"
#include "rcspp/resource/functions/dominance/dominance_function.hpp"
#include "rcspp/resource/resource_traits.hpp"
#include "rcspp/utils/utils.hpp"

#ifndef RCSPP_MAX_DOMINANCE_KEYS
/// The most dominance keys a @c LabelList keeps (see @c rcspp::kMaxDominanceKeys).
#define RCSPP_MAX_DOMINANCE_KEYS 2
#endif

namespace rcspp {

/// @brief The most dominance keys a @c LabelList keeps: @c RCSPP_MAX_DOMINANCE_KEYS, 2 by default.
///        A list with keys holds, for each label, one 8-byte slot per key it can have.
inline constexpr size_t kMaxDominanceKeys = RCSPP_MAX_DOMINANCE_KEYS;
static_assert(kMaxDominanceKeys >= 1, "RCSPP_MAX_DOMINANCE_KEYS must be at least 1");

namespace detail {

/// @brief Whether a component value of type @p T fits in a dominance key: it is copied byte for
///        byte into an 8-byte slot and out of it, so it must be trivially copyable, at most 8
///        bytes, and default constructible. A @c NumericalResource fits; a set or a bitset, which
///        keeps its elements on the heap, does not.
template <typename T>
inline constexpr bool kFitsInDominanceKey =
    std::is_trivially_copyable_v<T> && sizeof(T) <= sizeof(std::uint64_t) &&
    std::is_default_constructible_v<T>;

/// @brief The dominance function that is exactly the AND of the components' dominances, for a
///        composition: @c CompositionDominanceFunction of the same types.
template <typename ResourceType>
struct ComponentWiseDominanceOf;

template <typename... ResourceTypes>
struct ComponentWiseDominanceOf<ResourceTypeComposition<ResourceTypes...>> {
        using type = CompositionDominanceFunction<ResourceTypes...>;
};

/// @brief The dominance keys of a @c LabelList in cost order: components whose values the list
///        keeps beside each label's cost, so as to refuse, without reading the labels, the pairs a
///        key component's own dominance refuses.
///
/// A key is a component number, numbered as @c AlgorithmBaseParams::dominance_ignored_components
/// numbers them: by type, in the order of the composition's types, then in registration order
/// within a type. The model names the components; it states no rule. The rule is the component's
/// own dominance function: a key holds a copy of the component's value, and the list asks the
/// node's function about two copies, @c check_dominance forward and @c check_back_dominance
/// backward. Any dominance function works, built-in or the model's own, as long as the component's
/// value fits in a key (@ref kFitsInDominanceKey).
///
/// **When it is exact.** A key refuses a pair only when the component's own dominance refuses it.
/// That is a refusal of the label's dominance when the composition's dominance needs every
/// component's: @c DominanceFunction::requires_component_dominance, which
/// @c CompositionDominanceFunction declares. When the composition's dominance says false, the keys
/// refuse nothing and every pair is compared in full. Every label at a node reaches the node's own
/// function objects (the label factory resets a label's resource from the node's), so the
/// function a key calls is the one the full comparison would call.
///
/// **What is bound when.** The keys are bound when the first label is stored after the list is
/// cleared: each key's component is found, its function object kept, and the keys turned on or off.
///
/// **How a key calls the function.** A key on an exact @c ValueDominanceFunction runs that
/// function's own @c check_dominance, called without the vtable; a key on any other function calls
/// it through the vtable. When the list has at most two keys, all on @c ValueDominanceFunction, a
/// scan picks the code for their value types once, when it starts (@ref with_test).
///
/// **After a key pass.** When the composition's dominance is exactly @c
/// CompositionDominanceFunction (the AND of the components', nothing more), a pair the keys let
/// through is compared on the other components only: a key is the component's own test, on the same
/// values, so the component would pass again. They are tested in the composition's order, those
/// whose cost is their value
/// (@c CostKind::Value) last, each reached directly by its type and index. Under any other
/// composition dominance, the pair is compared in full.
///
/// Built with @c RCSPP_VERIFY_COST_ORDER (@c kVerifyCostOrder), the list compares every pair a key
/// refuses in full, and every pair compared on the other components only, and throws
/// @c std::logic_error on a difference; it also checks that every label stored reaches the key's
/// function object.
///
/// @tparam ResourceType The labels' resource type: a composition, for a list with keys.
/// @tparam Direction    The list's direction policy.
template <class ResourceType, class Direction>
class DominanceKeys {
        static constexpr bool kComposed =
            // NOLINTNEXTLINE(whitespace/newline): a one-line requires expression
            requires(const Label<ResourceType>& label) { label.get_resource().get_components(); };

        /// The composition's tuple of vectors of components, one vector per resource type.
        template <typename R = ResourceType>
        using ComponentsOf = std::remove_cvref_t<
            decltype(std::declval<const Label<R>&>().get_resource().get_components())>;

        /// The value type of the components of type @p Type.
        template <typename Components, size_t Type>
        using ValueOf = std::remove_cvref_t<
            decltype(std::get<Type>(std::declval<const Components&>())[0]->get_value())>;

        static constexpr signed char kNotBuiltIn = -1;

    public:
        /// One label's keys: the bytes of each key component's value, 0 in the slots no key uses.
        using Slots = std::array<std::uint64_t, kMaxDominanceKeys>;

        DominanceKeys() = default;

        /// @param components The key components, tested in this order.
        /// @throws std::invalid_argument on more than @ref kMaxDominanceKeys components, or a
        ///         component named twice.
        explicit DominanceKeys(std::vector<size_t> components)
            : components_(std::move(components)) {
            if (components_.size() > kMaxDominanceKeys) {
                throw std::invalid_argument("LabelList: " + std::to_string(components_.size()) +
                                            " dominance keys, at most " +
                                            std::to_string(kMaxDominanceKeys) +
                                            " (RCSPP_MAX_DOMINANCE_KEYS)");
            }
            for (size_t k = 0; k < components_.size(); ++k) {
                for (size_t j = 0; j < k; ++j) {
                    if (components_[j] == components_[k]) {
                        throw std::invalid_argument("LabelList: dominance key component " +
                                                    std::to_string(components_[k]) +
                                                    " is named twice");
                    }
                }
            }
        }

        /// @brief The key components, in the order they are tested.
        [[nodiscard]] const std::vector<size_t>& components() const { return components_; }

        /// @brief The number of keys.
        [[nodiscard]] size_t size() const { return components_.size(); }

        /// @brief Whether the keys were bound since the last @ref unbind.
        [[nodiscard]] bool bound() const { return bound_; }

        /// @brief Whether the keys refuse pairs: there are keys, they are bound, and the
        ///        composition's dominance needs every component's.
        [[nodiscard]] bool active() const { return active_; }

        /// @brief Forgets the bound functions: the next label stored binds the keys again.
        void unbind() {
            bound_ = false;
            active_ = false;
        }

        /// @brief Binds the keys to the components of @p label, the first label stored since
        ///        @ref unbind: finds each key's component, keeps its dominance function, and turns
        ///        the keys on when the composition's dominance needs every component's.
        ///
        /// @throws std::invalid_argument when the labels' resource is not a composition, when a key
        ///         names a component the model does not have, or one whose value does not fit in a
        ///         key.
        void bind(const Label<ResourceType>& label) {
            if constexpr (!kComposed) {
                throw std::invalid_argument(
                    "LabelList: dominance keys need a composition of resources");
            } else {
                const auto& resource = label.get_resource();
                const auto& components = resource.get_components();
                constexpr size_t kTypes = std::tuple_size_v<ComponentsOf<>>;
                locate(components, std::make_index_sequence<kTypes>{});
                built_in_ = size() <= 2;
                for (size_t k = 0; k < size(); ++k) {
                    bind_key(components, k, std::make_index_sequence<kTypes>{});
                    built_in_ = built_in_ && built_in_type_[k] != kNotBuiltIn;
                }
                const auto& dominance = *resource.get_dominance_function();
                active_ = dominance.requires_component_dominance();
                skip_ =
                    active_ && typeid(dominance) ==
                                   typeid(typename ComponentWiseDominanceOf<ResourceType>::type);
                if (skip_) {
                    build_rest(components, std::make_index_sequence<kTypes>{});
                }
                bound_ = true;
            }
        }

        /// @brief @p label's keys: the bytes of each key component's value.
        [[nodiscard]] Slots read(const Label<ResourceType>& label) const {
            Slots slots{};
            if constexpr (kComposed) {
                const auto& components = label.get_resource().get_components();
                for (size_t k = 0; k < size(); ++k) {
                    slots[k] =
                        read_slot(components,
                                  k,
                                  std::make_index_sequence<std::tuple_size_v<ComponentsOf<>>>{});
                }
            }
            return slots;
        }

        /// @brief Runs @p body with the scan's key test, and returns what it returns.
        ///
        /// The test is called as `test(k, lhs, rhs)`: whether key @c k lets the label whose key
        /// holds @p lhs dominate the one whose key holds @p rhs, in the list's direction. When the
        /// list has at most two keys, all on @c ValueDominanceFunction, the test runs those
        /// functions' own code for the keys' value types, picked here once for the whole scan;
        /// otherwise each key calls its function through the vtable.
        template <typename Body>
        auto with_test(const Body& body) const {
            const VirtualTest generic{this};
            if constexpr (kComposed) {
                if (built_in_) {
                    std::optional<decltype(body(generic))> result;
                    pick_built_in(body,
                                  result,
                                  std::make_index_sequence<std::tuple_size_v<ComponentsOf<>>>{});
                    if (result.has_value()) {
                        return *result;
                    }
                }
            }
            return body(generic);
        }

        /// @brief Whether @p lhs dominates @p rhs, a pair the keys let through: on the components
        ///        the keys did not test when the composition's dominance is exactly the AND of the
        ///        components', in full otherwise.
        [[nodiscard]] bool dominates_after_keys(const Label<ResourceType>& lhs,
                                                const Label<ResourceType>& rhs) const {
            if constexpr (kComposed) {
                if (skip_) {
                    const bool result = rest_dominates(lhs, rhs);
                    if constexpr (kVerifyCostOrder) {
                        if (result != label_dominates<Direction>(lhs, rhs)) {
                            throw std::logic_error(
                                "LabelList: comparing a pair on the components the dominance keys "
                                "did not test gave another result than the full comparison");
                        }
                    }
                    return result;
                }
            }
            return label_dominates<Direction>(lhs, rhs);
        }

    private:
        /// The test through the vtable, for any key.
        struct VirtualTest {
                const DominanceKeys* keys;

                bool operator()(size_t k, std::uint64_t lhs, std::uint64_t rhs) const {
                    return keys->virtual_test_[k](keys->function_[k], lhs, rhs);
                }
        };

        /// @p T's value out of a key's bytes.
        template <typename T>
        static T from_slot(std::uint64_t slot) {
            T value;
            std::memcpy(static_cast<void*>(&value), &slot, sizeof(T));
            return value;
        }

        /// @brief A key's test through the vtable: the function's @c check_dominance forward, its
        ///        @c check_back_dominance backward.
        template <typename T>
        static bool test_virtual(void* function, std::uint64_t lhs, std::uint64_t rhs) {
            auto& dominance = *static_cast<DominanceFunction<T>*>(function);
            if constexpr (Direction::backward) {
                return dominance.check_back_dominance(from_slot<T>(lhs), from_slot<T>(rhs));
            } else {
                return dominance.check_dominance(from_slot<T>(lhs), from_slot<T>(rhs));
            }
        }

        /// @brief A key's test on an exact @c ValueDominanceFunction: its own @c check_dominance,
        ///        called without the vtable, with the arguments swapped backward when the function
        ///        reverses its backward comparison, as its inherited @c check_back_dominance does.
        template <typename T>
        struct ValueTest {
                ValueDominanceFunction<T>* function;
                bool swap;

                bool operator()(std::uint64_t lhs, std::uint64_t rhs) const {
                    const T lhs_value = from_slot<T>(lhs);
                    const T rhs_value = from_slot<T>(rhs);
                    return swap ? function->ValueDominanceFunction<T>::check_dominance(rhs_value,
                                                                                       lhs_value)
                                : function->ValueDominanceFunction<T>::check_dominance(lhs_value,
                                                                                       rhs_value);
                }
        };

        /// The test of a scan whose keys are all on @c ValueDominanceFunction, of value types
        /// @p T0 and @p T1 (the same function twice with one key).
        template <typename T0, typename T1>
        struct BuiltInTest {
                ValueTest<T0> first;
                ValueTest<T1> second;

                bool operator()(size_t k, std::uint64_t lhs, std::uint64_t rhs) const {
                    return k == 0 ? first(lhs, rhs) : second(lhs, rhs);
                }
        };

        /// The built-in test of key @p k. Its function was stored as a @c DominanceFunction<T>*,
        /// so it is converted back to that type before the downcast.
        template <typename T>
        [[nodiscard]] ValueTest<T> value_test(size_t k) const {
            auto* function = static_cast<DominanceFunction<T>*>(function_[k]);
            return ValueTest<T>{static_cast<ValueDominanceFunction<T>*>(function),
                                Direction::backward && reversed_[k]};
        }

        /// Runs @p body with the built-in test of the keys' value types, into @p result.
        template <typename Body, typename Result, size_t... Types>
        void pick_built_in(const Body& body, std::optional<Result>& result,
                           std::index_sequence<Types...> /*types*/) const {
            using Components = ComponentsOf<>;
            const size_t second_key = size() > 1 ? 1 : 0;
            const auto first = [&]<size_t A>() {
                using T0 = ValueOf<Components, A>;
                if constexpr (is_numerical_resource_v<T0> && kFitsInDominanceKey<T0>) {
                    if (static_cast<size_t>(built_in_type_[0]) != A) {
                        return;
                    }
                    const auto second = [&]<size_t B>() {
                        using T1 = ValueOf<Components, B>;
                        if constexpr (is_numerical_resource_v<T1> && kFitsInDominanceKey<T1>) {
                            if (static_cast<size_t>(built_in_type_[second_key]) != B) {
                                return;
                            }
                            result = body(
                                BuiltInTest<T0, T1>{value_test<T0>(0), value_test<T1>(second_key)});
                        }
                    };  // NOLINT(readability/braces): a template lambda, which cpplint reads as a
                        // block
                    (second.template operator()<Types>(), ...);
                }
            };  // NOLINT(readability/braces): a template lambda, which cpplint reads as a block
            (first.template operator()<Types>(), ...);
        }

        /// Finds each key's type and index from its component number.
        template <typename Components, size_t... Types>
        void locate(const Components& components, std::index_sequence<Types...> /*types*/) {
            const std::array<size_t, sizeof...(Types)> sizes{std::get<Types>(components).size()...};
            size_t total = 0;
            for (const size_t count : sizes) {
                total += count;
            }
            for (size_t k = 0; k < size(); ++k) {
                size_t index = components_[k];
                size_t type = 0;
                while (type < sizes.size() && index >= sizes[type]) {
                    index -= sizes[type];
                    ++type;
                }
                if (type == sizes.size()) {
                    throw std::invalid_argument(
                        "LabelList: dominance key component " + std::to_string(components_[k]) +
                        ", but the model has " + std::to_string(total) +
                        " component(s), numbered from 0 in the order of the composition's types, "
                        "then registration order within a type");
                }
                type_[k] = type;
                index_[k] = index;
            }
        }

        /// Keeps key @p k's dominance function, its test through the vtable, whether it is an
        /// exact @c ValueDominanceFunction, and whether it reverses its backward comparison.
        template <typename Components, size_t... Types>
        void bind_key(const Components& components, size_t k,
                      std::index_sequence<Types...> /*types*/) {
            const auto bind = [&]<size_t Type>() {
                if (Type != type_[k]) {
                    return;
                }
                using T = ValueOf<Components, Type>;
                if constexpr (kFitsInDominanceKey<T>) {
                    DominanceFunction<T>* function =
                        std::get<Type>(components)[index_[k]]->get_dominance_function();
                    function_[k] = function;
                    virtual_test_[k] = &test_virtual<T>;
                    reversed_[k] = function->is_back_dominance_reversed();
                    built_in_type_[k] = kNotBuiltIn;
                    if constexpr (is_numerical_resource_v<T>) {
                        if (typeid(*function) == typeid(ValueDominanceFunction<T>)) {
                            built_in_type_[k] = static_cast<signed char>(Type);
                        }
                    }
                } else {
                    throw std::invalid_argument(
                        "LabelList: dominance key component " + std::to_string(components_[k]) +
                        " holds a " + short_type_name<T>() +
                        ", which does not fit in a key: a key holds a trivially copyable value of "
                        "at most 8 bytes, such as a NumericalResource");
                }
            };  // NOLINT(readability/braces): a template lambda, which cpplint reads as a block
            (bind.template operator()<Types>(), ...);
        }

        /// The bytes of key @p k's component value among @p components.
        template <typename Components, size_t... Types>
        std::uint64_t read_slot(const Components& components, size_t k,
                                std::index_sequence<Types...> /*types*/) const {
            std::uint64_t slot = 0;
            const auto read = [&]<size_t Type>() {
                using T = ValueOf<Components, Type>;
                if constexpr (kFitsInDominanceKey<T>) {
                    if (Type != type_[k]) {
                        return;
                    }
                    const auto& component = *std::get<Type>(components)[index_[k]];
                    if constexpr (kVerifyCostOrder) {
                        if (static_cast<const void*>(component.get_dominance_function()) !=
                            function_[k]) {
                            throw std::logic_error(
                                "LabelList: two labels at one node reach different dominance "
                                "functions for dominance key component " +
                                std::to_string(components_[k]));
                        }
                    }
                    std::memcpy(&slot, static_cast<const void*>(&component.get_value()), sizeof(T));
                }
            };  // NOLINT(readability/braces): a template lambda, which cpplint reads as a block
            (read.template operator()<Types>(), ...);
            return slot;
        }

        /// Lists the components the keys do not cover, in the composition's order, those whose
        /// cost is their value last.
        template <typename Components, size_t... Types>
        void build_rest(const Components& components, std::index_sequence<Types...> /*types*/) {
            rest_.clear();
            std::vector<std::pair<size_t, size_t>> costs;
            const auto add = [&]<size_t Type>() {
                const auto& of_type = std::get<Type>(components);
                for (size_t index = 0; index < of_type.size(); ++index) {
                    bool keyed = false;
                    for (size_t k = 0; k < size(); ++k) {
                        keyed = keyed || (type_[k] == Type && index_[k] == index);
                    }
                    if (keyed) {
                        continue;
                    }
                    (of_type[index]->cost_kind() == CostKind::Value ? costs : rest_)
                        .emplace_back(Type, index);
                }
            };  // NOLINT(readability/braces): a template lambda, which cpplint reads as a block
            (add.template operator()<Types>(), ...);
            rest_.insert(rest_.end(), costs.begin(), costs.end());
        }

        /// Whether every component in @c rest_ of @p lhs dominates that of @p rhs.
        [[nodiscard]] bool rest_dominates(const Label<ResourceType>& lhs,
                                          const Label<ResourceType>& rhs) const {
            const auto& lhs_components = lhs.get_resource().get_components();
            const auto& rhs_components = rhs.get_resource().get_components();
            for (const auto& [type, index] : rest_) {
                if (!component_dominates(
                        lhs_components,
                        rhs_components,
                        type,
                        index,
                        std::make_index_sequence<std::tuple_size_v<ComponentsOf<>>>{})) {
                    return false;
                }
            }
            return true;
        }

        /// Whether component @p index of type @p type of @p lhs dominates that of @p rhs, in the
        /// list's direction.
        template <typename Components, size_t... Types>
        static bool component_dominates(const Components& lhs, const Components& rhs, size_t type,
                                        size_t index, std::index_sequence<Types...> /*types*/) {
            bool result = true;
            const auto test = [&]<size_t Type>() {
                if (Type != type) {
                    return false;
                }
                const auto& lhs_component = *std::get<Type>(lhs)[index];
                const auto& rhs_component = *std::get<Type>(rhs)[index];
                if constexpr (Direction::backward) {
                    result = lhs_component.back_dominates(rhs_component);
                } else {
                    result = lhs_component <= rhs_component;
                }
                return true;
            };  // NOLINT(readability/braces): a template lambda, which cpplint reads as a block
            static_cast<void>((test.template operator()<Types>() || ...));
            return result;
        }

        std::vector<size_t> components_;                ///< the key components, by component number
        std::array<size_t, kMaxDominanceKeys> type_{};  ///< each key's resource type
        std::array<size_t, kMaxDominanceKeys> index_{};    ///< each key's index within its type
        std::array<void*, kMaxDominanceKeys> function_{};  ///< each key's DominanceFunction<T>*
        std::array<bool (*)(void*, std::uint64_t, std::uint64_t), kMaxDominanceKeys>
            virtual_test_{};  ///< each key's test through the vtable
        std::array<signed char, kMaxDominanceKeys>
            built_in_type_{};  ///< the type of a key on an exact ValueDominanceFunction, or -1
        std::array<bool, kMaxDominanceKeys> reversed_{};  ///< whether it reverses backward
        std::vector<std::pair<size_t, size_t>> rest_;     ///< the components left after a key pass
        bool bound_ = false;                              ///< whether the keys are bound
        bool active_ = false;                             ///< whether the keys refuse pairs
        bool built_in_ = false;  ///< whether a scan picks the built-in test
        bool skip_ = false;      ///< whether a pair the keys pass is compared on rest_ only
};

}  // namespace detail

}  // namespace rcspp
