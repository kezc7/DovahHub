#pragma once
// DMN-59 and DMN-60: the player's own list, kept in DovahHub-Menu.ini. [Pinned] holds the rows pinned to the top, one
// line each in pin order ("mod:<id>=1", "hotkey:<id>=2"); [HiddenMods] holds the mods hidden from the list
// ("<id>=true"), as [HiddenHotkeys] does for hotkeys. Game-independent, so the tests reach it.

#include "features/menu/core/Catalog.h"
#include "features/menu/core/Ini.h"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace DovahMenu::Core::Lists
{
    // At most this many pins, so the Pinned group and the first mods still fit on one screen.
    inline constexpr std::size_t kMaxPins = 6;

    // "mod:<id>" or "hotkey:<id>", lower-case: the page's and the INI's name for a pinnable row.
    inline std::string PinKey(std::string_view a_kind, std::string_view a_id) { return ToLower(std::string(a_kind) + ":" + std::string(a_id)); }

    // A pin key the INI can hold: "mod:" or "hotkey:", then an id with none of = ; # [ ] or a line break.
    inline bool ValidPinKey(std::string_view a_key)
    {
        const bool kind = a_key.starts_with("mod:") || a_key.starts_with("hotkey:");
        const auto id = a_key.substr(a_key.find(':') + 1);
        return kind && !id.empty() && a_key.size() <= 300 && a_key.find_first_of("=;#[]\r\n") == std::string_view::npos;
    }

    struct Pins
    {
        std::vector<std::string> keys;  // in pin order, lower-case
        long highest = 0;               // the largest order number written, so a new pin goes after it
    };

    // [Pinned], in order: by each line's number, then by the line's place in the file. Lines that aren't a pin key
    // or have no positive number are skipped; a key twice keeps its first line.
    inline Pins ReadPins(const Ini& a_ini)
    {
        struct Line { long order; std::size_t at; std::string key; };
        std::vector<Line> lines;
        Pins out;
        if (const auto* section = a_ini.section("Pinned")) {
            std::size_t at = 0;
            for (const auto& [key, value] : section->entries) {
                const auto lower = ToLower(key);
                char* end = nullptr;
                const long order = std::strtol(value.c_str(), &end, 10);
                ++at;
                if (!ValidPinKey(lower) || order <= 0 || !end || *end != '\0') {
                    continue;
                }
                if (std::ranges::any_of(lines, [&](const Line& l) { return l.key == lower; })) {
                    continue;
                }
                lines.push_back({ order, at, lower });
                out.highest = (std::max)(out.highest, order);  // in parentheses: Windows.h's max macro
            }
        }
        std::ranges::stable_sort(lines, [](const Line& a, const Line& b) { return a.order != b.order ? a.order < b.order : a.at < b.at; });
        for (auto& line : lines) {
            out.keys.push_back(std::move(line.key));
        }
        return out;
    }

    // [HiddenMods]: the lower-case ids with a true value.
    inline std::set<std::string> ReadHiddenMods(const Ini& a_ini)
    {
        std::set<std::string> out;
        if (const auto* section = a_ini.section("HiddenMods")) {
            for (const auto& [key, value] : section->entries) {
                if (a_ini.getBool("HiddenMods", key, false)) {
                    out.insert(ToLower(key));
                }
            }
        }
        return out;
    }
}
