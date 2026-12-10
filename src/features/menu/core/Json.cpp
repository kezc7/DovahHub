#include "features/menu/core/Json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace DovahMenu::Core
{
    namespace
    {
        const Json kNull{};

        struct Parser
        {
            std::string_view text;
            std::size_t pos = 0;
            std::string error;
            std::size_t nodes = 0;

            bool fail(const char* a_what)
            {
                if (error.empty()) {
                    error = std::string(a_what) + " at offset " + std::to_string(pos);
                }
                return false;
            }

            void skipSpace()
            {
                while (pos < text.size()) {
                    const char c = text[pos];
                    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                        ++pos;
                    } else if (c == '/' && pos + 1 < text.size() && text[pos + 1] == '/') {
                        // Line comments: manifests written by hand sometimes carry them.
                        while (pos < text.size() && text[pos] != '\n') {
                            ++pos;
                        }
                    } else if (c == '/' && pos + 1 < text.size() && text[pos + 1] == '*') {
                        pos += 2;
                        while (pos + 1 < text.size() && !(text[pos] == '*' && text[pos + 1] == '/')) {
                            ++pos;
                        }
                        pos = pos + 2 <= text.size() ? pos + 2 : text.size();
                    } else {
                        break;
                    }
                }
            }

            bool peek(char a_c)
            {
                skipSpace();
                return pos < text.size() && text[pos] == a_c;
            }

            bool consume(char a_c)
            {
                if (peek(a_c)) {
                    ++pos;
                    return true;
                }
                return false;
            }

            static void appendUtf8(std::string& a_out, std::uint32_t a_cp)
            {
                if (a_cp < 0x80) {
                    a_out.push_back(static_cast<char>(a_cp));
                } else if (a_cp < 0x800) {
                    a_out.push_back(static_cast<char>(0xC0 | (a_cp >> 6)));
                    a_out.push_back(static_cast<char>(0x80 | (a_cp & 0x3F)));
                } else if (a_cp < 0x10000) {
                    a_out.push_back(static_cast<char>(0xE0 | (a_cp >> 12)));
                    a_out.push_back(static_cast<char>(0x80 | ((a_cp >> 6) & 0x3F)));
                    a_out.push_back(static_cast<char>(0x80 | (a_cp & 0x3F)));
                } else {
                    a_out.push_back(static_cast<char>(0xF0 | (a_cp >> 18)));
                    a_out.push_back(static_cast<char>(0x80 | ((a_cp >> 12) & 0x3F)));
                    a_out.push_back(static_cast<char>(0x80 | ((a_cp >> 6) & 0x3F)));
                    a_out.push_back(static_cast<char>(0x80 | (a_cp & 0x3F)));
                }
            }

            bool hex4(std::uint32_t& a_out)
            {
                if (pos + 4 > text.size()) {
                    return fail("truncated \\u escape");
                }
                a_out = 0;
                for (int i = 0; i < 4; ++i) {
                    const char c = text[pos++];
                    a_out <<= 4;
                    if (c >= '0' && c <= '9') {
                        a_out |= static_cast<std::uint32_t>(c - '0');
                    } else if (c >= 'a' && c <= 'f') {
                        a_out |= static_cast<std::uint32_t>(c - 'a' + 10);
                    } else if (c >= 'A' && c <= 'F') {
                        a_out |= static_cast<std::uint32_t>(c - 'A' + 10);
                    } else {
                        return fail("bad \\u escape");
                    }
                }
                return true;
            }

            bool parseString(std::string& a_out)
            {
                if (!consume('"')) {
                    return fail("expected string");
                }
                while (pos < text.size()) {
                    const char c = text[pos++];
                    if (c == '"') {
                        return true;
                    }
                    if (c != '\\') {
                        a_out.push_back(c);
                        continue;
                    }
                    if (pos >= text.size()) {
                        break;
                    }
                    const char e = text[pos++];
                    switch (e) {
                    case '"': a_out.push_back('"'); break;
                    case '\\': a_out.push_back('\\'); break;
                    case '/': a_out.push_back('/'); break;
                    case 'b': a_out.push_back('\b'); break;
                    case 'f': a_out.push_back('\f'); break;
                    case 'n': a_out.push_back('\n'); break;
                    case 'r': a_out.push_back('\r'); break;
                    case 't': a_out.push_back('\t'); break;
                    case 'u': {
                        std::uint32_t cp = 0;
                        if (!hex4(cp)) {
                            return false;
                        }
                        // DMN-54: a lone surrogate becomes U+FFFD (never invalid UTF-8), and an escape after a high
                        // surrogate that isn't its low half is read on its own, not swallowed.
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            const auto at = pos;
                            std::uint32_t low = 0;
                            if (pos + 6 <= text.size() && text[pos] == '\\' && text[pos + 1] == 'u') {
                                pos += 2;
                                if (!hex4(low)) {
                                    return false;
                                }
                            }
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                            } else {
                                pos = at;
                                cp = 0xFFFD;
                            }
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            cp = 0xFFFD;
                        }
                        appendUtf8(a_out, cp);
                        break;
                    }
                    default:
                        return fail("bad escape");
                    }
                }
                return fail("unterminated string");
            }

            bool parseValue(Json& a_out, std::size_t a_depth = 0)
            {
                if (a_depth > 64 || ++nodes > 100000) {
                    return fail("JSON nesting or value limit exceeded");
                }
                skipSpace();
                if (pos >= text.size()) {
                    return fail("unexpected end");
                }
                const char c = text[pos];
                if (c == '{') {
                    ++pos;
                    Json::Object object;
                    if (consume('}')) {
                        a_out = Json(std::move(object));
                        return true;
                    }
                    for (;;) {
                        std::string key;
                        skipSpace();
                        if (!parseString(key)) {
                            return false;
                        }
                        if (!consume(':')) {
                            return fail("expected ':'");
                        }
                        Json value;
                        if (!parseValue(value, a_depth + 1)) {
                            return false;
                        }
                        object[std::move(key)] = std::move(value);
                        if (consume(',')) {
                            if (peek('}')) {  // trailing comma
                                ++pos;
                                break;
                            }
                            continue;
                        }
                        if (consume('}')) {
                            break;
                        }
                        return fail("expected ',' or '}'");
                    }
                    a_out = Json(std::move(object));
                    return true;
                }
                if (c == '[') {
                    ++pos;
                    Json::Array array;
                    if (consume(']')) {
                        a_out = Json(std::move(array));
                        return true;
                    }
                    for (;;) {
                        Json value;
                        if (!parseValue(value, a_depth + 1)) {
                            return false;
                        }
                        array.push_back(std::move(value));
                        if (consume(',')) {
                            if (peek(']')) {
                                ++pos;
                                break;
                            }
                            continue;
                        }
                        if (consume(']')) {
                            break;
                        }
                        return fail("expected ',' or ']'");
                    }
                    a_out = Json(std::move(array));
                    return true;
                }
                if (c == '"') {
                    std::string s;
                    if (!parseString(s)) {
                        return false;
                    }
                    a_out = Json(std::move(s));
                    return true;
                }
                if (text.substr(pos, 4) == "true") {
                    pos += 4;
                    a_out = Json(true);
                    return true;
                }
                if (text.substr(pos, 5) == "false") {
                    pos += 5;
                    a_out = Json(false);
                    return true;
                }
                if (text.substr(pos, 4) == "null") {
                    pos += 4;
                    a_out = Json(nullptr);
                    return true;
                }
                if (c == '-' || (c >= '0' && c <= '9')) {
                    const std::size_t start = pos;
                    while (pos < text.size()) {
                        const char d = text[pos];
                        if ((d >= '0' && d <= '9') || d == '-' || d == '+' || d == '.' || d == 'e' || d == 'E') {
                            ++pos;
                        } else {
                            break;
                        }
                    }
                    const std::string number(text.substr(start, pos - start));
                    char* end = nullptr;
                    const double value = std::strtod(number.c_str(), &end);
                    if (!end || *end != '\0') {
                        return fail("bad number");
                    }
                    a_out = Json(value);
                    return true;
                }
                return fail("unexpected character");
            }
        };

        // DHUB-214 (DovahHub's DHUB-140 rule): the length of the well-formed UTF-8 sequence at a_at, or 0 when the byte
        // there doesn't start one (a cp1252 or cp1251 name from a plugin), so the writer puts U+FFFD in its place.
        std::size_t Utf8Length(const std::string& a_in, std::size_t a_at)
        {
            const auto byte = [&](std::size_t k) { return static_cast<unsigned char>(a_in[a_at + k]); };
            const unsigned char c = byte(0);
            std::size_t length = 0;
            unsigned char low = 0x80, high = 0xBF;  // the second byte's range
            if (c >= 0xC2 && c <= 0xDF) {
                length = 2;
            } else if (c >= 0xE0 && c <= 0xEF) {
                length = 3;
                low = c == 0xE0 ? 0xA0 : 0x80;   // no overlong forms
                high = c == 0xED ? 0x9F : 0xBF;  // no surrogates
            } else if (c >= 0xF0 && c <= 0xF4) {
                length = 4;
                low = c == 0xF0 ? 0x90 : 0x80;
                high = c == 0xF4 ? 0x8F : 0xBF;  // nothing past U+10FFFF
            } else {
                return 0;
            }
            if (a_at + length > a_in.size() || byte(1) < low || byte(1) > high) {
                return 0;
            }
            for (std::size_t k = 2; k < length; ++k) {
                if (byte(k) < 0x80 || byte(k) > 0xBF) {
                    return 0;
                }
            }
            return length;
        }

        void escapeString(std::string& a_out, const std::string& a_in)
        {
            a_out.push_back('"');
            for (std::size_t i = 0; i < a_in.size(); ++i) {
                const unsigned char c = static_cast<unsigned char>(a_in[i]);
                switch (c) {
                case '"': a_out += "\\\""; break;
                case '\\': a_out += "\\\\"; break;
                case '\b': a_out += "\\b"; break;
                case '\f': a_out += "\\f"; break;
                case '\n': a_out += "\\n"; break;
                case '\r': a_out += "\\r"; break;
                case '\t': a_out += "\\t"; break;
                case '<': a_out += "\\u003c"; break;  // never closes a <script> when inlined
                default:
                    if (c < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                        a_out += buf;
                    } else if (c == 0xE2 && i + 2 < a_in.size() && static_cast<unsigned char>(a_in[i + 1]) == 0x80 &&
                               (static_cast<unsigned char>(a_in[i + 2]) == 0xA8 || static_cast<unsigned char>(a_in[i + 2]) == 0xA9)) {
                        a_out += static_cast<unsigned char>(a_in[i + 2]) == 0xA8 ? "\\u2028" : "\\u2029";
                        i += 2;
                    } else if (c < 0x80) {
                        a_out.push_back(static_cast<char>(c));
                    } else if (const auto length = Utf8Length(a_in, i); length) {
                        a_out.append(a_in, i, length);
                        i += length - 1;
                    } else {
                        a_out += "\\ufffd";  // a byte that isn't UTF-8
                    }
                }
            }
            a_out.push_back('"');
        }
    }

    const Json& Json::operator[](std::string_view a_key) const
    {
        if (!isObject()) {
            return kNull;
        }
        const auto it = m_object.find(std::string(a_key));
        return it == m_object.end() ? kNull : it->second;
    }

    std::string Json::text(std::string_view a_key, std::string_view a_default) const
    {
        const Json& v = (*this)[a_key];
        if (v.isString()) {
            return v.asString();
        }
        if (v.isNumber()) {
            const double n = v.asNumber();
            if (n == std::floor(n) && std::fabs(n) < 1e15) {
                return std::to_string(static_cast<long long>(n));
            }
            return std::to_string(n);
        }
        if (v.isBool()) {
            return v.asBool() ? "true" : "false";
        }
        return std::string(a_default);
    }

    std::optional<Json> Json::Parse(std::string_view a_text, std::string* a_error)
    {
        // Skip a UTF-8 BOM.
        if (a_text.size() >= 3 && static_cast<unsigned char>(a_text[0]) == 0xEF && static_cast<unsigned char>(a_text[1]) == 0xBB &&
            static_cast<unsigned char>(a_text[2]) == 0xBF) {
            a_text.remove_prefix(3);
        }
        Parser parser{ a_text };
        Json value;
        if (!parser.parseValue(value)) {
            if (a_error) {
                *a_error = parser.error;
            }
            return std::nullopt;
        }
        parser.skipSpace();
        if (parser.pos != a_text.size()) {
            if (a_error) {
                *a_error = "trailing characters at offset " + std::to_string(parser.pos);
            }
            return std::nullopt;
        }
        return value;
    }

    std::string Json::dump() const
    {
        std::string out;
        dumpTo(out);
        return out;
    }

    void Json::dumpTo(std::string& a_out) const
    {
        switch (m_type) {
        case Type::Null:
            a_out += "null";
            break;
        case Type::Bool:
            a_out += m_bool ? "true" : "false";
            break;
        case Type::Number: {
            if (std::isfinite(m_number) && m_number == std::floor(m_number) && std::fabs(m_number) < 1e15) {
                a_out += std::to_string(static_cast<long long>(m_number));
            } else if (std::isfinite(m_number)) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.17g", m_number);
                a_out += buf;
            } else {
                a_out += "null";
            }
            break;
        }
        case Type::String:
            escapeString(a_out, m_string);
            break;
        case Type::Array: {
            a_out.push_back('[');
            bool first = true;
            for (const auto& item : m_array) {
                if (!first) {
                    a_out.push_back(',');
                }
                first = false;
                item.dumpTo(a_out);
            }
            a_out.push_back(']');
            break;
        }
        case Type::Object: {
            a_out.push_back('{');
            bool first = true;
            for (const auto& [key, value] : m_object) {
                if (!first) {
                    a_out.push_back(',');
                }
                first = false;
                escapeString(a_out, key);
                a_out.push_back(':');
                value.dumpTo(a_out);
            }
            a_out.push_back('}');
            break;
        }
        }
    }
}
