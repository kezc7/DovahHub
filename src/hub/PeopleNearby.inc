    // --- OStim Standalone encounters. One per OStim scene with the player, for each other unique
    // actor in it, counted at scene start. Keyed by plugin|localFormId (the People row id) and
    // kept in the co-save. ---
    constexpr std::size_t kMaxEncounterPeople = 4096;
    std::mutex g_encounterMutex;
    std::unordered_map<std::string, std::uint32_t> g_encounters;
    // A copy of the Count OStim encounters setting the listener reads.
    std::atomic_bool g_ostimEncounters{ true };
    // Set once at kPostPostLoad, when OStim answered.
    std::atomic_bool g_ostimFound{ false };

    // 0 when counting is off or OStim wasn't found, so nothing is shown.
    std::uint32_t EncounterCount(const std::string& id)
    {
        if (!g_ostimFound.load() || !g_ostimEncounters.load()) {
            return 0;
        }
        const std::lock_guard lock{ g_encounterMutex };
        const auto it = g_encounters.find(id);
        return it == g_encounters.end() ? 0 : it->second;
    }

    // --- People seen nearby. A few times a second, every loaded unique NPC close to the player,
    // in front of them and in their line of sight is noted by People row id, so People can list
    // the people you've passed as well as the ones you've talked to. Kept in the co-save. ---
    constexpr std::size_t kMaxSeenPeople = 20000;
    constexpr float kSeenDistance = 1200.0f;  // about 17 m
    constexpr float kSeenCosine = 0.3f;  // within about 70 degrees of where the player faces
    std::mutex g_seenMutex;
    std::unordered_set<std::string> g_seenPeople;
    std::uint32_t g_seenNew = 0;  // noted since the page last got the list

    bool SeenPerson(const std::string& id)
    {
        const std::lock_guard lock{ g_seenMutex };
        return g_seenPeople.contains(id);
    }

    // DHUB-121: a door of this interior that leads outside: its other side's position and worldspace.
    bool PersonPlaceDoor(RE::TESObjectCELL* a_cell, RE::NiPoint3& a_at, RE::TESWorldSpace*& a_world)
    {
        bool found = false;
        if (!a_cell) {
            return false;
        }
        a_cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
            auto* teleport = a_ref ? a_ref->extraList.GetByType<RE::ExtraTeleport>() : nullptr;
            auto* data = teleport ? teleport->teleportData : nullptr;
            auto linked = data ? data->linkedDoor.get() : RE::NiPointer<RE::TESObjectREFR>{};
            auto* other = linked ? linked->GetParentCell() : nullptr;
            auto* world = linked ? RootWorld(linked->GetWorldspace()) : nullptr;
            if (other && other->IsExteriorCell() && world) {
                a_at = linked->GetPosition();
                a_world = world;
                found = true;
                return RE::BSContainer::ForEachResult::kStop;
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
        return found;
    }

    // DHUB-121: where someone's Location picture is centred (PersonPlace::Choose): outdoors where they are; inside the
    // door out of that interior (named under the picture); else their location's map marker; else nowhere.
    void FillPersonPlace(RE::Actor* a_actor, PersonRow& a_row)
    {
        using namespace DovahHub::PersonPlace;
        auto* cell = a_actor->GetParentCell();
        auto* world = RootWorld(a_actor->GetWorldspace());
        Facts facts;
        facts.exterior = cell && cell->IsExteriorCell() && world;
        RE::NiPoint3 at = facts.exterior ? a_actor->GetPosition() : RE::NiPoint3{};
        RE::TESWorldSpace* placeWorld = facts.exterior ? world : nullptr;
        if (!facts.exterior && cell && cell->IsInteriorCell()) {
            facts.door = PersonPlaceDoor(cell, at, placeWorld);
            if (const char* name = cell->GetFullName(); name && *name) a_row.placeInside = name;
        }
        if (!facts.exterior && !facts.door) {
            auto* location = a_actor->GetCurrentLocation();
            for (int depth = 0; location && depth < 4 && !facts.marker; ++depth, location = location->parentLoc) {
                const auto marker = location->worldLocMarker.get();
                auto* markerWorld = marker ? RootWorld(marker->GetWorldspace()) : nullptr;
                if (marker && markerWorld) {
                    at = marker->GetPosition();
                    placeWorld = markerWorld;
                    facts.marker = true;
                }
            }
        }
        const auto from = Choose(facts);
        a_row.placeFrom = std::string(Name(from));
        if (from == From::Unknown || !placeWorld) {
            a_row.placeFrom = "unknown";
            a_row.placeInside.clear();
            return;
        }
        a_row.placeWorld = FormKey(placeWorld);
        a_row.placeX = at.x;
        a_row.placeY = at.y;
    }

    // Game thread.
    void SeenPeopleTick()
    {
        static std::chrono::steady_clock::time_point last{};
        const auto now = std::chrono::steady_clock::now();
        if (now - last < std::chrono::milliseconds(1500)) {
            return;
        }
        last = now;
        auto* ui = RE::UI::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* processLists = RE::ProcessLists::GetSingleton();
        if (!g_saveReady.load() || !ui || ui->GameIsPaused() || !player || !player->Is3DLoaded() || !processLists) {
            return;
        }
        const auto eye = player->GetPosition();
        const float heading = player->GetAngleZ();
        const float forwardX = std::sin(heading), forwardY = std::cos(heading);
        std::vector<std::string> noted;
        processLists->ForAllActors([&](RE::Actor* actor) {
            auto* base = actor ? actor->GetActorBase() : nullptr;
            if (!actor || actor == player || !base || !base->IsUnique() || actor->IsDynamicForm() || !actor->Is3DLoaded()) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            const char* name = PersonName(actor);
            if (!name || !name[0]) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            const auto at = actor->GetPosition();
            const float dx = at.x - eye.x, dy = at.y - eye.y, dz = at.z - eye.z;
            const float flat = std::sqrt(dx * dx + dy * dy);
            if (flat > kSeenDistance || std::abs(dz) > kSeenDistance / 2 || flat < 1.0f ||
                (dx * forwardX + dy * forwardY) / flat < kSeenCosine) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            auto id = FormKey(actor);
            if (SeenPerson(id)) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            bool unused = false;
            if (player->HasLineOfSight(actor, unused)) {
                noted.push_back(std::move(id));
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
        if (noted.empty()) {
            return;
        }
        const std::lock_guard lock{ g_seenMutex };
        for (auto& id : noted) {
            if (g_seenPeople.size() >= kMaxSeenPeople) {
                break;
            }
            if (g_seenPeople.insert(std::move(id)).second) {
                ++g_seenNew;
            }
        }
    }

    // Game thread (queued by the listener below).
    void CountOStimEncounter(const std::vector<RE::FormID>& actorIds)
    {
        if (!g_ostimEncounters.load()) {
            return;
        }
        for (const auto id : actorIds) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            auto* base = actor ? actor->GetActorBase() : nullptr;
            if (!actor || !base || !base->IsUnique()) {
                logger::info("DovahHub: OStim encounter not counted for {:08X} (not a unique actor)", id);
                continue;
            }
            const std::string key = FormKey(actor);
            std::uint32_t total = 0;
            {
                const std::lock_guard lock{ g_encounterMutex };
                auto it = g_encounters.find(key);
                if (it == g_encounters.end()) {
                    if (g_encounters.size() >= kMaxEncounterPeople) {
                        logger::warn("DovahHub: OStim encounter not counted for {} (limit of {} people reached)", key, kMaxEncounterPeople);
                        continue;
                    }
                    it = g_encounters.emplace(key, 0).first;
                }
                total = ++it->second;
            }
            const char* name = PersonName(actor);
            logger::info("DovahHub: OStim encounter counted for {} ({}), now {}", name ? name : "", key, total);
        }
    }

    // OStim calls this on whatever thread started the scene, while it holds
    // its own thread lock: only copy the FormIDs and count on the game thread.
    class OStimStartListener : public OStim::ThreadEventListener
    {
    public:
        void listen(OStim::Thread* thread) override
        {
            if (!thread || !g_ostimEncounters.load() || !thread->isPlayerThread()) {
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::vector<RE::FormID> actorIds;
            const auto count = thread->getActorCount();
            for (std::uint32_t i = 0; i < count; ++i) {
                auto* threadActor = thread->getActor(i);
                auto* actor = threadActor ? static_cast<RE::Actor*>(threadActor->getGameActor()) : nullptr;
                if (actor && actor != player) {
                    actorIds.push_back(actor->GetFormID());
                }
            }
            if (actorIds.empty()) {
                return;
            }
            DovahHub::GameThread::Defer([actorIds]() { CountOStimEncounter(actorIds); });
        }
    };

    // At kPostPostLoad, once every plugin has loaded. OStim fills the map in
    // during Dispatch; without OStim it stays null.
    void ConnectOStim()
    {
        const auto* messaging = SKSE::GetMessagingInterface();
        OStim::InterfaceExchangeMessage message{};
        if (messaging) {
            messaging->Dispatch(OStim::InterfaceExchangeMessage::MESSAGE_TYPE, &message, sizeof(message), "OStim");
        }
        if (!message.interfaceMap) {
            logger::info("DovahHub: OStim not found; encounters are not counted");
            return;
        }
        auto* threads = static_cast<OStim::ThreadInterface*>(message.interfaceMap->queryInterface(OStim::ThreadInterface::NAME));
        if (!threads) {
            logger::warn("DovahHub: OStim found but its Threads interface is missing; encounters are not counted");
            return;
        }
        static OStimStartListener listener;
        threads->registerThreadStartListener(&listener);
        g_ostimFound.store(true);
        const auto version = threads->getVersion();
        logger::info("DovahHub: OStim found (version {}.{}.{}), scene-start listener registered",
                     (version >> 24) & 0xFF, (version >> 16) & 0xFF, (version >> 4) & 0xFFF);
    }

    // Is this actor a summon? The base's Summonable flag, the flag on the record it was built from
    // (templated or leveled summons get a new temporary base each time), or the live "summoned
    // creature" state. Plain reads.
    bool IsSummonActor(const RE::Actor* actor, const RE::TESNPC* base)
    {
        if (!actor || !base) return false;  // DHUB-282: Together's helper asks for every actor, base or not
        if (base->IsSummonable()) {
            return true;
        }
        if (const auto* root = base->GetRootFaceNPC(); root && root->IsSummonable()) {
            return true;
        }
        if (const auto* templ = base->baseTemplateForm ? base->baseTemplateForm->As<RE::TESNPC>() : nullptr; templ && templ->IsSummonable()) {
            return true;
        }
        return actor->IsSummoned();
    }

    // Everyone People lists, sorted by name: the page's list and the module API's. Game thread.
    std::vector<PersonRow> CollectPeople(std::size_t& a_closeCount)
    {
        std::vector<PersonRow> rows;
        std::size_t closeCount = 0;
        // Someone let in only by rank can have several unique references; keep the best placed one,
        // and none if another copy was talked to.
        std::unordered_map<RE::FormID, PersonRow> closeOnlyByBase;
        std::unordered_set<RE::FormID> talkedBases;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* playerBase = player ? player->GetActorBase() : nullptr;

        if (!player || !playerBase) {
            logger::warn("DovahHub: people unavailable because the player reference is unavailable");
        } else {
            // Collect under the form-map read lock and evaluate after releasing it, since the condition
            // and location calls may take it again. The full walk runs once per load (g_peopleActorIds);
            // refreshes look the kept IDs up again and add unique actors loaded nearby since.
            std::vector<RE::FormID> candidateIds;
            {
                const std::lock_guard cacheLock{ g_peopleActorMutex };
                if (!g_peopleActorIds) {
                    const auto started = std::chrono::steady_clock::now();
                    std::unordered_set<RE::FormID> found;
                    const auto& [map, lock] = RE::TESForm::GetAllForms();
                    const RE::BSReadLockGuard guard{ lock };
                    if (map) {
                        for (const auto& entry : *map) {
                            auto* form = entry.second;
                            if (form && form->GetFormType() == RE::FormType::ActorCharacter) {
                                auto* actor = form->As<RE::Actor>();
                                auto* base = actor ? actor->GetActorBase() : nullptr;
                                if (actor && actor != player && base && base->IsUnique()) {
                                    found.insert(actor->GetFormID());
                                }
                            }
                        }
                    }
                    logger::info("DovahHub: people scan found {} unique actor references in {} ms (kept until the next load)",
                        found.size(), std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
                    g_peopleActorIds = std::move(found);
                }
                if (auto* processLists = RE::ProcessLists::GetSingleton()) {
                    processLists->ForAllActors([&](RE::Actor* actor) {
                        auto* base = actor ? actor->GetActorBase() : nullptr;
                        if (actor && actor != player && base && base->IsUnique()) {
                            g_peopleActorIds->insert(actor->GetFormID());
                        }
                        return RE::BSContainer::ForEachResult::kContinue;
                    });
                }
                candidateIds.assign(g_peopleActorIds->begin(), g_peopleActorIds->end());
            }
            // DHUB-125: everyone the journal's active quests point at is listed too, met or not.
            const auto questTargets = QuestTargets();
            for (const auto& [id, quests] : questTargets) {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                auto* base = actor ? actor->GetActorBase() : nullptr;
                if (base && base->IsUnique() && std::ranges::find(candidateIds, id) == candidateIds.end()) candidateIds.push_back(id);
            }
            std::vector<RE::Actor*> actors;
            actors.reserve(candidateIds.size());
            std::size_t retiredLiving = 0;
            for (const auto id : candidateIds) {
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && actor != player) {
                    if (IsRetiredLivingPerson(actor)) {
                        ++retiredLiving;
                        if (HasTalkedToPlayer(actor, player) || EncounterCount(FormKey(actor)) > 0) {
                            const char* retiredName = PersonName(actor);
                            logger::info("DovahHub: people: {} ({:08X}) left out: disabled living reference",
                                         retiredName ? retiredName : "<unnamed>", actor->GetFormID());
                        }
                        continue;
                    }
                    actors.push_back(actor);
                }
            }
            logger::info("DovahHub: people candidates {} unique actor references ({} disabled living references left out)", actors.size(), retiredLiving);

            // A reference the game makes on the fly (a summon, made again each cast) is listed once per
            // person, preferring the living nearby copy. Nothing built from the player's own record.
            {
                std::unordered_map<RE::FormID, RE::Actor*> bestCopy;
                const auto score = [](RE::Actor* a) { return (a->IsDead() ? 0 : 2) + (a->Is3DLoaded() ? 1 : 0); };
                for (auto* actor : actors) {
                    auto* base = actor->GetActorBase();
                    if (!actor->IsDynamicForm() || !base) {
                        continue;
                    }
                    auto& best = bestCopy[base->GetFormID()];
                    if (!best || score(actor) > score(best)) {
                        best = actor;
                    }
                }
                const std::size_t before = actors.size();
                std::size_t copies = 0, playerLike = 0;
                std::erase_if(actors, [&](RE::Actor* actor) {
                    auto* base = actor->GetActorBase();
                    if (base && (base == playerBase || base->GetRootFaceNPC() == playerBase ||
                                 (base->faceNPC && base->faceNPC == playerBase))) {
                        ++playerLike;
                        return true;
                    }
                    if (actor->IsDynamicForm() && base && bestCopy[base->GetFormID()] != actor) {
                        ++copies;
                        return true;
                    }
                    return false;
                });
                if (copies > 0 || playerLike > 0) {
                    logger::info("DovahHub: people: {} extra copies of made-on-the-fly people and {} built from the player left out ({} -> {})",
                                 copies, playerLike, before, actors.size());
                }
            }

            const auto spouses = PeopleSpouses();
            RE::TESFaction* potentialFollowerFaction = nullptr;
            if (auto* defaultObjects = RE::BGSDefaultObjectManager::GetSingleton()) {
                potentialFollowerFaction =
                    defaultObjects->GetObject<RE::TESFaction>(RE::DEFAULT_OBJECT::kPotentialFollowerFaction);
            }

            for (auto* actor : actors) {
                auto* base = actor->GetActorBase();
                if (!base || !base->IsUnique()) {
                    continue;
                }
                const char* name = PersonName(actor);
                if (!name || name[0] == '\0') {
                    continue;
                }
                // The game's relationship rank with the player, shown on People and Relationships (it no
                // longer decides who is listed; see below).
                auto* relationship = RE::BGSRelationship::GetRelationship(base, playerBase);
                if (!relationship) {
                    relationship = RE::BGSRelationship::GetRelationship(playerBase, base);
                }
                // Summoned characters are never let in by rank alone, nor are references created on the fly:
                // every summon cast makes one and the dead copies piled up as Deceased. Spouses, followers and
                // friends are plugin references; anyone talked to still gets in.
                const bool summon = IsSummonActor(actor, base);
                const bool talked = HasTalkedToPlayer(actor, player);
                // Anyone with an OStim encounter is let in too, for Relationships, whatever their rank.
                std::string personId = FormKey(actor);
                const std::uint32_t encounters = EncounterCount(personId);
                // Rank alone doesn't let anyone in: mods give many NPCs Lover or Friend ranks by default, and
                // a plugin's rank looks the same as one earned in play. It stays as a label; being listed
                // needs evidence: you've talked, they follow you, or an OStim encounter.
                const bool following = !summon && !actor->IsDynamicForm() && InPlayerParty(actor);  // DHUB-162
                // Seen nearby counts too (see SeenPeopleTick), shown as such until you talk to them.
                const bool seen = !summon && !actor->IsDynamicForm() && SeenPerson(personId);
                const auto quested = questTargets.find(actor->GetFormID());
                const bool inQuest = quested != questTargets.end();
                if (!talked && !following && encounters == 0 && !seen && !inQuest) {
                    continue;
                }

                PersonRow row{};
                row.name = name;
                row.id = std::move(personId);
                row.encounters = encounters;
                row.seen = seen && !talked && !following;
                row.unmet = inQuest && !talked && !following && !seen && encounters == 0;
                if (inQuest) row.roles.quests = quested->second;
                row.refId = actor->GetFormID();
                row.baseId = HexFormId(base->GetFormID());
                row.female = base->IsFemale();
                if (base->npcClass) {
                    if (const char* className = base->npcClass->GetName(); className && className[0] != '\0') {
                        row.className = className;
                    }
                }
                if (auto* race = actor->GetRace()) {
                    if (const char* raceName = race->GetName(); raceName && raceName[0] != '\0') {
                        row.race = raceName;
                    }
                    row.creature = !race->data.flags.any(RE::RACE_DATA::Flag::kFaceGenHead);
                }
                row.level = actor->GetLevel();
                row.essential = actor->IsEssential();
                row.isProtected = actor->IsProtected();
                if (base->voiceType) {
                    if (const char* voice = base->voiceType->GetFormEditorID(); voice && voice[0] != '\0') {
                        row.voiceType = voice;
                    }
                }
                row.dead = actor->IsDead();
                row.loaded = actor->Is3DLoaded();
                row.following = InPlayerParty(actor);  // DHUB-130
                row.hostile = actor->IsAngryWithPlayer() || (row.loaded && !row.dead && actor->IsHostileToActor(player));
                row.recruitable = potentialFollowerFaction && actor->IsInFaction(potentialFollowerFaction);
                row.summon = summon;

                row.relationship = relationship ? RelationshipName(relationship->level.get()) : "";
                row.gameRank = relationship ? 4 - static_cast<int>(relationship->level.get()) : 0;
                // DHUB-127: a spouse is a Lover; nothing else but the game's own rank (or the player's choice, below) is.
                if (spouses.contains(actor->GetFormID())) {
                    row.relationship = DovahHub::PeopleRoles::ShownRank(row.relationship, true, "");
                    row.gameRank = 4;
                }

                if (auto* location = actor->GetCurrentLocation()) {
                    if (const char* locationName = location->GetName(); locationName && locationName[0] != '\0') {
                        row.location = locationName;
                    }
                    if (location->parentLoc) {
                        if (const char* parentName = location->parentLoc->GetName(); parentName && parentName[0] != '\0') {
                            row.locationParent = parentName;
                        }
                    }
                    row.locationCategory = LocationCategory(location);
                    row.hold = HoldOf(location);
                }
                FillPersonPlace(actor, row);

                // Base factions first, then ExtraFactionChanges, which can re-rank or remove (rank < 0) a base
                // faction, so the last rank seen wins.
                std::vector<std::pair<RE::TESFaction*, std::int32_t>> factions;
                std::unordered_map<RE::TESFaction*, std::size_t> factionIndex;
                actor->VisitFactions([&](RE::TESFaction* faction, std::int8_t rank) {
                    if (!faction) {
                        return false;
                    }
                    if (const auto it = factionIndex.find(faction); it != factionIndex.end()) {
                        factions[it->second].second = rank;
                    } else {
                        factionIndex[faction] = factions.size();
                        factions.emplace_back(faction, rank);
                    }
                    return false;
                });
                FillRoles(actor, base, factions, row.roles);
                for (const auto& [faction, rank] : factions) {
                    if (rank < 0) {
                        continue;
                    }
                    if (faction->IsVendor()) {
                        row.vendor = true;
                    }
                    const char* factionName = faction->GetName();
                    if (!factionName || factionName[0] == '\0') {
                        continue;
                    }
                    row.factions.push_back({ factionName, FactionRankTitle(faction, rank, row.female), faction->IsPlayerEnemy() });
                }

                if (base->relationships) {
                    for (auto* related : *base->relationships) {
                        if (!related) {
                            continue;
                        }
                        RE::TESNPC* other = related->npc1 == base ? related->npc2 : related->npc1;
                        if (!other || other == playerBase) {
                            continue;
                        }
                        const char* otherName = other->GetName();
                        if (!otherName || otherName[0] == '\0') {
                            continue;
                        }
                        // Which side is the association's "parent" is not
                        // documented in the headers -- verify in-game.
                        std::string label;
                        if (related->assocType) {
                            const auto role = other == related->npc1 ? RE::BGSAssociationType::Members::kParent : RE::BGSAssociationType::Members::kChild;
                            const auto sex = other->IsFemale() ? RE::BGSAssociationType::Sexes::kFemale : RE::BGSAssociationType::Sexes::kMale;
                            const auto& text = related->assocType->associationLabels[role][sex];
                            if (!text.empty()) {
                                label = text.c_str();
                            }
                        }
                        if (label.empty()) {
                            label = RelationshipName(related->level.get());
                        }
                        row.related.push_back({ otherName, label, HexFormId(other->GetFormID()) });
                    }
                }

                if (const auto it = g_portraitMap.find(row.id); it != g_portraitMap.end()) {
                    row.portrait = "portraits/" + it->second;
                } else if (auto saved = AutoPortraitFor(actor); !saved.empty()) {
                    row.portrait = std::move(saved);
                    row.portraitAuto = true;
                }
                if (const auto it = g_noteMap.find(row.id); it != g_noteMap.end()) {
                    row.note = it->second;
                }
                if (const auto it = g_personPrefs.find(row.id); it != g_personPrefs.end()) {
                    if (!it->second.rank.empty()) {
                        row.relationshipAuto = row.relationship.empty() ? "Acquaintance" : row.relationship;
                        row.relationship = it->second.rank;
                    }
                    row.excluded = it->second.excluded;
                }

                if (talked) {
                    talkedBases.insert(base->GetFormID());
                    rows.push_back(std::move(row));
                } else {
                    // Prefer the copy with encounters, then one loaded near the player, then a living one.
                    const auto score = [](const PersonRow& r) { return (r.encounters > 0 ? 4 : 0) + (r.loaded ? 2 : 0) + (r.dead ? 0 : 1); };
                    auto [it, added] = closeOnlyByBase.try_emplace(base->GetFormID(), row);
                    if (!added && score(row) > score(it->second)) {
                        it->second = std::move(row);
                    }
                }
            }
        }
        for (auto& [baseId, row] : closeOnlyByBase) {
            if (!talkedBases.contains(baseId)) {
                rows.push_back(std::move(row));
            }
        }
        closeCount = static_cast<std::size_t>(std::ranges::count_if(rows, [](const PersonRow& r) {
            return r.relationship == "Lover" || r.relationship == "Ally" || r.relationship == "Confidant" || r.relationship == "Friend";
        }));

        std::sort(rows.begin(), rows.end(), [](const PersonRow& a, const PersonRow& b) {
            return std::lexicographical_compare(a.name.begin(), a.name.end(), b.name.begin(), b.name.end(),
                [](unsigned char lhs, unsigned char rhs) { return std::tolower(lhs) < std::tolower(rhs); });
        });

        a_closeCount = closeCount;
        // DHUB-125: who Find Item searches.
        g_knownPeople.clear();
        for (const auto& row : rows) {
            if (row.excluded) continue;
            std::string where = row.location.empty() ? row.hold : (row.hold.empty() || row.hold == row.location ? row.location : row.location + ", " + row.hold);
            g_knownPeople.push_back({ row.refId, row.id, row.name, std::move(where), row.roles.merchant, row.dead });
        }
        return rows;
    }

    void RefreshPeople(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: people refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: people send failed because the Meridian view is invalid");
            return;
        }

        std::size_t closeCount = 0;
        std::vector<PersonRow> rows = CollectPeople(closeCount);

        const bool obodyAvailable = OBodyPresetAvailable();
        logger::info("DovahHub: OBody preset getter {}", obodyAvailable ? "available" : "unavailable");
        ListPortraitKnown();
        std::string script = std::string("window.dovahhubSetPeople({\"obodyAvailable\":") +
            (obodyAvailable ? "true" : "false") + ",\"portraitKnownStarted\":" + (g_portraitKnownStarted ? "true" : "false") +
            (g_autoPortraitsOn.load() ? "" : ",\"autoPortraits\":false") + (g_peopleInventories.load() ? ",\"inventories\":true" : "") +
            ",\"track\":" + TrackStateJson().dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ",\"people\":[";
        const auto field = [&script](const char* key, const std::string& value) {
            script += ",\"";
            script += key;
            script += "\":";
            script += EscapeJavaScriptString(value);
        };
        const auto flag = [&script](const char* key, bool value) {
            script += ",\"";
            script += key;
            script += "\":";
            script += value ? "true" : "false";
        };
        bool firstPerson = true;
        for (const auto& row : rows) {
            if (!firstPerson) {
                script.push_back(',');
            }
            firstPerson = false;
            script += "{\"id\":";
            script += EscapeJavaScriptString(row.id);
            script += ",\"refId\":";
            script += std::to_string(row.refId);
            field("baseId", row.baseId);
            field("name", row.name);
            field("className", row.className);
            field("race", row.race);
            flag("female", row.female);
            script += ",\"level\":";
            script += std::to_string(row.level);
            flag("essential", row.essential);
            flag("protected", row.isProtected);
            field("voiceType", row.voiceType);
            flag("dead", row.dead);
            flag("loaded", row.loaded);
            flag("following", row.following);
            flag("hostile", row.hostile);
            flag("vendor", row.vendor);
            flag("recruitable", row.recruitable);
            flag("summon", row.summon);
            flag("creature", row.creature);
            flag("seen", row.seen);
            // null hides the count: counting is off or OStim wasn't found.
            script += ",\"encounters\":";
            script += g_ostimFound.load() && g_ostimEncounters.load() ? std::to_string(row.encounters) : "null";
            field("relationship", row.relationship);
            field("location", row.location);
            field("locationParent", row.locationParent);
            field("locationCategory", row.locationCategory);
            field("hold", row.hold);
            // DHUB-125: {"trainer":{"skill","max"}|null,"merchant":{"start","end"}|null,"fence","innkeeper","marry","quests":[...]}.
            {
                const auto& r = row.roles;
                script += ",\"roles\":{\"trainer\":";
                script += r.trainer ? "{\"skill\":" + EscapeJavaScriptString(r.trainSkill) + ",\"max\":" + std::to_string(r.trainMax) + "}" : "null";
                script += ",\"merchant\":";
                script += r.merchant ? "{\"start\":" + std::to_string(r.vendorStart) + ",\"end\":" + std::to_string(r.vendorEnd) + "}" : "null";
                script += r.fence ? ",\"fence\":true" : "";
                script += r.innkeeper ? ",\"innkeeper\":true" : "";
                script += r.marry ? ",\"marry\":true" : "";
                script += ",\"quests\":[";
                for (std::size_t i = 0; i < r.quests.size(); ++i) {
                    if (i) script.push_back(',');
                    script += EscapeJavaScriptString(r.quests[i]);
                }
                script += "]}";
                script += row.unmet ? ",\"unmet\":true" : "";
            }
            // DHUB-121: {"world","x","y","inside","from"}, or null when nowhere is known.
            script += ",\"place\":";
            if (row.placeFrom == "unknown" || row.placeWorld.empty()) {
                script += "null";
            } else {
                script += "{\"world\":" + EscapeJavaScriptString(row.placeWorld) + ",\"x\":" + FormatWorldCoordinate(row.placeX) +
                          ",\"y\":" + FormatWorldCoordinate(row.placeY) + ",\"inside\":" + EscapeJavaScriptString(row.placeInside) +
                          ",\"from\":" + EscapeJavaScriptString(row.placeFrom) + "}";
            }
            script += ",\"factions\":[";
            for (std::size_t i = 0; i < row.factions.size(); ++i) {
                if (i) {
                    script.push_back(',');
                }
                script += "{\"name\":";
                script += EscapeJavaScriptString(row.factions[i].name);
                script += ",\"title\":";
                script += EscapeJavaScriptString(row.factions[i].title);
                script += ",\"enemy\":";
                script += row.factions[i].enemy ? "true" : "false";
                script += '}';
            }
            script += "],\"related\":[";
            for (std::size_t i = 0; i < row.related.size(); ++i) {
                if (i) {
                    script.push_back(',');
                }
                script += "{\"name\":";
                script += EscapeJavaScriptString(row.related[i].name);
                script += ",\"label\":";
                script += EscapeJavaScriptString(row.related[i].label);
                script += ",\"baseId\":";
                script += EscapeJavaScriptString(row.related[i].baseId);
                script += '}';
            }
            script += ']';
            script += ",\"portrait\":";
            script += row.portrait.empty() ? "null" : EscapeJavaScriptString(row.portrait);
            script += row.portraitAuto ? ",\"portraitAuto\":true" : "";
            script += PortraitNew(row.refId) ? ",\"portraitNew\":true" : "";
            field("note", row.note);
            if (!row.relationshipAuto.empty()) {
                field("relationshipAuto", row.relationshipAuto);
            }
            script += row.excluded ? ",\"excluded\":true" : "";
            script += '}';
        }
        script += "],\"customRanks\":[";
        for (std::size_t i = 0; i < g_customRanks.size(); ++i) {
            if (i) {
                script.push_back(',');
            }
            script += EscapeJavaScriptString(g_customRanks[i]);
        }
        script += "],\"rankOrder\":[";
        for (std::size_t i = 0; i < g_rankOrder.size(); ++i) {
            if (i) {
                script.push_back(',');
            }
            script += EscapeJavaScriptString(g_rankOrder[i]);
        }
        script += "]});";

        const auto encounterCount = std::ranges::count_if(rows, [](const PersonRow& r) { return r.encounters > 0; });
        logger::info("DovahHub: people snapshot resolved with count {} ({} Friend or closer, {} with OStim encounters)",
                     rows.size(), closeCount, encounterCount);
        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: people snapshot sent");
        } else {
            logger::error("DovahHub: people send failed because Meridian rejected the dispatch");
        }
    }

    enum class PortraitHeadwear { Other, Hood, Helmet };

    // Both attachment paths must use the same policy: a helmet is not a
    // wig just because its addon claims Hair/Circlet/Ears instead of Head.
    PortraitHeadwear ClassifyPortraitHeadwear(RE::TESObjectARMO* a_armor, std::string_view a_model)
    {
        const auto lower = [](std::string_view text) {
            std::string result(text);
            std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return result;
        };
        const std::string name = lower(a_armor && a_armor->GetName() ? a_armor->GetName() : "");
        const std::string model = lower(a_model);
        if (name.find("hood") != std::string::npos || name.find("cowl") != std::string::npos ||
            model.find("hood") != std::string::npos || model.find("cowl") != std::string::npos) return PortraitHeadwear::Hood;
        if ((a_armor && a_armor->HasKeywordByEditorID("ArmorHelmet")) ||
            name.find("helm") != std::string::npos || model.find("helm") != std::string::npos) return PortraitHeadwear::Helmet;
        return PortraitHeadwear::Other;
    }

    // Hair a FaceGen head file can't hold. A wig, long hair, circlet or ears worn as an item or
    // built into a custom skin lives in an armor addon on biped slot 31, 41, 42 or 43 but not 30
    // (helmets and hoods stay out). For someone away the head comes from the file, so these models
    // are added: the skin's addons, then what they wear, else their default outfit.
    std::vector<std::string> HairModelsFor(RE::Actor* a_actor)
    {
        std::vector<std::string> models;
        auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
        auto* race = a_actor ? a_actor->GetRace() : nullptr;
        if (!npc || !race) {
            return models;
        }
        const bool female = npc->GetSex() == RE::SEXES::kFemale;
        using Slot = RE::BIPED_MODEL::BipedObjectSlot;
        const auto consider = [&](RE::TESObjectARMO* a_armor) {
            if (!a_armor) {
                return;
            }
            for (auto* addon : a_armor->armorAddons) {
                if (!addon || !addon->IsValidRace(race)) {
                    continue;
                }
                const auto& slots = addon->bipedModelData.bipedObjectSlots;
                if (slots.any(Slot::kHead) || slots.none(Slot::kHair, Slot::kLongHair, Slot::kCirclet, Slot::kEars)) {
                    continue;
                }
                // A piece that is also a body, hands or feet (some bodies claim a hair slot) isn't hair.
                if (slots.any(Slot::kBody, Slot::kHands, Slot::kForearms, Slot::kFeet, Slot::kCalves)) {
                    continue;
                }
                const char* model = addon->bipedModels[female ? RE::SEXES::kFemale : RE::SEXES::kMale].GetModel();
                if (!model || !*model) {
                    model = addon->bipedModels[female ? RE::SEXES::kMale : RE::SEXES::kFemale].GetModel();
                }
                if (!model || !*model) {
                    continue;
                }
                std::string path = model;
                if (ClassifyPortraitHeadwear(a_armor, path) != PortraitHeadwear::Other) {
                    continue;  // hoods use HeadgearModelsFor; helmets never enter headshots
                }
                std::string lower = path;
                std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (lower.rfind("meshes\\", 0) != 0 && lower.rfind("meshes/", 0) != 0) {
                    path = "meshes\\" + path;
                }
                // Physics collision bodies worn as "hair" have nothing to draw.
                if (lower.find("collision") != std::string::npos) {
                    continue;
                }
                if (std::find(models.begin(), models.end(), path) == models.end() && GameFileExists(path)) {
                    models.push_back(std::move(path));
                }
            }
        };
        consider(npc->skin ? npc->skin : race->skin);
        const auto before = models.size();
        for (const auto& [object, entry] : a_actor->GetInventory()) {
            if (object && entry.first > 0 && entry.second && entry.second->IsWorn()) {
                consider(object->As<RE::TESObjectARMO>());
            }
        }
        if (models.size() == before && npc->defaultOutfit) {
            for (auto* item : npc->defaultOutfit->outfitItems) {
                consider(item ? item->As<RE::TESObjectARMO>() : nullptr);
            }
        }
        return models;
    }

    // Whether a worn piece is on the actor as the game shows them. A script can keep a piece
    // equipped but undrawn; unloaded actors can't be checked and count as showing it.
    bool DrawnOnActor(RE::Actor* a_actor, const RE::TESObjectARMO* a_armor)
    {
        const auto& biped = a_actor && a_actor->Is3DLoaded() ? a_actor->GetBiped(false) : RE::BSTSmartPointer<RE::BipedAnim>{};
        if (!biped) {
            return true;
        }
        for (const auto& part : biped->objects) {
            if (part.item == a_armor && part.partClone && !part.partClone->GetAppCulled()) {
                return true;
            }
        }
        return false;
    }

    // Portrait policy: hoods yes, helmets no. Only actual head/hair-slot
    // hood/cowl addons cover the natural hairstyle; shoulder cowls do not.
    // The live Full body preview still shows the actor's real equipment.
    std::vector<std::string> HeadgearModelsFor(RE::Actor* a_actor)
    {
        std::vector<std::string> models;
        auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
        auto* race = a_actor ? a_actor->GetRace() : nullptr;
        if (!npc || !race) {
            return models;
        }
        const bool female = npc->GetSex() == RE::SEXES::kFemale;
        // Serana's hood is scripted off indoors while it stays equipped.
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* serana = data ? data->LookupForm<RE::TESNPC>(0x2B6C, "Dawnguard.esm") : nullptr;
        auto* cell = a_actor->GetParentCell();
        const bool seranaIndoors = serana && npc == serana && cell && cell->IsInteriorCell();
        using Slot = RE::BIPED_MODEL::BipedObjectSlot;
        const auto lower = [](std::string_view a_text) {
            std::string result(a_text);
            std::transform(result.begin(), result.end(), result.begin(), [](unsigned char a_character) {
                return static_cast<char>(std::tolower(a_character));
            });
            return result;
        };
        const auto consider = [&](RE::TESObjectARMO* a_armor) {
            if (!a_armor) {
                return;
            }
            for (auto* addon : a_armor->armorAddons) {
                if (!addon || !addon->IsValidRace(race)) {
                    continue;
                }
                const char* model = addon->bipedModels[female ? RE::SEXES::kFemale : RE::SEXES::kMale].GetModel();
                if (!model || !*model) {
                    model = addon->bipedModels[female ? RE::SEXES::kMale : RE::SEXES::kFemale].GetModel();
                }
                if (!model || !*model) {
                    continue;
                }
                std::string path = model;
                const std::string modelName = lower(path);
                const auto& slots = addon->bipedModelData.bipedObjectSlots;
                // Most hoods use the Head slot. Some custom outfits reserve only a hair slot to hide the
                // hairstyle; their names still say hood or cowl, which is the only safe extra case.
                const auto headwear = ClassifyPortraitHeadwear(a_armor, path);
                const bool hoodLike = headwear == PortraitHeadwear::Hood;
                // An outfit name can contain "hood" while this addon is its
                // body/cape. Slot 46 shoulder cowls do not cover the hair.
                const bool helmetLike = headwear == PortraitHeadwear::Helmet;
                if (slots.any(Slot::kBody, Slot::kHands, Slot::kForearms, Slot::kFeet, Slot::kCalves) || helmetLike ||
                    (!slots.any(Slot::kHead) && !(slots.any(Slot::kHair, Slot::kLongHair) && hoodLike))) {
                    continue;
                }
                if (seranaIndoors && modelName.find("dlc01\\clothes\\vampire\\hood") != std::string::npos) {
                    logger::info("DovahHub: {:08X}: hood {} left off indoors", a_actor->GetFormID(), path);
                    continue;
                }
                if (modelName.rfind("meshes\\", 0) != 0 && modelName.rfind("meshes/", 0) != 0) {
                    path = "meshes\\" + path;
                }
                if (std::find(models.begin(), models.end(), path) == models.end() && GameFileExists(path)) {
                    models.push_back(std::move(path));
                }
            }
        };
        bool hasWornArmor = false;
        for (const auto& [object, entry] : a_actor->GetInventory()) {
            if (object && entry.first > 0 && entry.second && entry.second->IsWorn()) {
                if (auto* armor = object->As<RE::TESObjectARMO>()) {
                    hasWornArmor = true;
                    if (!DrawnOnActor(a_actor, armor)) {
                        logger::info("DovahHub: {:08X}: {} is worn but not drawn, so not on the portrait", a_actor->GetFormID(),
                                     armor->GetName() ? armor->GetName() : "");
                        continue;
                    }
                    consider(armor);
                }
            }
        }
        if (!hasWornArmor && !a_actor->Is3DLoaded() && npc->defaultOutfit) {
            for (auto* item : npc->defaultOutfit->outfitItems) {
                consider(item ? item->As<RE::TESObjectARMO>() : nullptr);
            }
        }
        return models;
    }

