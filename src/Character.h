#pragma once
// DHUB-195: the Character sheet (read-only player numbers: actor values, the player's spells, two globals and the bounties) (src/Character.cpp).
#include <string>
#include "Inventory.h"
#include "host/HostView.h"

namespace DovahHub::Character
{
    // A number for the page: one decimal place, or null when it isn't finite.
    std::string JsonNumber(float value);
    // Sends the Character sheet to the page (game thread), reading the inventory unless given one.
    void RefreshCharacter(Host::View::ViewHandle view, const Inventory::InventoryMap* sharedInventory = nullptr);
}
