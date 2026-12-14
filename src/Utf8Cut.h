#pragma once
// DHUB-245: text cut to at most a_max bytes on a whole UTF-8 character. A character cut in two is written to the
// co-save as U+FFFD (three bytes), which could take a name past its limit again and lose the whole record.
// Walks back at most three bytes (a character is four at most), so text that isn't UTF-8 is still cut near a_max.

#include <cstddef>
#include <string>

namespace DovahHub::Utf8
{
    inline void CutTo(std::string& a_text, std::size_t a_max)
    {
        if (a_text.size() <= a_max) return;
        std::size_t cut = a_max;
        while (cut > 0 && a_max - cut < 3 && (static_cast<unsigned char>(a_text[cut]) & 0xC0) == 0x80) --cut;
        a_text.resize(cut);
    }
}
