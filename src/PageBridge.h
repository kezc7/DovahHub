#pragma once
// DHUB-191: one way to build a call into the page. A script built by hand can be broken by a number that isn't finite
// (std::to_string writes "nan"), by text that isn't valid UTF-8 (nlohmann's default dump throws), or by a line or
// paragraph separator inside a string. Call() writes each argument as JSON with invalid bytes replaced, numbers that
// aren't finite as null, and U+2028/U+2029 escaped, and calls the function only if the page has it:
//
//   Call("dovahhubNowUpdate", { payload })            ->  window.dovahhubNowUpdate && window.dovahhubNowUpdate({...});
//   Call("DovahHubChoices.refresh", { id })           ->  window.DovahHubChoices && window.DovahHubChoices.refresh && ...
//
// A name that isn't a plain dotted identifier gives an empty script, which the caller doesn't run.
// No game types here, so tests/page-bridge.cpp checks it.
#include <initializer_list>
#include <string>
#include <string_view>

#include "third_party/nlohmann/json.hpp"

namespace DovahHub::PageBridge
{
    // Letters, digits, _ and $, not starting with a digit; segments joined by single dots.
    inline bool IsCallableName(std::string_view a_name)
    {
        if (a_name.empty() || a_name.size() > 128) return false;
        bool segmentStart = true;
        for (const char c : a_name) {
            if (c == '.') {
                if (segmentStart) return false;  // leading dot or ".."
                segmentStart = true;
                continue;
            }
            const bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '$';
            const bool digit = c >= '0' && c <= '9';
            if (!letter && !(digit && !segmentStart)) return false;
            segmentStart = false;
        }
        return !segmentStart;  // no trailing dot
    }

    // JSON text that is always a valid script literal. Never throws for bad UTF-8: those bytes become U+FFFD.
    inline std::string Literal(const nlohmann::json& a_value)
    {
        std::string text = a_value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        // U+2028 and U+2029 are E2 80 A8 and E2 80 A9. Older script engines end a line at them, even inside a string.
        std::string out;
        out.reserve(text.size());
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (i + 2 < text.size() && static_cast<unsigned char>(text[i]) == 0xE2 && static_cast<unsigned char>(text[i + 1]) == 0x80 &&
                (static_cast<unsigned char>(text[i + 2]) == 0xA8 || static_cast<unsigned char>(text[i + 2]) == 0xA9)) {
                out += static_cast<unsigned char>(text[i + 2]) == 0xA8 ? "\\u2028" : "\\u2029";
                i += 2;
                continue;
            }
            out.push_back(text[i]);
        }
        return out;
    }

    inline std::string Call(std::string_view a_function, std::initializer_list<nlohmann::json> a_args)
    {
        if (!IsCallableName(a_function)) return {};
        // window.a && window.a.b && window.a.b(...): each step is checked, so a page without it does nothing.
        std::string guard;
        std::size_t at = 0;
        while (true) {
            const auto dot = a_function.find('.', at);
            if (!guard.empty()) guard += " && ";
            guard += "window.";
            guard += a_function.substr(0, dot);
            if (dot == std::string_view::npos) break;
            at = dot + 1;
        }
        std::string script = guard + " && window." + std::string(a_function) + "(";
        bool first = true;
        for (const auto& arg : a_args) {
            if (!first) script += ",";
            script += Literal(arg);
            first = false;
        }
        script += ");";
        return script;
    }
}
