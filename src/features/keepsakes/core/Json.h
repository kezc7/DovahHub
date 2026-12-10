// From DovahHeraldry (src/core/Json.h), same author and licence; only the namespace changed.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace keepsakes::json
{
    // A small JSON value for the page's requests and the co-save. Objects keep their keys sorted (std::map), which
    // is all the model needs; numbers are doubles.
    class Value
    {
    public:
        enum class Type
        {
            Null,
            Bool,
            Number,
            String,
            Array,
            Object,
        };

        Value() = default;
        static Value Boolean(bool a_v);
        static Value Num(double a_v);
        static Value Str(std::string a_v);
        static Value Arr();
        static Value Obj();

        Type Kind() const { return _type; }
        bool IsNull() const { return _type == Type::Null; }
        bool IsString() const { return _type == Type::String; }
        bool IsNumber() const { return _type == Type::Number; }
        bool IsBool() const { return _type == Type::Bool; }
        bool IsArray() const { return _type == Type::Array; }
        bool IsObject() const { return _type == Type::Object; }

        bool                         AsBool(bool a_default = false) const { return _type == Type::Bool ? _bool : a_default; }
        double                       AsNumber(double a_default = 0) const { return _type == Type::Number ? _number : a_default; }
        const std::string&           AsString() const;
        const std::vector<Value>&    Items() const;
        const std::map<std::string, Value, std::less<>>& Members() const;

        // object lookup; a null value when missing or not an object
        const Value& operator[](std::string_view a_key) const;
        // array element; a null value when out of range
        const Value& operator[](std::size_t a_index) const;
        std::size_t  Size() const;

        Value& Push(Value a_v);
        Value& Set(std::string a_key, Value a_v);

        std::string Dump() const;

    private:
        using Array = std::vector<Value>;
        using Object = std::map<std::string, Value, std::less<>>;

        Array&  MutableArray();
        Object& MutableObject();

        // containers sit behind pointers (a value can't hold its own type directly); copies share them until one is
        // changed
        Type                    _type = Type::Null;
        bool                    _bool = false;
        double                  _number = 0;
        std::string             _string;
        std::shared_ptr<Array>  _array;
        std::shared_ptr<Object> _object;
    };

    // nullopt for anything that isn't one whole JSON value (trailing text included); a_maxDepth guards nesting
    std::optional<Value> Parse(std::string_view a_text, int a_maxDepth = 32);

    std::string Escape(std::string_view a_text);
}
