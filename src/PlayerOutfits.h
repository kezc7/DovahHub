#pragma once
#include "PlayerOutfitState.h"
#include <functional>
namespace SKSE {class SerializationInterface;}
namespace DovahHub::PlayerOutfits
{
    constexpr std::uint32_t kRecord=0x504F5554; // POUT, per-save player presets
    using BusyCheck=bool(*)();
    using Notify=std::function<void(bool,const std::string&)>;
    nlohmann::json Snapshot(BusyCheck busy);
    void Change(std::string_view payload,BusyCheck busy,Notify notify);
    // Game thread, a few times a second (and as the sleep menu opens): if automatic changes are on
    // and the situation (0 adventuring, 1 town, 2 home, 3 bed) calls for a different outfit, change
    // into it. announce reports the result (a HUD line).
    void Tick(int situation,BusyCheck busy,Notify announce);
    std::uint64_t Epoch();
    // The player's outfit the last finished change put on: its id (0 = what they had on before an
    // automatic change), name, and whether the automatic changes did it.
    struct Worn { std::uint32_t id=0; std::string name; bool automatic=false; };
    Worn LastWorn();
    // The saved outfits ({id, name}) and the automatic slots, without reading the inventory.
    nlohmann::json Presets();
    // Any case; 0 when there's none.
    std::uint32_t PresetIdByName(std::string_view name);
    std::uint64_t Revision();
    void Save(SKSE::SerializationInterface* serialization);
    void Load(SKSE::SerializationInterface* serialization,std::uint32_t version,std::uint32_t length);
    void Revert();
}
