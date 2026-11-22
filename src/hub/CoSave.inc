    // --- Co-save. Per-character history lives in SKSE's co-save beside each save, one record per
    // feature, so it always matches the loaded save. Strings are a 32-bit length then the bytes. ---
    constexpr std::uint32_t kCosaveId = 'WYFR';
    constexpr std::uint32_t kBestiaryRecord = 'BSTY';
    constexpr std::uint32_t kBestiaryKeysRecord = 'BKEY';  // DHUB-108
    constexpr std::uint32_t kBestiaryVersion = 1;
    constexpr std::uint32_t kJourneyRecord = 'JRNY';
    constexpr std::uint32_t kJourneyVersion = 1;
    constexpr std::uint32_t kEncounterRecord = 'OSEN';
    constexpr std::uint32_t kEncounterVersion = 1;
    constexpr std::uint32_t kSeenRecord = 'SEEN';
    constexpr std::uint32_t kSeenVersion = 1;
    constexpr std::uint32_t kMaxCosaveString = 1024;

    bool WriteCosaveString(SKSE::SerializationInterface* a_intfc, const std::string& value)
    {
        const auto length = static_cast<std::uint32_t>(std::min<std::size_t>(value.size(), kMaxCosaveString));
        return a_intfc->WriteRecordData(length) && (length == 0 || a_intfc->WriteRecordData(value.data(), length));
    }

    bool ReadCosaveString(SKSE::SerializationInterface* a_intfc, std::string& value)
    {
        std::uint32_t length = 0;
        if (a_intfc->ReadRecordData(length) != sizeof(length) || length > kMaxCosaveString) {
            return false;
        }
        value.resize(length);
        return length == 0 || a_intfc->ReadRecordData(value.data(), length) == length;
    }

    void SaveBestiary(SKSE::SerializationInterface* a_intfc)
    {
        const std::lock_guard lock{ g_bestiaryMutex };
        if (!a_intfc->OpenRecord(kBestiaryRecord, kBestiaryVersion)) {
            logger::error("DovahHub: bestiary co-save record could not be opened");
            return;
        }
        const auto count = static_cast<std::uint32_t>(g_bestiary.size());
        bool ok = a_intfc->WriteRecordData(count);
        for (const auto& entry : g_bestiary) {
            ok = ok && WriteCosaveString(a_intfc, entry.name) && WriteCosaveString(a_intfc, entry.race) &&
                 WriteCosaveString(a_intfc, entry.category) && a_intfc->WriteRecordData(entry.kills) &&
                 a_intfc->WriteRecordData(entry.maxLevel) && a_intfc->WriteRecordData(entry.firstDays) &&
                 WriteCosaveString(a_intfc, entry.firstDate) && WriteCosaveString(a_intfc, entry.firstLocation) &&
                 a_intfc->WriteRecordData(entry.lastDays) && WriteCosaveString(a_intfc, entry.lastDate) &&
                 WriteCosaveString(a_intfc, entry.lastLocation);
        }
        logger::info("DovahHub: bestiary saved ({} entries{})", count, ok ? "" : ", write failed");
        // DHUB-108: the foe keys, in a record of their own: [name, race, raceKey, baseKey] per keyed entry, in the
        // bestiary's order, so loading matches each to its entry by place and checks the name and race.
        nlohmann::json keys = nlohmann::json::array();
        for (std::size_t i = 0; i < g_bestiary.size(); ++i) {
            const auto& entry = g_bestiary[i];
            if (!entry.raceKey.empty() || !entry.baseKey.empty()) keys.push_back({ i, entry.name, entry.race, entry.raceKey, entry.baseKey });
        }
        const auto text = keys.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        if (!a_intfc->OpenRecord(kBestiaryKeysRecord, 2) || !a_intfc->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size()))) {
            logger::error("DovahHub: bestiary keys could not be written to the co-save");
        }
    }

    void LoadBestiaryKeys(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
    {
        // Version 2 (0.99.0). Version 1 was only in builds before the first 0.99.0 beta: dropped.
        if (a_version != 2 || a_length > 4 * 1024 * 1024) return;
        std::string text(a_length, '\0');
        if (a_intfc->ReadRecordData(text.data(), a_length) != a_length) return;
        const auto keys = nlohmann::json::parse(text, nullptr, false);
        if (!keys.is_array()) return;
        const std::lock_guard lock{ g_bestiaryMutex };  // the bestiary record is written, so read, before this one
        std::size_t kept = 0;
        for (const auto& row : keys) {
            if (!row.is_array() || row.size() != 5 || !row[0].is_number_unsigned() || !row[1].is_string() || !row[2].is_string() || !row[3].is_string() || !row[4].is_string()) continue;
            const auto at = row[0].get<std::size_t>();
            if (at >= g_bestiary.size() || g_bestiary[at].name != row[1].get<std::string>() || g_bestiary[at].race != row[2].get<std::string>()) continue;
            g_bestiary[at].raceKey = row[3].get<std::string>().substr(0, 120);
            g_bestiary[at].baseKey = row[4].get<std::string>().substr(0, 120);
            ++kept;
        }
        logger::info("DovahHub: bestiary keys loaded ({} of {} entries keyed)", kept, g_bestiary.size());
    }

    void LoadBestiary(SKSE::SerializationInterface* a_intfc, std::uint32_t version)
    {
        if (version != kBestiaryVersion) {
            logger::warn("DovahHub: bestiary record version {} not understood; starting empty", version);
            return;
        }
        std::uint32_t count = 0;
        if (a_intfc->ReadRecordData(count) != sizeof(count)) {
            return;
        }
        std::vector<BestiaryEntry> loaded;
        loaded.reserve(std::min<std::uint32_t>(count, kMaxBestiaryEntries));
        for (std::uint32_t i = 0; i < count && loaded.size() < kMaxBestiaryEntries; ++i) {
            BestiaryEntry entry;
            const bool ok = ReadCosaveString(a_intfc, entry.name) && ReadCosaveString(a_intfc, entry.race) &&
                            ReadCosaveString(a_intfc, entry.category) &&
                            a_intfc->ReadRecordData(entry.kills) == sizeof(entry.kills) &&
                            a_intfc->ReadRecordData(entry.maxLevel) == sizeof(entry.maxLevel) &&
                            a_intfc->ReadRecordData(entry.firstDays) == sizeof(entry.firstDays) &&
                            ReadCosaveString(a_intfc, entry.firstDate) && ReadCosaveString(a_intfc, entry.firstLocation) &&
                            a_intfc->ReadRecordData(entry.lastDays) == sizeof(entry.lastDays) &&
                            ReadCosaveString(a_intfc, entry.lastDate) && ReadCosaveString(a_intfc, entry.lastLocation);
            if (!ok) {
                logger::warn("DovahHub: bestiary record ended early after {} entries", loaded.size());
                break;
            }
            loaded.push_back(std::move(entry));
        }
        const std::lock_guard lock{ g_bestiaryMutex };
        g_bestiary = std::move(loaded);
        logger::info("DovahHub: bestiary loaded ({} entries)", g_bestiary.size());
    }

    void SaveJourney(SKSE::SerializationInterface* a_intfc)
    {
        const std::lock_guard lock{ g_journeyMutex };
        if (!a_intfc->OpenRecord(kJourneyRecord, kJourneyVersion)) {
            logger::error("DovahHub: journey co-save record could not be opened");
            return;
        }
        const auto count = static_cast<std::uint32_t>(g_journey.size());
        bool ok = a_intfc->WriteRecordData(count) && a_intfc->WriteRecordData(g_journeyDropped);
        for (const auto& entry : g_journey) {
            ok = ok && WriteCosaveString(a_intfc, entry.kind) && WriteCosaveString(a_intfc, entry.title) &&
                 WriteCosaveString(a_intfc, entry.detail) && WriteCosaveString(a_intfc, entry.key) &&
                 a_intfc->WriteRecordData(entry.days) && WriteCosaveString(a_intfc, entry.date) &&
                 WriteCosaveString(a_intfc, entry.location);
        }
        logger::info("DovahHub: journey saved ({} entries{})", count, ok ? "" : ", write failed");
    }

    void LoadJourney(SKSE::SerializationInterface* a_intfc, std::uint32_t version)
    {
        if (version != kJourneyVersion) {
            logger::warn("DovahHub: journey record version {} not understood; starting empty", version);
            return;
        }
        std::uint32_t count = 0;
        std::uint32_t dropped = 0;
        if (a_intfc->ReadRecordData(count) != sizeof(count) || a_intfc->ReadRecordData(dropped) != sizeof(dropped)) {
            return;
        }
        std::deque<JourneyEntry> loaded;
        for (std::uint32_t i = 0; i < count && loaded.size() < kMaxJourneyEntries; ++i) {
            JourneyEntry entry;
            const bool ok = ReadCosaveString(a_intfc, entry.kind) && ReadCosaveString(a_intfc, entry.title) &&
                            ReadCosaveString(a_intfc, entry.detail) && ReadCosaveString(a_intfc, entry.key) &&
                            a_intfc->ReadRecordData(entry.days) == sizeof(entry.days) &&
                            ReadCosaveString(a_intfc, entry.date) && ReadCosaveString(a_intfc, entry.location);
            if (!ok) {
                logger::warn("DovahHub: journey record ended early after {} entries", loaded.size());
                break;
            }
            // Entries saved before kept an English sentence; from now on only what they are about.
            entry.title = DovahHub::Journey::SubjectOf(entry.kind, entry.title, entry.key).name;
            loaded.push_back(std::move(entry));
        }
        const std::lock_guard lock{ g_journeyMutex };
        g_journey = std::move(loaded);
        g_journeyDropped = dropped;
        logger::info("DovahHub: journey loaded ({} entries)", g_journey.size());
    }

    // Quests recorded before only journal quests counted (scripted scenes such as Riften's) go, as in
    // Together. A quest no loaded file has now (a removed mod) stays. Game thread, after a load.
    RE::TESForm* FormFromKey(std::string_view a_key);
    void DropBackgroundJourneyQuests()
    {
        std::vector<std::string> keys;
        {
            const std::lock_guard lock{ g_journeyMutex };
            for (const auto& entry : g_journey) {
                if (const auto key = DovahHub::Journey::QuestKey(entry.kind, entry.key); !key.empty()) keys.emplace_back(key);
            }
        }
        std::set<std::string> background;
        for (const auto& key : keys) {
            auto* quest = FormFromKey(key);
            if (auto* asQuest = quest ? quest->As<RE::TESQuest>() : nullptr; asQuest && !DovahHub::Biography::JournalVisible(asQuest)) {
                background.insert(key);
            }
        }
        std::size_t dropped = 0;
        if (!background.empty()) {
            const std::lock_guard lock{ g_journeyMutex };
            dropped = std::erase_if(g_journey, [&](const JourneyEntry& entry) {
                const auto key = DovahHub::Journey::QuestKey(entry.kind, entry.key);
                return !key.empty() && background.contains(std::string(key));
            });
        }
        logger::info("DovahHub: journey checked {} finished quests: {} never in the journal, {} entries dropped",
            keys.size(), background.size(), dropped);
    }

    // --- Library entries modules add (DovahHub_API.h AddLibraryEntry): listed on the Library's Keepsakes
    // shelf, kept per save; their text stays with the module, which shows it on its own tab. ---
    struct ModuleLibraryEntry
    {
        std::string module, key, title, kind, subject;
        double days = -1.0;
    };
    constexpr std::uint32_t kModuleLibraryRecord = 'MLIB';
    constexpr std::uint32_t kModuleLibraryVersion = 1;
    constexpr std::size_t kMaxModuleLibraryEntries = 2000;
    std::mutex g_moduleLibraryMutex;
    std::vector<ModuleLibraryEntry> g_moduleLibrary;

    void SaveModuleLibrary(SKSE::SerializationInterface* a_intfc)
    {
        const std::lock_guard lock{ g_moduleLibraryMutex };
        if (g_moduleLibrary.empty() || !a_intfc->OpenRecord(kModuleLibraryRecord, kModuleLibraryVersion)) {
            return;
        }
        bool ok = a_intfc->WriteRecordData(static_cast<std::uint32_t>(g_moduleLibrary.size()));
        for (const auto& entry : g_moduleLibrary) {
            ok = ok && WriteCosaveString(a_intfc, entry.module) && WriteCosaveString(a_intfc, entry.key) && WriteCosaveString(a_intfc, entry.title) &&
                 WriteCosaveString(a_intfc, entry.kind) && WriteCosaveString(a_intfc, entry.subject) && a_intfc->WriteRecordData(entry.days);
        }
        logger::info("DovahHub: module library entries saved ({}{})", g_moduleLibrary.size(), ok ? "" : ", write failed");
    }

    void LoadModuleLibrary(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
    {
        std::uint32_t count = 0;
        if (a_version != kModuleLibraryVersion || a_intfc->ReadRecordData(count) != sizeof(count)) {
            return;
        }
        std::vector<ModuleLibraryEntry> loaded;
        for (std::uint32_t i = 0; i < count && loaded.size() < kMaxModuleLibraryEntries; ++i) {
            ModuleLibraryEntry entry;
            if (!(ReadCosaveString(a_intfc, entry.module) && ReadCosaveString(a_intfc, entry.key) && ReadCosaveString(a_intfc, entry.title) &&
                  ReadCosaveString(a_intfc, entry.kind) && ReadCosaveString(a_intfc, entry.subject) &&
                  a_intfc->ReadRecordData(entry.days) == sizeof(entry.days))) {
                logger::warn("DovahHub: module library record ended early after {} entries", loaded.size());
                break;
            }
            loaded.push_back(std::move(entry));
        }
        const std::lock_guard lock{ g_moduleLibraryMutex };
        g_moduleLibrary = std::move(loaded);
        logger::info("DovahHub: module library entries loaded ({})", g_moduleLibrary.size());
    }

    // OStim encounter counts, kept even while counting is off.
    void SaveEncounters(SKSE::SerializationInterface* a_intfc)
    {
        const std::lock_guard lock{ g_encounterMutex };
        if (!a_intfc->OpenRecord(kEncounterRecord, kEncounterVersion)) {
            logger::error("DovahHub: OStim encounter co-save record could not be opened");
            return;
        }
        const auto count = static_cast<std::uint32_t>(g_encounters.size());
        bool ok = a_intfc->WriteRecordData(count);
        for (const auto& [id, encounters] : g_encounters) {
            ok = ok && WriteCosaveString(a_intfc, id) && a_intfc->WriteRecordData(encounters);
        }
        logger::info("DovahHub: OStim encounters saved ({} people{})", count, ok ? "" : ", write failed");
    }

    void LoadEncounters(SKSE::SerializationInterface* a_intfc, std::uint32_t version)
    {
        if (version != kEncounterVersion) {
            logger::warn("DovahHub: OStim encounter record version {} not understood; starting empty", version);
            return;
        }
        std::uint32_t count = 0;
        if (a_intfc->ReadRecordData(count) != sizeof(count)) {
            return;
        }
        std::unordered_map<std::string, std::uint32_t> loaded;
        for (std::uint32_t i = 0; i < count && loaded.size() < kMaxEncounterPeople; ++i) {
            std::string id;
            std::uint32_t encounters = 0;
            if (!ReadCosaveString(a_intfc, id) || a_intfc->ReadRecordData(encounters) != sizeof(encounters)) {
                logger::warn("DovahHub: OStim encounter record ended early after {} people", loaded.size());
                break;
            }
            if (!id.empty() && encounters > 0) {
                loaded[id] = encounters;
            }
        }
        const std::lock_guard lock{ g_encounterMutex };
        g_encounters = std::move(loaded);
        logger::info("DovahHub: OStim encounters loaded ({} people)", g_encounters.size());
    }

    void SaveSeenPeople(SKSE::SerializationInterface* a_intfc)
    {
        const std::lock_guard lock{ g_seenMutex };
        if (!a_intfc->OpenRecord(kSeenRecord, kSeenVersion)) {
            logger::error("DovahHub: seen people co-save record could not be opened");
            return;
        }
        const auto count = static_cast<std::uint32_t>(g_seenPeople.size());
        bool ok = a_intfc->WriteRecordData(count);
        for (const auto& id : g_seenPeople) {
            ok = ok && WriteCosaveString(a_intfc, id);
        }
        logger::info("DovahHub: seen people saved ({}{})", count, ok ? "" : ", write failed");
    }

    void LoadSeenPeople(SKSE::SerializationInterface* a_intfc, std::uint32_t version)
    {
        if (version != kSeenVersion) {
            logger::warn("DovahHub: seen people record version {} not understood; starting empty", version);
            return;
        }
        std::uint32_t count = 0;
        if (a_intfc->ReadRecordData(count) != sizeof(count)) {
            return;
        }
        std::unordered_set<std::string> loaded;
        for (std::uint32_t i = 0; i < count && loaded.size() < kMaxSeenPeople; ++i) {
            std::string id;
            if (!ReadCosaveString(a_intfc, id)) {
                logger::warn("DovahHub: seen people record ended early after {}", loaded.size());
                break;
            }
            if (!id.empty()) {
                loaded.insert(std::move(id));
            }
        }
        const std::lock_guard lock{ g_seenMutex };
        g_seenPeople = std::move(loaded);
        logger::info("DovahHub: seen people loaded ({})", g_seenPeople.size());
    }

    void OnCosaveSave(SKSE::SerializationInterface* a_intfc)
    {
        const auto choices = [] {
            const std::lock_guard lock{ g_saveChoicesMutex };
            return DovahHub::CharacterChoices::RecordToWrite({ g_saveWardrobe, g_saveRanks }, g_lastGoodChoices);
        }();
        logger::info("DovahHub: character choices saved under the choices lock ({} bytes, on the game thread: {})",
                     choices ? choices->bytes.size() : 0, DovahHub::ModuleHost::OnGameThread() ? "yes" : "no");
        if (!choices) {
            logger::error("DovahHub: character choices could not be encoded and this save has no earlier choices; none written");
        } else {
            if (!choices->fresh)
                logger::error("DovahHub: character choices could not be encoded; the last good choices were written again");
            if (!a_intfc->OpenRecord(kChoicesRecord, 1))
                logger::error("DovahHub: character choices record could not be opened in the co-save");
            else if (!a_intfc->WriteRecordData(choices->bytes.data(), static_cast<std::uint32_t>(choices->bytes.size())))
                logger::error("DovahHub: character choices could not be written to the co-save");
        }
        SaveBestiary(a_intfc);
        SaveJourney(a_intfc);
        SaveModuleLibrary(a_intfc);
        SaveEncounters(a_intfc);
        SaveSeenPeople(a_intfc);
        SaveTrack(a_intfc);
        DovahHub::Family::Save(a_intfc);
        DovahHub::PlayerOutfits::Save(a_intfc);
        DovahHub::Biography::Save(a_intfc);
        DovahHub::Together::Save(a_intfc);
        DovahHub::Scrapbook::Save(a_intfc);
        DovahHub::Talk::Save(a_intfc);
        DovahHub::Homes::Save(a_intfc);
        LoadoutsImpl::Save(a_intfc);
        LedgerImpl::Save(a_intfc);
        AtlasImpl::Save(a_intfc);
    }

    void OnCosaveLoad(SKSE::SerializationInterface* a_intfc)
    {
        std::uint32_t type = 0;
        std::uint32_t version = 0;
        std::uint32_t length = 0;
        while (a_intfc->GetNextRecordInfo(type, version, length)) {
            if (type == kChoicesRecord) {
                if (version != 1 || length > kMaxChoicesBytes) continue;
                std::string text(length, '\0');
                if (a_intfc->ReadRecordData(text.data(), length) != length) continue;
                DovahHub::CharacterChoices::State choices;
                if (DovahHub::CharacterChoices::Decode(text, version, choices)) {
                    const std::lock_guard lock{ g_saveChoicesMutex };
                    g_saveWardrobe = std::move(choices.wardrobe);
                    g_saveRanks = std::move(choices.ranks);
                    g_lastGoodChoices = std::move(text);
                } else logger::warn("DovahHub: invalid character choices record ignored");
            } else if (type == kBestiaryRecord) {
                LoadBestiary(a_intfc, version);
            } else if (type == kBestiaryKeysRecord) {
                LoadBestiaryKeys(a_intfc, version, length);
            } else if (type == kJourneyRecord) {
                LoadJourney(a_intfc, version);
            } else if (type == kModuleLibraryRecord) {
                LoadModuleLibrary(a_intfc, version);
            } else if (type == kEncounterRecord) {
                LoadEncounters(a_intfc, version);
            } else if (type == kSeenRecord) {
                LoadSeenPeople(a_intfc, version);
            } else if (type == kTrackRecord) {
                LoadTrack(a_intfc, version);
            } else if (type == DovahHub::Family::kRecord) {
                DovahHub::Family::Load(a_intfc, version, length);
            } else if (type == DovahHub::PlayerOutfits::kRecord) {
                DovahHub::PlayerOutfits::Load(a_intfc, version, length);
            } else if (type == DovahHub::Biography::kRecord) {
                DovahHub::Biography::Load(a_intfc, version, length);
            } else if (type == DovahHub::Together::kRecord) {
                DovahHub::Together::Load(a_intfc, version, length);
            } else if (type == DovahHub::Scrapbook::kRecord) {
                DovahHub::Scrapbook::Load(a_intfc, version, length);
            } else if (type == DovahHub::Talk::kRecord) {
                DovahHub::Talk::Load(a_intfc, version, length);
            } else if (type == DovahHub::Homes::kRecord) {
                DovahHub::Homes::Load(a_intfc, version, length);
            } else if (type == 0x4C4F5554) {  // LOUT: loadouts
                LoadoutsImpl::Load(a_intfc, version, length);
            } else if (type == 0x4C444752) {  // LDGR: the ledger
                LedgerImpl::Load(a_intfc, version, length);
            } else if (type == 0x41544C53) {  // ATLS: the map's layers and the trail
                AtlasImpl::Load(a_intfc, version, length);
            }
        }
    }

    // Called before every load and on a new game: a save without DovahHub
    // records starts with an empty history.
    void OnCosaveRevert(SKSE::SerializationInterface*)
    {
        ++g_characterGeneration;
        {
            const std::lock_guard lock{ g_saveChoicesMutex };
            g_saveWardrobe = "{}";
            g_saveRanks.clear();
            g_lastGoodChoices.clear();
        }
        ++g_obodyPresetRequest;
        g_saveReady = false;
        ++g_storyUiRequest;
        DovahHub::Biography::Revert();
        RevertTrack();
        DovahHub::Together::Revert();
        DovahHub::Scrapbook::Revert();
        DovahHub::Talk::Revert();
        DovahHub::Homes::Revert();
        g_libraryBookReturn.Cancel();
        DovahHub::Family::Revert();
        DovahHub::PlayerOutfits::Revert();
        LoadoutsImpl::Revert();
        LedgerImpl::Revert();
        AtlasImpl::Revert();
        NowImpl::Reset();
        {
            const std::lock_guard lock{ g_bestiaryMutex };
            g_bestiary.clear();
            g_recordedDeaths.clear();
            g_bestiaryDropped = 0;
        }
        {
            const std::lock_guard lock{ g_journeyMutex };
            g_journey.clear();
            g_journeyDropped = 0;
        }
        {
            const std::lock_guard lock{ g_moduleLibraryMutex };
            g_moduleLibrary.clear();
        }
        {
            const std::lock_guard lock{ g_seenMutex };
            g_seenPeople.clear();
            g_seenNew = 0;
        }
        const std::lock_guard lock{ g_encounterMutex };
        g_encounters.clear();
        // DHUB-153: the page caches ClearCharacterFileState empties are the game thread's. SKSE may call this on another
        // thread, so they're left to kPreLoadGame, kPostLoadGame and kNewGame, which clear them on the game thread and
        // come with every revert.
    }

    void RefreshSettings(Host::View::ViewHandle view, const char* outcome);
    bool SaveSettings();

