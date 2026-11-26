#pragma once
// DHUB-195: the shared inventory read, moved from main.cpp's hub/Common.inc as it was, and the Inventory tab's refresh
// (src/Inventory.cpp).
#include <optional>
#include "host/HostView.h"

namespace DovahHub::Inventory
{
    // One inventory read shared by refreshes that run together (on open and after an action).
    // A refresh given none reads its own.
    using InventoryMap = RE::TESObjectREFR::InventoryItemMap;

    inline const InventoryMap& InventoryOf(RE::PlayerCharacter* player, const InventoryMap* shared, std::optional<InventoryMap>& own)
    {
        return shared ? *shared : own.emplace(player->GetInventory());
    }

    // Sends the Inventory tab's rows to the page (game thread), reading the inventory unless given one.
    void RefreshInventory(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr);
}
