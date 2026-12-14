    // --- The page's side. ---
    struct ArmorIndexEntry
    {
        RE::TESObjectARMO* armor;
        std::string lower;
    };
    std::vector<ArmorIndexEntry> g_armorIndex;
    std::map<std::string, std::uint32_t> g_wardrobeNaturalHair;  // main thread

    // The page drops what it keeps of the last save (Together, Talk, Homes, Family, outfits, the story...).
    // DHUB-192: with the save epoch, so the page's own callbacks can tell a result for the last save (DovahHubSave.forSave).
    void TellPageSaveChanging()
    {
        EmitToPage("dovahhubSaveChanging", { g_characterGeneration.load() });
    }

    void ClearCharacterFileState()
    {
        g_portraitMap.clear();
        g_noteMap.clear();
        g_personPrefs.clear();
        g_customRanks.clear();
        g_rankOrder.clear();
        g_autoPortraits.clear();
        g_autoPortraitsListed = false;

        g_wardrobeLoaded = false;
        g_wardrobe = {};
        ++g_wardrobeGeneration;
        {
            const std::lock_guard lock{ g_wardrobePendingMutex };
            g_wardrobePending.clear();
        }
        // DHUB-145: g_wardrobeOutfitForms is kept: its outfits are taken off the NPC records before a save changes
        // (WardrobeRestoreBaseOutfits) and used again.
        g_wardrobeWorn.clear();
        g_wardrobePreviewing.clear();
        g_wardrobeSituational.clear();
        g_wardrobeNaturalHair.clear();
        {
            const std::lock_guard lock{ g_wardrobeAssignedMutex };
            g_wardrobeAssigned.clear();
        }
    }

    void OnWebImportLegacyChoices(const char*)
    {
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();
        DovahHub::GameThread::Defer([generation] {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            const auto read = [](const std::filesystem::path& path) {
                std::ifstream file(path, std::ios::binary);
                std::string text;
                char c;
                while (text.size() <= kMaxChoicesBytes && file.get(c)) text += c;
                return text.size() <= kMaxChoicesBytes ? text : std::string{};
            };
            const auto wardrobe = read(WardrobePath());
            const auto parsed = nlohmann::json::parse(wardrobe, nullptr, false);
            const auto ranks = read(GetPortraitDirectory() / "ranks.txt");
            // Merged into what the save already has; the save's own choices win (CharacterChoices.h).
            const auto merged = DovahHub::CharacterChoices::MergeLegacy(SaveChoices(), { parsed.is_object() ? parsed.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) : "{}", ranks });
            const auto imported = DovahHub::CharacterChoices::Encode(merged.state);
            DovahHub::CharacterChoices::State choices;
            if (!imported || !DovahHub::CharacterChoices::Decode(*imported, 1, choices)) {
                logger::warn("DovahHub: older choices not imported: the merged choices are invalid or over {} bytes", DovahHub::CharacterChoices::MaxBytes);
                g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubLegacyChoicesResult(\"Older choices are invalid or too large; nothing imported.\");");
                return;
            }
            {
                const std::lock_guard lock{ g_saveChoicesMutex };
                g_saveWardrobe = std::move(choices.wardrobe);
                g_saveRanks = std::move(choices.ranks);
            }
            LoadPersonPrefs();
            WardrobeOnGameLoad();
            logger::info("DovahHub: older choices merged into this save: {} outfit(s), {} person(s), {} custom rank(s) added; the save's own choices kept",
                         merged.outfits, merged.people, merged.ranks);
            const auto message = merged.outfits + merged.people + merged.ranks == 0
                ? std::string("Nothing new to import: this save already has those choices.")
                : Ui("Added {0} outfit(s), choices for {1} person(s) and {2} custom rank(s). This save's own choices were kept. Save the game to keep them.",
                              merged.outfits, merged.people, merged.ranks);
            g_viewApi->ExecuteJavaScript(g_view, ("window.dovahhubLegacyChoicesResult(" + EscapeJavaScriptString(message) + ");").c_str());
        });
    }

    std::string ArmorTypeName(RE::TESObjectARMO* a_armor)
    {
        return a_armor->IsHeavyArmor() ? "heavy" : a_armor->IsLightArmor() ? "light" : "clothing";
    }

    bool PlayerOutfitInventoryBusy()
    {
        const auto lock=ReadPlayerExtraLock();
        return lock && (lock->readers!=0 || lock->writeLocked);
    }
    void SendPlayerOutfitState()
    {
        if(!g_viewApi || !g_viewApi->IsValid(g_view))return;
        auto data=DovahHub::PlayerOutfits::Snapshot(PlayerOutfitInventoryBusy);
        if(auto* player=RE::PlayerCharacter::GetSingleton(); player && player->Is3DLoaded() && data.contains("auto")) data["auto"]["situation"]=PlayerSituationOf(player);
        // Inventory busy: read it again shortly (a few times) rather than leave the page waiting.
        static std::atomic<int> retries{ 0 };
        if (DovahHub::JsonRead::Value(data, "available", false)) retries = 0;
        else if (DovahHub::JsonRead::Value(data, "reason", std::string{}) == "lock" && retries.fetch_add(1) < 4) {
            DovahHub::GameThread::After(std::chrono::milliseconds(400), []() { SendPlayerOutfitState(); });
        }
        const auto script="window.dovahhubSetPlayerOutfits && window.dovahhubSetPlayerOutfits("+data.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
        g_viewApi->ExecuteJavaScript(g_view,script.c_str());
    }
    void PlayerOutfitResult(bool ok,const std::string& message)
    {
        if(!g_viewApi || !g_viewApi->IsValid(g_view))return;
        const nlohmann::json result={{"ok",ok},{"message",message},{"epoch",DovahHub::PlayerOutfits::Epoch()}};
        const auto script="window.dovahhubPlayerOutfitResult && window.dovahhubPlayerOutfitResult("+result.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
        g_viewApi->ExecuteJavaScript(g_view,script.c_str());
        SendPlayerOutfitState();
        if(!PlayerOutfitInventoryBusy()) {RefreshInventory(g_view);RefreshCharacter(g_view);}
    }
    void OnWebPlayerOutfitsGet(const char*)
    {
        DovahHub::GameThread::Defer([](){SendPlayerOutfitState();});
    }
    // An equip that finished: the player was re-dressed.
    void PlayerOutfitEquipResultFrom(bool ok,const std::string& message,const char* reason)
    {
        if(auto* player=ok ? RE::PlayerCharacter::GetSingleton() : nullptr) DispatchPlayerOutfitChanged(PlayerSituationOf(player),reason);
        PlayerOutfitResult(ok,message);
    }
    void PlayerOutfitEquipResult(bool ok,const std::string& message){PlayerOutfitEquipResultFrom(ok,message,"wardrobe");}
    void OnWebPlayerOutfitChange(const char* payload)
    {
        const std::string request=payload ? payload : "";
        const bool equip=ExtractJsonStringField(payload,"action")=="equip";
        DovahHub::GameThread::Defer([request,equip](){if(equip) KeepPlayerBefore();  /* DHUB-230 */ DovahHub::PlayerOutfits::Change(request,PlayerOutfitInventoryBusy,equip ? PlayerOutfitEquipResult : PlayerOutfitResult);});
    }

    nlohmann::json WardrobePeopleNearby();                                  // WardrobeCalls.inc
    bool WardrobeRedressIfChanged(RE::Actor* a_actor, bool a_reroll = false);  // WardrobeCalls.inc

    void SendWardrobeState(Host::View::ViewHandle a_view)
    {
        const auto view = a_view == Host::View::INVALID_VIEW_HANDLE ? g_view : a_view;
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            return;
        }
        nlohmann::json state;
        state["outfits"] = nlohmann::json::array();
        for (const auto& outfit : g_wardrobe.outfits) {
            nlohmann::json items = nlohmann::json::array();
            for (const auto& item : outfit.items) {
                items.push_back({ { "key", item.key }, { "name", item.name }, { "present", FormFromKey(item.key) != nullptr } });
            }
            state["outfits"].push_back({ { "id", outfit.id }, { "name", outfit.name }, { "items", items } });
        }
        state["assignments"] = nlohmann::json::object();
        for (const auto& [person, id] : g_wardrobe.assignments) {
            state["assignments"][person] = id;
        }
        state["situations"] = nlohmann::json::object();
        for (const auto& [person, ids] : g_wardrobe.situations) {
            state["situations"][person] = ids;
        }
        // DHUB-116: Random pools, by slot name.
        state["random"] = nlohmann::json::object();
        for (const auto& [person, pools] : g_wardrobe.random) {
            for (int i = 0; i < kWardrobeSlots; ++i) {
                if (!pools[i].empty()) state["random"][person][kWardrobeSituationNames[i]] = pools[i];
            }
        }
        // DHUB-120: the player's pieces each person has, by name.
        state["moved"] = nlohmann::json::object();
        for (const auto& [person, pieces] : g_wardrobe.moved) {
            for (const auto& piece : pieces) state["moved"][person].push_back(piece.name);
        }
        // DHUB-117, DHUB-119, DHUB-120: the settings, and who nearby the Wardrobe may dress.
        {
            using namespace DovahHub::WardrobeRules;
            state["settings"] = { { "emptySlots", EmptySlotsName(g_wardrobe.emptySlots) }, { "followers", AccessName(g_wardrobe.who.followers) },
                                  { "friends", AccessName(g_wardrobe.who.friends) }, { "others", AccessName(g_wardrobe.who.others) },
                                  { "keepFavourites", g_wardrobe.keepFavourites } };
        }
        state["people"] = WardrobePeopleNearby();
        state["wigs"] = nlohmann::json::object();
        for (const auto& [person, wig] : g_wardrobe.wigs) {
            state["wigs"][person] = { { "key", wig.key }, { "name", wig.name }, { "present", FormFromKey(wig.key) != nullptr } };
        }
        state["hair"] = nlohmann::json::object();
        for (const auto& [person, colour] : g_wardrobe.hair) {
            state["hair"][person] = colour;
        }
        // Natural hair colours of the people asked about (the editor's "Natural" swatch).
        state["natural"] = nlohmann::json::object();
        for (const auto& [person, colour] : g_wardrobeNaturalHair) {
            state["natural"][person] = colour;
        }
        // What each dressed person is wearing now, and why.
        state["worn"] = nlohmann::json::object();
        for (const auto& [id, worn] : g_wardrobeWorn) {
            if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                state["worn"][FormKey(actor)] = { { "situation", kWardrobeSituationNames[worn.first] }, { "id", worn.second } };
            }
        }
        const std::string script = "window.dovahhubSetWardrobe && window.dovahhubSetWardrobe(" +
                                   state.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
        g_viewApi->ExecuteJavaScript(view, script.c_str());
    }

    // Once a re-dress has finished. The game builds each piece's 3D in the background after the
    // equip, so a view taken too soon catches them half dressed. Every 150 ms (up to 5 s) check
    // that each worn armour piece has its 3D on the biped (partClone), then tell the page to
    // retake the view.
    bool WardrobeDressSettled(RE::Actor* a_actor)
    {
        const auto& biped = a_actor ? a_actor->GetBiped(false) : RE::BSTSmartPointer<RE::BipedAnim>{};
        if (!biped || !a_actor->Is3DLoaded()) {
            return false;
        }
        const auto worn = a_actor->GetInventory([](RE::TESBoundObject& a_object) { return a_object.IsArmor(); });
        for (const auto& [object, entry] : worn) {
            if (!entry.second || !(entry.second->IsWorn(false) || entry.second->IsWorn(true))) {
                continue;
            }
            bool drawn = false;
            for (const auto& part : biped->objects) {
                if (part.item == object && part.partClone) {
                    drawn = true;
                    break;
                }
            }
            if (!drawn) {
                return false;
            }
        }
        return true;
    }

    // DHUB-190: it stops once DovahHub closes or another save is loaded, instead of polling on for the whole five seconds.
    void NotifyWhenDressed(RE::ActorHandle a_handle, int a_tries = 34, std::uint64_t a_generation = g_characterGeneration.load())
    {
        DovahHub::GameThread::After(std::chrono::milliseconds(150), [a_handle, a_tries, a_generation]() {
            if (!g_isOpen || a_generation != g_characterGeneration.load()) {
                return;
            }
            auto actor = a_handle.get();
            if (!actor) {
                return;
            }
            if (!WardrobeDressSettled(actor.get()) && a_tries > 0) {
                NotifyWhenDressed(a_handle, a_tries - 1, a_generation);
                return;
            }
            if (g_isOpen && g_viewApi && g_viewApi->IsValid(g_view)) {
                const std::string script = std::format("window.dovahhubWardrobeDressed && window.dovahhubWardrobeDressed({{\"refId\":{}}});",
                                                       actor->GetFormID());
                g_viewApi->ExecuteJavaScript(g_view, script.c_str());
            }
        });
    }

    void SendWardrobeResult(bool a_ok, const std::string& a_message);

    // DHUB-154: a wardrobe call is for the save that was loaded when the page asked. During a load, or once another save
    // is in, it's refused (the page is told); otherwise this save's wardrobe is loaded before anything changes it.
    bool WardrobeCallStale(std::uint64_t a_generation)
    {
        if (!g_saveReady.load() || a_generation != g_characterGeneration.load()) {
            logger::info("DovahHub: a wardrobe change from the page was dropped: the save changed or isn't ready");
            SendWardrobeResult(false, "Wait for the game to finish loading.");
            return true;
        }
        if (!g_wardrobeLoaded) {
            LoadWardrobe();
        }
        return false;
    }

    void SendWardrobeResult(bool a_ok, const std::string& a_message)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        const nlohmann::json result{ { "ok", a_ok }, { "message", a_message } };
        const std::string script = "window.dovahhubWardrobeResult && window.dovahhubWardrobeResult(" + result.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // Page: {refId?}. The state, with that person's natural hair colour.
    void OnWebWardrobeGet(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        DovahHub::GameThread::Defer([refId]() {
            if (!g_wardrobeLoaded) {
                LoadWardrobe();
            }
            auto* actor = refId >= 1.0 ? RE::TESForm::LookupByID<RE::Actor>(static_cast<RE::FormID>(refId)) : nullptr;
            auto* npc = actor ? actor->GetActorBase() : nullptr;
            if (npc && npc->headRelatedData && npc->headRelatedData->hairColor) {
                const auto& c = npc->headRelatedData->hairColor->color;
                g_wardrobeNaturalHair[FormKey(actor)] = (static_cast<std::uint32_t>(c.red) << 16) | (static_cast<std::uint32_t>(c.green) << 8) | c.blue;
            }
            SendWardrobeState();
        });
    }

    // Page: {q}. Up to 150 playable, named armour records whose name or
    // plugin contains q, by name.
    void OnWebWardrobeSearch(const char* a_payload)
    {
        // {wigs: true}: only hair-slot pieces that aren't helmets or bodies.
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        const bool wigs = request.is_object() && DovahHub::JsonRead::Value(request, "wigs", false);
        std::string query = ExtractJsonStringField(a_payload, "q");
        std::transform(query.begin(), query.end(), query.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        DovahHub::GameThread::Defer([query, wigs]() {
            if (g_armorIndex.empty()) {
                if (auto* data = RE::TESDataHandler::GetSingleton()) {
                    for (auto* armor : data->GetFormArray<RE::TESObjectARMO>()) {
                        if (!armor || IsBodyArmor(armor)) {
                            continue;
                        }
                        const char* name = armor->GetName();
                        if (!name || !*name) {
                            continue;
                        }
                        auto* file = armor->GetFile(0);
                        std::string lower = std::string(name) + " " + (file ? std::string(file->GetFilename()) : std::string());
                        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        g_armorIndex.push_back({ armor, std::move(lower) });
                    }
                    std::sort(g_armorIndex.begin(), g_armorIndex.end(), [](const auto& a, const auto& b) { return a.lower < b.lower; });
                    logger::info("DovahHub: wardrobe indexed {} playable armour record(s)", g_armorIndex.size());
                }
            }
            nlohmann::json items = nlohmann::json::array();
            std::size_t total = 0;
            if (!query.empty()) {
                for (const auto& entry : g_armorIndex) {
                    if (entry.lower.find(query) == std::string::npos) {
                        continue;
                    }
                    if (wigs) {
                        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
                        const auto& slots = entry.armor->bipedModelData.bipedObjectSlots;
                        if (!slots.any(Slot::kHair) || slots.any(Slot::kHead, Slot::kBody)) {
                            continue;
                        }
                    }
                    if (++total > 150) {
                        continue;
                    }
                    auto* armor = entry.armor;
                    auto* file = armor->GetFile(0);
                    items.push_back({ { "key", FormKey(armor) },
                                      { "name", armor->GetName() },
                                      { "plugin", file ? std::string(file->GetFilename()) : std::string() },
                                      { "type", ArmorTypeName(armor) },
                                      { "slots", static_cast<std::uint32_t>(armor->bipedModelData.bipedObjectSlots.underlying()) } });
                }
            }
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
                return;
            }
            const nlohmann::json result{ { "q", query }, { "wigs", wigs }, { "total", total }, { "items", items } };
            const std::string script = "window.dovahhubWardrobeSearchResults && window.dovahhubWardrobeSearchResults(" + result.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
            g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        });
    }

    // Page: {id (0 = new), name, items: [{key, name}]}.
    void OnWebWardrobeSave(const char* a_payload)
    {
        const auto root = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!root.is_object()) {
            return;
        }
        WardrobeOutfit outfit;
        outfit.id = DovahHub::JsonRead::Value(root, "id", 0);
        outfit.name = DovahHub::JsonRead::Value(root, "name", std::string());
        if (outfit.name.size() > 80) {
            outfit.name.resize(80);
        }
        if (const auto items = root.find("items"); items != root.end() && items->is_array()) {
            for (const auto& item : *items) {
                if (item.is_object() && item.contains("key") && outfit.items.size() < 32) {
                    outfit.items.push_back({ DovahHub::JsonRead::Value(item, "key", std::string()), DovahHub::JsonRead::Value(item, "name", std::string()) });
                }
            }
        }
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, outfit]() mutable {
            if (WardrobeCallStale(generation)) return;
            if (!g_wardrobeLoaded) {
                LoadWardrobe();
            }
            if (outfit.name.empty()) {
                outfit.name = "Outfit";
            }
            bool replaced = false;
            for (auto& existing : g_wardrobe.outfits) {
                if (outfit.id > 0 && existing.id == outfit.id) {
                    existing = outfit;
                    replaced = true;
                }
            }
            if (!replaced) {
                outfit.id = g_wardrobe.nextId++;
                g_wardrobe.outfits.push_back(outfit);
            }
            SaveWardrobe();
            logger::info("DovahHub: wardrobe outfit {} '{}' saved ({} item(s))", outfit.id, outfit.name, outfit.items.size());
            SendWardrobeState();
            SendWardrobeResult(true, Ui("Saved {0}.", outfit.name));
        });
    }

    // Someone the Wardrobe may dress (DHUB-119: who they are to the player decides, by the Wardrobe settings;
    // never a child; unique characters only). a_saveOnly: saving what they wear is enough (Save only allows it).
    RE::Actor* WardrobeTarget(double a_refId, std::string* a_why, bool a_saveOnly = false)
    {
        auto* actor = a_refId >= 1.0 ? RE::TESForm::LookupByID<RE::Actor>(static_cast<RE::FormID>(a_refId)) : nullptr;
        auto* npc = actor ? actor->GetActorBase() : nullptr;
        if (!actor || actor->IsPlayerRef() || !npc) {
            *a_why = "They aren't here.";
            return nullptr;
        }
        if (!g_wardrobeLoaded) {
            LoadWardrobe();
        }
        const auto verdict = WardrobeAccessOf(actor);
        if (verdict.access == DovahHub::WardrobeRules::Access::Off ||
            (verdict.access == DovahHub::WardrobeRules::Access::SaveOnly && !a_saveOnly)) {
            *a_why = verdict.why;
            return nullptr;
        }
        return actor;
    }

    // Page: {refId, items: [keys]}. Puts the items on them now, unsaved.
    void OnWebWardrobePreview(const char* a_payload)
    {
        const auto root = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!root.is_object()) {
            return;
        }
        const double refId = DovahHub::JsonRead::Value(root, "refId", 0.0);
        std::vector<std::string> keys;
        if (const auto items = root.find("items"); items != root.end() && items->is_array()) {
            for (const auto& key : *items) {
                if (key.is_string() && keys.size() < 32) {
                    keys.push_back(key.get<std::string>());
                }
            }
        }
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId, keys]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor) {
                SendWardrobeResult(false, why);
                return;
            }
            std::string missing;
            if (!g_wardrobePreviewing.contains(actor->GetFormID())) KeepPersonBefore(actor);  // DHUB-230: before the outfit goes on
            g_wardrobePreviewing.insert(actor->GetFormID());
            const bool ok = WardrobeDressInItems(actor, keys, true, &missing);
            NotifyWhenDressed(actor->GetHandle());
            SendWardrobeResult(ok, ok ? (missing.empty() ? "Previewing." : "Previewing; some items aren't in this game.") : "Couldn't dress them.");
        });
    }

    // Page: {refId}. Back to what they wear for real.
    // Page: {refId, force}. Dismisses a companion (Dismiss.h), then sends the companions again once
    // the follower scripts have had a moment.
    void OnWebDismissCompanion(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const bool force = ExtractJsonBoolField(a_payload, "force", false);
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();
        if (!g_saveReady.load()) return;
        DovahHub::GameThread::Defer([generation, refId, force]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            auto* actor = refId >= 1.0 ? RE::TESForm::LookupByID<RE::Actor>(static_cast<RE::FormID>(refId)) : nullptr;
            nlohmann::json result;
            if (!actor || actor->IsPlayerRef()) {
                result = { { "ok", false }, { "route", "none" }, { "message", "They aren't here." } };
            } else if (!InPlayerParty(actor)) {  // DHUB-162: Follower Control's followers too, not only the game's teammates
                result = { { "ok", false }, { "route", "none" }, { "message", "They aren't following you." } };
            } else {
                result = DovahHub::Dismiss::Companion(actor, force);
            }
            result["refId"] = static_cast<std::uint32_t>(refId);
            if (g_viewApi && g_viewApi->IsValid(g_view)) {
                const std::string script = "window.dovahhubDismissResult && window.dovahhubDismissResult(" + result.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
                g_viewApi->ExecuteJavaScript(g_view, script.c_str());
            }
            DovahHub::GameThread::After(std::chrono::milliseconds(2500), []() {  // DHUB-193
                if (g_isOpen) {
                    RefreshCompanions(g_view);
                }
            });
        });
    }

    void OnWebWardrobeCancel(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            if (auto* actor = WardrobeTarget(refId, &why)) {
                WardrobeApplyAssigned(actor, true);
                NotifyWhenDressed(actor->GetHandle());
            }
            SendWardrobeState();
            SendWardrobeResult(true, "");
        });
    }

    // Page: {refId, id}. Assigns outfit id (0 = their own again) and dresses them.
    void OnWebWardrobeAssign(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const int id = static_cast<int>(ExtractJsonNumberField(a_payload, "id").value_or(0.0));
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId, id]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor) {
                SendWardrobeResult(false, why);
                return;
            }
            const auto person = FormKey(actor);
            const auto* outfit = id > 0 ? WardrobeOutfitById(id) : nullptr;
            if (outfit) {
                g_wardrobe.assignments[person] = id;
            } else {
                g_wardrobe.assignments.erase(person);
            }
            SaveWardrobe();
            const bool ok = WardrobeApplyAssigned(actor, true);
            NotifyWhenDressed(actor->GetHandle());
            const char* name = actor->GetDisplayFullName();
            logger::info("DovahHub: wardrobe: {} ({}) now wears {}", name ? name : "?", person, outfit ? outfit->name : std::string("their own outfit"));
            SendWardrobeState();
            // A situational outfit may win where they are now: say so.
            const auto worn = g_wardrobeWorn.find(actor->GetFormID());
            const auto* wearing = worn != g_wardrobeWorn.end() ? WardrobeOutfitById(worn->second.second) : nullptr;
            const std::string usual = outfit ? outfit->name : std::string("their own outfit");
            if (worn != g_wardrobeWorn.end() && worn->second.second != (outfit ? id : 0)) {
                const std::string worn_name = wearing ? wearing->name : std::string("their own outfit");
                SendWardrobeResult(ok, worn->second.first == kWardrobeTown ? Ui("{0} is now their usual; in town they wear {1}.", usual, worn_name) :
                                       worn->second.first == kWardrobeCastle ? Ui("{0} is now their usual; in a castle they wear {1}.", usual, worn_name) :
                                       worn->second.first == kWardrobeCold ? Ui("{0} is now their usual; in the cold they wear {1}.", usual, worn_name) :
                                       worn->second.first == kWardrobeHome ? Ui("{0} is now their usual; at home they wear {1}.", usual, worn_name) :
                                       worn->second.first == kWardrobeSleep ? Ui("{0} is now their usual; asleep they wear {1}.", usual, worn_name) :
                                       Ui("{0} is now their usual; adventuring they wear {1}.", usual, worn_name));
                return;
            }
            SendWardrobeResult(ok, outfit ? Ui("{0} now wears {1}.", name ? name : "They", outfit->name)
                                          : Ui("{0} is back in their own outfit.", name ? name : "They"));
        });
    }

    // Page: {refId, key, name}. Their wig (key "" = none); re-dressed now.
    void OnWebWardrobeWig(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const std::string key = ExtractJsonStringField(a_payload, "key");
        std::string name = ExtractJsonStringField(a_payload, "name");
        if (name.size() > 80) {
            name.resize(80);
        }
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId, key, name]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor) {
                SendWardrobeResult(false, why);
                return;
            }
            auto* form = key.empty() ? nullptr : FormFromKey(key);
            if (!key.empty() && (!form || !form->Is(RE::FormType::Armor))) {
                SendWardrobeResult(false, "That wig isn't in this game.");
                return;
            }
            const auto person = FormKey(actor);
            if (form) {
                g_wardrobe.wigs[person] = { key, name.empty() ? std::string(form->GetName()) : name };
            } else {
                g_wardrobe.wigs.erase(person);
            }
            SaveWardrobe();
            bool ok = true;
            if (actor->Is3DLoaded()) {
                ok = WardrobeApplyAssigned(actor, true);
                NotifyWhenDressed(actor->GetHandle());
                if (!form && !g_wardrobe.hair.contains(person)) {
                    QueueHairRetint(actor, { 1 });
                }
            }
            const char* who = actor->GetDisplayFullName();
            logger::info("DovahHub: wardrobe: {} ({}) wig {}", who ? who : "?", person, form ? key : std::string("removed"));
            SendWardrobeState();
            SendWardrobeResult(ok, form ? "Wig on." : "Wig off.");
        });
    }

    // Page: {refId, colour: "#rrggbb" | ""}. Their hair colour ("" = natural), shown now.
    void OnWebWardrobeHair(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const std::string text = ExtractJsonStringField(a_payload, "colour");
        std::optional<std::uint32_t> colour;
        if (text.size() == 7 && text[0] == '#') {
            std::uint32_t value = 0;
            if (std::from_chars(text.data() + 1, text.data() + 7, value, 16).ec == std::errc{}) {
                colour = value;
            }
        }
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId, colour]() {
            if (WardrobeCallStale(generation)) return;
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor) {
                SendWardrobeResult(false, why);
                return;
            }
            const auto person = FormKey(actor);
            if (colour) {
                g_wardrobe.hair[person] = *colour;
            } else {
                g_wardrobe.hair.erase(person);
            }
            SaveWardrobe();
            WardrobeRetintHair(actor);
            ++g_hairRetintGeneration[actor->GetFormID()];  // a pending retint must not bring back the old colour
            SendWardrobeState();
        });
    }

    // Page: {refId, situation: "adventuring"|"town"|"home"|"sleep"|"castle"|"cold", id}. id 0 = falls back
    // (Castle to Town, the rest to their usual), -1 = their own outfit, else an outfit. Saved, and they're
    // re-dressed now if it changes what they wear.
    void OnWebWardrobeSituation(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const int id = static_cast<int>(ExtractJsonNumberField(a_payload, "id").value_or(0.0));
        const std::string which = ExtractJsonStringField(a_payload, "situation");
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, refId, id, which]() {
            if (WardrobeCallStale(generation)) return;
            const auto found = std::find(kWardrobeSituationNames.begin(), kWardrobeSituationNames.begin() + kWardrobeSlots, which);
            std::string why;
            auto* actor = WardrobeTarget(refId, &why);
            if (!actor || found == kWardrobeSituationNames.begin() + kWardrobeSlots) {
                SendWardrobeResult(false, actor ? "Unknown situation." : why);
                return;
            }
            const int situation = static_cast<int>(found - kWardrobeSituationNames.begin());
            if (id > 0 && !WardrobeOutfitById(id)) {
                SendWardrobeResult(false, "That outfit is gone.");
                return;
            }
            const auto person = FormKey(actor);
            auto slots = g_wardrobe.situations[person];
            slots[situation] = (std::max)(-1, id);
            if (slots == DovahHub::WardrobeRules::Slots{}) {
                g_wardrobe.situations.erase(person);
            } else {
                g_wardrobe.situations[person] = slots;
            }
            SaveWardrobe();
            const char* name = actor->GetDisplayFullName();
            logger::info("DovahHub: wardrobe: {} ({}) {} outfit set to {}", name ? name : "?", person, which, id);
            SendWardrobeState();
            SendWardrobeResult(WardrobeRedressIfChanged(actor), "Saved.");
        });
    }

    // Page: {id}. Deletes an outfit; anyone wearing it goes back to their own.
    void OnWebWardrobeDelete(const char* a_payload)
    {
        const int id = static_cast<int>(ExtractJsonNumberField(a_payload, "id").value_or(0.0));
        const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();  // DHUB-154
        DovahHub::GameThread::Defer([generation, id]() {
            if (WardrobeCallStale(generation)) return;
            std::erase_if(g_wardrobe.outfits, [id](const WardrobeOutfit& o) { return o.id == id; });
            std::vector<std::string> undressed;
            for (auto it = g_wardrobe.assignments.begin(); it != g_wardrobe.assignments.end();) {
                if (it->second == id) {
                    undressed.push_back(it->first);
                    it = g_wardrobe.assignments.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = g_wardrobe.situations.begin(); it != g_wardrobe.situations.end();) {
                bool used = false;
                for (auto& slot : it->second) {
                    if (slot == id) {
                        slot = 0;
                        used = true;
                    }
                }
                if (used) {
                    undressed.push_back(it->first);
                }
                it = it->second == DovahHub::WardrobeRules::Slots{} ? g_wardrobe.situations.erase(it) : std::next(it);
            }
            // DHUB-116: and out of every Random pool.
            for (auto it = g_wardrobe.random.begin(); it != g_wardrobe.random.end();) {
                bool any = false;
                for (auto& pool : it->second) {
                    if (std::erase(pool, id) > 0) undressed.push_back(it->first);
                    any = any || !pool.empty();
                }
                it = any ? std::next(it) : g_wardrobe.random.erase(it);
            }
            SaveWardrobe();
            for (const auto& person : undressed) {
                auto* form = FormFromKey(person);
                if (auto* actor = form ? form->As<RE::Actor>() : nullptr; actor && actor->Is3DLoaded()) {
                    WardrobeApplyAssigned(actor, false);
                }
            }
            SendWardrobeState();
            SendWardrobeResult(true, "Deleted.");
        });
    }

