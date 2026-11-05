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

    // A visit, bed or default player ownership in a mod is not an acquisition signal.
    inline bool ConfirmedOwnership(bool vanillaCell, bool playerOwnsRoom, bool boughtPlot, bool manuallyConfirmed)
    {
        return boughtPlot || manuallyConfirmed || (vanillaCell && playerOwnsRoom);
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
