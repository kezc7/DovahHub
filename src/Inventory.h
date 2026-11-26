#pragma once
// DHUB-195: the shared inventory read, moved from main.cpp's hub/Common.inc as it was.
#include <optional>

namespace DovahHub::Inventory
{
    // One inventory read shared by refreshes that run together (on open and after an action).
    // A refresh given none reads its own.
    using InventoryMap = RE::TESObjectREFR::InventoryItemMap;

    inline const InventoryMap& InventoryOf(RE::PlayerCharacter* player, const InventoryMap* shared, std::optional<InventoryMap>& own)
    {
        return shared ? *shared : own.emplace(player->GetInventory());
    }
}
