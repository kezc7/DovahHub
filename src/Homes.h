#pragma once
#include "third_party/nlohmann/json.hpp"
#include "HomesState.h"
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace RE { class Actor; class TESForm; }
namespace SKSE { class SerializationInterface; }

// Player houses you own (LocTypePlayerHouse locations with a room owned by you or your
// faction, or a bought Hearthfire plot), who you know is there now, and your last visit.
namespace DovahHub::Homes
{
    inline constexpr std::uint32_t kRecord = 0x484F4D45;  // HOME
    inline constexpr std::uint32_t kVersion = 3;

    struct Helpers
    {
        std::function<std::string(const RE::TESForm*)> key;
        std::function<std::string()> date;
        std::function<bool(RE::Actor*)> known;                       // you have talked, or they follow you
        std::function<std::map<std::uint32_t, std::string>()> family;  // actor FormID -> "spouse" / "child"
        std::function<bool(RE::Actor*)> following;                   // DHUB-162: in your party, as Companions decides it
    };
    void Configure(Helpers helpers);  // kDataLoaded: also starts listening
    void SetReady(bool ready);
    nlohmann::json Snapshot();  // game thread
    std::string Change(std::string_view payload); // hide or restore a discovered home
    std::vector<std::pair<std::string, std::string>> Owned();  // {key, name}
    // The owned homes for other mods: [{key, name, hold, holdKey, cells: [cell keys], why}] (keys as helpers.key
    // makes them). Game thread.
    nlohmann::json OwnedDetails();
    void Save(SKSE::SerializationInterface* intfc);
    void Load(SKSE::SerializationInterface* intfc, std::uint32_t version, std::uint32_t length);
    void Revert();
}
