    // --- DHUB-195: Legacy of the Dragonborn's museum markers and the Museum tab are in src/Museum.cpp; the names stay as they
    // were here. ---
    using DovahHub::Museum::g_museumMarkers;
    using DovahHub::Museum::MuseumLookup;
    using DovahHub::Museum::g_museumLookup;
    using DovahHub::Museum::MuseumStates;
    using DovahHub::Museum::ResetMuseumLists;
    using DovahHub::Museum::FindMuseumLists;
    using DovahHub::Museum::BuildMuseumStates;
    using DovahHub::Museum::MuseumStateJson;
    using DovahHub::Museum::OnWebGetMuseum;
    using DovahHub::Museum::OnWebMuseumPage;

    struct InventoryRow
    {
        int categoryRank;
        std::string name;
        std::int32_t count;
        std::string modelPath;
        std::string formId;
        std::string equipped; // "", "right", "left", "both"
        bool favorite = false;
        bool quest = false;
        bool poison = false;
        bool read = false; // a book the player has read (the game's own kHasBeenRead flag)
        std::int32_t dropCount = 0;
        std::vector<std::string> actions;
        const char* compareSlot = nullptr;
        float compareValue = 0.0f;
        const char* subtype = "";
        std::int32_t value = 0;
        float weight = 0.0f;
        bool enchanted = false;
        // Ammo damage and kind, and armour class, straight from the record.
        float ammoDamage = -1.0f;
        const char* ammoKind = "";   // arrow | bolt
        const char* armorClass = ""; // light | heavy | clothing
        std::string museum = "null"; // as JSON
    };

    using DovahHub::ItemCategories::ItemSubtype;  // DHUB-195: src/ItemCategories.cpp

    // DHUB-195: form keys are in src/FormKeys.cpp.
    using DovahHub::FormKeys::HexFormId;
    using DovahHub::FormKeys::FormKey;

    using DovahHub::SafeNumber::FormatRecordValue;  // DHUB-195: src/SafeNumber.h

    // Equipment slot a weapon or armour piece competes for, using Loot's "best held" classes
    // (one-handed, two-handed, ranged, shield, head, body, hands, feet). Staffs, bound and
    // non-playable weapons, and unarmoured clothing or jewellery have no slot.
    const char* CompareSlotOf(RE::TESBoundObject* object)
    {
        if (const auto* weapon = object->As<RE::TESObjectWEAP>()) {
            if (weapon->weaponData.flags.any(RE::TESObjectWEAP::Data::Flag::kNonPlayable) || weapon->IsBound()) {
                return nullptr;
            }
            switch (weapon->GetWeaponType()) {
            case RE::WEAPON_TYPE::kOneHandSword:
            case RE::WEAPON_TYPE::kOneHandDagger:
            case RE::WEAPON_TYPE::kOneHandAxe:
            case RE::WEAPON_TYPE::kOneHandMace:
                return "oneHanded";
            case RE::WEAPON_TYPE::kTwoHandSword:
            case RE::WEAPON_TYPE::kTwoHandAxe:
                return "twoHanded";
            case RE::WEAPON_TYPE::kBow:
            case RE::WEAPON_TYPE::kCrossbow:
                return "ranged";
            default:
                return nullptr;
            }
        }
        if (auto* armor = object->As<RE::TESObjectARMO>()) {
            if (IsBodyArmor(armor) || !(armor->GetArmorRating() > 0.0f)) {
                return nullptr;
            }
            if (armor->IsShield()) {
                return "shield";
            }
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            if (armor->HasPartOf(Slot::kBody)) {
                return "body";
            }
            if (armor->HasPartOf(Slot::kHead) || armor->HasPartOf(Slot::kHair)) {
                return "head";
            }
            if (armor->HasPartOf(Slot::kHands)) {
                return "hands";
            }
            if (armor->HasPartOf(Slot::kFeet)) {
                return "feet";
            }
        }
        return nullptr;
    }

    void RefreshInventory(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr)
    {
        logger::info("DovahHub: inventory refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: inventory send failed because the Meridian view is invalid");
            return;
        }

        const auto museum = BuildMuseumStates();
        std::vector<InventoryRow> rows;

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            logger::warn("DovahHub: inventory unavailable because the player reference is unavailable");
        } else {
            std::optional<InventoryMap> ownInventory;
            const auto& inventory = InventoryOf(player, sharedInventory, ownInventory);
            const auto* playerBase = player->GetActorBase();
            const int playerSex = playerBase && playerBase->GetSex() == RE::SEXES::kFemale ?
                RE::TESBipedModelForm::Sexes::kFemale : RE::TESBipedModelForm::Sexes::kMale;
            std::unordered_set<RE::TESBoundObject*> realEntries;
            if (auto* changes = player->GetInventoryChanges(); changes && changes->entryList) {
                for (auto* realEntry : *changes->entryList) {
                    if (realEntry && realEntry->object) {
                        realEntries.insert(realEntry->object);
                    }
                }
            }
            for (const auto& [object, entry] : inventory) {
                if (!object || entry.first <= 0 || !entry.second) {
                    continue;
                }

                const char* displayName = entry.second->GetDisplayName();
                if (!displayName || displayName[0] == '\0') {
                    continue;
                }

                InventoryRow row{ InventoryCategoryRank(object), displayName, entry.first, {}, {} };
                if (const auto* model = object->As<RE::TESModel>()) {
                    if (const char* modelPath = model->GetModel(); modelPath && modelPath[0] != '\0') {
                        row.modelPath = modelPath;
                    }
                } else if (const auto* biped = object->As<RE::TESBipedModelForm>()) {
                    // Armour has no TESModel; its ground models are the per-sex world models. Prefer the
                    // player's sex, then the other (many items only fill the male one).
                    for (const int sex : { playerSex, 1 - playerSex }) {
                        if (const char* modelPath = biped->worldModels[sex].GetModel(); modelPath && modelPath[0] != '\0') {
                            row.modelPath = modelPath;
                            break;
                        }
                    }
                }
                // Name + category isn't unique (two mods can share both). The runtime FormID is unique
                // within a snapshot and is what the page keys selection on.
                row.formId = std::to_string(object->GetFormID());
                row.museum = MuseumStateJson(museum, object->GetFormID());

                const auto kind = ClassifyItem(object);
                const auto instances = InspectInstances(*entry.second, entry.first);
                row.equipped = instances.wornRight && instances.wornLeft ? "both" : instances.wornRight ? "right" : instances.wornLeft ? "left" : "";
                row.favorite = entry.second->IsFavorited();
                row.quest = entry.second->IsQuestObject();
                row.poison = kind == ItemKind::Poison;
                if (const auto* book = object->As<RE::TESObjectBOOK>()) {
                    row.read = book->IsRead();
                }
                row.dropCount = row.quest ? 0 : std::max<std::int32_t>(0, instances.total - instances.wornCount);
                row.actions = AllowedItemActions(kind, instances, row.quest, row.favorite, realEntries.contains(object));
                // The value the vanilla Inventory menu shows (perks, smithing and enchantment included).
                row.subtype = ItemSubtype(object);
                row.value = entry.second->GetValue();
                row.weight = entry.second->GetWeight();
                row.enchanted = entry.second->IsEnchanted();
                if (const auto* ammo = object->As<RE::TESAmmo>()) {
                    const auto& data = ammo->GetRuntimeData().data;
                    // Damage as the inventory shows it, perks included (record values can differ, e.g. arrows).
                    // PlayerCharacter::GetDamage (40253) handles weapons and ammo and returns 0 otherwise;
                    // the record value is the fallback.
                    const float shown = player->GetDamage(entry.second.get());
                    row.ammoDamage = std::isfinite(shown) && shown > 0.0f ? shown : data.damage;
                    row.ammoKind = data.flags.any(RE::AMMO_DATA::Flag::kNonBolt) ? "arrow" : "bolt";
                } else if (auto* armor = object->As<RE::TESObjectARMO>()) {
                    // Rings, necklaces and circlets without an armour rating are jewellery: no class.
                    using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
                    const bool jewellery = !(armor->GetArmorRating() > 0.0f) &&
                                           (armor->HasPartOf(Slot::kRing) || armor->HasPartOf(Slot::kAmulet) || armor->HasPartOf(Slot::kCirclet));
                    row.armorClass = armor->IsHeavyArmor() ? "heavy" : armor->IsLightArmor() ? "light" :
                                     jewellery ? "" : armor->IsClothing() ? "clothing" : "";
                }
                if (const char* slot = CompareSlotOf(object)) {
                    row.compareSlot = slot;
                    row.compareValue = object->IsWeapon() ? player->GetDamage(entry.second.get()) : player->GetArmorValue(entry.second.get());
                }
                rows.push_back(std::move(row));
            }
        }

        std::stable_sort(rows.begin(), rows.end(), [](const InventoryRow& a, const InventoryRow& b) {
            if (a.categoryRank != b.categoryRank) {
                return a.categoryRank < b.categoryRank;
            }
            return std::lexicographical_compare(
                a.name.begin(), a.name.end(), b.name.begin(), b.name.end(),
                [](unsigned char lhs, unsigned char rhs) {
                    return std::tolower(lhs) < std::tolower(rhs);
                });
        });

        std::string script = "window.dovahhubSetInventory([";
        bool firstItem = true;
        for (const auto& row : rows) {
            if (!firstItem) {
                script.push_back(',');
            }
            script += "{\"name\":";
            script += EscapeJavaScriptString(row.name);
            script += ",\"count\":";
            script += std::to_string(row.count);
            script += ",\"category\":";
            script += EscapeJavaScriptString(InventoryCategoryLabel(row.categoryRank));
            script += ",\"modelPath\":";
            script += row.modelPath.empty() ? "null" : EscapeJavaScriptString(row.modelPath);
            script += ",\"formId\":";
            script += EscapeJavaScriptString(row.formId);
            script += ",\"museum\":";
            script += row.museum;
            script += ",\"equipped\":";
            script += EscapeJavaScriptString(row.equipped);
            script += ",\"favorite\":";
            script += row.favorite ? "true" : "false";
            script += ",\"quest\":";
            script += row.quest ? "true" : "false";
            script += ",\"poison\":";
            script += row.poison ? "true" : "false";
            script += ",\"read\":";
            script += row.read ? "true" : "false";
            script += ",\"dropCount\":";
            script += std::to_string(row.dropCount);
            script += ",\"subtype\":\"";
            script += row.subtype;
            script += "\",\"value\":";
            script += std::to_string(row.value);
            script += ",\"weight\":";
            script += std::isfinite(row.weight) && row.weight >= 0.0f ? FormatRecordValue(std::round(row.weight * 10.0f) / 10.0f) : "null";
            script += ",\"enchanted\":";
            script += row.enchanted ? "true" : "false";
            if (row.ammoKind[0] != '\0' && std::isfinite(row.ammoDamage) && row.ammoDamage >= 0.0f) {
                script += ",\"ammo\":{\"kind\":\"";
                script += row.ammoKind;
                script += "\",\"damage\":";
                script += FormatRecordValue(std::round(row.ammoDamage * 10.0f) / 10.0f);
                script += '}';
            }
            if (row.armorClass[0] != '\0') {
                script += ",\"armorClass\":\"";
                script += row.armorClass;
                script += '"';
            }
            if (row.compareSlot && std::isfinite(row.compareValue)) {
                script += ",\"compare\":{\"slot\":\"";
                script += row.compareSlot;
                script += "\",\"value\":";
                script += FormatRecordValue(std::round(row.compareValue * 10.0f) / 10.0f);
                script += '}';
            }
            script += ",\"actions\":[";
            for (std::size_t i = 0; i < row.actions.size(); ++i) {
                if (i) {
                    script.push_back(',');
                }
                script += EscapeJavaScriptString(row.actions[i]);
            }
            script += "]}";
            firstItem = false;
        }
        script += "]);";

        logger::info("DovahHub: inventory snapshot resolved with item count {}", rows.size());
        if (rows.empty()) {
            logger::info("DovahHub: inventory snapshot is empty");
        }

        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: inventory sent to page");
        } else {
            logger::error("DovahHub: inventory send failed because Meridian rejected the dispatch");
        }
    }

    // Spell skill -> school bucket. Spells without a clear school fall back to Powers.
    const char* SchoolCategory(RE::ActorValue skill)
    {
        switch (skill) {
        case RE::ActorValue::kAlteration:
            return "Alteration";
        case RE::ActorValue::kConjuration:
            return "Conjuration";
        case RE::ActorValue::kDestruction:
            return "Destruction";
        case RE::ActorValue::kIllusion:
            return "Illusion";
        case RE::ActorValue::kRestoration:
            return "Restoration";
        default:
            return "Powers";
        }
    }

    struct SpellRow
    {
        std::string name;
        std::string category;
        std::string type;
        std::int32_t cost;
        bool equipped;
        std::string description;
        std::string formId;  // stable key and action target
        std::string slot;             // "right", "left", "both", "voice" or ""
        bool favorite = false;
        std::vector<std::string> actions;
        // Skill level: the highest minimum skill among the spell's effects, -1 if none.
        std::int32_t skillLevel = -1;
    };

