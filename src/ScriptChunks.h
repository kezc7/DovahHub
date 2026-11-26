#pragma once
// A big page script as several small ones the page puts back together (window.dovahhubChunk in index.html), for
// Magelight: one script of about 64 KB went missing there without a word (Magelight 1.7), and no Magelight version
// documents a size it promises to deliver. Each part's whole script stays under kMaxPartScript, far below any size
// seen to go missing; the page runs the script once every part of it has arrived, in order, and drops a set that never
// finishes. No game types, so tests/script-chunks.cpp builds it on its own.
#include "JsEscape.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::ScriptChunks
{
    // Scripts up to this size go as they are.
    inline constexpr std::size_t kWhole = 16 * 1024;
    // The most one part's script may be, escaping and the call around it included.
    inline constexpr std::size_t kMaxPartScript = 24 * 1024;

    // Where a cut at a_at would split a UTF-8 sequence, the cut moves back to the sequence's start.
    inline std::size_t CharBoundary(std::string_view a_text, std::size_t a_at)
    {
        if (a_at >= a_text.size()) return a_text.size();
        while (a_at > 0 && (static_cast<unsigned char>(a_text[a_at]) & 0xC0) == 0x80) --a_at;
        return a_at;
    }

    // The script as it is when it's small; otherwise the parts' scripts, to be run in order. a_id names the set; any
    // number not used for the last few sets will do.
    inline std::vector<std::string> Split(std::string_view a_script, std::uint64_t a_id, std::size_t a_whole = kWhole,
        std::size_t a_maxPart = kMaxPartScript)
    {
        if (a_script.size() <= a_whole) return { std::string(a_script) };
        std::vector<std::string> literals;
        for (std::size_t at = 0; at < a_script.size();) {
            std::size_t take = (std::min)(a_whole, a_script.size() - at);
            std::string literal;
            for (;;) {
                auto end = CharBoundary(a_script, at + take);
                if (end <= at) end = (std::min)(a_script.size(), at + take);  // a sequence longer than the slice: take it whole
                literal = JsEscape::EscapeJavaScriptString(a_script.substr(at, end - at));
                if (literal.size() + 96 <= a_maxPart || take <= 64) {
                    take = end - at;
                    break;
                }
                take /= 2;  // escaping grew it past the limit: a smaller slice
            }
            literals.push_back(std::move(literal));
            at += take;
        }
        std::vector<std::string> parts;
        parts.reserve(literals.size());
        const auto id = std::to_string(a_id), count = std::to_string(literals.size());
        for (std::size_t i = 0; i < literals.size(); ++i) {
            parts.push_back("window.dovahhubChunk&&window.dovahhubChunk(" + id + "," + std::to_string(i) + "," + count + "," + literals[i] + ");");
        }
        return parts;
    }
}
