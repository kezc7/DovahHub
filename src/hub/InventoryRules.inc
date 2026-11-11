    // --- Inventory actions. The item kind decides which actions native allows; the page only
    // draws what native lists, and native re-checks everything when an action arrives. ---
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

    // A body's own armour (BodyArmor.h): never loot, gear or an outfit piece.
    bool IsBodyArmor(const RE::TESObjectARMO* a_armor)
    {
        if (!a_armor) {
            return true;
        }
        const char* name = a_armor->GetName();
        DovahHub::BodyArmor::Record record;
        record.nonPlayable = (a_armor->formFlags & RE::TESObjectARMO::RecordFlags::kNonPlayable) != 0;
        record.named = name && name[0] != '\0';
        record.hasModel = !a_armor->armorAddons.empty();
        record.slots = static_cast<std::uint32_t>(a_armor->GetSlotMask().underlying());
        record.value = a_armor->value;
        record.weight = a_armor->weight;
        record.rating = static_cast<float>(a_armor->armorRating) / 100.0f;  // the record's own rating
        return DovahHub::BodyArmor::IsBodyPart(record);
    }

    ItemKind ClassifyItem(RE::TESBoundObject* object)
    {
        if (!object) {
            return ItemKind::Other;
        }
        if (auto* weapon = object->As<RE::TESObjectWEAP>()) {
            if (weapon->weaponData.flags.any(RE::TESObjectWEAP::Data::Flag::kNonPlayable) || weapon->IsBound()) {
                return ItemKind::Other;
            }
            switch (weapon->GetWeaponType()) {
            case RE::WEAPON_TYPE::kOneHandSword:
            case RE::WEAPON_TYPE::kOneHandDagger:
            case RE::WEAPON_TYPE::kOneHandAxe:
            case RE::WEAPON_TYPE::kOneHandMace:
            case RE::WEAPON_TYPE::kStaff:
                return ItemKind::OneHandedWeapon;
            case RE::WEAPON_TYPE::kHandToHandMelee:
                return ItemKind::Other;
            default:
                return ItemKind::Weapon;
            }
        }
        if (auto* armor = object->As<RE::TESObjectARMO>()) {
            return IsBodyArmor(armor) ? ItemKind::Other : ItemKind::Armor;
        }
        if (object->GetFormType() == RE::FormType::Ammo) {
            return ItemKind::Ammo;
        }
        if (auto* light = object->As<RE::TESObjectLIGH>()) {
            return light->CanBeCarried() ? ItemKind::Torch : ItemKind::Other;
        }
        if (object->GetFormType() == RE::FormType::Scroll) {
            return ItemKind::Scroll;
        }
        if (auto* alchemy = object->As<RE::AlchemyItem>()) {
            return alchemy->IsPoison() ? ItemKind::Poison : ItemKind::Consumable;
        }
        if (object->GetFormType() == RE::FormType::Ingredient) {
            return ItemKind::Consumable;
        }
        if (object->As<RE::TESObjectBOOK>()) {
            return ItemKind::Book;
        }
        return ItemKind::Other;
    }

    bool IsEquippable(ItemKind kind)
    {
        switch (kind) {
        case ItemKind::OneHandedWeapon:
        case ItemKind::Weapon:
        case ItemKind::Armor:
        case ItemKind::Ammo:
        case ItemKind::Torch:
        case ItemKind::Scroll:
            return true;
        default:
            return false;
        }
    }

    // One carried item split into its instances. GetInventory() copies each InventoryEntryData,
    // but the ExtraDataList pointers inside are the game's own, so they can go straight to the
    // equip/drop calls. Instances without extra data are only counted (plainCount).
    struct ItemInstances
    {
        std::int32_t total = 0;
        std::int32_t wornCount = 0;
        std::int32_t plainCount = 0;
        RE::ExtraDataList* wornRight = nullptr;
        RE::ExtraDataList* wornLeft = nullptr;
        std::vector<std::pair<RE::ExtraDataList*, std::int32_t>> unworn;
    };

    ItemInstances InspectInstances(const RE::InventoryEntryData& entry, std::int32_t total)
    {
        ItemInstances out;
        out.total = total;
        std::int32_t listed = 0;
        if (entry.extraLists) {
            for (auto* xList : *entry.extraLists) {
                if (!xList) {
                    continue;
                }
                const std::int32_t count = std::max<std::int32_t>(1, xList->GetCount());
                listed += count;
                const bool right = xList->HasType<RE::ExtraWorn>();
                const bool left = xList->HasType<RE::ExtraWornLeft>();
                if (right || left) {
                    out.wornCount += count;
                    if (right && !out.wornRight) {
                        out.wornRight = xList;
                    }
                    if (left && !out.wornLeft) {
                        out.wornLeft = xList;
                    }
                } else {
                    out.unworn.emplace_back(xList, count);
                }
            }
        }
        out.plainCount = std::max<std::int32_t>(0, total - listed);
        return out;
    }

    // The player's real InventoryEntryData for an object (favourites must be
    // set on the game's own entry, not on GetInventory()'s copy).
    RE::InventoryEntryData* FindRealInventoryEntry(RE::PlayerCharacter* player, RE::TESBoundObject* object)
    {
        auto* changes = player ? player->GetInventoryChanges() : nullptr;
        if (!changes || !changes->entryList) {
            return nullptr;
        }
        for (auto* entry : *changes->entryList) {
            if (entry && entry->object == object) {
                return entry;
            }
        }
        return nullptr;
    }

    // Vanilla's LeftHand equip slot (Skyrim.esm 00013F43), resolved and
    // type-checked at kDataLoaded; "Equip Left" is hidden if it isn't found.
    RE::BGSEquipSlot* g_leftHandSlot = nullptr;
    RE::BGSEquipSlot* g_rightHandSlot = nullptr;  // Skyrim.esm 00013F42

    std::vector<std::string> AllowedItemActions(ItemKind kind, const ItemInstances& inst, bool quest, bool favorite, bool hasRealEntry)
    {
        std::vector<std::string> actions;
        const std::int32_t unwornCount = inst.total - inst.wornCount;
        if (IsEquippable(kind)) {
            if (inst.wornCount > 0) {
                actions.emplace_back("unequip");
            }
            // Left hand specifically (controller LT), for when both hands
            // hold a copy and plain "unequip" would take the right one.
            if (inst.wornLeft && kind == ItemKind::OneHandedWeapon && g_leftHandSlot) {
                actions.emplace_back("unequipLeft");
            }
            // The only copy is in one hand: move it to the other (LT / RT, as
            // the vanilla menu does) -- unequip, then equip on the next task.
            if (unwornCount == 0 && kind == ItemKind::OneHandedWeapon && g_leftHandSlot) {
                if (inst.wornRight && !inst.wornLeft) {
                    actions.emplace_back("moveLeft");
                } else if (inst.wornLeft && !inst.wornRight) {
                    actions.emplace_back("moveRight");
                }
            }
            if (unwornCount > 0) {
                actions.emplace_back("equip");
                if (kind == ItemKind::OneHandedWeapon && g_leftHandSlot) {
                    actions.emplace_back("equipLeft");
                }
            }
        }
        if (kind == ItemKind::Consumable) {
            actions.emplace_back("use");
        }
        if (kind == ItemKind::Book) {
            actions.emplace_back("read");
        }
        if (hasRealEntry) {
            actions.emplace_back(favorite ? "unfavorite" : "favorite");
        }
        if (!quest && unwornCount > 0) {
            actions.emplace_back("drop");
        }
        return actions;
    }

