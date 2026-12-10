#pragma once

#include <string>
#include <string_view>

namespace dovah
{
    // DHR-90: at most a_max bytes of UTF-8 text, never cutting a character in two (a reply to DovahHub, a label, a name
    // shown on the page must stay valid UTF-8 whatever language it is in)
    inline std::string Utf8Prefix(std::string_view a_text, std::size_t a_max)
    {
        if (a_text.size() <= a_max) return std::string(a_text);
        std::size_t cut = a_max;
        while (cut > 0 && (static_cast<unsigned char>(a_text[cut]) & 0xC0) == 0x80) --cut;
        return std::string(a_text.substr(0, cut));
    }
}
