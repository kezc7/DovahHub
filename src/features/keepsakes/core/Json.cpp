#include "core/Json.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace keepsakes::json
{
    namespace
    {
        const Value&                                          NullValue() { static const Value v; return v; }
        const std::string&                                    EmptyString() { static const std::string s; return s; }
        const std::vector<Value>&                             EmptyArray() { static const std::vector<Value> a; return a; }
        const std::map<std::string, Value, std::less<>>&      EmptyObject() { static const std::map<std::string, Value, std::less<>> o; return o; }

        struct Parser
        {
            std::string_view text;
            std::size_t      at = 0;
            int              maxDepth;

            void Skip()
            {
                while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r' || text[at] == '\n')) ++at;
            }

            bool Literal(std::string_view a_word)
            {
                if (text.substr(at, a_word.size()) != a_word) return false;
                at += a_word.size();
                return true;
            }

            static void AppendUtf8(std::string& a_out, std::uint32_t a_cp)
            {
                if (a_cp < 0x80) a_out += static_cast<char>(a_cp);
                else if (a_cp < 0x800) {
                    a_out += static_cast<char>(0xC0 | (a_cp >> 6));
                    a_out += static_cast<char>(0x80 | (a_cp & 0x3F));
                } else if (a_cp < 0x10000) {
                    a_out += static_cast<char>(0xE0 | (a_cp >> 12));
                    a_out += static_cast<char>(0x80 | ((a_cp >> 6) & 0x3F));
                    a_out += static_cast<char>(0x80 | (a_cp & 0x3F));
                } else {
                    a_out += static_cast<char>(0xF0 | (a_cp >> 18));
                    a_out += static_cast<char>(0x80 | ((a_cp >> 12) & 0x3F));
                    a_out += static_cast<char>(0x80 | ((a_cp >> 6) & 0x3F));
                    a_out += static_cast<char>(0x80 | (a_cp & 0x3F));
                }
            }

            std::optional<std::uint32_t> Hex4()
            {
                if (at + 4 > text.size()) return std::nullopt;
                std::uint32_t v = 0;
                for (int i = 0; i < 4; ++i) {
                    const char c = text[at++];
                    v <<= 4;
                    if (c >= '0' && c <= '9') v |= c - '0';
                    else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
                    else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
                    else return std::nullopt;
                }
                return v;
            }

            std::optional<std::string> String()
            {
                if (at >= text.size() || text[at] != '"') return std::nullopt;
                ++at;
                std::string out;
                while (at < text.size()) {
                    const char c = text[at++];
                    if (c == '"') return out;
                    if (static_cast<unsigned char>(c) < 0x20) return std::nullopt;
                    if (c != '\\') {
                        out += c;
                        continue;
                    }
                    if (at >= text.size()) return std::nullopt;
                    switch (text[at++]) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        auto cp = Hex4();
                        if (!cp) return std::nullopt;
                        if (*cp >= 0xD800 && *cp < 0xDC00) {
                            if (!Literal("\\u")) return std::nullopt;
                            const auto low = Hex4();
                            if (!low || *low < 0xDC00 || *low >= 0xE000) return std::nullopt;
                            cp = 0x10000 + ((*cp - 0xD800) << 10) + (*low - 0xDC00);
                        }
                        AppendUtf8(out, *cp);
                        break;
                    }
                    default: return std::nullopt;
                    }
                }
                return std::nullopt;
            }

            std::optional<Value> Number()
            {
                const auto start = at;
                if (at < text.size() && text[at] == '-') ++at;
                if (at >= text.size() || !(text[at] >= '0' && text[at] <= '9')) return std::nullopt;
                while (at < text.size() && ((text[at] >= '0' && text[at] <= '9') || text[at] == '.' || text[at] == 'e' || text[at] == 'E' || text[at] == '+' || text[at] == '-')) ++at;
                // DKS-52: from_chars reads the C locale's way whatever locale the process is in (strtod follows it)
                const auto number = text.substr(start, at - start);
                double     v = 0;
                const auto read = std::from_chars(number.data(), number.data() + number.size(), v);
                if (read.ec != std::errc() || read.ptr != number.data() + number.size() || !std::isfinite(v)) return std::nullopt;
                return Value::Num(v);
            }

            std::optional<Value> Parse(int a_depth)
            {
                if (a_depth > maxDepth) return std::nullopt;
                Skip();
                if (at >= text.size()) return std::nullopt;
                const char c = text[at];
                if (c == '{') {
                    ++at;
                    auto obj = Value::Obj();
                    Skip();
                    if (at < text.size() && text[at] == '}') { ++at; return obj; }
                    while (true) {
                        Skip();
                        auto key = String();
                        if (!key) return std::nullopt;
                        Skip();
                        if (at >= text.size() || text[at++] != ':') return std::nullopt;
                        auto v = Parse(a_depth + 1);
                        if (!v) return std::nullopt;
                        obj.Set(std::move(*key), std::move(*v));
                        Skip();
                        if (at >= text.size()) return std::nullopt;
                        if (text[at] == ',') { ++at; continue; }
                        if (text[at] == '}') { ++at; return obj; }
                        return std::nullopt;
                    }
                }
                if (c == '[') {
                    ++at;
                    auto arr = Value::Arr();
                    Skip();
                    if (at < text.size() && text[at] == ']') { ++at; return arr; }
                    while (true) {
                        auto v = Parse(a_depth + 1);
                        if (!v) return std::nullopt;
                        arr.Push(std::move(*v));
                        Skip();
                        if (at >= text.size()) return std::nullopt;
                        if (text[at] == ',') { ++at; continue; }
                        if (text[at] == ']') { ++at; return arr; }
                        return std::nullopt;
                    }
                }
                if (c == '"') {
                    auto s = String();
                    if (!s) return std::nullopt;
                    return Value::Str(std::move(*s));
                }
                if (Literal("true")) return Value::Boolean(true);
                if (Literal("false")) return Value::Boolean(false);
                if (Literal("null")) return Value();
                return Number();
            }
        };

        void DumpTo(const Value& a_v, std::string& a_out)
        {
            switch (a_v.Kind()) {
            case Value::Type::Null: a_out += "null"; break;
            case Value::Type::Bool: a_out += a_v.AsBool() ? "true" : "false"; break;
            case Value::Type::Number: {
                const double v = a_v.AsNumber();
                // DKS-52: JSON has no nan or infinity; and to_chars writes a point whatever the locale
                if (!std::isfinite(v)) {
                    a_out += "null";
                    break;
                }
                char       buf[64];
                const auto wrote = v == std::floor(v) && std::fabs(v) < 1e15 ? std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed, 0)
                                                                              : std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::general, 17);
                a_out.append(buf, wrote.ec == std::errc() ? wrote.ptr : buf);
                break;
            }
            case Value::Type::String:
                a_out += '"';
                a_out += Escape(a_v.AsString());
                a_out += '"';
                break;
            case Value::Type::Array: {
                a_out += '[';
                bool first = true;
                for (const auto& item : a_v.Items()) {
                    if (!first) a_out += ',';
                    first = false;
                    DumpTo(item, a_out);
                }
                a_out += ']';
                break;
            }
            case Value::Type::Object: {
                a_out += '{';
                bool first = true;
                for (const auto& [key, item] : a_v.Members()) {
                    if (!first) a_out += ',';
                    first = false;
                    a_out += '"';
                    a_out += Escape(key);
                    a_out += "\":";
                    DumpTo(item, a_out);
                }
                a_out += '}';
                break;
            }
            }
        }
    }

    Value Value::Boolean(bool a_v)
    {
        Value v;
        v._type = Type::Bool;
        v._bool = a_v;
        return v;
    }

    Value Value::Num(double a_v)
    {
        Value v;
        v._type = Type::Number;
        v._number = a_v;
        return v;
    }

    Value Value::Str(std::string a_v)
    {
        Value v;
        v._type = Type::String;
        v._string = std::move(a_v);
        return v;
    }

    Value Value::Arr()
    {
        Value v;
        v._type = Type::Array;
        v._array = std::make_shared<Array>();
        return v;
    }

    Value Value::Obj()
    {
        Value v;
        v._type = Type::Object;
        v._object = std::make_shared<Object>();
        return v;
    }

    const std::string&        Value::AsString() const { return _type == Type::String ? _string : EmptyString(); }
    const std::vector<Value>& Value::Items() const { return _type == Type::Array && _array ? *_array : EmptyArray(); }
    const std::map<std::string, Value, std::less<>>& Value::Members() const { return _type == Type::Object && _object ? *_object : EmptyObject(); }

    const Value& Value::operator[](std::string_view a_key) const
    {
        if (_type != Type::Object || !_object) return NullValue();
        const auto it = _object->find(a_key);
        return it == _object->end() ? NullValue() : it->second;
    }

    const Value& Value::operator[](std::size_t a_index) const
    {
        if (_type != Type::Array || !_array || a_index >= _array->size()) return NullValue();
        return (*_array)[a_index];
    }

    std::size_t Value::Size() const
    {
        if (_type == Type::Array && _array) return _array->size();
        if (_type == Type::Object && _object) return _object->size();
        return 0;
    }

    Value::Array& Value::MutableArray()
    {
        if (_type != Type::Array) { *this = Arr(); }
        if (_array.use_count() > 1) _array = std::make_shared<Array>(*_array);
        return *_array;
    }

    Value::Object& Value::MutableObject()
    {
        if (_type != Type::Object) { *this = Obj(); }
        if (_object.use_count() > 1) _object = std::make_shared<Object>(*_object);
        return *_object;
    }

    Value& Value::Push(Value a_v)
    {
        MutableArray().push_back(std::move(a_v));
        return *this;
    }

    Value& Value::Set(std::string a_key, Value a_v)
    {
        MutableObject().insert_or_assign(std::move(a_key), std::move(a_v));
        return *this;
    }

    std::string Value::Dump() const
    {
        std::string out;
        DumpTo(*this, out);
        return out;
    }

    std::optional<Value> Parse(std::string_view a_text, int a_maxDepth)
    {
        Parser p{ a_text, 0, a_maxDepth };
        auto   v = p.Parse(0);
        if (!v) return std::nullopt;
        p.Skip();
        if (p.at != a_text.size()) return std::nullopt;
        return v;
    }

    std::string Escape(std::string_view a_text)
    {
        std::string out;
        out.reserve(a_text.size() + 8);
        for (const char c : a_text) {
            switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out += buf;
                } else {
                    out += c;
                }
            }
        }
        return out;
    }
}
