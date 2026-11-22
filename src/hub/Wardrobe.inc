    // --- Wardrobe: follower outfits, the way Tailor (heathbrownkeyworks/Tailor, MIT) does them. An
    // outfit is a list of armour records in wardrobe.json (beside notes.txt, backed up with the
    // portraits). Dressing an NPC gives their base a runtime BGSOutfit with those records: old
    // outfit items removed (Actor::RemoveOutfitItems, 19690), the outfit set
    // (TESNPC::SetDefaultOutfit / SetSleepOutfit), its items made in the hidden outfit inventory
    // (InventoryChanges::InitOutfitItems, 16072) and equipped. The outfit change flags are cleared
    // so the runtime form never reaches the save; assignments are re-applied after loading and
    // when an assigned NPC's cell attaches, 50 ms apart (dressing many in one frame can overrun
    // RaceMenu's body-morph memory) and retried until their 3D loads. Unique NPCs only, since the
    // outfit lives on the base. ---
    struct WardrobeItem
    {
        std::string key;  // "plugin|local", FormKey
        std::string name;
    };

    struct WardrobeOutfit
    {
        int id = 0;
        std::string name;
        std::vector<WardrobeItem> items;
    };

    struct WardrobeState
    {
        std::vector<WardrobeOutfit> outfits;
        int nextId = 1;
        std::map<std::string, int> assignments;  // person FormKey -> outfit id
        // Per person, by situation (adventuring, town, home, sleep, castle, cold; DHUB-116 added the last two):
        // 0 = falls back (Castle to Town, the rest to their usual), -1 = their own outfit, else an outfit id.
        std::map<std::string, DovahHub::WardrobeRules::Slots> situations;
        // DHUB-116: Random on for a situation: the outfits it picks from, by the same slots.
        std::map<std::string, std::array<std::vector<int>, DovahHub::WardrobeRules::kSlots>> random;
        // DHUB-120: the player's own pieces moved to each person, still theirs to give back.
        std::map<std::string, std::vector<DovahHub::WardrobeRules::Moved>> moved;
        // DHUB-117, DHUB-119, DHUB-120: the Wardrobe's settings.
        DovahHub::WardrobeRules::EmptySlots emptySlots = DovahHub::WardrobeRules::kDefaultEmptySlots;
        DovahHub::WardrobeRules::Who who;
        bool keepFavourites = true;
        // A wig (hair-slot armour) and hair colour (0xRRGGBB) per person.
        std::map<std::string, WardrobeItem> wigs;
        std::map<std::string, std::uint32_t> hair;
    };

    enum WardrobeSituation : int
    {
        kWardrobeAdventuring = DovahHub::WardrobeRules::kAdventuring,
        kWardrobeTown = DovahHub::WardrobeRules::kTown,
        kWardrobeHome = DovahHub::WardrobeRules::kHome,
        kWardrobeSleep = DovahHub::WardrobeRules::kSleep,
        kWardrobeCastle = DovahHub::WardrobeRules::kCastle,
        kWardrobeCold = DovahHub::WardrobeRules::kCold,
        kWardrobeCombat = DovahHub::WardrobeRules::kCombat,  // not a slot: what g_wardrobeWorn says in a fight
    };
    constexpr int kWardrobeSlots = DovahHub::WardrobeRules::kSlots;
    // Six slot names, then "combat".
    constexpr auto kWardrobeSituationNames = DovahHub::WardrobeRules::kNames;

    // The four situations the player's own outfits, the API and kMsgOutfitChanged know: Castle is Town, Cold and a
    // fight are Everyday (adventuring).
    int WardrobeLegacySituation(int a_situation)
    {
        return a_situation == kWardrobeCastle ? kWardrobeTown : a_situation >= kWardrobeSlots || a_situation == kWardrobeCold || a_situation < 0 ? kWardrobeAdventuring : a_situation;
    }

    // Main thread (task queue) only.
    WardrobeState g_wardrobe;
    bool g_wardrobeLoaded = false;
    std::unordered_map<RE::FormID, std::pair<RE::BGSOutfit*, RE::BGSOutfit*>> g_originalOutfits;  // base -> default, sleep
    std::unordered_map<RE::FormID, std::array<RE::BGSOutfit*, 2>> g_wardrobeOutfitForms;          // actor -> pair
    std::atomic<std::uint64_t> g_wardrobeGeneration{ 1 };
    // Assigned actors' FormIDs, for the cell sink (which may run off the
    // main thread): rebuilt whenever assignments change.
    std::mutex g_wardrobeAssignedMutex;
    std::unordered_set<RE::FormID> g_wardrobeAssigned;
    // Main thread: who has situational outfits (polled), what each dressed actor was last put in
    // ({situation, outfit id or 0 = their own}), and who is being previewed (left alone by the poll).
    std::vector<RE::FormID> g_wardrobeSituational;
    std::unordered_map<RE::FormID, std::pair<int, int>> g_wardrobeWorn;
    // DHUB-116: each dressed actor's Random picks: the situation they were rolled in, and the pick per slot. A new
    // situation rolls again; a fight doesn't.
    struct WardrobeRolls
    {
        int situation = -1;
        std::map<int, int> picks;
    };
    std::unordered_map<RE::FormID, WardrobeRolls> g_wardrobeRolls;
    std::unordered_set<RE::FormID> g_wardrobePreviewing;
    // Location types (Skyrim.esm), as Tailor reads them; checked by editor ID at load.
    RE::BGSKeyword* g_kwPlayerHouse = nullptr;
    RE::BGSKeyword* g_kwCastle = nullptr;  // DHUB-116: LocTypeCastle, found by editor ID
    std::vector<RE::BGSKeyword*> g_kwTownish;

    RE::TESForm* FormFromKey(std::string_view a_key)
    {
        const auto bar = a_key.rfind('|');
        if (bar == std::string_view::npos) {
            return nullptr;
        }
        std::uint32_t local = 0;
        const auto hex = a_key.substr(bar + 1);
        if (std::from_chars(hex.data(), hex.data() + hex.size(), local, 16).ec != std::errc{}) {
            return nullptr;
        }
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) {
            return nullptr;
        }
        if (auto* form = data->LookupForm(local, a_key.substr(0, bar)); form && FormKey(form) == a_key) {
            return form;
        }
        // A key names the file FormKey read (GetFile(0)), which isn't always the defining file (Lydia's
        // is "Update.esm|000A2C94"). Try the same local ID in every loaded file's range and keep the
        // form whose own key matches. Cached per key.
        static std::unordered_map<std::string, RE::FormID> resolved;  // hits only: a reference may not exist yet
        static std::mutex resolvedMutex;
        const std::string key(a_key);
        {
            const std::lock_guard lock{ resolvedMutex };
            if (const auto it = resolved.find(key); it != resolved.end()) {
                return RE::TESForm::LookupByID(it->second);
            }
        }
        RE::TESForm* match = nullptr;
        for (auto* file : data->files) {
            if (!file || (file->GetCompileIndex() == 0xFF && !file->IsLight())) {
                continue;
            }
            const RE::FormID id = file->IsLight()
                ? (0xFE000000u | (static_cast<RE::FormID>(file->GetSmallFileCompileIndex()) << 12) | (local & 0xFFF))
                : ((static_cast<RE::FormID>(file->GetCompileIndex()) << 24) | (local & 0xFFFFFF));
            auto* form = RE::TESForm::LookupByID(id);
            if (form && FormKey(form) == a_key) {
                match = form;
                break;
            }
        }
        if (match) {
            const std::lock_guard lock{ resolvedMutex };
            resolved.emplace(key, match->GetFormID());
            logger::info("DovahHub: {} found as {:08X}", key, match->GetFormID());
        }
        return match;
    }

    void RebuildWardrobeAssigned();  // below

    std::filesystem::path WardrobePath()
    {
        return GetPortraitDirectory() / "wardrobe.json";
    }

    void LoadWardrobe()
    {
        try {
        g_wardrobeLoaded = true;
        g_wardrobe = {};
        const std::string text = SaveChoices().wardrobe;
        const auto root = nlohmann::json::parse(text, nullptr, false, true);
        if (!root.is_object()) {
            logger::warn("DovahHub: wardrobe.json could not be read; starting empty");
            return;
        }
        g_wardrobe.nextId = DovahHub::JsonRead::Value(root, "nextId", 1);
        if (const auto it = root.find("outfits"); it != root.end() && it->is_array()) {
            for (const auto& entry : *it) {
                if (!entry.is_object()) {
                    continue;
                }
                WardrobeOutfit outfit;
                outfit.id = DovahHub::JsonRead::Value(entry, "id", 0);
                outfit.name = DovahHub::JsonRead::Value(entry, "name", std::string());
                if (const auto items = entry.find("items"); items != entry.end() && items->is_array()) {
                    for (const auto& item : *items) {
                        if (item.is_object() && item.contains("key")) {
                            outfit.items.push_back({ DovahHub::JsonRead::Value(item, "key", std::string()), DovahHub::JsonRead::Value(item, "name", std::string()) });
                        }
                    }
                }
                if (outfit.id > 0) {
                    g_wardrobe.nextId = (std::max)(g_wardrobe.nextId, outfit.id + 1);
                    g_wardrobe.outfits.push_back(std::move(outfit));
                }
            }
        }
        if (const auto it = root.find("assignments"); it != root.end() && it->is_object()) {
            for (const auto& [person, id] : it->items()) {
                if (id.is_number_integer()) {
                    g_wardrobe.assignments[person] = id.get<int>();
                }
            }
        }
        if (const auto it = root.find("situations"); it != root.end() && it->is_object()) {
            for (const auto& [person, slots] : it->items()) {
                if (!slots.is_object()) {
                    continue;
                }
                DovahHub::WardrobeRules::Slots ids{};
                bool any = false;
                for (int i = 0; i < kWardrobeSlots; ++i) {
                    const auto value = slots.find(kWardrobeSituationNames[i]);
                    if (value != slots.end() && value->is_number_integer()) {
                        ids[i] = (std::max)(-1, value->get<int>());
                        any = any || ids[i] != 0;
                    }
                }
                if (any) {
                    g_wardrobe.situations[person] = ids;
                }
            }
        }
        if (const auto it = root.find("random"); it != root.end() && it->is_object()) {
            for (const auto& [person, slots] : it->items()) {
                if (!slots.is_object()) {
                    continue;
                }
                std::array<std::vector<int>, kWardrobeSlots> pools{};
                bool any = false;
                for (int i = 0; i < kWardrobeSlots; ++i) {
                    const auto value = slots.find(kWardrobeSituationNames[i]);
                    if (value == slots.end() || !value->is_array()) {
                        continue;
                    }
                    for (const auto& id : *value) {
                        if (id.is_number_integer() && id.get<int>() > 0 && pools[i].size() < 16 &&
                            std::find(pools[i].begin(), pools[i].end(), id.get<int>()) == pools[i].end()) {
                            pools[i].push_back(id.get<int>());
                        }
                    }
                    any = any || !pools[i].empty();
                }
                if (any) {
                    g_wardrobe.random[person] = pools;
                }
            }
        }
        if (const auto it = root.find("moved"); it != root.end() && it->is_object()) {
            for (const auto& [person, pieces] : it->items()) {
                if (!pieces.is_array()) {
                    continue;
                }
                for (const auto& piece : pieces) {
                    if (piece.is_object() && piece.contains("key")) {
                        DovahHub::WardrobeRules::AddMoved(g_wardrobe.moved[person],
                                                          { DovahHub::JsonRead::Value(piece, "key", std::string()), DovahHub::JsonRead::Value(piece, "enchant", std::string()),
                                                            DovahHub::JsonRead::Value(piece, "temper", 0), DovahHub::JsonRead::Value(piece, "name", std::string()) });
                    }
                }
            }
        }
        if (const auto it = root.find("settings"); it != root.end() && it->is_object()) {
            using namespace DovahHub::WardrobeRules;
            g_wardrobe.emptySlots = EmptySlotsFrom(it->value("emptySlots", std::string()));
            g_wardrobe.who.followers = AccessFrom(it->value("followers", std::string()), Access::Full);
            g_wardrobe.who.friends = AccessFrom(it->value("friends", std::string()), Access::SaveOnly);
            g_wardrobe.who.others = AccessFrom(it->value("others", std::string()), Access::Off);
            g_wardrobe.keepFavourites = it->value("keepFavourites", true);
        }
        if (const auto it = root.find("wigs"); it != root.end() && it->is_object()) {
            for (const auto& [person, wig] : it->items()) {
                if (wig.is_object() && wig.contains("key")) {
                    g_wardrobe.wigs[person] = { DovahHub::JsonRead::Value(wig, "key", std::string()), DovahHub::JsonRead::Value(wig, "name", std::string()) };
                }
            }
        }
        if (const auto it = root.find("hair"); it != root.end() && it->is_object()) {
            for (const auto& [person, colour] : it->items()) {
                if (colour.is_number_unsigned()) {
                    g_wardrobe.hair[person] = colour.get<std::uint32_t>() & 0xFFFFFF;
                }
            }
        }
        RebuildWardrobeAssigned();
        logger::info("DovahHub: wardrobe loaded ({} outfit(s), {} assignment(s))", g_wardrobe.outfits.size(), g_wardrobe.assignments.size());
            } catch (const nlohmann::json::exception& error) {
            g_wardrobe = {};
            g_wardrobeLoaded = true;
            SetSaveWardrobe("{}");
            RebuildWardrobeAssigned();
            logger::warn("DovahHub: malformed saved wardrobe ignored: {}", error.what());
        }
    }

    void SaveWardrobe()
    {
        // DHUB-154: never an empty wardrobe over the save's: only once a save is ready and its wardrobe was read.
        if (!g_saveReady.load() || !g_wardrobeLoaded) {
            logger::warn("DovahHub: wardrobe not saved: {}", g_saveReady.load() ? "this save's wardrobe wasn't read first" : "no save is ready");
            return;
        }
        nlohmann::json root;
        root["version"] = 1;
        root["nextId"] = g_wardrobe.nextId;
        root["outfits"] = nlohmann::json::array();
        for (const auto& outfit : g_wardrobe.outfits) {
            nlohmann::json items = nlohmann::json::array();
            for (const auto& item : outfit.items) {
                items.push_back({ { "key", item.key }, { "name", item.name } });
            }
            root["outfits"].push_back({ { "id", outfit.id }, { "name", outfit.name }, { "items", items } });
        }
        root["assignments"] = nlohmann::json::object();
        for (const auto& [person, id] : g_wardrobe.assignments) {
            root["assignments"][person] = id;
        }
        root["situations"] = nlohmann::json::object();
        for (const auto& [person, ids] : g_wardrobe.situations) {
            nlohmann::json slots = nlohmann::json::object();
            for (int i = 0; i < kWardrobeSlots; ++i) {
                if (ids[i] != 0) {
                    slots[kWardrobeSituationNames[i]] = ids[i];
                }
            }
            root["situations"][person] = slots;
        }
        root["random"] = nlohmann::json::object();
        for (const auto& [person, pools] : g_wardrobe.random) {
            nlohmann::json slots = nlohmann::json::object();
            for (int i = 0; i < kWardrobeSlots; ++i) {
                if (!pools[i].empty()) {
                    slots[kWardrobeSituationNames[i]] = pools[i];
                }
            }
            if (!slots.empty()) {
                root["random"][person] = slots;
            }
        }
        root["moved"] = nlohmann::json::object();
        for (const auto& [person, pieces] : g_wardrobe.moved) {
            nlohmann::json list = nlohmann::json::array();
            for (const auto& piece : pieces) {
                list.push_back({ { "key", piece.key }, { "enchant", piece.enchant }, { "temper", piece.temper }, { "name", piece.name } });
            }
            if (!list.empty()) {
                root["moved"][person] = list;
            }
        }
        {
            using namespace DovahHub::WardrobeRules;
            root["settings"] = { { "emptySlots", EmptySlotsName(g_wardrobe.emptySlots) }, { "followers", AccessName(g_wardrobe.who.followers) },
                                 { "friends", AccessName(g_wardrobe.who.friends) }, { "others", AccessName(g_wardrobe.who.others) },
                                 { "keepFavourites", g_wardrobe.keepFavourites } };
        }
        root["wigs"] = nlohmann::json::object();
        for (const auto& [person, wig] : g_wardrobe.wigs) {
            root["wigs"][person] = { { "key", wig.key }, { "name", wig.name } };
        }
        root["hair"] = nlohmann::json::object();
        for (const auto& [person, colour] : g_wardrobe.hair) {
            root["hair"][person] = colour;
        }
        SetSaveWardrobe(root.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
        RebuildWardrobeAssigned();
    }

    // Everyone the wardrobe dresses: an usual outfit, situational ones, or both.
    std::vector<std::string> WardrobePeople()
    {
        std::set<std::string> people;
        for (const auto& [person, id] : g_wardrobe.assignments) {
            people.insert(person);
        }
        for (const auto& [person, ids] : g_wardrobe.situations) {
            people.insert(person);
        }
        for (const auto& [person, pools] : g_wardrobe.random) {
            people.insert(person);
        }
        for (const auto& [person, wig] : g_wardrobe.wigs) {
            people.insert(person);
        }
        for (const auto& [person, colour] : g_wardrobe.hair) {
            people.insert(person);
        }
        return { people.begin(), people.end() };
    }

    void RebuildWardrobeAssigned()
    {
        std::unordered_set<RE::FormID> ids;
        for (const auto& person : WardrobePeople()) {
            if (auto* form = FormFromKey(person)) {
                ids.insert(form->GetFormID());
            }
        }
        // Polled for a new situation or a fight: anyone with situations or Random. Someone with only an usual
        // outfit wears it everywhere, fights included (DHUB-116), so there's nothing to poll.
        std::set<RE::FormID> polled;
        for (const auto& [person, slots] : g_wardrobe.situations) {
            if (auto* form = FormFromKey(person)) {
                polled.insert(form->GetFormID());
            }
        }
        for (const auto& [person, pools] : g_wardrobe.random) {
            if (auto* form = FormFromKey(person)) {
                polled.insert(form->GetFormID());
            }
        }
        g_wardrobeSituational.assign(polled.begin(), polled.end());
        const std::lock_guard lock{ g_wardrobeAssignedMutex };
        g_wardrobeAssigned = std::move(ids);
    }

    const WardrobeOutfit* WardrobeOutfitById(int a_id)
    {
        for (const auto& outfit : g_wardrobe.outfits) {
            if (outfit.id == a_id) {
                return &outfit;
            }
        }
        return nullptr;
    }

    // At data load, before any save changes them: each NPC's own outfits,
    // which Reset puts back.
    void CaptureOriginalOutfits()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) {
            return;
        }
        for (auto* npc : data->GetFormArray<RE::TESNPC>()) {
            if (npc) {
                g_originalOutfits[npc->GetFormID()] = { npc->defaultOutfit, npc->sleepOutfit };
            }
        }
        logger::info("DovahHub: wardrobe noted the default outfits of {} NPCs", g_originalOutfits.size());
    }

    // Puts a_outfit on the actor (null leaves them bare of outfit items) and
    // equips what it gives them. a_sleep is their sleep outfit to set.
    bool WardrobeDress(RE::Actor* a_actor, RE::BGSOutfit* a_outfit, RE::BGSOutfit* a_sleep, bool a_now)
    {
        auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!npc || a_actor->IsPlayerRef()) {
            return false;
        }
        a_actor->InitInventoryIfRequired();
        a_actor->RemoveOutfitItems(nullptr);
        npc->SetDefaultOutfit(a_outfit);
        npc->SetSleepOutfit(a_sleep);
        // Runtime outfit forms have temporary FF FormIDs: never save them.
        npc->RemoveChange(RE::TESNPC::ChangeFlags::kDefaultOutfit);
        npc->RemoveChange(RE::TESNPC::ChangeFlags::kSleepOutfit);
        if (!a_outfit) {
            return true;
        }
        auto* inventory = a_actor->GetInventoryChanges();
        if (!inventory) {
            return false;
        }
        inventory->InitOutfitItems(a_outfit, a_actor->GetLevel());
        const auto outfitId = a_outfit->GetFormID();
        std::vector<std::pair<RE::TESBoundObject*, RE::ExtraDataList*>> wear;
        if (inventory->entryList) {
            for (auto* entry : *inventory->entryList) {
                if (!entry || !entry->object || !entry->extraLists) {
                    continue;
                }
                for (auto* extra : *entry->extraLists) {
                    auto* tag = extra ? extra->GetByType<RE::ExtraOutfitItem>() : nullptr;
                    if (tag && tag->id == outfitId) {
                        wear.emplace_back(entry->object, extra);
                    }
                }
            }
        }
        if (auto* equip = RE::ActorEquipManager::GetSingleton(); equip && !a_actor->IsDisabled()) {
            for (const auto& [object, extra] : wear) {
                equip->EquipObject(a_actor, object, extra, 1, nullptr, !a_now, false, false, a_now);
            }
        }
        logger::info("DovahHub: wardrobe dressed {:08X} in outfit {:08X} ({} of {} item(s) made)", a_actor->GetFormID(), outfitId,
                     wear.size(), a_outfit->outfitItems.size());
        return true;
    }

    // --- Wigs. A wig is hair-slot armour that goes into the runtime outfit with the rest, so it's
    // made, worn and remade like any outfit piece and never sits in their inventory. Headgear wins:
    // if anything the outfit gives shares a slot with the wig, the wig is left out. ---
    std::uint32_t WardrobeSlotsOf(RE::TESForm* a_form, int a_depth = 0)
    {
        if (!a_form || a_depth > 4) {
            return 0;
        }
        if (auto* armor = a_form->As<RE::TESObjectARMO>()) {
            return static_cast<std::uint32_t>(armor->bipedModelData.bipedObjectSlots.underlying());
        }
        std::uint32_t slots = 0;
        if (auto* list = a_form->As<RE::TESLevItem>()) {
            for (const auto& entry : list->entries) {
                slots |= WardrobeSlotsOf(entry.form, a_depth + 1);
            }
        }
        return slots;
    }

    RE::TESObjectARMO* WardrobeWigFor(const std::string& a_person)
    {
        const auto it = g_wardrobe.wigs.find(a_person);
        auto* form = it != g_wardrobe.wigs.end() ? FormFromKey(it->second.key) : nullptr;
        return form ? form->As<RE::TESObjectARMO>() : nullptr;
    }

    // Tailor's EnsureArmorAddonRace: a wig made for other races gets this
    // NPC's race added to its best addon, in memory only, so it still shows.
    void WardrobeFitWig(RE::TESObjectARMO* a_wig, RE::TESNPC* a_npc)
    {
        auto* race = a_npc ? a_npc->GetRace() : nullptr;
        if (!a_wig || !race || a_wig->GetArmorAddon(race)) {
            return;
        }
        const auto sex = static_cast<std::uint32_t>(a_npc->GetSex()) == 1 ? 1u : 0u;
        RE::TESObjectARMA* best = nullptr;
        for (auto* addon : a_wig->armorAddons) {
            const char* model = addon ? addon->bipedModels[sex].GetModel() : nullptr;
            if (model && *model && (!best || addon->additionalRaces.size() > best->additionalRaces.size())) {
                best = addon;
            }
        }
        if (best) {
            best->additionalRaces.push_back(race);
            logger::info("DovahHub: wardrobe: wig {:08X} fitted to race {:08X}", a_wig->GetFormID(), race->GetFormID());
        }
    }

    void WardrobeAddWig(RE::Actor* a_actor, std::vector<RE::TESForm*>& a_forms)
    {
        auto* wig = WardrobeWigFor(FormKey(a_actor));
        if (!wig) {
            return;
        }
        std::uint32_t covered = 0;
        for (auto* form : a_forms) {
            covered |= WardrobeSlotsOf(form);
        }
        const auto wigSlots = WardrobeSlotsOf(wig);
        if ((covered & wigSlots) != 0) {
            logger::info("DovahHub: wardrobe: {:08X}'s wig stays off under their headgear", a_actor->GetFormID());
            return;
        }
        WardrobeFitWig(wig, a_actor->GetActorBase());
        a_forms.push_back(wig);
    }

    // Dresses the actor in these records (armour or leveled lists) through their own pair of
    // runtime outfits (the worn one is never edited in place). a_sleep null = same outfit asleep.
    bool WardrobeDressInForms(RE::Actor* a_actor, const std::vector<RE::TESForm*>& a_forms, RE::BGSOutfit* a_sleep, bool a_now)
    {
        auto& pair = g_wardrobeOutfitForms[a_actor->GetFormID()];
        auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::BGSOutfit>();
        for (auto& form : pair) {
            if (!form && factory) {
                form = factory->Create();
            }
        }
        if (!pair[0] || !pair[1]) {
            return false;
        }
        auto* npc = a_actor->GetActorBase();
        auto* next = npc && npc->defaultOutfit == pair[0] ? pair[1] : pair[0];
        next->outfitItems.clear();
        for (auto* form : a_forms) {
            next->outfitItems.push_back(form);
        }
        return WardrobeDress(a_actor, next, a_sleep ? a_sleep : next, a_now);
    }

    // DHUB-145: the runtime outfits live on the NPC records, which outlast a save. Before another save loads or a new
    // game starts, every record left in one of them gets its own outfits back (as they were at data load), so a person
    // dressed in one save isn't still dressed in the next. The runtime outfits stay in g_wardrobeOutfitForms and are
    // used again (the engine never frees them: they have no FormID), so loading doesn't leave a new pair behind each time.
    void WardrobeRestoreBaseOutfits()
    {
        std::unordered_set<const RE::BGSOutfit*> ours;
        for (const auto& [actor, pair] : g_wardrobeOutfitForms) {
            for (auto* form : pair) {
                if (form) ours.insert(form);
            }
        }
        auto* data = RE::TESDataHandler::GetSingleton();
        if (ours.empty() || !data) {
            return;
        }
        std::size_t restored = 0;
        for (auto* npc : data->GetFormArray<RE::TESNPC>()) {
            if (!npc || (!ours.contains(npc->defaultOutfit) && !ours.contains(npc->sleepOutfit))) {
                continue;
            }
            const auto it = g_originalOutfits.find(npc->GetFormID());
            npc->SetDefaultOutfit(it != g_originalOutfits.end() ? it->second.first : nullptr);
            npc->SetSleepOutfit(it != g_originalOutfits.end() ? it->second.second : nullptr);
            npc->RemoveChange(RE::TESNPC::ChangeFlags::kDefaultOutfit);
            npc->RemoveChange(RE::TESNPC::ChangeFlags::kSleepOutfit);
            ++restored;
        }
        for (auto& [actor, pair] : g_wardrobeOutfitForms) {
            for (auto* form : pair) {
                if (form) form->outfitItems.clear();
            }
        }
        logger::info("DovahHub: wardrobe gave {} NPC record(s) their own outfits back before the next save", restored);
    }

    // These armour records, plus their wig.
    bool WardrobeDressInItems(RE::Actor* a_actor, const std::vector<std::string>& a_keys, bool a_now, std::string* a_missing)
    {
        std::vector<RE::TESForm*> forms;
        for (const auto& key : a_keys) {
            auto* armor = FormFromKey(key);
            if (armor && armor->Is(RE::FormType::Armor)) {
                forms.push_back(armor);
            } else if (a_missing) {
                *a_missing += (a_missing->empty() ? "" : ", ") + key;
            }
        }
        WardrobeAddWig(a_actor, forms);
        return WardrobeDressInForms(a_actor, forms, nullptr, a_now);
    }

    // --- DHUB-117, DHUB-118, DHUB-120: the copies of a record someone carries, told apart by what was done to
    // them. A copy with no extra data at all has no ExtraDataList; it's counted from what's left over. ---
    struct WardrobeCopy
    {
        RE::TESBoundObject* object = nullptr;
        RE::ExtraDataList* extra = nullptr;
        bool outfitItem = false;  // made by an outfit (ExtraOutfitItem): the engine's to remove
        bool worn = false;
        bool favourite = false;
        bool quest = false;
        std::string enchant;      // the enchantment's FormKey, "" for none
        float health = 1.0f;      // tempering (ExtraHealth)
        bool enchanted = false;   // its own enchantment, or the record's
    };

    WardrobeCopy WardrobeCopyOf(RE::TESBoundObject* a_object, RE::ExtraDataList* a_extra)
    {
        WardrobeCopy copy;
        copy.object = a_object;
        copy.extra = a_extra;
        if (a_extra) {
            copy.outfitItem = a_extra->HasType(RE::ExtraDataType::kOutfitItem);
            copy.worn = a_extra->HasType(RE::ExtraDataType::kWorn) || a_extra->HasType(RE::ExtraDataType::kWornLeft);
            copy.favourite = a_extra->HasType(RE::ExtraDataType::kHotkey);
            if (auto* aliases = a_extra->GetByType<RE::ExtraAliasInstanceArray>()) {
                for (auto* alias : aliases->aliases) {
                    if (alias && alias->alias && alias->alias->IsQuestObject()) copy.quest = true;
                }
            }
            if (auto* enchantment = a_extra->GetByType<RE::ExtraEnchantment>(); enchantment && enchantment->enchantment) {
                copy.enchant = FormKey(enchantment->enchantment);
            }
            if (auto* health = a_extra->GetByType<RE::ExtraHealth>()) copy.health = health->health;
        }
        auto* armor = a_object ? a_object->As<RE::TESObjectARMO>() : nullptr;
        copy.enchanted = !copy.enchant.empty() || (armor && armor->formEnchanting);
        return copy;
    }

    std::vector<WardrobeCopy> WardrobeCopiesOf(RE::Actor* a_actor, RE::TESBoundObject* a_object)
    {
        std::vector<WardrobeCopy> out;
        auto* changes = a_actor && a_object ? a_actor->GetInventoryChanges() : nullptr;
        if (!changes || !changes->entryList) {
            return out;
        }
        // The record's base count in their container, plus what's been added or taken.
        std::int32_t count = 0;
        if (auto* container = a_actor->GetContainer()) {
            container->ForEachContainerObject([&](RE::ContainerObject& a_entry) {
                if (a_entry.obj == a_object) count += a_entry.count;
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }
        for (auto* entry : *changes->entryList) {
            if (!entry || entry->object != a_object) {
                continue;
            }
            count += entry->countDelta;
            if (entry->extraLists) {
                for (auto* extra : *entry->extraLists) {
                    if (!extra) continue;
                    out.push_back(WardrobeCopyOf(a_object, extra));
                    count -= (std::max)(1, static_cast<int>(extra->GetCount()));
                }
            }
        }
        if (count > 0) {
            out.push_back(WardrobeCopyOf(a_object, nullptr));
        }
        return out;
    }

    DovahHub::WardrobeRules::Moved WardrobeMovedOf(const WardrobeCopy& a_copy, const std::string& a_key)
    {
        const char* name = a_copy.extra ? a_copy.extra->GetDisplayName(a_copy.object) : nullptr;
        return { a_key, a_copy.enchant, static_cast<int>(std::lround(a_copy.health * 1000.0f)),
                 name && *name ? std::string(name) : std::string(a_copy.object ? a_copy.object->GetName() : "") };
    }

    // A moved piece they still carry (never an outfit-made copy), or nothing.
    std::optional<WardrobeCopy> WardrobeFindMoved(RE::Actor* a_actor, const DovahHub::WardrobeRules::Moved& a_piece)
    {
        auto* form = FormFromKey(a_piece.key);
        auto* object = form ? form->As<RE::TESBoundObject>() : nullptr;
        for (const auto& copy : WardrobeCopiesOf(a_actor, object)) {
            if (!copy.outfitItem && WardrobeMovedOf(copy, a_piece.key).Same(a_piece)) return copy;
        }
        return std::nullopt;
    }

    // DHUB-120: an outfit with the player's moved pieces in it: the outfit makes only the records no moved piece
    // still with them covers, and the moved pieces go on. A moved piece that's gone (taken back, sold) leaves the
    // books, and its record is made again. Moved pieces are ordinary items, never outfit items, so re-dressing
    // (after a load, a cell attach, a new situation) never removes them.
    bool WardrobeDressInItems(RE::Actor* a_actor, const std::vector<std::string>& a_keys, bool a_now, std::string* a_missing);  // below

    bool WardrobeDressOutfit(RE::Actor* a_actor, const std::string& a_person, const std::vector<std::string>& a_keys, bool a_now, std::string* a_missing)
    {
        const auto books = g_wardrobe.moved.find(a_person);
        if (books == g_wardrobe.moved.end() || books->second.empty()) {
            return WardrobeDressInItems(a_actor, a_keys, a_now, a_missing);
        }
        const auto plan = DovahHub::WardrobeRules::PlanMoved(a_keys, books->second,
            [&](const DovahHub::WardrobeRules::Moved& a_piece) { return WardrobeFindMoved(a_actor, a_piece).has_value(); });
        for (const auto& piece : plan.gone) {
            logger::info("DovahHub: wardrobe: {:08X} no longer has the moved {}; their outfit makes that piece again", a_actor->GetFormID(), piece.name);
            DovahHub::WardrobeRules::RemoveMoved(books->second, piece);
        }
        if (!plan.gone.empty()) {
            if (books->second.empty()) g_wardrobe.moved.erase(books);
            SaveWardrobe();
        }
        const bool ok = WardrobeDressInItems(a_actor, plan.make, a_now, a_missing);
        auto* equip = RE::ActorEquipManager::GetSingleton();
        for (const auto& piece : plan.wear) {
            const auto copy = WardrobeFindMoved(a_actor, piece);
            if (copy && equip && !a_actor->IsDisabled()) {
                equip->EquipObject(a_actor, copy->object, copy->extra, 1, nullptr, !a_now, false, false, a_now);
                logger::info("DovahHub: wardrobe: {:08X} wears the moved {} (the player's own)", a_actor->GetFormID(), piece.name);
            }
        }
        return ok;
    }

    bool WardrobeRestoreOriginal(RE::Actor* a_actor);  // below

    // Their own outfit -- with their wig, when they have one, through a
    // runtime copy of it (their own sleep outfit is kept for bed).
    bool WardrobeDressOwn(RE::Actor* a_actor)
    {
        auto* npc = a_actor->GetActorBase();
        if (!npc || !WardrobeWigFor(FormKey(a_actor))) {
            return WardrobeRestoreOriginal(a_actor);
        }
        const auto it = g_originalOutfits.find(npc->GetFormID());
        if (it == g_originalOutfits.end()) {
            return false;
        }
        std::vector<RE::TESForm*> forms;
        if (it->second.first) {
            for (auto* form : it->second.first->outfitItems) {
                if (form) {
                    forms.push_back(form);
                }
            }
        }
        WardrobeAddWig(a_actor, forms);
        return WardrobeDressInForms(a_actor, forms, it->second.second, false);
    }

    // --- Hair colour (as Tailor's RetintActorHair). Every hair-tint material on the actor gets a
    // per-actor copy with the colour set: the engine shares hair materials by content, so editing
    // one in place would recolour everyone with that hair. The copy goes through
    // SetMaterial(.., false), which files it in the engine's material cache; ours is freed unless
    // adopted. The NPC record isn't touched, so nothing reaches the save; the colour is reapplied
    // whenever their 3D is rebuilt (after dressing and on cell attach, at 1, 5 and 12 s). A wig
    // without a chosen colour takes their natural hair colour. ---
    bool RetintHairGeometry(RE::BSGeometry* a_geometry, const RE::NiColor& a_colour)
    {
        auto* shader = a_geometry ? a_geometry->lightingShaderProp_cast() : nullptr;
        if (!shader || !shader->material || shader->material->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint) {
            return false;
        }
        auto* old = static_cast<RE::BSLightingShaderMaterialHairTint*>(shader->material);
        if (old->tintColor == a_colour) {
            return false;
        }
        auto* copy = static_cast<RE::BSLightingShaderMaterialHairTint*>(old->Create());
        if (!copy) {
            return false;
        }
        copy->CopyMembers(old);
        copy->tintColor = a_colour;
        shader->SetMaterial(copy, false);
        if (shader->material != copy) {
            delete copy;
        }
        return true;
    }

    bool WardrobeHairTint(RE::Actor* a_actor, RE::NiColor& a_out)
    {
        const auto person = FormKey(a_actor);
        std::uint32_t rgb = 0;
        if (const auto it = g_wardrobe.hair.find(person); it != g_wardrobe.hair.end()) {
            rgb = it->second;
        } else {
            auto* npc = a_actor->GetActorBase();
            if (!npc || !npc->headRelatedData || !npc->headRelatedData->hairColor) {
                return false;
            }
            const auto& c = npc->headRelatedData->hairColor->color;
            rgb = (static_cast<std::uint32_t>(c.red) << 16) | (static_cast<std::uint32_t>(c.green) << 8) | c.blue;
        }
        // Hair tints are byte / 128 (Tailor).
        a_out.red = static_cast<float>((rgb >> 16) & 0xFF) / 128.0f;
        a_out.green = static_cast<float>((rgb >> 8) & 0xFF) / 128.0f;
        a_out.blue = static_cast<float>(rgb & 0xFF) / 128.0f;
        return true;
    }

    void WardrobeRetintHair(RE::Actor* a_actor)
    {
        auto* root = a_actor && a_actor->Is3DLoaded() ? a_actor->Get3D() : nullptr;
        RE::NiColor colour;
        if (!root || !WardrobeHairTint(a_actor, colour)) {
            return;
        }
        int changed = 0;
        RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geometry) {
            changed += RetintHairGeometry(a_geometry, colour) ? 1 : 0;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (changed > 0) {
            logger::info("DovahHub: wardrobe: {:08X} hair retinted ({} material(s))", a_actor->GetFormID(), changed);
        }
    }

    std::unordered_map<RE::FormID, std::uint32_t> g_hairRetintGeneration;  // main thread

    void QueueHairRetint(RE::Actor* a_actor, std::initializer_list<int> a_seconds)
    {
        const auto handle = a_actor->GetHandle();
        const auto id = a_actor->GetFormID();
        const auto generation = ++g_hairRetintGeneration[id];
        const auto loadGeneration = g_wardrobeGeneration.load();
        for (const int seconds : a_seconds) {
            std::thread([handle, id, generation, loadGeneration, seconds]() {
                std::this_thread::sleep_for(std::chrono::seconds(seconds));
                DovahHub::GameThread::Defer([handle, id, generation, loadGeneration]() {
                    if (loadGeneration != g_wardrobeGeneration.load() || g_hairRetintGeneration[id] != generation) {
                        return;
                    }
                    if (auto actor = handle.get()) {
                        WardrobeRetintHair(actor.get());
                    }
                });
            }).detach();
        }
    }

    bool WardrobeWantsRetint(const std::string& a_person)
    {
        return g_wardrobe.hair.contains(a_person) || g_wardrobe.wigs.contains(a_person);
    }

    bool WardrobeRestoreOriginal(RE::Actor* a_actor)
    {
        auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!npc) {
            return false;
        }
        const auto it = g_originalOutfits.find(npc->GetFormID());
        if (it == g_originalOutfits.end()) {
            return false;
        }
        // Already in it: nothing to undo (and whatever they were given stays on).
        if (npc->defaultOutfit == it->second.first && npc->sleepOutfit == it->second.second) {
            return true;
        }
        return WardrobeDress(a_actor, it->second.first, it->second.second, false);
    }

    // DHUB-116: is a snowy region's weather mostly snow? The cell's regions' weather lists, by chance.
    bool WardrobeSnowyRegion(RE::TESObjectCELL* a_cell)
    {
        auto* regions = a_cell ? a_cell->GetRegionList(false) : nullptr;
        if (!regions) {
            return false;
        }
        int snow = 0, all = 0;
        for (auto* region : *regions) {
            if (!region || !region->dataList) {
                continue;
            }
            for (auto* data : region->dataList->regionDataList) {
                if (!data || data->GetType() != RE::TESRegionData::Type::kWeather) {
                    continue;
                }
                for (auto* type : static_cast<RE::TESRegionDataWeather*>(data)->weatherTypes) {
                    if (!type || !type->weather) {
                        continue;
                    }
                    const int chance = static_cast<int>((std::min)(type->chance, 100u));
                    all += chance;
                    if (type->weather->data.flags.any(RE::TESWeather::WeatherDataFlag::kSnow)) snow += chance;
                }
            }
        }
        return DovahHub::WardrobeRules::SnowyRegion(snow, all);
    }

    // Bed only once the engine confirms actual sleep (intending to sleep or waiting for the animation isn't sleep).
    // Otherwise the location chain and the weather decide, by WardrobeRules::SituationOf: Sleep > Castle > Home >
    // Town > Cold > Adventuring. Cold is outdoors in rain or snow, or outdoors in a region that's mostly snow.
    int WardrobeSituationOf(RE::Actor* a_actor)
    {
        DovahHub::WardrobeRules::Place place;
        place.sleeping = a_actor->AsActorState()->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping;
        DovahHub::WardrobeRules::ReadLocation(a_actor->GetCurrentLocation(), g_kwPlayerHouse, g_kwCastle, g_kwTownish, place);
        auto* cell = a_actor->GetParentCell();
        place.outdoors = cell && cell->IsExteriorCell();
        if (place.outdoors) {
            // The sky is the one the player sees; an NPC in a loaded exterior is under it too.
            auto* sky = RE::Sky::GetSingleton();
            auto* weather = sky ? sky->currentWeather : nullptr;
            place.precipitation = weather && weather->data.flags.any(RE::TESWeather::WeatherDataFlag::kRainy, RE::TESWeather::WeatherDataFlag::kSnow);
            place.snowyRegion = WardrobeSnowyRegion(cell);
        }
        return DovahHub::WardrobeRules::SituationOf(place);
    }

    // The player's own outfits know four situations: Castle is Town, Cold is Everyday.
    int PlayerSituationOf(RE::Actor* a_player)
    {
        return WardrobeLegacySituation(WardrobeSituationOf(a_player));
    }

    DovahHub::WardrobeRules::Plan WardrobePlanOf(const std::string& a_person)
    {
        DovahHub::WardrobeRules::Plan plan;
        if (const auto it = g_wardrobe.assignments.find(a_person); it != g_wardrobe.assignments.end()) plan.usual = it->second;
        if (const auto it = g_wardrobe.situations.find(a_person); it != g_wardrobe.situations.end()) plan.slots = it->second;
        if (const auto it = g_wardrobe.random.find(a_person); it != g_wardrobe.random.end()) plan.random = it->second;
        return plan;
    }

    std::uint32_t WardrobeRandom()
    {
        static std::mt19937 engine{ std::random_device{}() };
        return static_cast<std::uint32_t>(engine());
    }

    // The outfit for that situation (WardrobeRules::Resolve): in a fight their usual; else the situation's own, a
    // Random pick for it, its fallback's, Everyday's; else (0) their own outfit. a_actor: whose Random picks (none:
    // nothing is rolled). a_reroll: pick again for the slot that decides now.
    int WardrobeResolve(const std::string& a_person, int a_situation, bool a_inCombat = false, RE::FormID a_actor = 0, bool a_reroll = false)
    {
        const auto plan = WardrobePlanOf(a_person);
        const auto exists = [](int a_id) { return WardrobeOutfitById(a_id) != nullptr; };
        WardrobeRolls* rolls = nullptr;
        if (a_actor != 0) {
            rolls = &g_wardrobeRolls[a_actor];
            if (!a_inCombat && rolls->situation != a_situation) {
                rolls->situation = a_situation;  // a new situation: pick again
                rolls->picks.clear();
            }
        }
        const int worn = a_actor != 0 && g_wardrobeWorn.contains(a_actor) ? g_wardrobeWorn[a_actor].second : 0;
        const auto rolled = [&](int a_slot) {
            if (!rolls) return 0;
            auto& pick = rolls->picks[a_slot];
            const bool deciding = DovahHub::WardrobeRules::RollSlot(plan, a_situation) == a_slot;
            if (pick == 0 || !exists(pick) || (a_reroll && deciding)) {
                std::vector<int> pool;
                for (const int id : plan.random[a_slot]) {
                    if (exists(id)) pool.push_back(id);
                }
                pick = DovahHub::WardrobeRules::Roll(pool, a_reroll && deciding ? worn : 0, WardrobeRandom());
            }
            return pick;
        };
        return DovahHub::WardrobeRules::Resolve(plan, a_situation, a_inCombat, exists, rolled);
    }

    // What they should wear where they are now (their own outfit when the
    // wardrobe has nothing for them).
    // kMsgOutfitChanged to every plugin listening to "DovahHub".
    // a_reason: what dressed them, "wardrobe" (the Wardrobe tab), "situation" (they moved), "load", "attach"
    // (their cell loaded) or "api" (another mod).
    // DHUB-116: the message keeps its four situation names (DovahHub_API.h): Castle is sent as "town", Cold and a
    // fight as "everyday".
    void DispatchOutfitChanged(const std::string& a_actor, int a_outfit, int a_situation, const char* a_reason)
    {
        static constexpr const char* kNames[] = { "everyday", "town", "home", "bed" };
        const nlohmann::json message{ { "actor", a_actor }, { "outfit", (std::max)(0, a_outfit) },
                                      { "situation", kNames[WardrobeLegacySituation(a_situation)] }, { "reason", a_reason } };
        DovahHub::ModuleHost::Dispatch(DOVAHHUB_API::kMsgOutfitChanged, message.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    }

    // The player's: the same message, with which of the player's own outfits went on.
    void DispatchPlayerOutfitChanged(int a_situation, const char* a_reason)
    {
        static constexpr const char* kNames[] = { "everyday", "town", "home", "bed" };
        const auto worn = DovahHub::PlayerOutfits::LastWorn();
        const nlohmann::json message{ { "actor", "player" }, { "outfit", 0 }, { "situation", kNames[WardrobeLegacySituation(a_situation)] },
                                      { "reason", a_reason }, { "playerOutfit", worn.id }, { "name", worn.name },
                                      { "how", worn.automatic ? "automatic" : "manual" } };
        DovahHub::ModuleHost::Dispatch(DOVAHHUB_API::kMsgOutfitChanged, message.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    }

    void WardrobeAfterDress(RE::Actor* a_actor, const WardrobeOutfit& a_outfit);  // below: DHUB-117, 118, 120

    bool WardrobeApplyAssigned(RE::Actor* a_actor, bool a_now, const char* a_reason = "wardrobe", bool a_reroll = false)
    {
        const bool fighting = a_actor->IsInCombat();
        const int situation = fighting ? kWardrobeCombat : WardrobeSituationOf(a_actor);
        const int id = WardrobeResolve(FormKey(a_actor), fighting ? kWardrobeAdventuring : situation, fighting, a_actor->GetFormID(), a_reroll);
        g_wardrobePreviewing.erase(a_actor->GetFormID());
        g_wardrobeWorn[a_actor->GetFormID()] = { situation, id };
        const auto person = FormKey(a_actor);
        if (WardrobeWantsRetint(person) && a_actor->Is3DLoaded()) {
            QueueHairRetint(a_actor, { 1, 5, 12 });
        }
        const auto* outfit = id > 0 ? WardrobeOutfitById(id) : nullptr;
        DispatchOutfitChanged(person, outfit ? id : 0, situation, a_reason);
        if (!outfit) {
            return WardrobeDressOwn(a_actor);
        }
        std::vector<std::string> keys;
        for (const auto& item : outfit->items) {
            keys.push_back(item.key);
        }
        std::string missing;
        const bool ok = WardrobeDressOutfit(a_actor, person, keys, a_now, &missing);
        if (!missing.empty()) {
            logger::warn("DovahHub: wardrobe outfit '{}' has items not in this game: {}", outfit->name, missing);
        }
        if (ok) {
            WardrobeAfterDress(a_actor, *outfit);
        }
        return ok;
    }

    // DHUB-118: for each outfit piece, a better copy of the same record they carry (enchanted, or tempered higher;
    // WardrobeRules::IsBetterCopy) goes on in its place. The outfit isn't changed: the copy is worn until it's taken
    // back, and put on again after each re-dress.
    void WardrobeWearBetterCopies(RE::Actor* a_actor, const WardrobeOutfit& a_outfit)
    {
        auto* equip = RE::ActorEquipManager::GetSingleton();
        if (!equip || a_actor->IsDisabled()) {
            return;
        }
        for (const auto& item : a_outfit.items) {
            auto* form = FormFromKey(item.key);
            auto* armor = form ? form->As<RE::TESObjectARMO>() : nullptr;
            if (!armor) {
                continue;
            }
            // What the outfit makes: the record as it is.
            const DovahHub::WardrobeRules::Copy made{ armor->formEnchanting != nullptr, 1.0f };
            std::optional<WardrobeCopy> best;
            for (const auto& copy : WardrobeCopiesOf(a_actor, armor)) {
                if (copy.outfitItem) continue;
                const DovahHub::WardrobeRules::Copy candidate{ copy.enchanted, copy.health };
                if (!DovahHub::WardrobeRules::IsBetterCopy(made, candidate)) continue;
                if (!best || DovahHub::WardrobeRules::IsBetterCopy({ best->enchanted, best->health }, candidate)) best = copy;
            }
            if (!best || best->worn) {
                continue;
            }
            equip->EquipObject(a_actor, best->object, best->extra, 1, nullptr, true, false, false, false);
            logger::info("DovahHub: wardrobe: {:08X} puts on a better {} ({}, tempered {:.2f}) in place of the outfit's", a_actor->GetFormID(),
                         armor->GetName(), best->enchanted ? "enchanted" : "not enchanted", best->health);
        }
    }

    // DHUB-117: what they may keep on in slots the outfit leaves empty (the Wardrobe setting; by default anything
    // but headgear). Gear another mod put on there is taken off now; it stays in their inventory.
    void WardrobeClearEmptySlots(RE::Actor* a_actor, const WardrobeOutfit& a_outfit)
    {
        std::uint32_t covered = 0;
        for (const auto& item : a_outfit.items) {
            covered |= WardrobeSlotsOf(FormFromKey(item.key));
        }
        if (auto* wig = WardrobeWigFor(FormKey(a_actor))) covered |= WardrobeSlotsOf(wig);
        auto* equip = RE::ActorEquipManager::GetSingleton();
        auto* changes = a_actor->GetInventoryChanges();
        if (!equip || !changes || !changes->entryList || a_actor->IsDisabled()) {
            return;
        }
        std::vector<std::pair<RE::TESObjectARMO*, RE::ExtraDataList*>> off;
        for (auto* entry : *changes->entryList) {
            auto* armor = entry && entry->object ? entry->object->As<RE::TESObjectARMO>() : nullptr;
            if (!armor || !entry->extraLists) {
                continue;
            }
            for (auto* extra : *entry->extraLists) {
                const auto copy = WardrobeCopyOf(armor, extra);
                if (!copy.worn || copy.outfitItem) continue;
                if (!DovahHub::WardrobeRules::KeepExtra(g_wardrobe.emptySlots, WardrobeSlotsOf(armor), covered)) off.emplace_back(armor, extra);
            }
        }
        for (const auto& [armor, extra] : off) {
            equip->UnequipObject(a_actor, armor, extra, 1, nullptr, true, false, false, false, nullptr);
            logger::info("DovahHub: wardrobe: {:08X} takes off {} (empty slots: {})", a_actor->GetFormID(), armor->GetName(),
                         DovahHub::WardrobeRules::EmptySlotsName(g_wardrobe.emptySlots));
        }
    }

    void WardrobeAfterDress(RE::Actor* a_actor, const WardrobeOutfit& a_outfit)
    {
        WardrobeWearBetterCopies(a_actor, a_outfit);
        WardrobeClearEmptySlots(a_actor, a_outfit);
    }

    // Who has a re-dress on its way. After a load the queued re-dress and the situation poll
    // could both dress the same person; the poll leaves anyone in here alone, and only one
    // re-dress is queued per person.
    std::mutex g_wardrobePendingMutex;
    std::unordered_set<RE::FormID> g_wardrobePending;

    bool WardrobeReapplyPending(RE::FormID a_id)
    {
        const std::lock_guard lock{ g_wardrobePendingMutex };
        return g_wardrobePending.contains(a_id);
    }

    void ScheduleWardrobeReapply(RE::ActorHandle a_handle, RE::FormID a_id, std::chrono::milliseconds a_delay, int a_tries,
                                 std::uint64_t a_generation, const char* a_reason)
    {
        std::thread([a_handle, a_id, a_delay, a_tries, a_generation, a_reason]() {
            std::this_thread::sleep_for(a_delay);
            DovahHub::GameThread::Defer([a_handle, a_id, a_tries, a_generation, a_reason]() {
                if (a_generation != g_wardrobeGeneration.load()) {
                    return;  // a load since: the set was cleared
                }
                const auto done = [a_id]() {
                    const std::lock_guard lock{ g_wardrobePendingMutex };
                    g_wardrobePending.erase(a_id);
                };
                auto actor = a_handle.get();
                if (!actor) {
                    done();
                    return;
                }
                if (!actor->Is3DLoaded()) {
                    if (a_tries > 0) {
                        ScheduleWardrobeReapply(a_handle, a_id, std::chrono::milliseconds(100), a_tries - 1, a_generation, a_reason);
                    } else {
                        done();
                    }
                    return;
                }
                done();
                WardrobeApplyAssigned(actor.get(), false, a_reason);
            });
        }).detach();
    }

    // Re-dresses an assigned actor once their 3D is loaded: a_delay first, then every 100 ms for
    // up to 20 s. Real time, since a task queued from a task can run in the same frame. Nothing
    // is queued if one is already on its way.
    // a_reason is a string literal ("load", "attach"): it outlives the queued task.
    void QueueWardrobeReapply(RE::Actor* a_actor, std::chrono::milliseconds a_delay, const char* a_reason, int a_tries = 200)
    {
        if (!a_actor) {
            return;
        }
        const auto id = a_actor->GetFormID();
        {
            const std::lock_guard lock{ g_wardrobePendingMutex };
            if (!g_wardrobePending.insert(id).second) {
                return;
            }
        }
        ScheduleWardrobeReapply(a_actor->GetHandle(), id, a_delay, a_tries, g_wardrobeGeneration.load(), a_reason);
    }

    std::atomic<int> g_wardrobeStagger{ 0 };
    std::atomic<std::int64_t> g_wardrobeStaggerAt{ 0 };

    std::chrono::milliseconds NextWardrobeStagger()
    {
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (now - g_wardrobeStaggerAt.exchange(now) > 2000) {
            g_wardrobeStagger = 0;
        }
        return std::chrono::milliseconds(50 * g_wardrobeStagger++);
    }

    class WardrobeCellSink final : public RE::BSTEventSink<RE::TESCellAttachDetachEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::TESCellAttachDetachEvent* a_event,
                                              RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override
        {
            if (!a_event || !a_event->attached || !a_event->reference) {
                return RE::BSEventNotifyControl::kContinue;
            }
            auto* actor = a_event->reference->As<RE::Actor>();
            if (!actor || actor->IsPlayerRef()) {
                return RE::BSEventNotifyControl::kContinue;
            }
            bool assigned = false;
            {
                const std::lock_guard lock{ g_wardrobeAssignedMutex };
                assigned = g_wardrobeAssigned.contains(actor->GetFormID());
            }
            if (assigned) {
                QueueWardrobeReapply(actor, NextWardrobeStagger(), "attach");
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void SendWardrobeState(Host::View::ViewHandle a_view = Host::View::INVALID_VIEW_HANDLE);  // below

    // A few times a second, anyone with situational outfits whose situation (or outfit for it)
    // changed is re-dressed, one per pass so several at once are spaced out. Not while previewed,
    // not while paused. DHUB-116: a fight is a change too: their usual outfit goes on.
    void WardrobePollSituations()
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->GameIsPaused() || g_wardrobeSituational.empty()) {
            return;
        }
        for (const auto id : g_wardrobeSituational) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor || actor->IsPlayerRef() || !actor->Is3DLoaded() || actor->IsDead() || actor->IsDisabled() ||
                g_wardrobePreviewing.contains(id) || WardrobeReapplyPending(id)) {
                continue;
            }
            const bool fighting = actor->IsInCombat();
            const int situation = fighting ? kWardrobeCombat : WardrobeSituationOf(actor);
            const int outfit = WardrobeResolve(FormKey(actor), fighting ? kWardrobeAdventuring : situation, fighting, id);
            const auto worn = g_wardrobeWorn.find(id);
            if (worn != g_wardrobeWorn.end() && worn->second.second == outfit &&
                (worn->second.first == situation || fighting || worn->second.first == kWardrobeCombat)) {
                // The same outfit: a fight, or the end of one, changes nothing to wear. Note where they are.
                worn->second.first = situation;
                continue;
            }
            const char* name = actor->GetDisplayFullName();
            logger::info("DovahHub: wardrobe: {} ({:08X}) is now {}; dressing them in {}", name ? name : "?", id,
                         kWardrobeSituationNames[situation], outfit > 0 ? WardrobeOutfitById(outfit)->name : std::string("their own outfit"));
            WardrobeApplyAssigned(actor, false, "situation");
            SendWardrobeState();
            return;
        }
    }

    // The player's automatic outfits, same situations as companions. Not while paused or open,
    // except as the sleep menu opens in bed (so bed clothes go on before sleeping).
    void PlayerAutoOutfitAnnounce(bool ok, const std::string& message)
    {
        if (auto* player = ok ? RE::PlayerCharacter::GetSingleton() : nullptr) {
            DispatchPlayerOutfitChanged(PlayerSituationOf(player), "situation");
        }
        RE::SendHUDMessage::ShowHUDMessage(DovahHub::NativeText::Text(message).c_str());
        if (!ok) logger::info("DovahHub: {}", message);
        if (g_viewApi && g_viewApi->IsValid(g_view)) SendPlayerOutfitState();
    }
    void PlayerAutoOutfitTick(bool sleepMenu)
    {
        auto* ui = RE::UI::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!g_saveReady.load() || !ui || !player || !player->Is3DLoaded() || g_isOpen || g_closePending) return;
        const auto sleepState = player->AsActorState()->GetSitSleepState();
        const bool bedMenu = (sleepMenu || ui->IsMenuOpen(RE::SleepWaitMenu::MENU_NAME)) &&
            (sleepState == RE::SIT_SLEEP_STATE::kIsSleeping || sleepState == RE::SIT_SLEEP_STATE::kWantToSleep ||
             sleepState == RE::SIT_SLEEP_STATE::kWaitingForSleepAnim);
        // Keep retrying a busy inventory while the bed menu is paused. Waiting
        // with T and other paused menus never count as going to bed.
        if (!bedMenu && ui->GameIsPaused()) return;
        DovahHub::PlayerOutfits::Tick(bedMenu ? static_cast<int>(kWardrobeSleep) : PlayerSituationOf(player), PlayerOutfitInventoryBusy, PlayerAutoOutfitAnnounce);
    }

    void StartWardrobePoll()
    {
        static std::atomic<bool> pending{ false };
        std::thread([]() {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                if (pending.exchange(true)) {
                    continue;
                }
                DovahHub::GameThread::Defer([]() {
                    pending = false;
                    WardrobePollSituations();
                    PlayerAutoOutfitTick(false);
                    LoadoutsImpl::Tick();
                    LedgerImpl::Tick();
                    AtlasImpl::Tick();
                    NowImpl::Tick();
                    SeenPeopleTick();
                });
            }
        }).detach();
    }

    void WardrobeOnDataLoaded()
    {
        CaptureOriginalOutfits();
        // The wardrobe is read when a save loads, not here.
        g_wardrobeLoaded = false;
        g_wardrobe = {};
        // LocTypePlayerHouse; LocTypeCity, LocTypeTown, LocTypeSettlement, LocTypeDwelling, LocTypeInn.
        const auto keyword = [](RE::FormID a_id, std::string_view a_editorId) -> RE::BGSKeyword* {
            auto* form = RE::TESForm::LookupByID<RE::BGSKeyword>(a_id);
            const char* editorId = form ? form->GetFormEditorID() : nullptr;
            if (!form || !editorId || a_editorId != editorId) {
                logger::warn("DovahHub: wardrobe: keyword {:08X} isn't {} ({}); that situation won't be recognised", a_id, a_editorId,
                             editorId ? editorId : "missing");
                return nullptr;
            }
            return form;
        };
        g_kwPlayerHouse = keyword(0x000FC1A3, "LocTypePlayerHouse");
        // DHUB-116: Castle (a jarl's palace or keep), by editor ID.
        g_kwCastle = nullptr;
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            for (auto* form : data->GetFormArray<RE::BGSKeyword>()) {
                const char* editorId = form ? form->GetFormEditorID() : nullptr;
                if (editorId && std::string_view(editorId) == "LocTypeCastle") {
                    g_kwCastle = form;
                    break;
                }
            }
        }
        if (!g_kwCastle) logger::warn("DovahHub: wardrobe: LocTypeCastle isn't loaded; Castle won't be recognised");
        g_kwTownish.clear();
        for (const auto& [id, editorId] : { std::pair<RE::FormID, std::string_view>{ 0x00013168, "LocTypeCity" },
                                            { 0x00013166, "LocTypeTown" },
                                            { 0x00013167, "LocTypeSettlement" },
                                            { 0x000130DC, "LocTypeDwelling" },
                                            { 0x0001CB87, "LocTypeInn" } }) {
            if (auto* form = keyword(id, editorId)) {
                g_kwTownish.push_back(form);
            }
        }
        logger::info("DovahHub: wardrobe situations: player house {}, castle {}, {} town keyword(s)", g_kwPlayerHouse ? "found" : "missing",
                     g_kwCastle ? "found" : "missing", g_kwTownish.size());
        StartWardrobePoll();
        static WardrobeCellSink sink;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESCellAttachDetachEvent>(&sink);
            logger::info("DovahHub: wardrobe cell sink registered");
        }
    }

    // --- DHUB-119: who the Wardrobe may dress, by who they are to the player (WardrobeRules::AccessFor). ---
    // Spouses, as the Family page knows them.
    std::set<RE::FormID> WardrobeSpouses()
    {
        std::set<RE::FormID> out;
        const auto family = DovahHub::Family::Snapshot(true);
        if (const auto it = family.find("members"); it != family.end() && it->is_array()) {
            for (const auto& member : *it) {
                if (member.is_object() && DovahHub::JsonRead::Value(member, "role", std::string()) == "spouse" && DovahHub::JsonRead::Value(member, "actor", 0u) != 0) {
                    out.insert(DovahHub::JsonRead::Value(member, "actor", 0u));
                }
            }
        }
        return out;
    }

    DovahHub::WardrobeRules::Person WardrobePersonOf(RE::Actor* a_actor, const std::set<RE::FormID>& a_spouses)
    {
        DovahHub::WardrobeRules::Person person;
        auto* base = a_actor->GetActorBase();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* playerBase = player ? player->GetActorBase() : nullptr;
        person.child = a_actor->IsChild();
        person.unique = base && base->IsUnique();
        person.follower = InPlayerParty(a_actor);  // DHUB-162: who follows you, as Companions decides it
        person.spouse = a_spouses.contains(a_actor->GetFormID());
        if (base && playerBase) {
            auto* relationship = RE::BGSRelationship::GetRelationship(base, playerBase);
            if (!relationship) relationship = RE::BGSRelationship::GetRelationship(playerBase, base);
            if (relationship) {
                using Level = RE::BGSRelationship::RELATIONSHIP_LEVEL;
                switch (relationship->level.get()) {
                case Level::kLover: person.rank = 4; break;
                case Level::kAlly: person.rank = 3; break;
                case Level::kConfidant: person.rank = 2; break;
                case Level::kFriend: person.rank = 1; break;
                case Level::kAcquaintance: person.rank = 0; break;
                default: person.rank = -1; break;
                }
            }
        }
        return person;
    }

    DovahHub::WardrobeRules::Verdict WardrobeAccessOf(RE::Actor* a_actor)
    {
        return DovahHub::WardrobeRules::AccessFor(g_wardrobe.who, WardrobePersonOf(a_actor, WardrobeSpouses()));
    }

    void WardrobeOnGameLoad()
    {
        ++g_wardrobeGeneration;
        {
            const std::lock_guard lock{ g_wardrobePendingMutex };
            g_wardrobePending.clear();
        }
        // DHUB-145: the runtime outfits are kept and used again (see WardrobeRestoreBaseOutfits).
        g_wardrobeWorn.clear();
        g_wardrobeRolls.clear();
        g_wardrobePreviewing.clear();
        LoadWardrobe();
        RebuildWardrobeAssigned();
        const auto people = WardrobePeople();
        std::size_t queued = 0;
        for (const auto& person : people) {
            auto* form = FormFromKey(person);
            auto* actor = form ? form->As<RE::Actor>() : nullptr;
            if (actor && actor->Is3DLoaded()) {
                QueueWardrobeReapply(actor, std::chrono::milliseconds(500) + NextWardrobeStagger(), "load");
                ++queued;
            }
        }
        logger::info("DovahHub: wardrobe after load: {} of {} assigned NPC(s) nearby re-dressed", queued, people.size());
    }

