    // --- Alchemy. Every ingredient with its four effects, which ones the player has discovered
    // (IngredientItem::gamedata.knownEffectFlags, bit i = effect i) and how many are carried. The
    // page works out what can be brewed. Read-only. ---
    void RefreshAlchemy(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: alchemy send failed because the Meridian view is invalid");
            return;
        }

        std::unordered_map<const RE::TESBoundObject*, std::int32_t> carried;
        if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Is3DLoaded()) {
            std::optional<InventoryMap> ownInventory;
            for (const auto& [object, entry] : InventoryOf(player, sharedInventory, ownInventory)) {
                if (object && entry.first > 0 && object->GetFormType() == RE::FormType::Ingredient) {
                    carried[object] = entry.first;
                }
            }
        }

        std::string script = "window.dovahhubSetAlchemy({\"ingredients\":[";
        std::size_t ingredientCount = 0;
        if (auto* dataHandler = RE::TESDataHandler::GetSingleton()) {
            for (auto* ingredient : dataHandler->GetFormArray<RE::IngredientItem>()) {
                if (!ingredient || ingredient->effects.empty()) {
                    continue;
                }
                const char* name = ingredient->GetName();
                if (!name || name[0] == '\0') {
                    continue;
                }
                const auto known = ingredient->gamedata.knownEffectFlags;
                std::string effects;
                std::uint32_t index = 0;
                for (auto* effect : ingredient->effects) {
                    const auto bit = index++;
                    auto* base = effect ? effect->baseEffect : nullptr;
                    const char* effectName = base ? base->GetName() : nullptr;
                    if (!effectName || effectName[0] == '\0') {
                        continue;
                    }
                    if (!effects.empty()) {
                        effects.push_back(',');
                    }
                    effects += "{\"id\":" + EscapeJavaScriptString(HexFormId(base->GetFormID()));
                    effects += ",\"name\":" + EscapeJavaScriptString(effectName);
                    effects += ",\"known\":";
                    effects += bit < 16 && (known & (1u << bit)) != 0 ? "true" : "false";
                    effects += ",\"hostile\":";
                    effects += base->IsHostile() || base->IsDetrimental() ? "true" : "false";
                    effects += '}';
                }
                if (effects.empty()) {
                    continue;
                }
                if (ingredientCount++) {
                    script.push_back(',');
                }
                const auto it = carried.find(ingredient);
                script += "{\"id\":" + EscapeJavaScriptString(HexFormId(ingredient->GetFormID()));
                script += ",\"name\":" + EscapeJavaScriptString(name);
                script += ",\"count\":" + std::to_string(it != carried.end() ? it->second : 0);
                script += ",\"effects\":[" + effects + "]}";
            }
        }
        script += "]});";

        logger::info("DovahHub: alchemy resolved with {} ingredients ({} kinds carried)", ingredientCount, carried.size());
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: alchemy send failed because Meridian rejected the dispatch");
        }
    }

    // --- The crafting station we took over: set when the vanilla CraftingMenu opens at a
    // kCreateObject station with the setting on, cleared on every close. Game thread only. ---
    struct CraftStation
    {
        RE::TESFurniture* furniture = nullptr;
        RE::ObjectRefHandle ref;
        std::string name;
        RE::ActorValue skill = RE::ActorValue::kNone;
    };

    std::optional<CraftStation> g_craftStation;
    // The vanilla menu has been told to quit; DovahHub opens once it has.
    bool g_craftTakeoverPending = false;

    bool IsCraftSkill(RE::ActorValue skill)
    {
        const auto value = static_cast<std::int32_t>(skill);
        return value >= static_cast<std::int32_t>(RE::ActorValue::kOneHanded) &&
               value <= static_cast<std::int32_t>(RE::ActorValue::kEnchanting);
    }

    // How many of a material the player has, counted the same way
    // BGSConstructibleObject::CreateItem checks it (quest items excluded).
    std::int32_t CraftMaterialCount(RE::PlayerCharacter* player, const RE::TESBoundObject* object)
    {
        auto* changes = player ? player->GetInventoryChanges() : nullptr;
        if (!changes || !object) {
            return 0;
        }
        return changes->GetCount(object, [](const RE::InventoryEntryData* entry) { return !entry->IsQuestObject(); });
    }

    RE::TESBoundObject* CraftedItemOf(const RE::BGSConstructibleObject* recipe)
    {
        auto* created = recipe ? recipe->createdItem : nullptr;
        return created && created->IsBoundObject() ? static_cast<RE::TESBoundObject*>(created) : nullptr;
    }

    // The made item's group in the Crafting sidebar.
    const char* CraftKind(RE::TESBoundObject* item)
    {
        if (item->IsWeapon()) return "weapon";
        if (item->IsAmmo()) return "ammo";
        if (auto* armor = item->As<RE::TESObjectARMO>()) {
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            const bool jewellerySlot = armor->HasPartOf(Slot::kRing) || armor->HasPartOf(Slot::kAmulet) || armor->HasPartOf(Slot::kCirclet);
            return jewellerySlot && !(armor->GetArmorRating() > 0.0f) ? "jewellery" : "armour";
        }
        if (auto* alchemy = item->As<RE::AlchemyItem>()) return alchemy->IsFood() ? "food" : "potion";
        if (item->GetFormType() == RE::FormType::Scroll) return "scroll";
        return "other";
    }

    // Station kind from the furniture's crafting keywords (mod stations carrying one count too).
    // Only "smelter" changes the page so far.
    const char* CraftStationType(RE::TESFurniture* furniture)
    {
        if (!furniture) return "other";
        if (furniture->HasKeywordString("CraftingSmelter")) return "smelter";
        if (furniture->HasKeywordString("CraftingTanningRack")) return "tanning";
        if (furniture->HasKeywordString("CraftingCookpot")) return "cooking";
        if (furniture->HasKeywordString("CraftingSmithingForge") || furniture->HasKeywordString("CraftingSmithingSkyforge")) return "forge";
        return "other";
    }

    // A made item filed as ore or ingot (vanilla's VendorItemOreIngot keyword).
    bool IsOreOrIngot(RE::TESBoundObject* item)
    {
        const auto* keywords = item ? item->As<RE::BGSKeywordForm>() : nullptr;
        return keywords && keywords->HasKeywordString("VendorItemOreIngot");
    }

    // The station's recipes: every constructible object the game's CanBeCreatedOnWorkbench accepts
    // (station keyword, then conditions such as perks and "has some of this material"). Mod
    // recipes are included by the same rule. station is null when the menu was opened elsewhere,
    // which hides the Crafting tab.
    void RefreshCrafting(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: crafting send failed because the Meridian view is invalid");
            return;
        }

        if (!g_craftStation) {
            if (!g_viewApi->ExecuteJavaScript(view, "window.dovahhubSetCrafting({\"station\":null,\"recipes\":[]});")) {
                logger::error("DovahHub: crafting send failed because Meridian rejected the dispatch");
            }
            return;
        }

        const auto& station = *g_craftStation;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const char* skillName = IsCraftSkill(station.skill) ? SkillName(station.skill) : nullptr;
        const char* stationType = CraftStationType(station.furniture);

        std::string script = "window.dovahhubSetCrafting({\"station\":{\"name\":";
        script += EscapeJavaScriptString(station.name);
        script += ",\"skill\":";
        script += skillName ? EscapeJavaScriptString(skillName) : "null";
        script += ",\"type\":";
        script += EscapeJavaScriptString(stationType);
        script += "},\"recipes\":[";

        const auto museum = BuildMuseumStates();
        std::size_t recipeCount = 0;
        if (auto* dataHandler = RE::TESDataHandler::GetSingleton(); dataHandler && player) {
            for (auto* recipe : dataHandler->GetFormArray<RE::BGSConstructibleObject>()) {
                if (!recipe || !recipe->CanBeCreatedOnWorkbench(station.furniture, true)) {
                    continue;
                }
                auto* item = CraftedItemOf(recipe);
                const char* name = item ? item->GetName() : nullptr;
                if (!name || name[0] == '\0') {
                    continue;
                }

                std::string materials;
                bool canMake = true;
                bool melt = false;  // melts a weapon or armour down
                std::map<RE::FormID, std::int32_t> totalNeeded;
                if (recipe->requiredItems.containerObjects) {
                    for (std::uint32_t i = 0; i < recipe->requiredItems.numContainerObjects; ++i) {
                        const auto* entry = recipe->requiredItems.containerObjects[i];
                        if (!entry || !entry->obj) {
                            continue;
                        }
                        if (entry->obj->IsWeapon() || entry->obj->IsArmor()) {
                            melt = true;
                        }
                        const std::int32_t needed = std::abs(entry->count);
                        const std::int32_t sumNeeded = (totalNeeded[entry->obj->GetFormID()] += needed);
                        const std::int32_t have = CraftMaterialCount(player, entry->obj);
                        if (have < sumNeeded) {
                            canMake = false;
                        }
                        const char* materialName = entry->obj->GetName();
                        if (!materials.empty()) {
                            materials.push_back(',');
                        }
                        materials += "{\"name\":" + EscapeJavaScriptString(materialName && materialName[0] ? materialName : "Unknown item");
                        materials += ",\"needed\":" + std::to_string(needed);
                        materials += ",\"have\":" + std::to_string(have) + '}';
                    }
                }

                if (recipeCount++) {
                    script.push_back(',');
                }
                script += "{\"id\":" + EscapeJavaScriptString(HexFormId(recipe->GetFormID()));
                script += ",\"name\":" + EscapeJavaScriptString(name);
                // The made item's form, for the station preview.
                script += ",\"itemFormId\":" + EscapeJavaScriptString(std::to_string(item->GetFormID()));
                script += ",\"count\":" + std::to_string(recipe->data.numConstructed);
                script += ",\"kind\":" + EscapeJavaScriptString(CraftKind(item));
                script += ",\"museum\":" + MuseumStateJson(museum, item->GetFormID());
                script += ",\"subtype\":" + EscapeJavaScriptString(ItemSubtype(item));
                script += ",\"value\":" + std::to_string(RE::TESValueForm::GetFormValue(item));
                // Weight and armour class feed the list and its Armor / Clothing split. TESForm::GetWeight is
                // -1 for forms with no weight field (arrows, bolts); leave it out then.
                if (const float weight = item->GetWeight(); weight >= 0.0f) {
                    script += ",\"weight\":" + FormatRecordValue(weight);
                }
                if (const auto* armor = item->As<RE::TESObjectARMO>()) {
                    script += ",\"armorClass\":";
                    script += armor->IsHeavyArmor() ? "\"heavy\"" : armor->IsLightArmor() ? "\"light\"" : "\"clothing\"";
                }
                if (auto* weapon = item->As<RE::TESObjectWEAP>()) {
                    script += ",\"damage\":" + std::to_string(weapon->GetAttackDamage());
                } else if (auto* armor = item->As<RE::TESObjectARMO>(); armor && armor->GetArmorRating() > 0.0f) {
                    script += ",\"armor\":" + FormatRecordValue(armor->GetArmorRating());
                }
                script += ",\"ingot\":";
                script += IsOreOrIngot(item) ? "true" : "false";
                script += ",\"melt\":";
                script += melt ? "true" : "false";
                script += ",\"materials\":[" + materials + "]";
                script += ",\"canMake\":";
                script += canMake ? "true" : "false";
                script += '}';
            }
        }
        script += "]});";

        logger::info("DovahHub: crafting resolved with {} recipes at {} ({})", recipeCount, station.name, stationType);
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: crafting send failed because Meridian rejected the dispatch");
        }
    }

    struct CraftOutcome
    {
        bool ok;
        std::string message;
    };

    // Make one recipe at the station. Everything is re-checked: the recipe is looked up again,
    // must still pass the station and condition check, and every material must be carried. The
    // item is made by BGSConstructibleObject::CreateItem, experience uses the game's CalcSkillUse,
    // and ItemCrafted plus the story manager's craft event are sent, as the vanilla menu does.
    CraftOutcome CraftRecipe(RE::FormID formId)
    {
        if (!g_craftStation) {
            return { false, "DovahHub isn't at a crafting station." };
        }
        const auto& station = *g_craftStation;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* recipe = RE::TESForm::LookupByID<RE::BGSConstructibleObject>(formId);
        auto* item = CraftedItemOf(recipe);
        if (!player || !item) {
            return { false, "That recipe no longer exists." };
        }
        const char* rawName = item->GetName();
        const std::string name = rawName && rawName[0] ? rawName : "item";
        if (!recipe->CanBeCreatedOnWorkbench(station.furniture, true)) {
            return { false, Ui("{0} can't be made here.", name) };
        }
        if (recipe->data.numConstructed == 0) {
            return { false, Ui("Couldn't make {0}.", name) };
        }
        if (recipe->requiredItems.numContainerObjects > 0 && !recipe->requiredItems.containerObjects) {
            return { false, Ui("Couldn't make {0}.", name) };
        }
        std::map<RE::FormID, std::int32_t> totalNeeded;
        for (std::uint32_t i = 0; i < recipe->requiredItems.numContainerObjects; ++i) {
            const auto* entry = recipe->requiredItems.containerObjects[i];
            if (!entry || !entry->obj) {
                return { false, Ui("Couldn't make {0}.", name) };
            }
            const std::int32_t sumNeeded = (totalNeeded[entry->obj->GetFormID()] += std::abs(entry->count));
            if (CraftMaterialCount(player, entry->obj) < sumNeeded) {
                const char* materialName = entry->obj->GetName();
                return { false, Ui("Not enough {0}.", materialName && materialName[0] ? std::string(materialName) : std::string("materials")) };
            }
        }
        if (!recipe->CreateItem()) {
            return { false, Ui("Couldn't make {0}.", name) };
        }

        float experience = 0.0f;
        if (IsCraftSkill(station.skill)) {
            experience = recipe->CalcSkillUse();
            player->AddSkillExperience(station.skill, experience);
        }

        // ItemCrafted's flags are only partly understood (CommonLib notes
        // unk08 for weapon smithing and alchemy, unk0A for weapon smithing).
        if (auto* source = RE::ItemCrafted::GetEventSource()) {
            RE::ItemCrafted::Event event{};
            event.item = item;
            event.unk08 = station.skill == RE::ActorValue::kSmithing;
            event.unk0A = station.skill == RE::ActorValue::kSmithing && item->IsWeapon();
            source->SendEvent(&event);
        }
        if (const auto ref = station.ref.get()) {
            if (auto* manager = RE::BGSStoryEventManager::GetSingleton()) {
                const RE::BGSCraftItemEvent event(ref.get(), ref->GetCurrentLocation(), item);
                manager->AddEvent(event);
            }
        }

        const auto count = recipe->data.numConstructed;
        logger::info("DovahHub: crafted {:08X} -> {} x{} ({} {} experience)", formId, name, count, experience,
                     IsCraftSkill(station.skill) ? SkillName(station.skill) : "no");
        return { true, count > 1 ? Ui("Made {0} ({1}).", name, count) : Ui("Made {0}.", name) };
    }

