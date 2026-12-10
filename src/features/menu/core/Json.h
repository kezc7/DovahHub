#pragma once
// A small JSON value: enough to read Magelight manifests and dovahmenu.json files and to write the
// entry list for the hub page. No dependencies.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace DovahMenu::Core
{
    class Json
    {
    public:
        enum class Type
        {
            Null,
            Bool,
            Number,
            String,
            Array,
            Object
        };

        using Array = std::vector<Json>;
        using Object = std::map<std::string, Json>;

        Json() = default;
        Json(std::nullptr_t) {}
        Json(bool a_value) : m_type(Type::Bool), m_bool(a_value) {}
        Json(double a_value) : m_type(Type::Number), m_number(a_value) {}
        Json(int a_value) : m_type(Type::Number), m_number(a_value) {}
        Json(std::uint32_t a_value) : m_type(Type::Number), m_number(a_value) {}
        Json(std::string a_value) : m_type(Type::String), m_string(std::move(a_value)) {}
        Json(const char* a_value) : m_type(Type::String), m_string(a_value ? a_value : "") {}
        Json(std::string_view a_value) : m_type(Type::String), m_string(a_value) {}
        Json(Array a_value) : m_type(Type::Array), m_array(std::move(a_value)) {}
        Json(Object a_value) : m_type(Type::Object), m_object(std::move(a_value)) {}

        Type type() const { return m_type; }
        bool isNull() const { return m_type == Type::Null; }
        bool isBool() const { return m_type == Type::Bool; }
        bool isNumber() const { return m_type == Type::Number; }
        bool isString() const { return m_type == Type::String; }
        bool isArray() const { return m_type == Type::Array; }
        bool isObject() const { return m_type == Type::Object; }

        bool asBool(bool a_default = false) const { return isBool() ? m_bool : a_default; }
        double asNumber(double a_default = 0.0) const { return isNumber() ? m_number : a_default; }
        const std::string& asString() const { return m_string; }
        const Array& asArray() const { return m_array; }
        const Object& asObject() const { return m_object; }
        Array& asArray() { return m_array; }
        Object& asObject() { return m_object; }

        // Object member lookup; a Null value when absent or not an object.
        const Json& operator[](std::string_view a_key) const;
        bool has(std::string_view a_key) const { return isObject() && m_object.find(std::string(a_key)) != m_object.end(); }

        // A string member, or a number member spelt out ("hotkey": 199 -> "199"), else the default.
        std::string text(std::string_view a_key, std::string_view a_default = "") const;

        // Parse; nullopt with an error message on malformed input.
        static std::optional<Json> Parse(std::string_view a_text, std::string* a_error = nullptr);

        // Serialise. Compact; strings are escaped so the output is also a valid JS literal
        // (U+2028/U+2029 escaped).
        std::string dump() const;

    private:
        void dumpTo(std::string& a_out) const;

        Type m_type = Type::Null;
        bool m_bool = false;
        double m_number = 0.0;
        std::string m_string;
        Array m_array;
        Object m_object;
    };
}
