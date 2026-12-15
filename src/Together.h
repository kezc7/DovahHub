#pragma once
#include "TogetherState.h"
#include <functional>
#include <string>

namespace RE { class Actor; class TESForm; }
namespace SKSE { class SerializationInterface; }

// Per-companion history: time together, kills, places found, quests, gifts and
// favourite places, recorded while they travel with the player.
namespace DovahHub::Together
{
    struct Helpers
    {
        std::function<std::string(const RE::TESForm*)> key;  // "Plugin|ID", as the Companions tab uses
        std::function<std::string()> date;                   // the game's date, as the page shows it
        std::function<bool(const RE::Actor*)> summon;        // summons and other temporary helpers
        std::function<bool(RE::Actor*)> party;               // DHUB-258: following the player, as Companions lists them
    };
    void Configure(Helpers helpers);  // kDataLoaded: also starts listening
    void SetReady(bool ready);        // a save has loaded (or a new game started)
    void Checkpoint();                // game thread: who is with you now
    Json Snapshot(const std::string& key);  // game thread
    Json Joined();  // [{key, name, days, date, place}]
    void Save(SKSE::SerializationInterface* intfc);
    void Load(SKSE::SerializationInterface* intfc, std::uint32_t version, std::uint32_t length);
    void Revert();
}
