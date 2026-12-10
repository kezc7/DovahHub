// DHR-90: text cut for DovahHub's replies and the page never splits a UTF-8 character.
#include <string>

#include "Harness.h"
#include "core/Utf8.h"

using namespace dovah;

namespace
{
    // every lead byte followed by as many continuation bytes as it says
    bool ValidUtf8(const std::string& a_text)
    {
        for (std::size_t i = 0; i < a_text.size();) {
            const auto c = static_cast<unsigned char>(a_text[i]);
            const std::size_t n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
            if (!n || i + n > a_text.size()) return false;
            for (std::size_t k = 1; k < n; ++k)
                if ((static_cast<unsigned char>(a_text[i + k]) & 0xC0) != 0x80) return false;
            i += n;
        }
        return true;
    }
}

TEST("utf-8: a cut keeps whole characters (DHR-90)")
{
    CHECK(Utf8Prefix("short", 80) == "short");
    CHECK(Utf8Prefix("abcdef", 3) == "abc");
    // "With me now · bordure": the middle dot is two bytes, cut at each of them
    const std::string caption = "With me now \xC2\xB7 bordure";
    CHECK(Utf8Prefix(caption, 13) == "With me now ");
    CHECK(Utf8Prefix(caption, 14) == "With me now \xC2\xB7");
    // Japanese, three bytes a character, and a four-byte one: every length gives valid text, never longer than asked
    const std::string text = "\xE3\x81\x84\xE3\x81\xA4\xE3\x82\x82\xE4\xB8\x80\xE7\xB7\x92\xF0\x9F\x90\xBA";
    for (std::size_t n = 0; n <= text.size() + 1; ++n) {
        const auto cut = Utf8Prefix(text, n);
        CHECK(cut.size() <= n && ValidUtf8(cut) && text.starts_with(cut));
    }
    CHECK(Utf8Prefix(text, 4) == "\xE3\x81\x84");
    CHECK(Utf8Prefix("", 0).empty() && Utf8Prefix("\xC3\x86", 1).empty());
}
