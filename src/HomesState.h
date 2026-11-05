#pragma once

#include "third_party/nlohmann/json.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace DovahHub::Homes::Storage
{
    inline constexpr std::size_t kMaxCoSaveBytes = 64 * 1024;
    inline constexpr std::size_t kMaxVisits = 64;
    inline constexpr std::size_t kMaxHiddenHomes = 128;
    inline constexpr std::size_t kMaxHomeKeyLength = 160;
    inline constexpr std::size_t kMaxNameLength = 256;
    inline constexpr std::size_t kMaxHoldLength = 256;
    inline constexpr std::size_t kMaxDateLength = 128;

    // Bethesda's own plugins: the base game, its DLC, and Creation Club files (named ccXXXsse###...),
    // whose player-owned rooms are only the player's once bought. Mods often own a home for the player
    // from the start, so theirs need confirming.
    inline bool IsOfficialPlugin(std::string_view a_file)
    {
        std::string name(a_file);
        for (auto& c : name) {
            c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        }
        for (const char* official : { "skyrim.esm", "update.esm", "dawnguard.esm", "hearthfires.esm", "dragonborn.esm" }) {
            if (name == official) {
                return true;
            }
        }
        const auto letters = [&](std::size_t a_from, std::size_t a_count) {
            for (std::size_t i = a_from; i < a_from + a_count; ++i) {
                if (i >= name.size() || name[i] < 'a' || name[i] > 'z') return false;
            }
            return true;
        };
        const auto digits = [&](std::size_t a_from, std::size_t a_count) {
            for (std::size_t i = a_from; i < a_from + a_count; ++i) {
                if (i >= name.size() || name[i] < '0' || name[i] > '9') return false;
            }
            return true;
        };
        const bool master = name.ends_with(".esm") || name.ends_with(".esl");
        return master && name.starts_with("cc") && letters(2, 3) && name.compare(5, 3, "sse") == 0 && digits(8, 3);
    }

    // A visit, bed or default player ownership in a mod is not an acquisition signal.
    inline bool ConfirmedOwnership(bool officialCell, bool playerOwnsRoom, bool boughtPlot, bool manuallyConfirmed)
    {
        return boughtPlot || manuallyConfirmed || (officialCell && playerOwnsRoom);
    }

    struct Visit
    {
        double days = 0;
        std::string date;
    };

    struct HiddenHome
    {
        std::string name;
        std::string hold;
    };

    struct State
    {
        std::map<std::string, Visit> visits;
        std::map<std::string, HiddenHome> hidden;
        std::map<std::string, HiddenHome> confirmed;
    };

    // Decode only touches output when the whole record is valid.
    bool Decode(std::string_view text, std::uint32_t version, State& output);
    bool Encode(const State& state, std::uint32_t version, std::string& output);
}
