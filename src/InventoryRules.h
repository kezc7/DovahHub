#pragma once
// DHUB-195: Which actions an inventory item allows: its kind, its instances (worn, plain, with extra data), and the hands. (src/InventoryRules.cpp).
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace DovahHub::InventoryRules
{
    enum class ItemKind
    {
        Other,
        OneHandedWeapon, // sword, dagger, war axe, mace, staff: can also go in the left hand
        Weapon,
        Armor,
        Ammo,
        Torch,
        Scroll,
        Consumable,      // potions, food, ingredients
        Poison,
        Book
    };

    // One carried item split into its instances (see the .cpp).
    struct ItemInstances
    {
        std::int32_t total = 0;
        std::int32_t wornCount = 0;
        std::int32_t plainCount = 0;
        RE::ExtraDataList* wornRight = nullptr;
        RE::ExtraDataList* wornLeft = nullptr;
        std::vector<std::pair<RE::ExtraDataList*, std::int32_t>> unworn;
    };

    bool IsBodyArmor(const RE::TESObjectARMO* a_armor);
    ItemKind ClassifyItem(RE::TESBoundObject* object);
    bool IsEquippable(ItemKind kind);
    ItemInstances InspectInstances(const RE::InventoryEntryData& entry, std::int32_t total);
    RE::InventoryEntryData* FindRealInventoryEntry(RE::PlayerCharacter* player, RE::TESBoundObject* object);
    // Vanilla's LeftHand and RightHand equip slots (Skyrim.esm 00013F43, 00013F42), set at kDataLoaded.
    extern RE::BGSEquipSlot* g_leftHandSlot;
    extern RE::BGSEquipSlot* g_rightHandSlot;
    std::vector<std::string> AllowedItemActions(ItemKind kind, const ItemInstances& inst, bool quest, bool favorite, bool hasRealEntry);
}
