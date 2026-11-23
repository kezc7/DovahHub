#include "pch.h"
#include "ItemCategories.h"

// DHUB-195: moved from main.cpp's sections as they were, into a translation unit of its own.
// An item's inventory category, as the game's menu groups them, and its finer kind for the icon.
namespace DovahHub::ItemCategories
{
    // Hard-coded match to vanilla's inventory categories: Weapons, Apparel, Potions (poisons
    // included), Scrolls, Food, Ingredients, Books, Keys, then Misc. Only used to order the
    // snapshot sent to the page.
    int InventoryCategoryRank(RE::TESBoundObject* object)
    {
        if (!object) {
            return 8;
        }

        switch (object->GetFormType()) {
        case RE::FormType::Weapon:
        case RE::FormType::Ammo:  // arrows and bolts sit under Weapons in the game's menu
            return 0;
        case RE::FormType::Armor:
            return 1;
        case RE::FormType::AlchemyItem:
            if (const auto* alchemy = object->As<RE::AlchemyItem>(); alchemy && alchemy->IsFood()) {
                return 4;
            }
            return 2;
        case RE::FormType::Scroll:
            return 3;
        case RE::FormType::Ingredient:
            return 5;
        case RE::FormType::Book:
        case RE::FormType::Note:
            return 6;
        case RE::FormType::KeyMaster:
            return 7;
        default:
            return 8;
        }
    }

    // Labels matching the ranks returned by InventoryCategoryRank above.
    // Kept as a fixed lookup, not a generic category registry.
    const char* InventoryCategoryLabel(int categoryRank)
    {
        switch (categoryRank) {
        case 0:
            return "Weapons";
        case 1:
            return "Apparel";
        case 2:
            return "Potions";
        case 3:
            return "Scrolls";
        case 4:
            return "Food";
        case 5:
            return "Ingredients";
        case 6:
            return "Books";
        case 7:
            return "Keys";
        default:
            return "Misc";
        }
    }
    // Finer item kind for the list icon and tooltip: weapon animation type, main armour slot or
    // a few misc kinds. Empty means use the category icon.
    const char* ItemSubtype(RE::TESBoundObject* object)
    {
        if (auto* weapon = object->As<RE::TESObjectWEAP>()) {
            switch (weapon->GetWeaponType()) {
            case RE::WEAPON_TYPE::kOneHandSword: return "sword";
            case RE::WEAPON_TYPE::kOneHandDagger: return "dagger";
            case RE::WEAPON_TYPE::kOneHandAxe: return "waraxe";
            case RE::WEAPON_TYPE::kOneHandMace: return "mace";
            case RE::WEAPON_TYPE::kTwoHandSword: return "greatsword";
            case RE::WEAPON_TYPE::kTwoHandAxe: return weapon->HasKeywordString("WeapTypeWarhammer") ? "warhammer" : "battleaxe";
            case RE::WEAPON_TYPE::kBow: return "bow";
            case RE::WEAPON_TYPE::kCrossbow: return "crossbow";
            case RE::WEAPON_TYPE::kStaff: return "staff";
            default: return "";
            }
        }
        if (auto* armor = object->As<RE::TESObjectARMO>()) {
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            if (armor->IsShield()) return "shield";
            if (armor->HasPartOf(Slot::kBody)) return "body";
            if (armor->HasPartOf(Slot::kHead) || armor->HasPartOf(Slot::kHair) || armor->HasPartOf(Slot::kCirclet)) return "head";
            if (armor->HasPartOf(Slot::kHands)) return "hands";
            if (armor->HasPartOf(Slot::kFeet)) return "feet";
            if (armor->HasPartOf(Slot::kRing)) return "ring";
            if (armor->HasPartOf(Slot::kAmulet)) return "amulet";
            return "";
        }
        if (object->IsAmmo()) return "ammo";
        if (object->IsSoulGem()) return "soulgem";
        if (object->IsLockpick()) return "lockpick";
        if (const auto* alchemy = object->As<RE::AlchemyItem>(); alchemy && alchemy->IsPoison()) return "poison";
        return "";
    }
}
