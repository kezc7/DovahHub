    // --- Journey log. A per-character timeline from the game's own events: level-ups, places
    // discovered, quests completed, dragon souls, dragons slain (from the bestiary) and skills
    // reaching 25/50/75/100. Stored in the co-save beside the bestiary. An entry keeps what it is
    // about, and the page words it in the player's language (JourneyText.h). ---
    struct JourneyEntry
    {
        std::string kind; // level | location | quest | soul | dragon | skill
        std::string title;  // what it is about: the place, quest, dragon or skill, or the level reached
        std::string detail;
        std::string key;  // dedupe key for events that must only log once
        float days = 0.0f;
        std::string date;
        std::string location;
    };

    constexpr std::size_t kMaxJourneyEntries = 3000;
    std::mutex g_journeyMutex;
    std::deque<JourneyEntry> g_journey;
    std::uint32_t g_journeyDropped = 0;

    void AddJourneyEntry(const char* kind, std::string title, std::string detail, std::string key)
    {
        JourneyEntry entry;
        entry.kind = kind;
        entry.title = std::move(title);
        entry.detail = std::move(detail);
        entry.key = std::move(key);
        if (auto* calendar = RE::Calendar::GetSingleton()) {
            entry.days = calendar->GetDaysPassed();
            entry.date = FormatGameDate(*calendar) + ", " + FormatGameClock(calendar->GetHour());
        }
        entry.location = PlayerLocationName();

        const std::lock_guard lock{ g_journeyMutex };
        if (!entry.key.empty()) {
            for (const auto& existing : g_journey) {
                if (existing.key == entry.key) {
                    return;
                }
            }
        }
        logger::info("DovahHub: journey entry ({}) {}", entry.kind, entry.title);
        g_journey.push_back(std::move(entry));
        if (g_journey.size() > kMaxJourneyEntries) {
            g_journey.pop_front();
            ++g_journeyDropped;
        }
    }

    const char* SkillName(RE::ActorValue skill)
    {
        switch (skill) {
        case RE::ActorValue::kOneHanded: return "One-Handed";
        case RE::ActorValue::kTwoHanded: return "Two-Handed";
        case RE::ActorValue::kArchery: return "Archery";
        case RE::ActorValue::kBlock: return "Block";
        case RE::ActorValue::kSmithing: return "Smithing";
        case RE::ActorValue::kHeavyArmor: return "Heavy Armor";
        case RE::ActorValue::kLightArmor: return "Light Armor";
        case RE::ActorValue::kPickpocket: return "Pickpocket";
        case RE::ActorValue::kLockpicking: return "Lockpicking";
        case RE::ActorValue::kSneak: return "Sneak";
        case RE::ActorValue::kAlchemy: return "Alchemy";
        case RE::ActorValue::kSpeech: return "Speech";
        case RE::ActorValue::kAlteration: return "Alteration";
        case RE::ActorValue::kConjuration: return "Conjuration";
        case RE::ActorValue::kDestruction: return "Destruction";
        case RE::ActorValue::kIllusion: return "Illusion";
        case RE::ActorValue::kRestoration: return "Restoration";
        case RE::ActorValue::kEnchanting: return "Enchanting";
        default: return nullptr;
        }
    }

    class JourneySink final :
        public RE::BSTEventSink<RE::LevelIncrease::Event>,
        public RE::BSTEventSink<RE::LocationDiscovery::Event>,
        public RE::BSTEventSink<RE::DragonSoulsGained::Event>,
        public RE::BSTEventSink<RE::SkillIncrease::Event>,
        public RE::BSTEventSink<RE::TESQuestStageEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::LevelIncrease::Event* a_event, RE::BSTEventSource<RE::LevelIncrease::Event>*) override
        {
            if (a_event && a_event->newLevel > 0 && g_saveReady.load()) {
                const auto newLevel = a_event->newLevel;
                const auto generation = g_characterGeneration.load();
                DovahHub::GameThread::Defer([newLevel, generation]() {
                    if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                    const auto level = std::to_string(newLevel);
                    AddJourneyEntry("level", level, "", "level:" + level);
                });
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::LocationDiscovery::Event* a_event, RE::BSTEventSource<RE::LocationDiscovery::Event>*) override
        {
            if (a_event && a_event->mapMarkerData && g_saveReady.load()) {
                if (const char* rawName = a_event->mapMarkerData->locationName.GetFullName(); rawName && rawName[0] != '\0') {
                    std::string name(rawName);
                    const auto generation = g_characterGeneration.load();
                    DovahHub::GameThread::Defer([name = std::move(name), generation]() {
                        if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                        AddJourneyEntry("location", name, "", std::string("location:") + name);
                    });
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::DragonSoulsGained::Event* a_event, RE::BSTEventSource<RE::DragonSoulsGained::Event>*) override
        {
            if (a_event && a_event->souls > 0.0f && g_saveReady.load()) {
                const auto generation = g_characterGeneration.load();
                DovahHub::GameThread::Defer([generation]() {
                    if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                    AddJourneyEntry("soul", "", "", "");
                });
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::SkillIncrease::Event* a_event, RE::BSTEventSource<RE::SkillIncrease::Event>*) override
        {
            if (!a_event || !g_saveReady.load()) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const auto av = a_event->actorValue;
            const auto generation = g_characterGeneration.load();
            DovahHub::GameThread::Defer([av, generation]() {
                if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                const char* skill = SkillName(av);
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!skill || !player) {
                    return;
                }
                const auto value = static_cast<int>(player->AsActorValueOwner()->GetBaseActorValue(av));
                if (value == 25 || value == 50 || value == 75 || value == 100) {
                    const auto level = std::to_string(value);
                    AddJourneyEntry("skill", skill, "", std::string("skill:") + skill + ":" + level);
                }
            });
            return RE::BSEventNotifyControl::kContinue;
        }

        // A stage change can complete a quest; the completed flag is read on
        // the next task, once the stage has been applied.
        RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* a_event, RE::BSTEventSource<RE::TESQuestStageEvent>*) override
        {
            if (!a_event || !g_saveReady.load()) {
                return RE::BSEventNotifyControl::kContinue;
            }
            const auto formId = a_event->formID;
            const auto generation = g_characterGeneration.load();
            DovahHub::GameThread::Defer([formId, generation]() {
                if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(formId);
                // Only quests the journal shows, as Your Story counts them: not scripted scenes.
                if (!quest || !quest->IsCompleted() || quest->GetType() == RE::QUEST_DATA::Type::kNone ||
                    !DovahHub::Biography::JournalVisible(quest)) {
                    return;
                }
                const char* name = quest->GetFullName();
                if (!name || name[0] == '\0') {
                    return;
                }
                AddJourneyEntry("quest", ResolveQuestText(quest, name),
                    QuestCategory(quest->GetType()), "quest:" + FormKey(quest));
            });
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void RefreshJourney(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: journey send failed because the Meridian view is invalid");
            return;
        }
        std::vector<JourneyEntry> entries;
        std::uint32_t dropped = 0;
        {
            const std::lock_guard lock{ g_journeyMutex };
            entries.assign(g_journey.begin(), g_journey.end());
            dropped = g_journeyDropped;
        }
        std::string script = "window.dovahhubSetJourney({\"entries\":[";
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const auto& entry = entries[i];
            if (i) {
                script.push_back(',');
            }
            script += "{\"seq\":" + std::to_string(i);
            const auto subject = DovahHub::Journey::SubjectOf(entry.kind, entry.title, entry.key);
            script += ",\"kind\":" + EscapeJavaScriptString(entry.kind);
            script += ",\"name\":" + EscapeJavaScriptString(subject.name);
            script += ",\"value\":" + EscapeJavaScriptString(subject.value);
            script += ",\"detail\":" + EscapeJavaScriptString(entry.detail);
            script += ",\"days\":" + FormatRecordValue(entry.days);
            script += ",\"date\":" + EscapeJavaScriptString(entry.date);
            script += ",\"location\":" + EscapeJavaScriptString(entry.location);
            script += '}';
        }
        script += "],\"dropped\":" + std::to_string(dropped) + "});";
        logger::info("DovahHub: journey resolved with {} entries", entries.size());
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: journey send failed because Meridian rejected the dispatch");
        }
    }

