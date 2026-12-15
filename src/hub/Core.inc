// --- What the module host (ModuleHost.cpp) needs from here: the view, the tabs, and the outfit
// calls of DovahHub_API.h on the wardrobe (NPCs, wardrobe.json) and PlayerOutfits ("player",
// per save). Game thread unless a comment says otherwise. ---
namespace DovahHub::Core
{
    // DHUB-51 (game thread; ModuleHost checks that). The rest is in the module previews section above.
    DOVAHHUB_API::Result RequestPreview(const std::string& a_module, const char* a_json, std::uint32_t* a_out)
    {
        if (!a_json || !a_out) return DOVAHHUB_API::Result::InvalidArgument;
        return RequestModulePreview(a_module, std::string_view(a_json, strnlen(a_json, 16384)), *a_out);
    }
    DOVAHHUB_API::Result ShowPreview(std::uint32_t a_handle, const char* a_element)
    {
        return a_element ? ShowModulePreview(a_handle, std::string_view(a_element, strnlen(a_element, 65))) : DOVAHHUB_API::Result::InvalidArgument;
    }
    DOVAHHUB_API::Result HidePreview(std::uint32_t a_handle) { return HideModulePreview(a_handle); }
    DOVAHHUB_API::Result CapturePreview(std::uint32_t a_handle, std::uint32_t a_width, std::uint32_t a_height, std::uint64_t* a_ticket)
    {
        if (!a_ticket) return DOVAHHUB_API::Result::InvalidArgument;
        return CaptureModulePreview(a_handle, a_width, a_height, *a_ticket, {});
    }
    DOVAHHUB_API::CaptureStatus CaptureStatus(std::uint64_t a_ticket)
    {
        return static_cast<DOVAHHUB_API::CaptureStatus>(g_moduleCaptures.State(a_ticket));
    }
    const char* CapturePath(std::uint64_t a_ticket) { return g_moduleCaptures.Path(a_ticket); }
    // DHUB-240: the pictures folder for DovahHub's own and API 1.1 modules' captures, the page folder for API 1.0's.
    std::filesystem::path CaptureFile(std::uint64_t a_ticket)
    {
        return g_moduleCaptures.FileOf(a_ticket, ViewDirectory(), DovahHub::PageFolders::GetPictureDirectory());
    }
    std::string CaptureReason(std::uint64_t a_ticket) { return g_moduleCaptures.Reason(a_ticket); }
    DOVAHHUB_API::Result ReleasePreview(std::uint32_t a_handle) { return ReleaseModulePreview(a_handle); }
    DovahHub::PreviewLifetime::Stats RecordCopyStats(const std::string& a_module) { return g_moduleRecordCopies->Count(a_module); }

    // DHUB-74: what DovahHub's own self-test reads back from the game after a preview step (game thread).
    SelfTestSurface ReadSelfTestSurface(std::uint32_t a_handle, std::string_view a_diffuse)
    {
        SelfTestSurface out;
        out.anyShown = PersonShown();
        out.onScreen = out.anyShown && g_personBoxVisible.load() && g_item3DBox.valid;
        out.shown = a_handle && g_modulePreviewShown == a_handle && out.anyShown;
        out.ready = out.shown && g_personStatus.load() == static_cast<int>(PersonStatus::Ready);
        out.failed = g_personStatus.load() == static_cast<int>(PersonStatus::Failed);
        if (!out.shown || !g_person.node) return out;
        const auto norm = [](std::string_view a_path) {
            std::string path(a_path);
            std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) { return static_cast<char>(c == '/' ? '\\' : std::tolower(c)); });
            if (path.starts_with("data\\")) path.erase(0, 5);
            if (path.starts_with("textures\\")) path.erase(0, 9);
            return path;
        };
        const auto wanted = norm(a_diffuse);
        RE::BSVisit::TraverseScenegraphGeometries(g_person.node.get(), [&](RE::BSGeometry* a_geometry) {
            auto* lighting = a_geometry ? a_geometry->lightingShaderProp_cast() : nullptr;
            auto* material = lighting && lighting->material ? static_cast<RE::BSLightingShaderMaterialBase*>(lighting->material) : nullptr;
            const auto textureSet = material ? material->GetTextureSet() : nullptr;
            if (!textureSet) return RE::BSVisit::BSVisitControl::kContinue;
            ++out.shapes;
            const char* diffuse = textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse);
            if (!wanted.empty() && diffuse && norm(diffuse) == wanted) ++out.matching;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return out;
    }
    bool SaveReady() { return g_saveReady.load(); }

    namespace
    {
        using DOVAHHUB_API::Result;

        // "Skyrim.esm|0x13BAB" and "Skyrim.esm|00013BAB" name the same form.
        std::string CanonicalKey(std::string_view a_key)
        {
            const auto bar = a_key.rfind('|');
            if (bar == std::string_view::npos || bar == 0) {
                return std::string(a_key);
            }
            auto hex = a_key.substr(bar + 1);
            if (hex.starts_with("0x") || hex.starts_with("0X")) {
                hex.remove_prefix(2);
            }
            std::uint32_t local = 0;
            const auto [end, error] = std::from_chars(hex.data(), hex.data() + hex.size(), local, 16);
            if (error != std::errc{} || end != hex.data() + hex.size()) {
                return std::string(a_key);
            }
            return std::string(a_key.substr(0, bar)) + "|" + HexFormId(local);
        }

        // A unique NPC's reference, from their base: nearby first, then every form (kept once found).
        RE::Actor* ReferenceOf(RE::TESNPC* a_npc)
        {
            static std::unordered_map<RE::FormID, RE::FormID> found;
            if (const auto it = found.find(a_npc->GetFormID()); it != found.end()) {
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(it->second); actor && actor->GetActorBase() == a_npc) {
                    return actor;
                }
            }
            RE::Actor* match = nullptr;
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                lists->ForAllActors([&](RE::Actor* a_actor) {
                    if (a_actor && a_actor->GetActorBase() == a_npc && !a_actor->IsDynamicForm()) {
                        match = a_actor;
                        return RE::BSContainer::ForEachResult::kStop;
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            if (!match) {
                const auto& [map, lock] = RE::TESForm::GetAllForms();
                const RE::BSReadLockGuard guard{ lock };
                if (map) {
                    for (const auto& entry : *map) {
                        auto* actor = entry.second && entry.second->GetFormType() == RE::FormType::ActorCharacter ? entry.second->As<RE::Actor>() : nullptr;
                        if (actor && actor->GetActorBase() == a_npc && !actor->IsDynamicForm()) {
                            match = actor;
                            break;
                        }
                    }
                }
            }
            if (match) {
                found[a_npc->GetFormID()] = match->GetFormID();
            }
            return match;
        }

        struct Target
        {
            RE::Actor* actor = nullptr;
            bool player = false;
            std::string key;  // the wardrobe's person key (the reference's FormKey), or "player"
            Result error = Result::Ok;
        };

        Target ResolveActor(const char* a_key)
        {
            Target target;
            if (!a_key || !*a_key) {
                target.error = Result::InvalidArgument;
                return target;
            }
            const std::string_view key(a_key, strnlen(a_key, 200));
            if (key == "player") {
                target.player = true;
                target.key = "player";
                target.actor = RE::PlayerCharacter::GetSingleton();
                target.error = target.actor ? Result::Ok : Result::NotFound;
                return target;
            }
            auto* form = FormFromKey(CanonicalKey(key));
            auto* actor = form ? form->As<RE::Actor>() : nullptr;
            if (!actor && form && form->Is(RE::FormType::NPC)) {
                actor = ReferenceOf(form->As<RE::TESNPC>());
            }
            auto* npc = actor ? actor->GetActorBase() : nullptr;
            if (!actor || actor->IsPlayerRef() || !npc) {
                target.error = Result::NotFound;
                return target;
            }
            if (!npc->IsUnique()) {
                target.error = Result::InvalidArgument;  // their outfit is every copy's
                return target;
            }
            target.actor = actor;
            target.key = FormKey(actor);
            return target;
        }

        bool NpcBusy(RE::Actor* a_actor)
        {
            return a_actor->IsDead() || a_actor->IsDisabled() || a_actor->IsInCombat() || g_wardrobePreviewing.contains(a_actor->GetFormID());
        }

        bool SameName(std::string_view a_left, std::string_view a_right)
        {
            return a_left.size() == a_right.size() && std::equal(a_left.begin(), a_left.end(), a_right.begin(), [](char x, char y) {
                return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
            });
        }

        // PlayerOutfits::Change answers at once, except for an equip that is under way.
        struct PlayerReply
        {
            bool called = false;
            bool ok = false;
            std::string message;
        };
        PlayerReply g_playerReply;

        void PlayerApiNotify(bool a_ok, const std::string& a_message)
        {
            g_playerReply = { true, a_ok, a_message };
            logger::info("DovahHub: player outfit (module API): {}", a_message);
            if (g_viewApi && g_viewApi->IsValid(g_view)) {
                SendPlayerOutfitState();
            }
        }

        void PlayerApiEquipNotify(bool a_ok, const std::string& a_message)
        {
            g_playerReply = { true, a_ok, a_message };
            logger::info("DovahHub: player outfit (module API): {}", a_message);
            PlayerOutfitEquipResultFrom(a_ok, a_message, "api");
        }

        PlayerReply PlayerChange(nlohmann::json a_request, DovahHub::PlayerOutfits::Notify a_notify)
        {
            a_request["epoch"] = DovahHub::PlayerOutfits::Epoch();
            g_playerReply = {};
            DovahHub::PlayerOutfits::Change(a_request.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), PlayerOutfitInventoryBusy, a_notify);
            return g_playerReply;
        }

        bool PlayerPresetExists(std::uint32_t a_id)
        {
            for (const auto& outfit : DovahHub::PlayerOutfits::Presets()["outfits"]) {
                if (DovahHub::JsonRead::Value(outfit, "id", 0u) == a_id) {
                    return true;
                }
            }
            return false;
        }

        // An outfit id from the API (0xFFFFFFFF = -1), or nullopt when it can't be one.
        std::optional<int> OutfitValue(std::uint32_t a_id)
        {
            if (a_id == 0xFFFFFFFFu) {
                return -1;
            }
            if (a_id > static_cast<std::uint32_t>((std::numeric_limits<int>::max)())) {
                return std::nullopt;
            }
            return static_cast<int>(a_id);
        }

        constexpr std::array<const char*, 4> kApiSituations{ "everyday", "town", "home", "bed" };
    }

    void RunScript(const std::string& a_script)
    {
        if (g_viewApi && g_viewApi->IsValid(g_view)) {
            g_viewApi->ExecuteJavaScript(g_view, a_script.c_str());
        }
    }

    Result OpenRoute(const std::string& a_route)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return Result::NotReady;
        }
        if (!g_isOpen && !InGame()) {
            logger::info("DovahHub: open of tab {} refused: no game loaded yet (main menu or loading)", a_route);
            return Result::NoSave;
        }
        const auto script = "window.dovahhubShowTab && window.dovahhubShowTab(" + EscapeJavaScriptString(a_route) + ");";
        if (g_isOpen) {
            g_viewApi->ExecuteJavaScript(g_view, script.c_str());
            return Result::Ok;
        }
        if (g_closePending || (g_viewApi->HasAnyFocus() && !g_viewApi->HasFocus(g_view))) {
            return Result::Busy;
        }
        // The tab first, so the first frame shown is the right one.
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        return OpenView() ? Result::Ok : Result::Busy;
    }

    bool CoreRouteAvailable(std::string_view a_route)
    {
        static constexpr std::string_view kAlways[] = { "people", "companions", "relationships", "family", "character", "stats",
            "milestones", "wardrobe", "homes", "journey", "library", "bestiary", "loot", "ledger", "settings" };
        if (std::find(std::begin(kAlways), std::end(kAlways), a_route) != std::end(kAlways)) {
            return true;
        }
        if (a_route == "museum") {
            return g_settings.museumTab;
        }
        static constexpr std::pair<std::string_view, Module> kGated[] = { { "skills", Module::Skills }, { "inventory", Module::Inventory },
            { "magic", Module::Magic }, { "story", Module::Story }, { "quests", Module::Quests }, { "map", Module::Map }, { "mods", Module::Mods } };
        for (const auto& [route, module] : kGated) {
            if (route == a_route) {
                return ModuleOn(module);
            }
        }
        return false;
    }

    std::filesystem::path ViewDirectory()
    {
        return GetWritableWebDirectory();
    }

    const char* LanguageCode()
    {
        return kLanguageCodes[g_languageIndex.load() % std::size(kLanguageCodes)];
    }

    const char* HostName()
    {
        const std::string_view name = g_viewApi ? g_viewApi->Name() : "";
        return name.starts_with("Magelight") ? "Magelight" : name.starts_with("PrismaUI") ? "PrismaUI" : "None";
    }

    std::string OpenKeyName()
    {
        const auto code = g_settings.openScanCode;
        static constexpr std::pair<std::uint32_t, const char*> kKeys[] = {
            { 0x02, "1" }, { 0x03, "2" }, { 0x04, "3" }, { 0x05, "4" }, { 0x06, "5" }, { 0x07, "6" }, { 0x08, "7" }, { 0x09, "8" },
            { 0x0A, "9" }, { 0x0B, "0" }, { 0x10, "Q" }, { 0x11, "W" }, { 0x12, "E" }, { 0x13, "R" }, { 0x14, "T" }, { 0x15, "Y" },
            { 0x16, "U" }, { 0x17, "I" }, { 0x18, "O" }, { 0x19, "P" }, { 0x1E, "A" }, { 0x1F, "S" }, { 0x20, "D" }, { 0x21, "F" },
            { 0x22, "G" }, { 0x23, "H" }, { 0x24, "J" }, { 0x25, "K" }, { 0x26, "L" }, { 0x2C, "Z" }, { 0x2D, "X" }, { 0x2E, "C" },
            { 0x2F, "V" }, { 0x30, "B" }, { 0x31, "N" }, { 0x32, "M" }, { 0x3B, "F1" }, { 0x3C, "F2" }, { 0x3D, "F3" }, { 0x3E, "F4" },
            { 0x3F, "F5" }, { 0x40, "F6" }, { 0x41, "F7" }, { 0x42, "F8" }, { 0x43, "F9" }, { 0x44, "F10" }, { 0x57, "F11" }, { 0x58, "F12" }
        };
        for (const auto& [scan, name] : kKeys) {
            if (scan == code) {
                return name;
            }
        }
        return "N";
    }

    void OpenHub()
    {
        OpenView();
    }

    bool CloseHub()
    {
        if (!g_isOpen || g_closePending) {
            return false;
        }
        CloseView();
        return true;
    }

    std::string ActorKey(std::uint32_t a_refId)
    {
        auto* actor = a_refId ? RE::TESForm::LookupByID<RE::Actor>(a_refId) : nullptr;
        return actor ? FormKey(actor) : std::string();
    }

    std::string GameDate(double a_days)
    {
        const auto* calendar = RE::Calendar::GetSingleton();
        return calendar ? FormatGameDateOfDays(*calendar, a_days) : std::string();
    }

    Result SaveOutfit(const char* a_actor, const char* a_name, std::uint32_t* a_outId)
    {
        if (a_outId) {
            *a_outId = 0;
        }
        if (!g_saveReady.load()) {
            return Result::NoSave;
        }
        std::string name = a_name ? std::string(a_name, strnlen(a_name, 80)) : std::string();
        if (name.find_first_not_of(' ') == std::string::npos) {
            return Result::InvalidArgument;
        }
        const auto target = ResolveActor(a_actor);
        if (target.error != Result::Ok) {
            return target.error;
        }
        if (target.player) {
            const auto existing = DovahHub::PlayerOutfits::PresetIdByName(name);
            const auto reply = PlayerChange({ { "action", "capture" }, { "name", name }, { "id", existing } }, PlayerApiNotify);
            if (!reply.called || !reply.ok) {
                return Result::Refused;
            }
            if (a_outId) {
                *a_outId = DovahHub::PlayerOutfits::PresetIdByName(name);
            }
            return Result::Ok;
        }
        if (NpcBusy(target.actor)) {
            return Result::Refused;
        }
        if (!g_wardrobeLoaded) {
            LoadWardrobe();
        }
        std::vector<WardrobeItem> items;
        const auto worn = target.actor->GetInventory([](RE::TESBoundObject& a_object) { return a_object.IsArmor(); });
        for (const auto& [object, entry] : worn) {
            const auto& data = entry.second;
            auto* armor = object ? object->As<RE::TESObjectARMO>() : nullptr;
            if (!data || !data->IsWorn() || data->IsQuestObject() || !armor || IsBodyArmor(armor)) {
                continue;
            }
            if (items.size() >= 32) {
                break;
            }
            const char* piece = armor->GetName();
            items.push_back({ FormKey(armor), piece ? piece : "" });
        }
        WardrobeOutfit* outfit = nullptr;
        for (auto& existing : g_wardrobe.outfits) {
            if (SameName(existing.name, name)) {
                outfit = &existing;
            }
        }
        if (!outfit) {
            g_wardrobe.outfits.push_back({ g_wardrobe.nextId++, name, {} });
            outfit = &g_wardrobe.outfits.back();
        }
        outfit->items = std::move(items);
        const int id = outfit->id;
        const auto count = outfit->items.size();
        SaveWardrobe();
        SendWardrobeState();
        logger::info("DovahHub: module API saved what {} wears as outfit {} '{}' ({} piece(s))", target.key, id, name, count);
        if (a_outId) {
            *a_outId = static_cast<std::uint32_t>(id);
        }
        return Result::Ok;
    }

    Result EquipOutfit(const char* a_actor, std::uint32_t a_id)
    {
        if (!g_saveReady.load()) {
            return Result::NoSave;
        }
        const auto target = ResolveActor(a_actor);
        if (target.error != Result::Ok) {
            return target.error;
        }
        if (target.player) {
            if (a_id == 0 || a_id == 0xFFFFFFFFu) {
                return Result::InvalidArgument;  // the player has no "own outfit" to go back to
            }
            if (!PlayerPresetExists(a_id)) {
                return Result::NotFound;
            }
            const auto reply = PlayerChange({ { "action", "equip" }, { "id", a_id } }, PlayerApiEquipNotify);
            return reply.called && !reply.ok ? Result::Refused : Result::Ok;
        }
        if (!g_wardrobeLoaded) {
            LoadWardrobe();
        }
        const auto id = OutfitValue(a_id);
        if (!id || *id < 0 || (*id > 0 && !WardrobeOutfitById(*id))) {
            return Result::NotFound;
        }
        if (NpcBusy(target.actor)) {
            return Result::Refused;
        }
        if (*id > 0) {
            g_wardrobe.assignments[target.key] = *id;
        } else {
            g_wardrobe.assignments.erase(target.key);
        }
        SaveWardrobe();
        const auto handle = target.actor->GetHandle();
        // DHUB-259: the re-dress is for this save; one that runs after a load or a new game does nothing (DHUB-199).
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([handle, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) {
                return;
            }
            const auto actor = handle.get();
            if (!actor) {
                return;
            }
            WardrobeApplyAssigned(actor.get(), true, "api");
            if (g_isOpen) {
                NotifyWhenDressed(handle);
            }
            SendWardrobeState();
        });
        logger::info("DovahHub: module API: {} wears outfit {} as usual", target.key, *id);
        return Result::Ok;
    }

    Result SetSituationOutfit(const char* a_actor, DOVAHHUB_API::Situation a_situation, std::uint32_t a_id)
    {
        if (!g_saveReady.load()) {
            return Result::NoSave;
        }
        const auto situation = static_cast<std::size_t>(a_situation);
        if (situation > 3) {
            return Result::InvalidArgument;
        }
        const auto target = ResolveActor(a_actor);
        if (target.error != Result::Ok) {
            return target.error;
        }
        const auto id = OutfitValue(a_id);
        if (!id) {
            return Result::NotFound;
        }
        if (target.player) {
            const auto wanted = static_cast<std::uint32_t>((std::max)(0, *id));
            if (wanted && !PlayerPresetExists(wanted)) {
                return Result::NotFound;
            }
            auto presets = DovahHub::PlayerOutfits::Presets();
            auto slots = presets["slots"];
            if (!slots.is_array() || slots.size() != 4) {
                slots = nlohmann::json::array({ 0, 0, 0, 0 });
            }
            slots[situation] = wanted;
            const bool enabled = DovahHub::JsonRead::Value(presets, "automatic", false) || wanted != 0;
            const auto reply = PlayerChange({ { "action", "auto" }, { "enabled", enabled }, { "slots", slots } }, PlayerApiNotify);
            return reply.called && reply.ok ? Result::Ok : Result::Refused;
        }
        if (!g_wardrobeLoaded) {
            LoadWardrobe();
        }
        if (*id > 0 && !WardrobeOutfitById(*id)) {
            return Result::NotFound;
        }
        auto slots = g_wardrobe.situations[target.key];
        slots[situation] = *id;
        if (slots == DovahHub::WardrobeRules::Slots{}) {
            g_wardrobe.situations.erase(target.key);
        } else {
            g_wardrobe.situations[target.key] = slots;
        }
        // The situation tick re-dresses them when it differs from what they wear.
        SaveWardrobe();
        SendWardrobeState();
        logger::info("DovahHub: module API: {} {} outfit set to {}", target.key, kApiSituations[situation], *id);
        return Result::Ok;
    }

    // DHUB-108: a Kill Log entry's keys, as recorded at its kills: the page names the entry by name, race and the
    // raceKey it was sent. An entry from before 0.99.0 has none until its next kill; a race name is never looked up.
    std::pair<std::string, std::string> BestiaryKeys(const std::string& a_name, const std::string& a_race, const std::string& a_raceKey)
    {
        const std::lock_guard lock{ g_bestiaryMutex };
        for (const auto& entry : g_bestiary) {
            if (entry.name == a_name && entry.race == a_race && entry.raceKey == a_raceKey) return { entry.raceKey, entry.baseKey };
        }
        return {};
    }

    // The API's key form ("Skyrim.esm|0x3C") and DovahHub's own both work.
    std::string MapPinsJson(const std::string& a_world) { return AtlasImpl::PinsJson(a_world.empty() ? a_world : CanonicalKey(a_world)); }

    std::string SelfTestWardrobeJson(int a_stage) { return WardrobeSelfTestJson(a_stage); }
    std::string SelfTestPeopleJson(int a_stage) { return PeopleSelfTestJson(a_stage); }

    // The self-test's 0.99.0 steps (SelfTestChecks.cpp): each reads state back and changes nothing. Game thread.
    std::string SelfTestFeaturesJson()
    {
        using Json = nlohmann::json;
        Json steps = Json::array();
        const auto add = [&steps](const char* a_step, bool a_ok, std::string a_detail, bool a_skip = false) {
            steps.push_back({ { "step", a_step }, { "result", a_skip ? "skip" : a_ok ? "pass" : "fail" }, { "detail", std::move(a_detail) } });
        };
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) {
            add("features", false, "no save is loaded", true);
            return Json{ { "steps", std::move(steps) } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        }

        // Loadouts (DHUB-91/92): the co-save record reads back the same; one DovahWheel slice per loadout (DHUB-93).
        std::size_t loadouts = 0;
        {
            std::string text;
            {
                const std::lock_guard lock{ LoadoutsImpl::mutex };
                text = DovahHub::Loadouts::Encode(LoadoutsImpl::state);
                loadouts = LoadoutsImpl::state.loadouts.size();
            }
            DovahHub::Loadouts::State back;
            const bool same = DovahHub::Loadouts::Decode(text, back) && DovahHub::Loadouts::Encode(back) == text;
            add("loadouts.record", same, std::format("{} loadouts, {} bytes{}", loadouts, text.size(), same ? ", read back the same" : ", but they don't read back the same"));
        }
        if (const auto* wheel = DOVAHWHEEL_API::RequestApi(); !wheel || !wheel->RegisterAction) {
            add("loadouts.wheel", false, "DovahWheel isn't installed", true);
        } else {
            const auto slices = LoadoutsImpl::wheelActions.size();
            add("loadouts.wheel", slices == loadouts, std::format("{} DovahWheel slices for {} loadouts", slices, loadouts));
        }

        // The Ledger (DHUB-104/105/107): the record reads back the same.
        {
            std::string text;
            std::size_t entries = 0, runs = 0;
            std::uint32_t session = 0;
            {
                const std::lock_guard lock{ LedgerImpl::mutex };
                text = DovahHub::Ledger::Encode(LedgerImpl::state);
                entries = LedgerImpl::state.entries.size();
                runs = LedgerImpl::state.runs.size();
                session = LedgerImpl::state.session;
            }
            DovahHub::Ledger::State back;
            const bool same = DovahHub::Ledger::Decode(text, back) && DovahHub::Ledger::Encode(back) == text;
            add("ledger.record", same, std::format("{} entries, {} runs, session {}, {} bytes{}", entries, runs, session, text.size(),
                                                   same ? ", read back the same" : ", but they don't read back the same"));
        }

        // The Map's layers (DHUB-95/96/98): the record reads back the same; GetMapPinsJson answers for where you are.
        {
            std::string text;
            std::size_t sessions = 0, points = 0, kills = 0;
            {
                const std::lock_guard lock{ AtlasImpl::mutex };
                text = DovahHub::Atlas::Encode(AtlasImpl::state);
                sessions = AtlasImpl::state.sessions.size();
                points = DovahHub::Atlas::PointCount(AtlasImpl::state);
                kills = AtlasImpl::state.kills.size();
            }
            DovahHub::Atlas::State back;
            const bool same = DovahHub::Atlas::Decode(text, back) && DovahHub::Atlas::Encode(back) == text;
            add("atlas.record", same, std::format("{} sessions, {} trail points (at most {}), {} kill cells, {} bytes{}", sessions, points, DovahHub::Atlas::kMaxPoints, kills,
                                                  text.size(), same ? ", read back the same" : ", but they don't read back the same"));
        }
        if (!player->GetWorldspace()) {
            add("atlas.pins", false, "indoors: interiors have no map", true);
        } else {
            const auto pins = Json::parse(AtlasImpl::PinsJson(std::string()), nullptr, false);
            const bool ok = pins.is_object() && DovahHub::JsonRead::Value(pins, "worldspace", std::string()).size() && pins.contains("layers") && pins["layers"].is_array();
            add("atlas.pins", ok, ok ? std::format("GetMapPinsJson answers for {}: {} layers from other mods", pins["worldspace"].get<std::string>(), pins["layers"].size())
                                     : "GetMapPinsJson's answer isn't what the API describes");
        }

        // The Kill Log's foe keys (DHUB-108): each names a race, and each baseKey a unique NPC from a plugin (for a
        // leveled unique, the real NPC, never its 0xFF stand-in).
        {
            std::vector<std::pair<std::string, std::string>> keyed;
            std::size_t total = 0;
            {
                const std::lock_guard lock{ g_bestiaryMutex };
                total = g_bestiary.size();
                for (const auto& entry : g_bestiary) {
                    if (!entry.raceKey.empty()) keyed.emplace_back(entry.raceKey, entry.baseKey);
                }
            }
            std::size_t uniques = 0;
            std::string wrong;
            for (const auto& [raceKey, baseKey] : keyed) {
                auto* race = FormFromKey(CanonicalKey(raceKey));
                if (!race || !race->Is(RE::FormType::Race)) wrong = "raceKey " + raceKey + " isn't a race";
                if (baseKey.empty()) continue;
                ++uniques;
                auto* npc = FormFromKey(CanonicalKey(baseKey));
                auto* base = npc ? npc->As<RE::TESNPC>() : nullptr;
                if (!base || (base->GetFormID() >> 24) == 0xFF || !base->IsUnique()) wrong = "baseKey " + baseKey + " isn't a unique NPC from a plugin";
            }
            if (keyed.empty()) add("bestiary.keys", false, std::format("no kills recorded since 0.99.0 among {} Kill Log entries", total), true);
            else add("bestiary.keys", wrong.empty(), wrong.empty() ? std::format("{} of {} Kill Log entries keyed, {} unique foes, every key names its form", keyed.size(), total, uniques) : wrong);
        }

        // DHUB-19: the light the last person preview was drawn in (the tabs step draws them first).
        {
            std::string rig;
            {
                const std::lock_guard lock{ g_personLightMutex };
                rig = g_personLightInUse;
            }
            if (rig.empty()) add("preview.light", false, "no person preview drawn yet this session", true);
            else add("preview.light", true, rig);
        }

        // Hub Remote (DHUB-99..103): the Now snapshot builds; the paired devices list reads.
        {
            const auto snapshot = NowImpl::Build(player);
            const bool ok = snapshot.is_object() && snapshot.contains("health") && snapshot.contains("place");
            add("now.snapshot", ok, ok ? std::format("{} bytes, {} followers", snapshot.dump(-1, ' ', false, Json::error_handler_t::replace).size(),
                                                     DovahHub::JsonRead::Value(snapshot, "followers", Json::array()).size())
                                       : "the snapshot is missing its health or place");
        }
        {
            const auto devices = Json::parse(DovahHub::Web::DevicesJson(), nullptr, false);
            std::size_t acting = 0;
            if (devices.is_array()) {
                for (const auto& d : devices) acting += DovahHub::JsonRead::Value(d, "actions", false) ? 1 : 0;
            }
            add("remote.devices", devices.is_array(), devices.is_array() ? std::format("{} paired devices, {} may act", devices.size(), acting) : "the device list doesn't read");
        }

        // The API: what siblings check before using the 0.99.0 calls.
        {
            const auto* api = DOVAHHUB_API::RequestApi();
            const bool loadoutsOk = DOVAHHUB_API::HasLoadouts(api), atlasOk = DOVAHHUB_API::HasAtlas(api), remoteOk = DOVAHHUB_API::HasRemote(api);
            add("api", loadoutsOk && atlasOk && remoteOk,
                std::format("HasLoadouts {}, HasAtlas {}, HasRemote {}", loadoutsOk ? "yes" : "no", atlasOk ? "yes" : "no", remoteOk ? "yes" : "no"));
        }
        return Json{ { "steps", std::move(steps) } }.dump(-1, ' ', false, Json::error_handler_t::replace);
    }

    // DHUB-106: a sibling's Ledger entry.
    Result LedgerEntry(const std::string& a_module, const char* a_json) { return LedgerImpl::Accept(a_module, a_json); }

    bool RemoteEnqueue(std::uint64_t a_generation, std::string a_title, std::string a_device,
        std::function<void()> a_run, std::function<void(const std::string&)> a_drop)
    {
        return RemoteImpl::Enqueue(a_generation, std::move(a_title), std::move(a_device), std::move(a_run), std::move(a_drop));
    }
    Result SaveLoadout(const char* a_actor, const char* a_name, std::uint32_t* a_outId) { return LoadoutsImpl::ApiSave(a_actor, a_name, a_outId); }
    Result EquipLoadout(const char* a_actor, std::uint32_t a_id) { return LoadoutsImpl::ApiEquip(a_actor, a_id); }
    std::string LoadoutsJson(const char* a_actor) { return LoadoutsImpl::ApiJson(a_actor); }

    const char* GetOutfitsJson(const char* a_actor)
    {
        static std::string out;
        nlohmann::json json;
        const auto finish = [&]() -> const char* {
            out = json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            return out.c_str();
        };
        if (!g_saveReady.load()) {
            json = { { "error", "no save loaded" } };
            return finish();
        }
        const bool libraryOnly = !a_actor || !*a_actor;
        const auto target = libraryOnly ? Target{} : ResolveActor(a_actor);
        if (!libraryOnly && target.error != Result::Ok) {
            json = { { "error", target.error == Result::NotFound ? "no such actor" : "not a unique actor" } };
            return finish();
        }
        if (target.player) {
            const auto presets = DovahHub::PlayerOutfits::Presets();
            const auto slots = DovahHub::JsonRead::Value(presets, "slots", nlohmann::json::array({ 0, 0, 0, 0 }));
            json = { { "outfits", presets["outfits"] }, { "automatic", DovahHub::JsonRead::Value(presets, "automatic", false) }, { "usual", slots[0] } };
            for (std::size_t i = 0; i < 4; ++i) {
                json["situations"][kApiSituations[i]] = slots[i];
            }
            return finish();
        }
        if (!g_wardrobeLoaded) {
            LoadWardrobe();
        }
        json["outfits"] = nlohmann::json::array();
        for (const auto& outfit : g_wardrobe.outfits) {
            json["outfits"].push_back({ { "id", outfit.id }, { "name", outfit.name } });
        }
        if (!libraryOnly) {
            const auto usual = g_wardrobe.assignments.find(target.key);
            json["usual"] = usual != g_wardrobe.assignments.end() ? usual->second : 0;
            const auto slots = g_wardrobe.situations.find(target.key);
            for (std::size_t i = 0; i < 4; ++i) {
                json["situations"][kApiSituations[i]] = slots != g_wardrobe.situations.end() ? slots->second[i] : 0;
            }
        }
        return finish();
    }

    // ---- reads for other mods (DovahHub_API.h, from 0.97.0). Game thread; keys in the API's form. ----
    namespace
    {
        nlohmann::json Page(std::vector<nlohmann::json>& a_items, std::uint32_t a_limit, std::uint32_t a_offset)
        {
            const std::size_t limit = a_limit == 0 ? 100 : (std::min)(a_limit, 500u);
            nlohmann::json items = nlohmann::json::array();
            for (std::size_t i = a_offset; i < a_items.size() && items.size() < limit; ++i) {
                items.push_back(std::move(a_items[i]));
            }
            return { { "total", a_items.size() }, { "items", std::move(items) } };
        }

        std::string Text(const nlohmann::json& a_json)
        {
            return a_json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        }

        // People, as the People tab lists them, kept for a few seconds: a module asking about several
        // people in a row doesn't scan for each.
        const std::vector<PersonRow>& PeopleNow()
        {
            static std::vector<PersonRow> rows;
            static std::chrono::steady_clock::time_point at{};
            static std::uint64_t generation = 0;
            const auto now = std::chrono::steady_clock::now();
            if (rows.empty() || now - at > std::chrono::seconds(5) || generation != g_characterGeneration.load()) {
                std::size_t close = 0;
                const auto started = now;
                rows = CollectPeople(close);
                at = std::chrono::steady_clock::now();
                generation = g_characterGeneration.load();
                logger::info("DovahHub: module API: people read ({} people, {} ms)", rows.size(),
                    std::chrono::duration_cast<std::chrono::milliseconds>(at - started).count());
            }
            return rows;
        }

        nlohmann::json PersonItem(const PersonRow& a_row)
        {
            return { { "key", ApiKey(a_row.id) }, { "name", a_row.name }, { "race", a_row.race }, { "female", a_row.female },
                { "rank", a_row.relationship }, { "gameRank", a_row.gameRank }, { "following", a_row.following }, { "dead", a_row.dead },
                { "met", a_row.seen ? "seen" : "talked" }, { "place", a_row.location }, { "hold", a_row.hold } };
        }

        // A PNG's or JPEG's size from its header; {0, 0} when it's neither.
        std::pair<std::uint32_t, std::uint32_t> ImageSize(const std::filesystem::path& a_file)
        {
            std::ifstream in(a_file, std::ios::binary);
            std::vector<unsigned char> head(64 * 1024);
            in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
            head.resize(static_cast<std::size_t>(in.gcount()));
            const auto be = [&](std::size_t a_at, int a_bytes) {
                std::uint32_t value = 0;
                for (int i = 0; i < a_bytes; ++i) value = (value << 8) | head[a_at + i];
                return value;
            };
            if (head.size() >= 24 && head[0] == 0x89 && head[1] == 'P' && head[2] == 'N' && head[3] == 'G') {
                return { be(16, 4), be(20, 4) };
            }
            for (std::size_t i = 2; head.size() >= 4 && head[0] == 0xFF && head[1] == 0xD8 && i + 9 < head.size();) {
                if (head[i] != 0xFF) break;
                const auto marker = head[i + 1];
                const auto length = be(i + 2, 2);
                if (length < 2) break;  // DHUB-282: a broken segment: no size rather than a wrong one
                if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
                    return { be(i + 7, 2), be(i + 5, 2) };
                }
                i += 2 + length;
            }
            return { 0, 0 };
        }
    }

    std::string BestiaryJson(std::uint32_t a_limit, std::uint32_t a_offset)
    {
        std::vector<BestiaryEntry> entries;
        {
            const std::lock_guard lock{ g_bestiaryMutex };
            entries = g_bestiary;
        }
        std::stable_sort(entries.begin(), entries.end(), [](const BestiaryEntry& a, const BestiaryEntry& b) { return a.kills > b.kills; });
        std::vector<nlohmann::json> items;
        for (const auto& e : entries) {
            items.push_back({ { "name", e.name }, { "race", e.race }, { "category", e.category }, { "kills", e.kills }, { "maxLevel", e.maxLevel },
                { "first", { { "days", e.firstDays }, { "date", e.firstDate }, { "place", e.firstLocation } } },
                { "last", { { "days", e.lastDays }, { "date", e.lastDate }, { "place", e.lastLocation } } } });
            if (!e.raceKey.empty()) items.back()["raceKey"] = e.raceKey;  // DHUB-108, from 0.99.0
            if (!e.baseKey.empty()) items.back()["baseKey"] = e.baseKey;
        }
        return Text(Page(items, a_limit, a_offset));
    }

    std::string PeopleJson(std::uint32_t a_limit, std::uint32_t a_offset)
    {
        if (!g_saveReady.load()) return Text({ { "total", 0 }, { "items", nlohmann::json::array() } });
        std::vector<nlohmann::json> items;
        for (const auto& row : PeopleNow()) {
            if (!row.excluded) items.push_back(PersonItem(row));
        }
        return Text(Page(items, a_limit, a_offset));
    }

    std::string PersonJson(const char* a_key, std::uint32_t a_lines)
    {
        if (!g_saveReady.load() || !a_key || !*a_key) return "{}";
        const auto target = ResolveActor(a_key);
        if (target.error != Result::Ok || target.player) return "{}";
        const auto& rows = PeopleNow();
        const auto row = std::ranges::find_if(rows, [&](const PersonRow& r) { return r.id == target.key && !r.excluded; });
        if (row == rows.end()) return "{}";
        auto out = PersonItem(*row);
        nlohmann::json told = nlohmann::json::array();
        const auto talk = DovahHub::Talk::Snapshot(target.key);
        if (const auto person = talk.find("person"); person != talk.end() && person->is_object() && person->contains("lines")) {
            std::vector<nlohmann::json> lines((*person)["lines"].begin(), (*person)["lines"].end());
            std::ranges::stable_sort(lines, [](const nlohmann::json& a, const nlohmann::json& b) { return DovahHub::JsonRead::Value(a, "days", 0.0) > DovahHub::JsonRead::Value(b, "days", 0.0); });
            for (auto& line : lines) {
                if (told.size() >= (std::min)(a_lines, 50u)) break;
                auto text = DovahHub::JsonRead::Value(line, "text", std::string());
                if (text.size() > 240) {
                    std::size_t cut = 240;
                    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;  // a whole character
                    text.resize(cut);
                }
                told.push_back({ { "text", text }, { "place", DovahHub::JsonRead::Value(line, "place", std::string()) }, { "date", DovahHub::JsonRead::Value(line, "date", std::string()) },
                    { "days", DovahHub::JsonRead::Value(line, "days", 0.0) }, { "kind", DovahHub::JsonRead::Value(line, "kind", std::string()) } });
            }
        }
        out["told"] = std::move(told);
        return Text(out);
    }

    std::string HomesJson()
    {
        if (!g_saveReady.load()) return Text({ { "total", 0 }, { "items", nlohmann::json::array() } });
        auto homes = DovahHub::Homes::OwnedDetails();
        for (auto& home : homes) {
            home["key"] = ApiKey(DovahHub::JsonRead::Value(home, "key", std::string()));
            home["holdKey"] = DovahHub::JsonRead::Value(home, "holdKey", std::string()).empty() ? std::string() : ApiKey(DovahHub::JsonRead::Value(home, "holdKey", std::string()));
            nlohmann::json cells = nlohmann::json::array();
            for (const auto& cell : home["cells"]) cells.push_back(ApiKey(cell.get<std::string>()));
            home["cells"] = std::move(cells);
        }
        return Text({ { "total", homes.size() }, { "items", std::move(homes) } });
    }

    // The picture DovahHub has: the one chosen for them, otherwise their automatic portrait; the player's
    // character card picture for "player".
    std::string PortraitJson(const char* a_key)
    {
        if (!g_saveReady.load() || !a_key || !*a_key) return "{}";
        const auto target = ResolveActor(a_key);
        if (target.error != Result::Ok) return "{}";
        const auto folder = GetPortraitDirectory();
        std::filesystem::path file;
        std::string kind;
        if (target.player) {
            file = folder / CardPictureName();
            kind = "card";
        } else if (const auto chosen = g_portraitMap.find(target.key); chosen != g_portraitMap.end()) {
            file = folder / chosen->second;
            kind = "chosen";
        } else if (const auto face = FaceGenKeyFor(target.actor)) {
            file = folder / AutoPortraitName(*face);
            kind = "automatic";
        }
        std::error_code error;
        if (file.empty() || !std::filesystem::is_regular_file(file, error)) return "{}";
        const auto [width, height] = ImageSize(file);
        if (!width || !height) return "{}";
        return Text({ { "path", file.string() }, { "width", width }, { "height", height }, { "kind", kind } });
    }

    // The save, and an entry's JSON with its key and title. Any thread (g_saveReady is atomic).
    Result ReadLibraryEntry(const std::string& a_module, const char* a_json, ModuleLibraryEntry& a_entry)
    {
        if (!g_saveReady.load()) return Result::NoSave;
        const auto json = nlohmann::json::parse(std::string_view(a_json ? a_json : "", a_json ? strnlen(a_json, 8192) : 0), nullptr, false);
        const auto text = [&](const char* a_field, std::size_t a_max) {
            return json.is_object() && json.contains(a_field) && json[a_field].is_string() && json[a_field].get_ref<const std::string&>().size() <= a_max
                ? json[a_field].get<std::string>() : std::string();
        };
        a_entry = ModuleLibraryEntry{ a_module, text("key", 120), text("title", 120), text("kind", 16), text("subject", 200) };
        if (a_entry.key.empty() || a_entry.title.empty()) return Result::InvalidArgument;
        if (json.contains("days") && json["days"].is_number() && std::isfinite(json["days"].get<double>())) a_entry.days = json["days"].get<double>();  // DHUB-282
        return Result::Ok;
    }

    // DHUB-273: what AddLibraryEntry would answer, without keeping anything, for a call off the game thread (the add
    // itself stays on the game thread). Any thread: g_saveReady, and the library read under g_moduleLibraryMutex.
    Result CheckLibraryEntry(const std::string& a_module, const char* a_json)
    {
        ModuleLibraryEntry entry;
        if (const auto read = ReadLibraryEntry(a_module, a_json, entry); read != Result::Ok) return read;
        const std::lock_guard lock{ g_moduleLibraryMutex };
        const bool known = std::ranges::any_of(g_moduleLibrary, [&](const ModuleLibraryEntry& e) { return e.module == a_module && e.key == entry.key; });
        return known || g_moduleLibrary.size() < kMaxModuleLibraryEntries ? Result::Ok : Result::Refused;
    }

    // DHUB-273: the same for RemoveLibraryEntry. Any thread.
    Result CheckLibraryRemove(const std::string& a_module, const char* a_key)
    {
        if (!g_saveReady.load()) return Result::NoSave;
        const std::string key(a_key ? a_key : "", a_key ? strnlen(a_key, 121) : 0);
        const std::lock_guard lock{ g_moduleLibraryMutex };
        const bool known = std::ranges::any_of(g_moduleLibrary, [&](const ModuleLibraryEntry& e) { return e.module == a_module && e.key == key; });
        return known ? Result::Ok : Result::NotFound;
    }

    Result AddLibraryEntry(const std::string& a_module, const char* a_json)
    {
        ModuleLibraryEntry entry;
        if (const auto read = ReadLibraryEntry(a_module, a_json, entry); read != Result::Ok) return read;
        const std::lock_guard lock{ g_moduleLibraryMutex };
        const auto existing = std::ranges::find_if(g_moduleLibrary, [&](const ModuleLibraryEntry& e) { return e.module == a_module && e.key == entry.key; });
        const bool updated = existing != g_moduleLibrary.end();
        if (updated) {
            *existing = std::move(entry);
        } else if (g_moduleLibrary.size() >= kMaxModuleLibraryEntries) {
            return Result::Refused;
        } else {
            g_moduleLibrary.push_back(std::move(entry));
        }
        logger::info("DovahHub: module {} library entry {} kept ({} in all)", a_module, updated ? "updated" : "added", g_moduleLibrary.size());
        return Result::Ok;
    }

    Result RemoveLibraryEntry(const std::string& a_module, const char* a_key)
    {
        if (!g_saveReady.load()) return Result::NoSave;
        const std::string key(a_key ? a_key : "", a_key ? strnlen(a_key, 121) : 0);
        const std::lock_guard lock{ g_moduleLibraryMutex };
        const auto removed = std::erase_if(g_moduleLibrary, [&](const ModuleLibraryEntry& e) { return e.module == a_module && e.key == key; });
        return removed ? Result::Ok : Result::NotFound;
    }
}

