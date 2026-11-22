#pragma once
// DHUB-148: reading an object's fields without exceptions. nlohmann's value(key, default) throws type_error when the key
// is there with another type (null included) or when the value isn't an object at all, and an exception that leaves a
// page call, the API or a load stops it half way. These give the default instead.
//
//   Value(json, "key", std::string())   a string, else the default
//   Value(json, "key", false)           a boolean, else the default
//   Value(json, "key", 0) / 0u / 0.0    a number (or a boolean, as 1 or 0, like the library), else the default; an
//                                       integer from a fractional number is truncated, one outside the type's range (or
//                                       NaN, infinity) gives the default
//   Value(json, "key", Json())          the field whatever its type, else the default
//
// No game types here, so tests/json-read.cpp checks them.
#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>

#include "third_party/nlohmann/json.hpp"

namespace DovahHub::JsonRead
{
    // The field, or null when the value isn't an object or has no such key.
    inline const nlohmann::json* Field(const nlohmann::json& a_object, std::string_view a_key)
    {
        if (!a_object.is_object()) return nullptr;
        const auto it = a_object.find(a_key);
        return it == a_object.end() ? nullptr : &*it;
    }

    inline std::string Value(const nlohmann::json& a_object, std::string_view a_key, const std::string& a_default)
    {
        const auto* field = Field(a_object, a_key);
        return field && field->is_string() ? field->get<std::string>() : a_default;
    }

    inline std::string Value(const nlohmann::json& a_object, std::string_view a_key, const char* a_default)
    {
        return Value(a_object, a_key, std::string(a_default ? a_default : ""));
    }

    inline bool Value(const nlohmann::json& a_object, std::string_view a_key, bool a_default)
    {
        const auto* field = Field(a_object, a_key);
        return field && field->is_boolean() ? field->get<bool>() : a_default;
    }

    template <class T>
        requires(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>)
    T Value(const nlohmann::json& a_object, std::string_view a_key, T a_default)
    {
        const auto* field = Field(a_object, a_key);
        if (field && field->is_boolean()) return static_cast<T>(field->get<bool>() ? 1 : 0);  // as the library converts
        if (!field || !field->is_number()) return a_default;
        if constexpr (std::is_floating_point_v<T>) {
            const double value = field->get<double>();
            const bool fits = std::isfinite(value) && std::fabs(value) <= static_cast<double>((std::numeric_limits<T>::max)());
            return fits ? static_cast<T>(value) : a_default;
        } else {
            if (field->is_number_unsigned()) {
                const auto value = field->get<std::uint64_t>();
                return value <= static_cast<std::uint64_t>((std::numeric_limits<T>::max)()) ? static_cast<T>(value) : a_default;
            }
            if (field->is_number_integer()) {
                const auto value = field->get<std::int64_t>();
                if constexpr (std::is_unsigned_v<T>) {
                    return value >= 0 && static_cast<std::uint64_t>(value) <= static_cast<std::uint64_t>((std::numeric_limits<T>::max)()) ?
                               static_cast<T>(value) : a_default;
                } else {
                    return value >= static_cast<std::int64_t>((std::numeric_limits<T>::min)()) &&
                                   value <= static_cast<std::int64_t>((std::numeric_limits<T>::max)()) ?
                               static_cast<T>(value) : a_default;
                }
            }
            const double value = std::trunc(field->get<double>());
            if (!std::isfinite(value) || value < static_cast<double>((std::numeric_limits<T>::min)()) ||
                value > static_cast<double>((std::numeric_limits<T>::max)())) {
                return a_default;
            }
            return static_cast<T>(value);
        }
    }

    // The field as it is (any type, as nlohmann's own value() gives for a json default), else the default. Callers check
    // the type they need; this only saves the throw when the value isn't an object.
    inline nlohmann::json Value(const nlohmann::json& a_object, std::string_view a_key, const nlohmann::json& a_default)
    {
        const auto* field = Field(a_object, a_key);
        return field ? *field : a_default;
    }

    // An array field, or null.
    inline const nlohmann::json* Array(const nlohmann::json& a_object, std::string_view a_key)
    {
        const auto* field = Field(a_object, a_key);
        return field && field->is_array() ? field : nullptr;
    }

    // An object field, or null.
    inline const nlohmann::json* Object(const nlohmann::json& a_object, std::string_view a_key)
    {
        const auto* field = Field(a_object, a_key);
        return field && field->is_object() ? field : nullptr;
    }
}
