    // --- Map. The game's own map markers: every reference with ExtraMapMarker, with its name,
    // MARKER_TYPE, position and discovery flags (kVisible = on the map, kCanTravelTo =
    // discovered). Also the player's position, heading and custom marker. Quest targets aren't
    // read (see RefreshMap). Every worldspace is covered: each marker belongs to its root
    // worldspace (walled cities share Tamriel's), and each root gets a terrain picture drawn by
    // WorldMap on a background thread. ---
    struct MapMarkerRow
    {
        std::string name;
        std::uint32_t type;
        float x;
        float y;
        bool known;
        bool canTravel;
        std::string hold;
        std::string world;  // root worldspace's FormKey
        std::string noteId;
        std::string note;
    };

    struct MapPoint
    {
        std::string name;
        float x;
        float y;
    };

    std::string FormatWorldCoordinate(float value)
    {
        char buffer[32]{};
        std::snprintf(buffer, sizeof(buffer), "%.0f", std::isfinite(value) ? value : 0.0f);
        return buffer;
    }

    // A child worldspace using its parent's landscape, LOD or map data (the walled cities) shares
    // the parent's coordinates, so it goes on the parent's map. Markarth's city only borrows the
    // map data, which is also what puts it on the game's world map. The depth cap guards loops.
    RE::TESWorldSpace* RootWorld(RE::TESWorldSpace* world)
    {
        for (int depth = 0; world && world->parentWorld && depth < 8; ++depth) {
            if (!world->parentUseFlags.any(RE::TESWorldSpace::ParentUseFlag::kUseLandData,
                                           RE::TESWorldSpace::ParentUseFlag::kUseLODData,
                                           RE::TESWorldSpace::ParentUseFlag::kUseMapData)) {
                break;
            }
            world = world->parentWorld;
        }
        return world;
    }

    std::string WorldName(RE::TESWorldSpace* world)
    {
        if (const char* name = world->GetFullName(); name && name[0] != '\0') {
            return name;
        }
        if (const char* editorId = world->GetFormEditorID(); editorId && editorId[0] != '\0') {
            return editorId;
        }
        return "Unknown world";
    }

    // Walking every form for map markers is slow (well over 100 ms). Map markers are persistent,
    // so walk once per load and keep their FormIDs (looked up each refresh, never held as pointers).
    std::mutex g_mapMarkerMutex;
    std::optional<std::vector<RE::FormID>> g_mapMarkerIds;

    void ClearMapMarkerCache()
    {
        const std::lock_guard lock{ g_mapMarkerMutex };
        g_mapMarkerIds.reset();
    }

    std::vector<RE::FormID> ScanMapMarkers()
    {
        std::vector<RE::FormID> found;
        const auto& [map, lock] = RE::TESForm::GetAllForms();
        const RE::BSReadLockGuard guard{ lock };
        if (map) {
            for (const auto& entry : *map) {
                auto* form = entry.second;
                if (!form || form->GetFormType() != RE::FormType::Reference) {
                    continue;
                }
                if (auto* ref = form->As<RE::TESObjectREFR>(); ref && ref->extraList.GetByType<RE::ExtraMapMarker>()) {
                    found.push_back(ref->GetFormID());
                }
            }
        }
        return found;
    }

    // Finished terrain pictures by root worldspace FormKey. Written by the WorldMap thread, read by RefreshMap.
    std::mutex g_worldMapMutex;
    std::unordered_map<std::string, WorldMap::Image> g_worldMapImages;

    void RefreshMap(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: map refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: map send failed because the Meridian view is invalid");
            return;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();

        std::vector<MapMarkerRow> markers;
        std::optional<std::pair<RE::NiPoint3, float>> playerPosition;
        std::string playerWorld;
        std::optional<RE::NiPoint3> customMarker;
        std::string customWorld;
        std::vector<MapPoint> questTargets;

        // Root worldspaces in the order first seen, with their FormKeys.
        std::vector<RE::TESWorldSpace*> worlds;
        std::unordered_map<RE::TESWorldSpace*, std::string> worldKeys;
        const auto keyOf = [&](RE::TESWorldSpace* world) -> const std::string& {
            auto [it, added] = worldKeys.try_emplace(world);
            if (added) {
                it->second = FormKey(world);
                worlds.push_back(world);
            }
            return it->second;
        };

        // Collect under the form-map read lock, read the markers after
        // releasing it (location lookups may take the lock again).
        std::vector<RE::FormID> markerIds;
        {
            const std::lock_guard cacheLock{ g_mapMarkerMutex };
            if (!g_mapMarkerIds) {
                g_mapMarkerIds = ScanMapMarkers();
                logger::info("DovahHub: map marker scan found {} markers (cached until the next load)", g_mapMarkerIds->size());
            }
            markerIds = *g_mapMarkerIds;
        }
        std::vector<RE::TESObjectREFR*> markerRefs;
        markerRefs.reserve(markerIds.size());
        for (const auto id : markerIds) {
            if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id)) {
                markerRefs.push_back(ref);
            }
        }

        for (auto* ref : markerRefs) {
            const auto* extra = ref->extraList.GetByType<RE::ExtraMapMarker>();
            const auto* data = extra ? extra->mapData : nullptr;
            auto* world = RootWorld(ref->GetWorldspace());
            if (!data || !world) {
                continue;
            }
            const char* name = data->locationName.GetFullName();
            if (!name || name[0] == '\0') {
                continue;
            }
            const auto position = ref->GetPosition();
            MapMarkerRow row{};
            row.name = name;
            row.type = static_cast<std::uint32_t>(data->type.get());
            row.x = position.x;
            row.y = position.y;
            row.known = data->flags.any(RE::MapMarkerData::Flag::kVisible);
            row.canTravel = data->flags.any(RE::MapMarkerData::Flag::kCanTravelTo);
            row.hold = HoldOf(ref->GetCurrentLocation());
            row.world = keyOf(world);
            row.noteId = "location:" + FormKey(ref);
            if (const auto it = g_noteMap.find(row.noteId); it != g_noteMap.end()) {
                row.note = it->second;
            }
            markers.push_back(std::move(row));
        }

        if (player) {
            // Any exterior worldspace now, including inside the walled
            // cities; interiors have no worldspace and send no position.
            if (auto* world = RootWorld(player->GetWorldspace())) {
                playerPosition = std::make_pair(player->GetPosition(), player->GetAngleZ());
                playerWorld = keyOf(world);
            }

            if (auto marker = player->GetInfoRuntimeData().playerMapMarker.get()) {
                if (auto* world = RootWorld(marker->GetWorldspace())) {
                    customMarker = marker->GetPosition();
                    customWorld = keyOf(world);
                }
            }

            // Quest targets are deliberately not read. Resolving them with TESQuestTarget::GetTrackingRef
            // outside the game's own quest-target code left the player's extra-data lock held for read,
            // and the game froze on its next write.
        }

        std::string script = "window.dovahhubSetMap({\"markers\":[";
        std::size_t knownCount = 0;
        for (std::size_t i = 0; i < markers.size(); ++i) {
            const auto& row = markers[i];
            if (i) {
                script.push_back(',');
            }
            if (row.known) {
                ++knownCount;
            }
            script += "{\"name\":";
            script += EscapeJavaScriptString(row.name);
            script += ",\"type\":";
            script += std::to_string(row.type);
            script += ",\"x\":";
            script += FormatWorldCoordinate(row.x);
            script += ",\"y\":";
            script += FormatWorldCoordinate(row.y);
            script += ",\"known\":";
            script += row.known ? "true" : "false";
            script += ",\"canTravel\":";
            script += row.canTravel ? "true" : "false";
            script += ",\"hold\":";
            script += EscapeJavaScriptString(row.hold);
            script += ",\"world\":";
            script += EscapeJavaScriptString(row.world);
            script += ",\"noteId\":";
            script += EscapeJavaScriptString(row.noteId);
            if (!row.note.empty()) {
                script += ",\"note\":";
                script += EscapeJavaScriptString(row.note);
            }
            script += '}';
        }
        script += "],\"player\":";
        if (playerPosition) {
            script += "{\"x\":" + FormatWorldCoordinate(playerPosition->first.x) +
                      ",\"y\":" + FormatWorldCoordinate(playerPosition->first.y) +
                      ",\"heading\":" + JsNumber(playerPosition->second) +  // DHUB-185
                      ",\"world\":" + EscapeJavaScriptString(playerWorld) + "}";
        } else {
            script += "null";
        }
        script += ",\"custom\":";
        if (customMarker) {
            script += "{\"x\":" + FormatWorldCoordinate(customMarker->x) + ",\"y\":" + FormatWorldCoordinate(customMarker->y) +
                      ",\"world\":" + EscapeJavaScriptString(customWorld) + "}";
        } else {
            script += "null";
        }
        // Timescale (game seconds per real second) for the travel planner's on-foot estimate. Read
        // through the checked global; Calendar::GetTimescale() dereferences it unchecked.
        script += ",\"timescale\":";
        if (auto* calendar = RE::Calendar::GetSingleton(); calendar && calendar->timeScale && std::isfinite(calendar->timeScale->value)) {
            script += FormatRecordValue(calendar->timeScale->value);
        } else {
            script += "null";
        }
        script += ",\"targets\":[";
        for (std::size_t i = 0; i < questTargets.size(); ++i) {
            if (i) {
                script.push_back(',');
            }
            script += "{\"quest\":" + EscapeJavaScriptString(questTargets[i].name) +
                      ",\"x\":" + FormatWorldCoordinate(questTargets[i].x) +
                      ",\"y\":" + FormatWorldCoordinate(questTargets[i].y) + "}";
        }
        // Each root worldspace, with its terrain picture once drawn (null until then). The picture's
        // edges are world coordinates, so the page places everything with one scale and offset.
        std::size_t picturesReady = 0;
        script += "],\"worlds\":[";
        {
            const std::lock_guard lock{ g_worldMapMutex };
            for (std::size_t i = 0; i < worlds.size(); ++i) {
                if (i) {
                    script.push_back(',');
                }
                const auto& key = worldKeys[worlds[i]];
                script += "{\"id\":" + EscapeJavaScriptString(key) + ",\"name\":" + EscapeJavaScriptString(WorldName(worlds[i])) + ",\"map\":";
                if (const auto it = g_worldMapImages.find(key); it != g_worldMapImages.end()) {
                    const auto& image = it->second;
                    script += "{\"file\":" + EscapeJavaScriptString("maps/" + image.file) +
                              ",\"width\":" + std::to_string(image.width) +
                              ",\"height\":" + std::to_string(image.height) +
                              ",\"left\":" + FormatWorldCoordinate(image.left) +
                              ",\"right\":" + FormatWorldCoordinate(image.right) +
                              ",\"top\":" + FormatWorldCoordinate(image.top) +
                              ",\"bottom\":" + FormatWorldCoordinate(image.bottom) + "}";
                    ++picturesReady;
                } else {
                    script += "null";
                }
                script += '}';
            }
        }
        script += "]});";

        logger::info("DovahHub: map snapshot resolved with {} markers ({} known) in {} worlds ({} pictures ready), player {}, {} quest targets",
                     markers.size(), knownCount, worlds.size(), picturesReady, playerPosition ? "placed" : "not outdoors", questTargets.size());
        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: map snapshot sent");
        } else {
            logger::error("DovahHub: map send failed because Meridian rejected the dispatch");
        }
    }

    // When a terrain picture finishes while the menu is open, resend the map so it appears without
    // reopening. Pictures finishing together share one resend.
    std::atomic<bool> g_mapResendQueued{ false };

    void QueueMapResend()
    {
        if (g_mapResendQueued.exchange(true)) {
            return;
        }
        if (!SKSE::GetTaskInterface()) {
            g_mapResendQueued = false;
            return;
        }
        DovahHub::GameThread::Defer([]() {
            g_mapResendQueued = false;
            if (g_isOpen && g_viewApi && g_viewApi->IsValid(g_view)) {
                RefreshMap(g_view);
            }
        });
    }

    // At kDataLoaded, on the game thread, copy the load order and worldspaces into plain strings,
    // then draw on a low-priority thread that only reads files.
    void StartWorldMapBuild()
    {
        auto* handler = RE::TESDataHandler::GetSingleton();
        const auto dataDirectory = GetDovahHubModuleDirectory().parent_path().parent_path();
        if (!handler || dataDirectory.empty()) {
            logger::warn("DovahHub: map terrain not started (data handler or Data folder unavailable)");
            return;
        }

        WorldMap::Request request;
        request.dataDirectory = dataDirectory;
        request.outputDirectory = GetWritableWebDirectory() / "maps";
        {
            const auto folder = request.outputDirectory.u8string();
            logger::info("DovahHub: map terrain pictures go to {}", std::string(folder.begin(), folder.end()));
        }

        // The engine's file list is in load order but also includes inactive files; keep only the loaded ones.
        std::unordered_set<const RE::TESFile*> loaded;
        for (std::uint32_t i = 0; i < handler->GetLoadedModCount(); ++i) {
            loaded.insert(handler->GetLoadedMods()[i]);
        }
        for (std::uint32_t i = 0; i < handler->GetLoadedLightModCount(); ++i) {
            loaded.insert(handler->GetLoadedLightMods()[i]);
        }
        for (auto* file : handler->files) {
            if (file && loaded.contains(file)) {
                request.loadOrder.emplace_back(file->GetFilename());
            }
        }
        if (request.loadOrder.size() != loaded.size()) {
            logger::warn("DovahHub: map terrain load order has {} of {} loaded plugins", request.loadOrder.size(), loaded.size());
        }

        // Draw each root worldspace that has map markers. If no markers are
        // found this early, draw every root worldspace instead.
        std::vector<RE::TESWorldSpace*> roots;
        const auto addRoot = [&](RE::TESWorldSpace* world) {
            if (world && std::find(roots.begin(), roots.end(), world) == roots.end()) {
                roots.push_back(world);
            }
        };
        const auto markerIds = ScanMapMarkers();
        for (const auto id : markerIds) {
            if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id)) {
                addRoot(RootWorld(ref->GetWorldspace()));
            }
        }
        if (roots.empty()) {
            for (auto* world : handler->GetFormArray<RE::TESWorldSpace>()) {
                if (world && RootWorld(world) == world) {
                    addRoot(world);
                }
            }
        }
        for (auto* world : roots) {
            auto* file = world->GetFile(0);
            if (!file) {
                continue;
            }
            request.worlds.push_back({ FormKey(world), std::string(file->GetFilename()), world->GetLocalFormID() });
        }
        logger::info("DovahHub: map terrain starting for {} worlds ({} markers) over {} plugins",
                     request.worlds.size(), markerIds.size(), request.loadOrder.size());

        // DHUB-193: one map build at a time on its own worker, below normal priority while it runs; a few may wait.
        struct MapBuilds;
        const bool queued = DovahHub::WorkQueue::Shared<1, 4, MapBuilds>().Post([request = std::move(request)]() {
            struct Priority
            {
                Priority() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }
                ~Priority() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL); }
            } priority;
            WorldMap::Build(
                request,
                [](const std::string& line) { logger::info("{}", line); },
                [](const WorldMap::Image& image) {
                    {
                        const std::lock_guard lock{ g_worldMapMutex };
                        g_worldMapImages[image.key] = image;
                    }
                    QueueMapResend();
                });
        });
        if (!queued) {
            logger::warn("DovahHub: map build not started: four builds are already waiting");
        }
    }

    struct PersonFaction
    {
        std::string name;
        std::string title;
        bool enemy;
    };

    struct PersonRelated
    {
        std::string name;
        std::string label;
        std::string baseId;
    };

    // OBody NG's read-only Papyrus getter. Needs the DLL loaded and a bound, matching native
    // function; an old or mismatched OBody must not read as "None assigned".
    bool OBodyPresetAvailable()
    {
        if (!g_saveReady.load() || !GetModuleHandleW(L"OBody.dll")) return false;
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
        if (!vm || !vm->GetScriptObjectType("OBodyNative", type) || !type ||
            type->linkedValid != RE::BSScript::ObjectTypeInfo::LinkValidState::kLinkedValid) return false;
        const auto* functions = type->GetGlobalFuncIter();
        for (std::uint32_t i = 0; functions && i < type->GetNumGlobalFuncs(); ++i) {
            const auto& function = functions[i].func;
            if (!function || function->GetName() != "GetPresetAssignedToActor") continue;
            if (!function->GetIsNative() || !function->GetIsStatic() ||
                !function->GetReturnType().IsString() || function->GetParamCount() != 1) return false;
            RE::BSFixedString name;
            RE::BSScript::TypeInfo parameter;
            function->GetParam(0, name, parameter);
            if (!parameter.IsObject() || !parameter.GetTypeInfo() ||
                std::string_view(parameter.GetTypeInfo()->GetName()) != "Actor") return false;
            return static_cast<RE::BSScript::NF_util::NativeFunctionBase*>(function.get())->HasStub();
        }
        return false;
    }

    void SendOBodyPreset(std::uint64_t token, const std::string& id, RE::FormID refId,
                        std::uint64_t generation, const char* status, const std::string& preset = {})
    {
        // Called only from the game-thread task queue. No actor pointer is
        // retained by the asynchronous VM callback or across save boundaries.
        if (token != g_obodyPresetRequest.load() || !PageShowing() || g_closePending ||
            !g_viewApi || !g_viewApi->IsValid(g_view)) return;
        const auto* actor = RE::TESForm::LookupByID<RE::Actor>(refId);
        if (std::string_view(status) == "ready" && (!actor || FormKey(actor) != id)) return;
        const std::string script = std::format(
            "window.dovahhubOBodyPreset && window.dovahhubOBodyPreset({{\"id\":{},\"refId\":{},\"generation\":{},\"status\":{},\"preset\":{}}});",
            EscapeJavaScriptString(id), refId, generation, EscapeJavaScriptString(status), EscapeJavaScriptString(preset));
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    class OBodyPresetReply final : public RE::BSScript::IStackCallbackFunctor
    {
    public:
        OBodyPresetReply(std::uint64_t a_token, std::string a_id, RE::FormID a_refId, std::uint64_t a_generation) :
            token(a_token), id(std::move(a_id)), refId(a_refId), generation(a_generation) {}
        void operator()(RE::BSScript::Variable value) override
        {
            const bool valid = value.IsString();
            const std::string preset = valid ? std::string(value.GetString()) : std::string();
            DovahHub::GameThread::Defer([token = token, id = id, refId = refId, generation = generation, valid, preset]() {
                SendOBodyPreset(token, id, refId, generation, valid ? "ready" : "failed", preset);
            });
        }
        void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}
    private:
        std::uint64_t token;
        std::string id;
        RE::FormID refId;
        std::uint64_t generation;
    };

    void OnWebGetOBodyPreset(const char* payload)
    {
        const auto id = ExtractJsonStringField(payload, "id");
        const auto ref = ExtractJsonNumberField(payload, "refId").value_or(0.0);
        const auto generation = ExtractJsonNumberField(payload, "generation").value_or(0.0);
        if (id.empty() || id.size() > 512 || !std::isfinite(ref) || ref < 1 || ref > 4294967295.0 || ref != std::floor(ref) ||
            !std::isfinite(generation) || generation < 1 || generation > 9007199254740991.0 || generation != std::floor(generation)) return;
        const auto token = ++g_obodyPresetRequest;
        DovahHub::GameThread::Defer([token, id, refId = static_cast<RE::FormID>(ref), generation = static_cast<std::uint64_t>(generation)]() {
            if (token != g_obodyPresetRequest.load() || !PageShowing() || g_closePending) return;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(refId);
            if (!player || !player->Is3DLoaded()) return;
            if (!actor || FormKey(actor) != id) {
                SendOBodyPreset(token, id, refId, generation, "failed");
                return;
            }
            if (!OBodyPresetAvailable()) {
                SendOBodyPreset(token, id, refId, generation, "unavailable");
                return;
            }
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            std::unique_ptr<RE::BSScript::IFunctionArguments> args{ RE::MakeFunctionArguments(std::move(actor)) };
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> reply{ new OBodyPresetReply(token, id, refId, generation) };
            logger::info("DovahHub: OBody preset read for {:08X}", refId);
            if (!vm->DispatchStaticCall("OBodyNative", "GetPresetAssignedToActor", args.get(), reply)) {
                logger::warn("DovahHub: OBody preset read could not be started");
                SendOBodyPreset(token, id, refId, generation, "failed");
            }
        });
    }

    struct PersonRow
    {
        std::string id;
        std::uint32_t refId;
        std::string baseId;
        std::string name;
        std::string className;
        std::string race;
        bool female;
        std::uint16_t level;
        bool essential;
        bool isProtected;
        std::string voiceType;
        bool dead;
        bool loaded;
        bool following;
        bool hostile;
        bool vendor;
        bool recruitable;
        bool summon = false;  // the base NPC is flagged Summonable
        bool creature = false;  // race has no FaceGen head; preview its base skin model
        std::uint32_t encounters = 0;  // OStim scenes with the player
        bool seen = false;  // listed for having been seen nearby, never talked to
        std::string relationship;
        std::string relationshipAuto;  // the game's rank, when a custom one is set
        int gameRank = 0;  // the game's relationship rank to the player, -4 (archnemesis) to 4 (lover)
        bool excluded = false;  // left off People / Relationships
        std::string location;
        std::string locationParent;
        std::string locationCategory;
        std::string hold;
        // DHUB-121: where the Location picture is centred (DovahHub's own map of placeWorld), and the interior they're
        // in, named under it. placeFrom "unknown": no picture.
        std::string placeWorld;
        float placeX = 0.0f;
        float placeY = 0.0f;
        std::string placeInside;
        std::string placeFrom = "unknown";
        std::vector<PersonFaction> factions;
        std::vector<PersonRelated> related;
        std::string portrait;
        bool portraitAuto = false;
        std::string note;
        // DHUB-125: trainer, merchant, fence, innkeeper, can marry, and the active quests that target them; unmet: listed
        // only because a quest targets them.
        PersonRoles roles;
        bool unmet = false;
    };

    // Walking every form for People is just as slow, so do it once per load and keep the unique
    // actor references' FormIDs (looked up each refresh, never held as pointers). Unique actors
    // scripts create later are added the first time they're loaded near the player.
    std::mutex g_peopleActorMutex;
    std::optional<std::unordered_set<RE::FormID>> g_peopleActorIds;

    void ClearPeopleActorCache()
    {
        const std::lock_guard lock{ g_peopleActorMutex };
        g_peopleActorIds.reset();
    }

