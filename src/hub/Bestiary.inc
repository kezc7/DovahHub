    // --- Bestiary. Every actor the player kills, grouped by display name and race, with counts
    // and when/where the first and latest kills happened. Kept in the co-save, so loading an older
    // save rolls it back too. ---
    struct BestiaryEntry
    {
        std::string name;
        std::string race;
        std::string category;
        std::uint32_t kills = 0;
        std::uint32_t maxLevel = 0;
        float firstDays = 0.0f;
        std::string firstDate;
        std::string firstLocation;
        float lastDays = 0.0f;
        std::string lastDate;
        std::string lastLocation;
        // DHUB-108: the stable keys other mods match on, in the API's form ("Skyrim.esm|0x13BAB"). Only from kills
        // recorded by 0.99.0 or later: an older entry has none until its next kill keys it (never guessed from a
        // name). raceKey is the victim's race at the kill (a werewolf is keyed under the werewolf race); baseKey only
        // for a unique foe. Kept in the BKEY record, so the bestiary record and older DovahHub versions are as they were.
        std::string raceKey;
        std::string baseKey;
    };

    constexpr std::size_t kMaxBestiaryEntries = 2000;
    constexpr std::size_t kMaxRecordedDeaths = 4096;
    std::mutex g_bestiaryMutex;
    // DHUB-108: a unique foe's base NPC, in the API's form; "" for anyone else. A leveled unique's base is a temporary
    // 0xFF form, so its root face NPC (the real one in a plugin) names it; with no file there either, there's no key.
    std::string BestiaryBaseKey(RE::Actor* a_victim)
    {
        auto* base = a_victim ? a_victim->GetActorBase() : nullptr;
        if (!base || !base->IsUnique()) return {};
        RE::TESNPC* npc = base;
        if ((base->GetFormID() >> 24) == 0xFF) npc = base->GetRootFaceNPC();
        if (!npc || (npc->GetFormID() >> 24) == 0xFF || !npc->GetFile(0)) return {};
        return DovahHub::ApiKey(FormKey(npc));
    }
    std::vector<BestiaryEntry> g_bestiary;
    // The death event can arrive more than once per actor (dying, then
    // dead); each death is counted once per session.
    std::unordered_set<RE::FormID> g_recordedDeaths;
    std::uint32_t g_bestiaryDropped = 0;

    // The game's own actor-type keywords on the race, in priority order.
    const char* CreatureCategory(const RE::TESRace* race)
    {
        if (!race) {
            return "Other";
        }
        if (race->HasKeywordString("ActorTypeDragon")) {
            return "Dragons";
        }
        if (race->HasKeywordString("ActorTypeDaedra")) {
            return "Daedra";
        }
        if (race->HasKeywordString("ActorTypeUndead")) {
            return "Undead";
        }
        if (race->HasKeywordString("ActorTypeDwarven")) {
            return "Automatons";
        }
        if (race->HasKeywordString("ActorTypeAnimal")) {
            return "Animals";
        }
        if (race->HasKeywordString("ActorTypeCreature")) {
            return "Creatures";
        }
        if (race->HasKeywordString("ActorTypeNPC")) {
            return "People";
        }
        return "Other";
    }

    std::string PlayerLocationName()
    {
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            if (auto* location = player->GetCurrentLocation()) {
                if (const char* name = location->GetName(); name && name[0] != '\0') {
                    return name;
                }
            }
        }
        return {};
    }

    void AddJourneyEntry(const char* kind, std::string title, std::string detail, std::string key);

    void RecordKill(RE::Actor* victim)
    {
        const char* displayName = victim->GetDisplayFullName();
        if (!displayName || displayName[0] == '\0') {
            return;
        }
        const auto* race = victim->GetRace();
        const std::string raceName = race && race->GetName() ? race->GetName() : "";

        std::string date;
        float days = 0.0f;
        if (auto* calendar = RE::Calendar::GetSingleton()) {
            date = FormatGameDate(*calendar) + ", " + FormatGameClock(calendar->GetHour());
            days = calendar->GetDaysPassed();
        }
        const std::string location = PlayerLocationName();
        const std::uint32_t level = victim->GetLevel();

        // DHUB-108: the race's key is part of an entry's identity, so two race forms with one name (NordRace and
        // NordRaceVampire are both "Nord") are entries of their own. An entry from before 0.99.0 (no key yet) takes the
        // key of its first kill from now on.
        const std::string raceKey = race && race->GetFile(0) ? DovahHub::ApiKey(FormKey(race)) : std::string();
        const std::string baseKey = BestiaryBaseKey(victim);
        bool isDragon = false;
        std::string dragonName;
        {
            const std::lock_guard lock{ g_bestiaryMutex };
            auto it = std::find_if(g_bestiary.begin(), g_bestiary.end(), [&](const BestiaryEntry& entry) {
                return entry.name == displayName && entry.race == raceName && entry.raceKey == raceKey;
            });
            if (it == g_bestiary.end() && !raceKey.empty()) {
                it = std::find_if(g_bestiary.begin(), g_bestiary.end(), [&](const BestiaryEntry& entry) {
                    return entry.name == displayName && entry.race == raceName && entry.raceKey.empty();
                });
            }
            if (it == g_bestiary.end()) {
                if (g_bestiary.size() >= kMaxBestiaryEntries) {
                    ++g_bestiaryDropped;
                    return;
                }
                BestiaryEntry entry;
                entry.name = displayName;
                entry.race = raceName;
                entry.category = CreatureCategory(race);
                entry.firstDays = days;
                entry.firstDate = date;
                entry.firstLocation = location;
                g_bestiary.push_back(std::move(entry));
                it = std::prev(g_bestiary.end());
            }
            if (it->raceKey.empty() && !raceKey.empty()) it->raceKey = raceKey;
            if (it->baseKey.empty() && !baseKey.empty()) {
                it->baseKey = baseKey;
                logger::info("DovahHub: bestiary: {} keyed {} (race {})", it->name, baseKey, it->raceKey);
            }
            if (it->category == "Dragons") {
                isDragon = true;
                dragonName = it->name;
            }
            it->maxLevel = (std::max)(it->maxLevel, level);
            it->lastDays = days;
            it->lastDate = date;
            it->lastLocation = location;
            ++it->kills;
            AtlasImpl::NoteKill(victim);  // DHUB-98: where you fight
        }
        if (isDragon) {
            // Every dragon slain goes in the journey log.
            AddJourneyEntry("dragon", dragonName, "", "");
        }
    }

    class DeathSink final : public RE::BSTEventSink<RE::TESDeathEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESDeathEvent* a_event,
            RE::BSTEventSource<RE::TESDeathEvent>*) override
        {
            if (!a_event || !a_event->actorDying || !a_event->actorKiller || !g_saveReady.load()) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const auto killerId = a_event->actorKiller->GetFormID();
            const auto victimId = a_event->actorDying->GetFormID();
            const auto generation = g_characterGeneration.load();
            DovahHub::GameThread::Defer([killerId, victimId, generation]() {
                if (!g_saveReady.load() || generation != g_characterGeneration.load()) {
                    return;
                }
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!player || killerId != player->GetFormID() || victimId == killerId) {
                    return;
                }
                auto* victim = RE::TESForm::LookupByID<RE::Actor>(victimId);
                if (!victim || victim == player) {
                    return;
                }
                {
                    const std::lock_guard lock{ g_bestiaryMutex };
                    if (g_recordedDeaths.size() >= kMaxRecordedDeaths) {
                        g_recordedDeaths.clear();
                    }
                    if (!g_recordedDeaths.insert(victimId).second) {
                        return;
                    }
                }
                RecordKill(victim);
            });
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void RefreshStats(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) return;
        const auto snapshot = DovahHub::VanillaStats::Read();
        nlohmann::json entries = nlohmann::json::array();
        for (const auto& entry : snapshot.entries) {
            entries.push_back({ { "name", entry.name }, { "label", entry.label },
                { "category", entry.category }, { "value", entry.value } });
        }
        // The Milestones table travels with the counters (single source: MilestoneTable.h).
        nlohmann::json milestones = nlohmann::json::array();
        for (const auto& m : DovahHub::Milestones::kTable) {
            nlohmann::json tiers = nlohmann::json::array();
            for (std::size_t i = 0; i < m.Count(); ++i) tiers.push_back(m.tiers[i]);
            milestones.push_back({ { "group", m.group }, { "title", m.title }, { "counter", m.counter }, { "tiers", std::move(tiers) }, { "text", m.text } });
        }
        const nlohmann::json payload{ { "available", snapshot.available },
            { "reason", snapshot.reason }, { "entries", std::move(entries) }, { "milestones", std::move(milestones) } };
        const std::string script = "window.dovahhubSetStats && window.dovahhubSetStats(" +
            payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
        const bool sent = g_viewApi->ExecuteJavaScript(view, script.c_str());
        logger::info("DovahHub: vanilla stats snapshot (sent={}, available={}, counters={}, reason={})",
            sent, snapshot.available, snapshot.entries.size(), snapshot.reason);
    }

    void OnWebGetStats(const char*)
    {
        DovahHub::GameThread::Defer([]() { RefreshStats(g_view); });
    }

    void StoryRequest(const char* raw,bool action)
    {
        const std::string payload=raw?raw:"";
        // An export carries the Markdown the page wrote.
        if(payload.size()>(action ? DovahHub::Biography::kMaxBytes+65536 : 4096)) return;
        const auto request=++g_storyUiRequest;
        const auto boundary=DovahHub::Biography::Epoch();
        DovahHub::GameThread::Defer([payload,request,boundary,action]() {
            if(request!=g_storyUiRequest.load() || boundary!=DovahHub::Biography::Epoch() || !PageShowing() || g_closePending || !ModuleOn(Module::Story)) return;
            try {
                const auto data=nlohmann::json::parse(payload);
                if(!data.is_object() || !data.contains("generation") || !data["generation"].is_number_unsigned() || data["generation"].get<std::uint64_t>()>9007199254740991ULL) return;
                for(const auto* key:{"page","chapter","category"}) if(data.contains(key) && (!data[key].is_number_unsigned() || data[key].get<std::uint64_t>()>4096)) return;
                if(data.contains("search") && (!data["search"].is_string() || data["search"].get_ref<const std::string&>().size()>320)) return;
                if(data.contains("entity") && (!data["entity"].is_string() || data["entity"].get_ref<const std::string&>().size()>768)) return;
                std::string message;
                if(action) {
                    const auto op=data.value("op",std::string{});
                    if(op=="options") message=DovahHub::Biography::Change(data);
                    else if(op=="export") message=DovahHub::Biography::Export(data);
                    else if(op=="book") {
                        // The page writes the Markdown in its language, then sends it back with "export".
                        const auto book=DovahHub::Biography::ExportBook(data);
                        if(book.contains("error")) message=book["error"].get<std::string>();
                        else {
                            const auto script="window.dovahhubStoryBook && window.dovahhubStoryBook("+book.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
                            g_viewApi->ExecuteJavaScript(g_view,script.c_str());
                        }
                    }
                    else if(op=="photos") { DovahHub::Scrapbook::SetEnabled(data.value("on",true)); message=DovahHub::Scrapbook::Enabled() ? "Pictures of big moments are on." : "Pictures of big moments are off."; }
                    else if(op=="remove-photo") message=data.contains("id") && data["id"].is_number_unsigned() && DovahHub::Scrapbook::Remove(data["id"].get<std::uint64_t>()) ? "Picture removed." : "That picture is already gone.";
                    else message="Unsupported story action.";
                }
                auto result=DovahHub::Biography::Snapshot(data);
                DovahHub::Scrapbook::Decorate(result);
                // A line someone in the quest said to the player (What they told you).
                for(const char* list:{"rows","latest","related"}) {
                    if(!result.contains(list) || !result[list].is_array()) continue;
                    for(auto& row:result[list]) {
                        const auto kind=row.value("kind",std::string{});
                        if((kind!="quest-start" && kind!="quest-complete") || !row.contains("subjectId") || !row["subjectId"].is_string()) continue;
                        if(auto quote=DovahHub::Talk::Quote(row["subjectId"].get<std::string>(),row.value("days",0.0)); !quote.is_null()) row["quote"]=std::move(quote);
                    }
                }
                if(result.contains("coverPhoto") && result["coverPhoto"].is_object())
                    result["coverPhoto"]["entry"]=DovahHub::Biography::Entry(result["coverPhoto"].value("id",std::uint64_t{0}));
                result["photos"]=DovahHub::Scrapbook::Enabled();
                // This playthrough's card picture, for the cover, when there is one.
                { std::error_code error; const auto card=CardPictureName();
                  result["cardPicture"]=std::filesystem::is_regular_file(GetPortraitDirectory()/card,error) ? "portraits/"+card : std::string(); }
                result["generation"]=data["generation"]; result["message"]=message;
                const auto script="window.dovahhubSetStory && window.dovahhubSetStory("+result.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
                g_viewApi->ExecuteJavaScript(g_view,script.c_str());
            } catch(const std::exception& e) { logger::warn("DovahHub: invalid story request: {}",e.what()); }
        });
    }

    // DHUB-72: DovahDamage 0.4.5+'s per-race records (its API v2), by the race's name as the Bestiary keeps it. Empty
    // without DovahDamage, with an older one, or off the game thread (its calls are game thread only).
    std::map<std::string, DovahHub::BestiaryRaces::Record> DovahDamageRaces()
    {
        static const DOVAHDAMAGE_API::DovahDamageApi2* api = nullptr;
        static bool told = false;
        if (!api) api = DOVAHDAMAGE_API::RequestApi2();
        if (!api || !api->GetRacesJson || !DovahGameThread::IsGameThread()) return {};
        const char* json = api->GetRacesJson(static_cast<std::uint32_t>(DovahHub::BestiaryRaces::kMaxRaces));
        auto races = DovahHub::BestiaryRaces::ByName(DovahHub::BestiaryRaces::Parse(json ? json : "[]"), [](std::uint32_t a_formId) {
            auto* race = RE::TESForm::LookupByID<RE::TESRace>(a_formId);
            return race && race->GetName() ? std::string(race->GetName()) : std::string();
        });
        if (!told) {
            told = true;
            logger::info("DovahHub: bestiary: DovahDamage {} gives per-race records ({} races now)", api->hostVersion ? api->hostVersion : "?", races.size());
        }
        return races;
    }

    void RefreshBestiary(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: bestiary send failed because the Meridian view is invalid");
            return;
        }
        const auto damage = DovahDamageRaces();

        std::vector<BestiaryEntry> entries;
        std::uint32_t dropped = 0;
        {
            const std::lock_guard lock{ g_bestiaryMutex };
            entries = g_bestiary;
            dropped = g_bestiaryDropped;
        }

        std::string script = "window.dovahhubSetBestiary({\"entries\":[";
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const auto& entry = entries[i];
            if (i) {
                script.push_back(',');
            }
            script += "{\"name\":" + EscapeJavaScriptString(entry.name);
            script += ",\"race\":" + EscapeJavaScriptString(entry.race);
            script += ",\"category\":" + EscapeJavaScriptString(entry.category);
            script += ",\"kills\":" + std::to_string(entry.kills);
            script += ",\"maxLevel\":" + std::to_string(entry.maxLevel);
            script += ",\"firstDays\":" + FormatRecordValue(entry.firstDays);
            script += ",\"firstDate\":" + EscapeJavaScriptString(entry.firstDate);
            script += ",\"firstLocation\":" + EscapeJavaScriptString(entry.firstLocation);
            script += ",\"lastDays\":" + FormatRecordValue(entry.lastDays);
            script += ",\"lastDate\":" + EscapeJavaScriptString(entry.lastDate);
            script += ",\"lastLocation\":" + EscapeJavaScriptString(entry.lastLocation);
            if (!entry.raceKey.empty()) script += ",\"raceKey\":" + EscapeJavaScriptString(entry.raceKey);  // DHUB-108
            if (const auto it = damage.find(entry.race); it != damage.end()) {
                script += ",\"damage\":" + DovahHub::BestiaryRaces::ToJson(it->second).dump();
            }
            script += '}';
        }
        script += "],\"dropped\":" + std::to_string(dropped) + "});";

        logger::info("DovahHub: bestiary resolved with {} entries", entries.size());
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: bestiary send failed because Meridian rejected the dispatch");
        }
    }

