#pragma once
// DHUB-195: an item's inventory category and finer kind (src/ItemCategories.cpp). Game thread.

namespace DovahHub::ItemCategories
{
    // 0 Weapons, 1 Apparel, 2 Potions, 3 Scrolls, 4 Food, 5 Ingredients, 6 Books, 7 Keys, 8 Misc.
    int InventoryCategoryRank(RE::TESBoundObject* object);
    // The label for a rank: "Weapons" ... "Misc".
    const char* InventoryCategoryLabel(int categoryRank);
    // "sword", "ring", "poison"...; "" for the category icon.
    const char* ItemSubtype(RE::TESBoundObject* object);
}
