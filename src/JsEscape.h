#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Game text as a JavaScript string literal for scripts sent to the page. The output is plain ASCII:
// anything else becomes a unicode escape, so a plugin's Windows-1252 name (an accented letter as one
// byte) can't make a script invalid UTF-8, which Magelight dropped without a word. No game types, so
// tests/js-escape.cpp builds it on its own.
namespace DovahHub::JsEscape
{
    // The next character of a game string as a code point. Plugins' strings are UTF-8 or Windows-1252;
    // a byte that doesn't start a valid UTF-8 sequence is read as Windows-1252.
    inline std::uint32_t NextCodePoint(std::string_view a_text, std::size_t& a_at)
    {
        static constexpr std::uint16_t kCp1252[32] = { 0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D, 0x017D, 0x8F,
                                                        0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178 };
        const auto lead = static_cast<unsigned char>(a_text[a_at]);
        // DHUB-151: only 0xE0..0xEF start three bytes; 0xF5..0xFF start nothing in UTF-8 and are Windows-1252 letters.
        const std::size_t length = lead >= 0xF0 && lead <= 0xF4 ? 4 : lead >= 0xE0 && lead <= 0xEF ? 3 : lead >= 0xC2 && lead <= 0xDF ? 2 : 1;
        if (lead >= 0x80 && length > 1 && a_at + length <= a_text.size()) {
            std::uint32_t point = lead & (length == 2 ? 0x1F : length == 3 ? 0x0F : 0x07);
            bool valid = true;
            for (std::size_t i = 1; i < length && valid; ++i) {
                const auto next = static_cast<unsigned char>(a_text[a_at + i]);
                valid = (next & 0xC0) == 0x80;
                point = (point << 6) | (next & 0x3F);
            }
            const bool shortest = length == 2 || (length == 3 && point >= 0x800) || (length == 4 && point >= 0x10000 && point <= 0x10FFFF);
            if (valid && shortest && !(point >= 0xD800 && point <= 0xDFFF)) {
                a_at += length;
                return point;
            }
        }
        ++a_at;
        return lead >= 0x80 && lead <= 0x9F ? kCp1252[lead - 0x80] : lead;
    }

    inline std::string EscapeJavaScriptString(std::string_view value)
    {
        std::string escaped;
        escaped.reserve(value.size() + 2);
        escaped.push_back('"');

        constexpr char hex[] = "0123456789abcdef";
        const auto unicode = [&](std::uint32_t a_unit) {
            escaped += "\\u";
            for (int shift = 12; shift >= 0; shift -= 4) {
                escaped.push_back(hex[(a_unit >> shift) & 0x0F]);
            }
        };
        for (std::size_t at = 0; at < value.size();) {
            const auto byte = static_cast<unsigned char>(value[at]);
            if (byte >= 0x80) {
                // Plain ASCII out: anything else as a unicode escape (a surrogate pair above U+FFFF).
                const auto point = NextCodePoint(value, at);
                if (point >= 0x10000) {
                    unicode(0xD800 + ((point - 0x10000) >> 10));
                    unicode(0xDC00 + ((point - 0x10000) & 0x3FF));
                } else {
                    unicode(point);
                }
                continue;
            }
            ++at;
            const auto character = static_cast<char>(byte);
            switch (byte) {
            case '"':
                escaped += "\\\"";
                break;
            case '\\':
                escaped += "\\\\";
                break;
            case '\b':
                escaped += "\\b";
                break;
            case '\f':
                escaped += "\\f";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                if (byte < 0x20 || byte == 0x7F) {
                    unicode(byte);
                } else {
                    escaped.push_back(character);
                }
                break;
            }
        }

        escaped.push_back('"');
        return escaped;
    }

    // A JSON array of strings for a page script, each escaped as EscapeJavaScriptString does (moved here from
    // hub/Character.inc, unchanged).
    inline void AppendStringArray(std::string& script, const std::vector<std::string>& values)
    {
        script.push_back('[');
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i) {
                script.push_back(',');
            }
            script += EscapeJavaScriptString(values[i]);
        }
        script.push_back(']');
    }
}
