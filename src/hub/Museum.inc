    // --- Legacy of the Dragonborn museum markers. The Curator's Companion quest script
    // TCC_IconSetScript holds three form lists: dbmNew (needed), dbmFound (found, not displayed)
    // and dbmDisp (on display). Legacy fills them with FormList.AddForm, so most entries live in
    // scriptAddedTempForms. Read-only. ---

    // A copy of DovahHubSettings::museumMarkers, set when the settings load
    // or change (game thread).
    bool g_museumMarkers = false;

    enum class MuseumLookup
    {
        kNotSearched,
        kFound,
        kNotFound
    };

    struct MuseumLists
    {
        RE::BGSListForm* needed = nullptr;    // dbmNew
        RE::BGSListForm* found = nullptr;     // dbmFound
        RE::BGSListForm* displayed = nullptr; // dbmDisp
    };

    MuseumLookup g_museumLookup = MuseumLookup::kNotSearched;
    MuseumLists g_museumLists;

    std::vector<std::string> g_museumPages;
    std::uint32_t g_museumSend = 0;

    // At kPostLoadGame and kNewGame: search again after the next load, once
    // its scripts are bound.
    void ResetMuseumLists()
    {
        g_museumLookup = MuseumLookup::kNotSearched;
        g_museumLists = {};
        g_museumPages.clear();
        ++g_museumSend;
    }

    RE::BGSListForm* MuseumListProperty(RE::BSScript::Object& script, const char* name)
    {
        const auto* variable = script.GetProperty(name);
        if (!variable || !variable->IsObject()) {
            return nullptr;
        }
        return variable->Unpack<RE::BGSListForm*>();
    }

    std::size_t MuseumListSize(const RE::BGSListForm* list)
    {
        return list->forms.size() + (list->scriptAddedTempForms ? list->scriptAddedTempForms->size() : 0);
    }

    // Once per load, on the game thread: find the quest carrying TCC_IconSetScript and read its
    // three list properties. No hard-coded FormIDs.
    void FindMuseumLists()
    {
        if (g_museumLookup != MuseumLookup::kNotSearched) {
            return;
        }
        g_museumLookup = MuseumLookup::kNotFound;

        const auto started = std::chrono::steady_clock::now();
        const auto elapsedMs = [&started]() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        };
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!policy || !dataHandler) {
            logger::warn("DovahHub: museum lists not searched because the script VM or data handler is unavailable");
            return;
        }

        RE::BSTSmartPointer<RE::BSScript::Object> script;
        RE::TESQuest* owner = nullptr;
        for (auto* quest : dataHandler->GetFormArray<RE::TESQuest>()) {
            if (!quest) {
                continue;
            }
            const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
            if (handle == policy->EmptyHandle()) {
                continue;
            }
            if (vm->FindBoundObject(handle, "TCC_IconSetScript", script) && script) {
                owner = quest;
                break;
            }
        }
        if (!owner) {
            logger::info("DovahHub: museum lists not found because no quest has TCC_IconSetScript ({} ms)", elapsedMs());
            return;
        }

        const MuseumLists lists{
            MuseumListProperty(*script, "dbmNew"),
            MuseumListProperty(*script, "dbmFound"),
            MuseumListProperty(*script, "dbmDisp"),
        };
        const char* missing = !lists.needed ? "dbmNew" : !lists.found ? "dbmFound" : !lists.displayed ? "dbmDisp" : nullptr;
        if (missing) {
            logger::warn("DovahHub: museum lists not found because {} on quest {:08X} is missing or not a form list", missing, owner->GetFormID());
            return;
        }

        g_museumLists = lists;
        g_museumLookup = MuseumLookup::kFound;
        logger::info("DovahHub: museum lists found on quest {:08X} in {} ms (needed {}, found {}, displayed {})",
                     owner->GetFormID(), elapsedMs(), MuseumListSize(lists.needed), MuseumListSize(lists.found),
                     MuseumListSize(lists.displayed));
    }

    using MuseumStates = std::unordered_map<RE::FormID, const char*>;

    // FormID -> state map per snapshot; empty when markers are off or the lists weren't found.
    // An item on several lists takes the later state (displayed > found > needed).
    MuseumStates BuildMuseumStates()
    {
        MuseumStates states;
        if (!g_museumMarkers) {
            return states;
        }
        FindMuseumLists();
        if (g_museumLookup != MuseumLookup::kFound) {
            return states;
        }
        const auto add = [&states](const RE::BGSListForm* list, const char* state) {
            for (const auto* form : list->forms) {
                if (form) {
                    states[form->GetFormID()] = state;
                }
            }
            if (list->scriptAddedTempForms) {
                for (const auto id : *list->scriptAddedTempForms) {
                    states[id] = state;
                }
            }
        };
        add(g_museumLists.needed, "needed");
        add(g_museumLists.found, "found");
        add(g_museumLists.displayed, "displayed");
        return states;
    }

    // The row's "museum" value: "needed", "found", "displayed" or null.
    std::string MuseumStateJson(const MuseumStates& states, RE::FormID id)
    {
        const auto it = states.find(id);
        return it != states.end() ? EscapeJavaScriptString(it->second) : "null";
    }

    // --- Museum tab. Everything on Legacy's three lists, sent when the tab opens: on display,
    // carried now, found but elsewhere, and still needed. ---
    const char* MuseumItemType(const RE::TESForm* a_form)
    {
        switch (a_form->GetFormType()) {
        case RE::FormType::Weapon: return "Weapon";
        case RE::FormType::Armor: return "Apparel";
        case RE::FormType::Book: return "Book";
        case RE::FormType::Ingredient: return "Ingredient";
        case RE::FormType::AlchemyItem: return "Potion";
        case RE::FormType::Scroll: return "Scroll";
        case RE::FormType::SoulGem: return "Soul gem";
        case RE::FormType::KeyMaster: return "Key";
        case RE::FormType::Ammo: return "Ammo";
        case RE::FormType::Light: return "Light";
        case RE::FormType::Misc: return "Misc";
        default: return "Item";
        }
    }

    // Forms carry their plugin filename, not a mod title. Keep the filename in the payload but
    // give a readable label for a few bundled files with awkward names.
    std::string_view MuseumSourceName(std::string_view a_plugin)
    {
        struct SourceName
        {
            std::string_view plugin;
            std::string_view name;
        };
        constexpr std::array<SourceName, 6> names{{
            { "Skyrim.esm", "Skyrim" },
            { "Update.esm", "Skyrim Update" },
            { "Dawnguard.esm", "Dawnguard" },
            { "HearthFires.esm", "Hearthfire" },
            { "Dragonborn.esm", "Dragonborn" },
            { "LegacyoftheDragonborn.esm", "Legacy of the Dragonborn" },
        }};
        for (const auto& entry : names) {
            if (a_plugin == entry.plugin) {
                return entry.name;
            }
        }
        if (a_plugin == "ccbgssse001-fish.esm") {
            return "Fishing";
        }
        return {};
    }

    // Legacy's lists include craftable replicas. A replica isn't a findable original, so it's
    // left out of this view (Legacy's lists are untouched).
    bool IsMuseumReplica(std::string_view a_name)
    {
        constexpr std::string_view marker = "(replica)";
        return std::search(a_name.begin(), a_name.end(), marker.begin(), marker.end(),
                           [](unsigned char left, unsigned char right) {
                               return std::tolower(left) == std::tolower(right);
                           }) != a_name.end();
    }

    // A page's script stays under this: Magelight 1.7's page thread dropped the 400-item pages
    // (about 66 KB) without a word, every time.
    constexpr std::size_t kMuseumPageBytes = 24 * 1024;
    // The last museum send, page by page: the page asks for each next one (and again for one that
    // didn't arrive), since Magelight drops calls sent in the same frame. Game thread.
    Host::View::ViewHandle g_museumView = Host::View::INVALID_VIEW_HANDLE;

    void SendMuseum(Host::View::ViewHandle a_view = Host::View::INVALID_VIEW_HANDLE)
    {
        const auto view = a_view == Host::View::INVALID_VIEW_HANDLE ? g_view : a_view;
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            return;
        }
        FindMuseumLists();
        if (g_museumLookup != MuseumLookup::kFound) {
            g_viewApi->ExecuteJavaScript(view, "window.dovahhubSetMuseum && window.dovahhubSetMuseum({\"available\":false,\"items\":[]});");
            return;
        }
        const auto started = std::chrono::steady_clock::now();
        MuseumStates states;  // displayed over found, found over needed
        const auto add = [&states](const RE::BGSListForm* a_list, const char* a_state) {
            for (const auto* form : a_list->forms) {
                if (form) {
                    states[form->GetFormID()] = a_state;
                }
            }
            if (a_list->scriptAddedTempForms) {
                for (const auto id : *a_list->scriptAddedTempForms) {
                    states[id] = a_state;
                }
            }
        };
        add(g_museumLists.needed, "needed");
        add(g_museumLists.found, "found");
        add(g_museumLists.displayed, "displayed");

        std::unordered_set<RE::FormID> carried;
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            for (const auto& [object, entry] : player->GetInventory()) {
                if (object && entry.first > 0) {
                    carried.insert(object->GetFormID());
                }
            }
        }

        std::vector<std::string> items;
        items.reserve(states.size());
        std::size_t unnamed = 0, replicas = 0;
        std::array<std::size_t, 4> counts{};  // displayed, carried, found, needed
        for (const auto& [id, state] : states) {
            const auto* form = RE::TESForm::LookupByID(id);
            const char* name = form ? form->GetName() : nullptr;
            if (!form || !name || name[0] == '\0') {
                ++unnamed;
                continue;
            }
            if (IsMuseumReplica(name)) {
                ++replicas;
                continue;
            }
            std::string status = state;
            if (status != "displayed" && carried.contains(id)) {
                status = "carried";
            }
            counts[status == "displayed" ? 0 : status == "carried" ? 1 : status == "found" ? 2 : 3]++;
            const auto* file = form->GetFile(0);
            const std::string plugin = file ? std::string(file->GetFilename()) : std::string();
            const std::string_view namedSource = MuseumSourceName(plugin);
            const std::string source = namedSource.empty() ? plugin : std::string(namedSource);
            items.push_back("{\"id\":\"" + std::format("{:08X}", id) + "\",\"name\":" + EscapeJavaScriptString(name) +
                            ",\"type\":" + EscapeJavaScriptString(MuseumItemType(form)) + ",\"plugin\":" + EscapeJavaScriptString(plugin) +
                            ",\"source\":" + EscapeJavaScriptString(source) +
                            ",\"state\":" + EscapeJavaScriptString(status) + "}");
        }
        // In pages of at most kMuseumPageBytes: Magelight drops a big call without a word. The first
        // page goes now; the page asks for the rest one at a time and keeps the list back until it has
        // them all.
        ++g_museumSend;
        g_museumView = view;
        g_museumPages.clear();
        std::vector<std::pair<std::size_t, std::size_t>> ranges;  // [first, last) of items
        for (std::size_t first = 0, bytes = 0, i = 0; i <= items.size(); ++i) {
            if (i == items.size() || (i > first && bytes + items[i].size() + 1 > kMuseumPageBytes - 160)) {
                ranges.emplace_back(first, i);
                first = i;
                bytes = 0;
            }
            if (i < items.size()) {
                bytes += items[i].size() + 1;
            }
        }
        const std::size_t pages = ranges.size();
        for (std::size_t page = 0; page < pages; ++page) {
            std::string script = std::format("window.dovahhubSetMuseum && window.dovahhubSetMuseum({{\"available\":true,\"send\":{},\"page\":{},\"pages\":{},\"items\":[",
                                             g_museumSend, page, pages);
            for (auto i = ranges[page].first; i < ranges[page].second; ++i) {
                script += i > ranges[page].first ? "," : "";
                script += items[i];
            }
            script += "]});";
            g_museumPages.push_back(std::move(script));
        }
        g_viewApi->ExecuteJavaScript(view, g_museumPages.front().c_str());
        logger::info("DovahHub: museum page 1 of {} sent ({} bytes, send {})", pages, g_museumPages.front().size(), g_museumSend);
        logger::info("DovahHub: museum sent in {} page(s): {} displayed, {} carried, {} found elsewhere, {} needed ({} replicas and {} unnamed left out) in {} ms",
                     pages, counts[0], counts[1], counts[2], counts[3], replicas, unnamed,
                     std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    }

    void OnWebGetMuseum(const char*)
    {
        DovahHub::GameThread::Defer([]() { SendMuseum(); });
    }

    // Page: {send, page}: the next page of that send, or one that didn't arrive.
    void OnWebMuseumPage(const char* a_payload)
    {
        logger::info("DovahHub: museum page request received: {}", a_payload ? a_payload : "");
        const auto send = static_cast<std::uint32_t>(ExtractJsonNumberField(a_payload, "send").value_or(0.0));
        const auto page = static_cast<std::size_t>((std::max)(0.0, ExtractJsonNumberField(a_payload, "page").value_or(0.0)));
        DovahHub::GameThread::Defer([send, page]() {
            if (send != g_museumSend || page >= g_museumPages.size() || !g_viewApi || !g_viewApi->IsValid(g_museumView)) {
                logger::info("DovahHub: museum page {} of send {} not sent (current send {}, {} page(s))", page + 1, send, g_museumSend, g_museumPages.size());
                return;
            }
            g_viewApi->ExecuteJavaScript(g_museumView, g_museumPages[page].c_str());
            logger::info("DovahHub: museum page {} of {} sent ({} bytes, send {})", page + 1, g_museumPages.size(), g_museumPages[page].size(), send);
        });
    }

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

    std::string HexFormId(RE::FormID id)
    {
        char buffer[9]{};
        std::snprintf(buffer, sizeof(buffer), "%08X", id);
        return buffer;
    }

    // Load-order-independent key for a form: plugin and local FormID ("Skyrim.esm|0001A2B3").
    // Location and quest notes are stored under it with a prefix.
    std::string FormKey(const RE::TESForm* form)
    {
        std::string plugin = "Unknown";
        if (auto* file = form->GetFile(0)) {
            plugin = std::string(file->GetFilename());
        }
        return plugin + "|" + HexFormId(form->GetLocalFormID());
    }

    std::string FormatRecordValue(float value)
    {
        char buffer[32]{};
        const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::general, 6);
        return error == std::errc{} ? std::string(buffer, end) : std::string("0");
    }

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

