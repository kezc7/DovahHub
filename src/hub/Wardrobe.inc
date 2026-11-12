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
        // Per person, by situation (adventuring, town, home, sleep): 0 = their usual (the assignment
        // above), -1 = their own outfit, else an outfit id.
        std::map<std::string, std::array<int, 4>> situations;
        // A wig (hair-slot armour) and hair colour (0xRRGGBB) per person.
        std::map<std::string, WardrobeItem> wigs;
        std::map<std::string, std::uint32_t> hair;
    };

    enum WardrobeSituation : int
    {
        kWardrobeAdventuring = 0,
        kWardrobeTown,
        kWardrobeHome,
        kWardrobeSleep,
    };
    constexpr std::array<const char*, 4> kWardrobeSituationNames{ "adventuring", "town", "home", "sleep" };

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
    std::unordered_set<RE::FormID> g_wardrobePreviewing;
    // Location types (Skyrim.esm), as Tailor reads them; checked by editor ID at load.
    RE::BGSKeyword* g_kwPlayerHouse = nullptr;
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
        g_wardrobe.nextId = root.value("nextId", 1);
        if (const auto it = root.find("outfits"); it != root.end() && it->is_array()) {
            for (const auto& entry : *it) {
                if (!entry.is_object()) {
                    continue;
                }
                WardrobeOutfit outfit;
                outfit.id = entry.value("id", 0);
                outfit.name = entry.value("name", std::string());
                if (const auto items = entry.find("items"); items != entry.end() && items->is_array()) {
                    for (const auto& item : *items) {
                        if (item.is_object() && item.contains("key")) {
                            outfit.items.push_back({ item.value("key", std::string()), item.value("name", std::string()) });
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
                std::array<int, 4> ids{};
                bool any = false;
                for (int i = 0; i < 4; ++i) {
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
        if (const auto it = root.find("wigs"); it != root.end() && it->is_object()) {
            for (const auto& [person, wig] : it->items()) {
                if (wig.is_object() && wig.contains("key")) {
                    g_wardrobe.wigs[person] = { wig.value("key", std::string()), wig.value("name", std::string()) };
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
            for (int i = 0; i < 4; ++i) {
                if (ids[i] != 0) {
                    slots[kWardrobeSituationNames[i]] = ids[i];
                }
            }
            root["situations"][person] = slots;
        }
        root["wigs"] = nlohmann::json::object();
        for (const auto& [person, wig] : g_wardrobe.wigs) {
            root["wigs"][person] = { { "key", wig.key }, { "name", wig.name } };
        }
        root["hair"] = nlohmann::json::object();
        for (const auto& [person, colour] : g_wardrobe.hair) {
            root["hair"][person] = colour;
        }
        SetSaveWardrobe(root.dump());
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
        g_wardrobeSituational.clear();
        for (const auto& [person, slots] : g_wardrobe.situations) {
            if (auto* form = FormFromKey(person)) {
                g_wardrobeSituational.push_back(form->GetFormID());
            }
        }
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

    // Bed only once the engine confirms actual sleep (intending to sleep or waiting for the
    // animation isn't sleep). Otherwise the location type decides: player house = home; city,
    // town, settlement, dwelling or inn = town; anywhere else = adventuring.
    int WardrobeSituationOf(RE::Actor* a_actor)
    {
        if (a_actor->AsActorState()->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping) {
            return kWardrobeSleep;
        }
        bool town = false;
        // A bedroom can be a dwelling inside a player-house location. Home wins
        // over Town anywhere in the bounded parent chain.
        auto* location = a_actor->GetCurrentLocation();
        for (int depth = 0; location && depth < 8; ++depth, location = location->parentLoc) {
            if (g_kwPlayerHouse && location->HasKeyword(g_kwPlayerHouse)) return kWardrobeHome;
            for (auto* keyword : g_kwTownish) town |= location->HasKeyword(keyword);
        }
        return town ? kWardrobeTown : kWardrobeAdventuring;
    }

    // The outfit for that situation: its own slot, else their usual, else
    // (0) their own outfit.
    int WardrobeResolve(const std::string& a_person, int a_situation)
    {
        if (const auto it = g_wardrobe.situations.find(a_person); it != g_wardrobe.situations.end()) {
            const int slot = it->second[a_situation];
            if (slot < 0) {
                return 0;
            }
            if (slot > 0 && WardrobeOutfitById(slot)) {
                return slot;
            }
        }
        const auto it = g_wardrobe.assignments.find(a_person);
        return it != g_wardrobe.assignments.end() && WardrobeOutfitById(it->second) ? it->second : 0;
    }

    // What they should wear where they are now (their own outfit when the
    // wardrobe has nothing for them).
    // kMsgOutfitChanged to every plugin listening to "DovahHub".
    // a_reason: what dressed them, "wardrobe" (the Wardrobe tab), "situation" (they moved), "load", "attach"
    // (their cell loaded) or "api" (another mod).
    void DispatchOutfitChanged(const std::string& a_actor, int a_outfit, int a_situation, const char* a_reason)
    {
        static constexpr const char* kNames[] = { "everyday", "town", "home", "bed" };
        const nlohmann::json message{ { "actor", a_actor }, { "outfit", (std::max)(0, a_outfit) },
                                      { "situation", kNames[std::clamp(a_situation, 0, 3)] }, { "reason", a_reason } };
        DovahHub::ModuleHost::Dispatch(DOVAHHUB_API::kMsgOutfitChanged, message.dump());
    }

    // The player's: the same message, with which of the player's own outfits went on.
    void DispatchPlayerOutfitChanged(int a_situation, const char* a_reason)
    {
        static constexpr const char* kNames[] = { "everyday", "town", "home", "bed" };
        const auto worn = DovahHub::PlayerOutfits::LastWorn();
        const nlohmann::json message{ { "actor", "player" }, { "outfit", 0 }, { "situation", kNames[std::clamp(a_situation, 0, 3)] },
                                      { "reason", a_reason }, { "playerOutfit", worn.id }, { "name", worn.name },
                                      { "how", worn.automatic ? "automatic" : "manual" } };
        DovahHub::ModuleHost::Dispatch(DOVAHHUB_API::kMsgOutfitChanged, message.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    }

    bool WardrobeApplyAssigned(RE::Actor* a_actor, bool a_now, const char* a_reason = "wardrobe")
    {
        const int situation = WardrobeSituationOf(a_actor);
        const int id = WardrobeResolve(FormKey(a_actor), situation);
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
        const bool ok = WardrobeDressInItems(a_actor, keys, a_now, &missing);
        if (!missing.empty()) {
            logger::warn("DovahHub: wardrobe outfit '{}' has items not in this game: {}", outfit->name, missing);
        }
        return ok;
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
    // changed is re-dressed, one per pass so several at once are spaced out. Not in combat, not
    // while previewed, not while paused.
    void WardrobePollSituations()
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->GameIsPaused() || g_wardrobeSituational.empty()) {
            return;
        }
        for (const auto id : g_wardrobeSituational) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor || actor->IsPlayerRef() || !actor->Is3DLoaded() || actor->IsDead() || actor->IsDisabled() ||
                actor->IsInCombat() || g_wardrobePreviewing.contains(id) || WardrobeReapplyPending(id)) {
                continue;
            }
            const int situation = WardrobeSituationOf(actor);
            const int outfit = WardrobeResolve(FormKey(actor), situation);
            const auto worn = g_wardrobeWorn.find(id);
            if (worn != g_wardrobeWorn.end() && worn->second.first == situation && worn->second.second == outfit) {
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
            DispatchPlayerOutfitChanged(WardrobeSituationOf(player), "situation");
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
        DovahHub::PlayerOutfits::Tick(bedMenu ? static_cast<int>(kWardrobeSleep) : WardrobeSituationOf(player), PlayerOutfitInventoryBusy, PlayerAutoOutfitAnnounce);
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
        logger::info("DovahHub: wardrobe situations: player house {}, {} town keyword(s)", g_kwPlayerHouse ? "found" : "missing", g_kwTownish.size());
        StartWardrobePoll();
        static WardrobeCellSink sink;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESCellAttachDetachEvent>(&sink);
            logger::info("DovahHub: wardrobe cell sink registered");
        }
    }

    void WardrobeOnGameLoad()
    {
        ++g_wardrobeGeneration;
        {
            const std::lock_guard lock{ g_wardrobePendingMutex };
            g_wardrobePending.clear();
        }
        g_wardrobeOutfitForms.clear();
        g_wardrobeWorn.clear();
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

