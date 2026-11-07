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

    // What shows the player owns a home. A room the player owns counts only in an official home: mods often
    // ship a home already the player's. Holding the home's key or having finished its own quest comes with
    // acquiring it, in a mod home too. A visit or a bed proves nothing.
    struct Evidence
    {
        bool official = false;
        bool playerOwnsRoom = false;
        bool boughtPlot = false;
        bool confirmed = false;
        bool holdsKey = false;
        bool questDone = false;
    };

    // Why the home counts as the player's, or empty when nothing shows it.
    inline std::string_view OwnershipReason(const Evidence& a_e)
    {
        if (a_e.boughtPlot) return "a bought Hearthfire plot";
        if (a_e.official && a_e.playerOwnsRoom) return "its rooms are yours";
        if (a_e.holdsKey) return "you hold its key";
        if (a_e.questDone) return "its quest is done";
        if (a_e.confirmed) return "you confirmed it";
        return {};
    }

    // The same reason as a code, for other mods (DovahHub_API.h GetHomesJson): "plot", "rooms", "key",
    // "quest" or "confirmed"; "" when the home doesn't count.
    inline std::string_view OwnershipCode(const Evidence& a_e)
    {
        if (a_e.boughtPlot) return "plot";
        if (a_e.official && a_e.playerOwnsRoom) return "rooms";
        if (a_e.holdsKey) return "key";
        if (a_e.questDone) return "quest";
        if (a_e.confirmed) return "confirmed";
        return {};
    }

    inline bool ConfirmedOwnership(bool officialCell, bool playerOwnsRoom, bool boughtPlot, bool manuallyConfirmed)
    {
        Evidence e;
        e.official = officialCell;
        e.playerOwnsRoom = playerOwnsRoom;
        e.boughtPlot = boughtPlot;
        e.confirmed = manuallyConfirmed;
        return !OwnershipReason(e).empty();
    }

    inline std::string Lower(std::string_view a_text)
    {
        std::string out(a_text);
        for (auto& c : out) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        return out;
    }

    // A key is the home's when its name holds the home's name ("Breezehome Key", "Key to Myrwatch"); a name
    // of under four letters matches too much to count.
    inline bool KeyFor(std::string_view a_key, std::string_view a_home)
    {
        if (a_home.size() < 4) return false;
        return Lower(a_key).find(Lower(a_home)) != std::string::npos;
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
