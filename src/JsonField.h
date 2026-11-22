#pragma once
// Where a field's value starts in a small, flat inbound JSON payload, as the page's listeners send them: just past the
// colon after the key, or npos. DHUB-171: string-aware. A quoted text that is a string value (or inside one, such as a
// note holding \"id\":1) is never taken for a key; only a string followed by a colon is, and only one whose text is the
// field's name. No game types here, so tests/json-field.cpp checks it.
#include <cctype>
#include <string>
#include <string_view>

namespace DovahHub::JsonField
{
    // The end of the string starting at a_at (a '"'): the index just past its closing quote, or npos if unclosed.
    inline std::size_t StringEnd(std::string_view a_text, std::size_t a_at)
    {
        for (std::size_t i = a_at + 1; i < a_text.size(); ++i) {
            if (a_text[i] == '\\') {
                ++i;  // the escaped character, whatever it is
            } else if (a_text[i] == '"') {
                return i + 1;
            }
        }
        return std::string_view::npos;
    }

    inline std::size_t FindValue(std::string_view a_text, std::string_view a_field)
    {
        for (std::size_t i = 0; i < a_text.size();) {
            if (a_text[i] != '"') {
                ++i;
                continue;
            }
            const auto end = StringEnd(a_text, i);
            if (end == std::string_view::npos) return std::string_view::npos;
            const auto name = a_text.substr(i + 1, end - i - 2);
            auto after = end;
            while (after < a_text.size() && std::isspace(static_cast<unsigned char>(a_text[after]))) ++after;
            if (after < a_text.size() && a_text[after] == ':' && name == a_field) {
                ++after;
                while (after < a_text.size() && std::isspace(static_cast<unsigned char>(a_text[after]))) ++after;
                return after;
            }
            i = end;  // past the whole string, key or value: nothing inside it is looked at again
        }
        return std::string_view::npos;
    }
}
