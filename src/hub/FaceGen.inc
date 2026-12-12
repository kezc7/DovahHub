    // --- FaceGen heads. Every NPC with a face has its head on disk:
    // meshes\actors\character\FaceGenData\FaceGeom\<plugin>\<8-hex local id>.nif, named after the
    // plugin that first defined the face NPC (templates follow faceNPC to the root). People not
    // loaded nearby show that head; once drawn it can be saved as portraits/fg_<plugin>_<id>.png
    // and used as the portrait wherever none was chosen. ---
    struct FaceGenKey
    {
        std::string plugin;
        std::uint32_t id = 0;
    };

    std::optional<FaceGenKey> FaceGenKeyFor(RE::Actor* a_actor)
    {
        auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base || a_actor->IsPlayerRef()) {
            return std::nullopt;  // the player's face is RaceMenu's, not FaceGen's
        }
        auto* root = base->GetRootFaceNPC();
        if (!root) {
            root = base;
        }
        auto* file = root->GetFile(0);
        if (!file || (root->GetFormID() >> 24) == 0xFF) {
            return std::nullopt;  // made at runtime: no FaceGen file
        }
        return FaceGenKey{ std::string(file->GetFilename()), root->GetLocalFormID() };
    }

    std::string FaceGeomPath(const FaceGenKey& a_key)
    {
        return std::format("meshes\\actors\\character\\FaceGenData\\FaceGeom\\{}\\{:08X}.nif", a_key.plugin, a_key.id);
    }

    std::string FaceTintPath(const FaceGenKey& a_key)
    {
        return std::format("textures\\actors\\character\\FaceGenData\\FaceTint\\{}\\{:08X}.dds", a_key.plugin, a_key.id);
    }

    // A plain file name (letters, digits, . _ -), as the portrait folder serves. Heads saved under
    // another prefix are ignored, so changing it makes everyone's head again on the next visit:
    // leave it alone, and let people use Remake all when the drawing improves.
    constexpr std::string_view kAutoPortraitPrefix = "pr11_";

    // A saved head, under this prefix or an earlier one (pr<n>_ or fg<n>_), as against a chosen picture.
    bool IsAutoHeadName(const std::string& a_name)
    {
        const auto underscore = a_name.find('_');
        return (a_name.starts_with("pr") || a_name.starts_with("fg")) && underscore != std::string::npos &&
               a_name.find_first_not_of("0123456789", 2) == underscore && a_name.ends_with(".png");
    }

    std::string AutoPortraitName(const FaceGenKey& a_key)
    {
        std::string name(kAutoPortraitPrefix);
        for (const char c : a_key.plugin) {
            name.push_back(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_' ? c : '_');
        }
        return name + std::format("_{:08X}.png", a_key.id);
    }

    // Under MO2 each installed version has its own portrait folder, so a fresh version would start
    // with no saved heads, notes or chosen pictures. At data load, copy what the new folder lacks
    // from sibling DovahHub folders: saved heads with the current prefix, chosen pictures, and
    // notes.txt / portraits.txt from the newest folder that has them. Nothing is overwritten.
    void CarryOverPortraits()
    {
        const auto served = GetPortraitDirectory();
        std::error_code error;
        // .../mods/<this mod>/PrismaUI/views/DovahHub, from the resolved folder (the portrait folder
        // is the game's Data view).
        const auto modFolder = GetServedWebDirectory().parent_path().parent_path().parent_path();
        const auto modsDir = modFolder.parent_path();
        const bool haveMods = !modFolder.empty() && !modsDir.empty() && std::filesystem::is_directory(modsDir, error);
        const auto lower = [](std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        };
        const std::string prefix(kAutoPortraitPrefix);
        std::vector<std::filesystem::path> sources;
        if (const auto store = GetPortraitStore(); !store.empty() && std::filesystem::is_directory(store, error)) {
            sources.push_back(store);
        }
        try {
            for (const auto& entry : (haveMods ? std::filesystem::directory_iterator(modsDir, error) : std::filesystem::directory_iterator())) {
                std::error_code entryError;
                if (!entry.is_directory(entryError) || entry.path() == modFolder) {
                    continue;
                }
                if (const auto name = lower(entry.path().filename().string()); name.rfind("dovahhub", 0) != 0 && name.rfind("wayframe", 0) != 0) {
                    continue;
                }
                // The Meridian build's folder, or another PrismaUI build's.
                for (const auto& portraits : { entry.path() / "MeridianUI" / "wayframe" / "portraits",
                                               entry.path() / "PrismaUI" / "views" / "DovahHub" / "portraits",
                                               entry.path() / "PrismaUI" / "views" / "Wayframe" / "portraits" }) {
                    if (std::filesystem::is_directory(portraits, entryError)) {
                        sources.push_back(portraits);
                    }
                }
            }
        } catch (const std::exception&) {
            logger::warn("DovahHub: listing the other DovahHub mod folders failed part-way");
        }
        std::filesystem::create_directories(served, error);
        // Newest first, so notes and the picture list come from the latest.
        const auto stamp = [](const std::filesystem::path& a_dir) {
            std::error_code e;
            std::filesystem::file_time_type newest{};
            for (const char* name : { "notes.txt", "portraits.txt", "ranks.txt", "wardrobe.json" }) {
                const auto file = a_dir / name;
                if (std::filesystem::exists(file, e)) {
                    newest = (std::max)(newest, std::filesystem::last_write_time(file, e));
                }
            }
            return newest;
        };
        std::sort(sources.begin(), sources.end(), [&](const auto& a, const auto& b) { return stamp(a) > stamp(b); });

        std::size_t heads = 0;
        std::size_t pictures = 0;
        std::size_t lists = 0;
        for (const auto& source : sources) {
            try {
                for (const auto& entry : std::filesystem::directory_iterator(source, error)) {
                    std::error_code fileError;
                    if (!entry.is_regular_file(fileError)) {
                        continue;
                    }
                    const std::string name = entry.path().filename().string();
                    const std::string lowered = lower(name);
                    const bool list = lowered == "notes.txt" || lowered == "portraits.txt" || lowered == "ranks.txt" || lowered == "wardrobe.json";
                    const bool autoHead = IsAutoHeadName(name);
                    if (autoHead && name.rfind(prefix, 0) != 0) {
                        continue;  // an older renderer's head: it will be saved again
                    }
                    const auto target = served / entry.path().filename();
                    if (std::filesystem::exists(target, fileError)) {
                        continue;
                    }
                    if (std::filesystem::copy_file(entry.path(), target, fileError) && !fileError) {
                        ++(list ? lists : autoHead ? heads : pictures);
                    }
                }
            } catch (const std::exception&) {
                logger::warn("DovahHub: copying from {} stopped part-way", source.string());
            }
        }
        if (heads + pictures + lists > 0) {
            logger::info("DovahHub: carried over from the backup and earlier DovahHub mod folders: {} saved head(s), {} picture(s), {} note/list file(s)",
                         heads, pictures, lists);
        }
        // Then everything here that the backup lacks (or is newer here) is
        // copied to it, so it holds what this folder holds.
        std::size_t backedUp = 0;
        if (const auto store = GetPortraitStore(); !store.empty()) {
            std::filesystem::create_directories(store, error);
            try {
                for (const auto& entry : std::filesystem::directory_iterator(served, error)) {
                    std::error_code fileError;
                    if (!entry.is_regular_file(fileError)) {
                        continue;
                    }
                    const auto target = store / entry.path().filename();
                    const bool missing = !std::filesystem::exists(target, fileError);
                    if (!missing && std::filesystem::last_write_time(target, fileError) >= std::filesystem::last_write_time(entry.path(), fileError)) {
                        continue;
                    }
                    if (std::filesystem::copy_file(entry.path(), target, std::filesystem::copy_options::overwrite_existing, fileError) && !fileError) {
                        ++backedUp;
                    }
                }
            } catch (const std::exception&) {
                logger::warn("DovahHub: backing up the portrait folder stopped part-way");
            }
            logger::info("DovahHub: portrait backup at {}: {} file(s) updated", store.string(), backedUp);
        }
    }

    constexpr std::uint32_t kMinPortraitWidth = 128;  // see g_peopleSurfaceSize

    // A saved head's width from its PNG header (0 if unreadable).
    std::uint32_t PngWidth(const std::filesystem::path& a_file)
    {
        std::ifstream file(a_file, std::ios::binary);
        unsigned char header[24]{};
        if (!file.read(reinterpret_cast<char*>(header), sizeof(header)) || header[1] != 'P' || header[2] != 'N' || header[3] != 'G') {
            return 0;
        }
        return (std::uint32_t(header[16]) << 24) | (std::uint32_t(header[17]) << 16) | (std::uint32_t(header[18]) << 8) | header[19];
    }

    // Saved heads (file names), listed once per session and added to as
    // new ones are saved. Main-thread task queue only.
    std::unordered_set<std::string> g_autoPortraits;
    bool g_autoPortraitsListed = false;

    void ListAutoPortraits()
    {
        if (g_autoPortraitsListed) {
            return;
        }
        g_autoPortraitsListed = true;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(GetPortraitDirectory(), ec)) {
            const auto name = entry.path().filename().string();
            if (name.starts_with(kAutoPortraitPrefix) && name.ends_with(".png")) {
                // A tiny one (saved before the surface was sized) counts as not made, so it gets redone.
                if (const auto width = PngWidth(entry.path()); width > 0 && width < kMinPortraitWidth) {
                    logger::info("DovahHub: saved portrait {} is only {} pixels wide; it will be made again", name, width);
                    continue;
                }
                g_autoPortraits.insert(name);
            }
        }
        // A head saved under an earlier prefix is dead weight once the current one exists.
        std::vector<std::filesystem::path> stale;
        for (const auto& entry : std::filesystem::directory_iterator(GetPortraitDirectory(), ec)) {
            const auto name = entry.path().filename().string();
            if (!IsAutoHeadName(name) || name.starts_with(kAutoPortraitPrefix)) {
                continue;
            }
            if (g_autoPortraits.contains(std::string(kAutoPortraitPrefix) + name.substr(name.find('_') + 1))) {
                stale.push_back(entry.path());
            }
        }
        std::size_t removed = 0;
        for (const auto& path : stale) {
            std::error_code removeError;
            removed += std::filesystem::remove(path, removeError) ? 1 : 0;
        }
        logger::info("DovahHub: {} saved FaceGen portrait(s) found, {} older copies removed", g_autoPortraits.size(), removed);
    }

    // People already offered an automatic portrait, as hex ref IDs in portraits/known.txt, so
    // opening People only makes portraits for people met since. A failed try is a "HEX !" line;
    // after three the automatic run leaves that person alone. Main-thread task queue only.
    std::unordered_set<std::uint32_t> g_portraitKnown;
    std::unordered_map<std::uint32_t, int> g_portraitFails;
    constexpr int kMaxPortraitTries = 3;
    bool g_portraitKnownListed = false;
    bool g_portraitKnownStarted = false;  // known.txt exists
    std::atomic_bool g_autoPortraitsOn{ true };  // [People] AutoPortraits
    std::atomic_bool g_liveBodyPreviews{ true };  // [Preview] LiveBodyPreviews
    constexpr std::size_t kMaxPortraitKnown = 65536;

    std::filesystem::path PortraitKnownFile() { return GetPortraitDirectory() / "known.txt"; }

    void ListPortraitKnown()
    {
        if (g_portraitKnownListed) {
            return;
        }
        g_portraitKnownListed = true;
        std::error_code ec;
        g_portraitKnownStarted = std::filesystem::exists(PortraitKnownFile(), ec);
        std::ifstream file(PortraitKnownFile());
        for (std::string line; std::getline(file, line) && g_portraitKnown.size() + g_portraitFails.size() < kMaxPortraitKnown;) {
            std::uint32_t id = 0;
            const auto [end, error] = std::from_chars(line.data(), line.data() + line.size(), id, 16);
            if (error != std::errc{} || !id) {
                continue;
            }
            if (std::string_view(end, line.data() + line.size() - end).find('!') != std::string_view::npos) {
                ++g_portraitFails[id];
            } else {
                g_portraitKnown.insert(id);
            }
        }
    }

    void MarkPortraitKnown(const std::vector<std::uint32_t>& a_ids, const std::vector<std::uint32_t>& a_failed)
    {
        ListPortraitKnown();
        std::error_code ec;
        std::filesystem::create_directories(GetPortraitDirectory(), ec);
        std::ofstream file(PortraitKnownFile(), std::ios::app);
        std::size_t added = 0;
        for (const auto id : a_ids) {
            if (id && g_portraitKnown.size() < kMaxPortraitKnown && g_portraitKnown.insert(id).second) {
                file << HexFormId(id) << '\n';
                ++added;
            }
        }
        for (const auto id : a_failed) {
            if (id && !g_portraitKnown.contains(id) && g_portraitFails.size() < kMaxPortraitKnown && g_portraitFails[id] < kMaxPortraitTries) {
                ++g_portraitFails[id];
                file << HexFormId(id) << " !\n";
            }
        }
        g_portraitKnownStarted = true;
        if (added) {
            logger::info("DovahHub: {} more people offered a portrait", added);
        }
    }

    bool PortraitNew(std::uint32_t a_refId)
    {
        if (g_portraitKnown.contains(a_refId)) {
            return false;
        }
        const auto fails = g_portraitFails.find(a_refId);
        return fails == g_portraitFails.end() || fails->second < kMaxPortraitTries;
    }

    // The head drawing's rules. Raise it when a change should redo the saved heads of the people it
    // touches (HeadRulesTouch says who): each of theirs is made once more, everyone else's is kept,
    // and the prefix stays. Saved heads are stamped in portraits/heads.txt ("name rules" lines); a
    // head without a line was drawn under rules 1.
    constexpr int kHeadRules = 2;  // 2: hoods only when drawn, Serana's hood off indoors
    std::unordered_map<std::string, int> g_headRules;  // main-thread task queue only
    bool g_headRulesListed = false;

    std::filesystem::path HeadRulesFile() { return GetPortraitDirectory() / "heads.txt"; }

    int HeadRulesOf(const std::string& a_name)
    {
        if (!g_headRulesListed) {
            g_headRulesListed = true;
            std::ifstream file(HeadRulesFile());
            std::string name;
            int rules = 0;
            while (file >> name >> rules) {
                g_headRules[name] = rules;
            }
        }
        const auto it = g_headRules.find(a_name);
        return it == g_headRules.end() ? 1 : it->second;
    }

    void StampHeadRules(const std::string& a_name)
    {
        if (HeadRulesOf(a_name) == kHeadRules) {
            return;
        }
        g_headRules[a_name] = kHeadRules;
        std::error_code ec;
        std::filesystem::create_directories(GetPortraitDirectory(), ec);
        std::ofstream(HeadRulesFile(), std::ios::app) << a_name << ' ' << kHeadRules << '\n';
    }

    // Who rules 2 changed: anyone wearing something in a head or hair slot.
    bool HeadRulesTouch(RE::Actor* a_actor)
    {
        using Slot = RE::BIPED_MODEL::BipedObjectSlot;
        for (const auto& [object, entry] : a_actor->GetInventory()) {
            auto* armor = object ? object->As<RE::TESObjectARMO>() : nullptr;
            if (armor && entry.first > 0 && entry.second && entry.second->IsWorn() &&
                armor->bipedModelData.bipedObjectSlots.any(Slot::kHead, Slot::kHair, Slot::kLongHair)) {
                return true;
            }
        }
        return false;
    }

    // "portraits/fg_....png" when this person's head has been saved under the current rules. One
    // saved under older rules that touch this person is dropped and offered again, so the automatic
    // run makes it once more.
    std::string AutoPortraitFor(RE::Actor* a_actor)
    {
        ListAutoPortraits();
        const auto key = FaceGenKeyFor(a_actor);
        if (!key) {
            return {};
        }
        const auto name = AutoPortraitName(*key);
        if (!g_autoPortraits.contains(name)) {
            return {};
        }
        if (const int rules = HeadRulesOf(name); rules < kHeadRules) {
            if (HeadRulesTouch(a_actor)) {
                ListPortraitKnown();
                g_autoPortraits.erase(name);
                g_portraitKnown.erase(a_actor->GetFormID());
                g_portraitFails.erase(a_actor->GetFormID());
                logger::info("DovahHub: person {:08X}: saved head {} drawn under head rules {}, now {}, and wears headgear; it will be made again",
                             a_actor->GetFormID(), name, rules, kHeadRules);
                return {};
            }
            StampHeadRules(name);
        }
        return "portraits/" + name;
    }

    bool GameFileExists(const std::string& a_path)
    {
        RE::BSResourceNiBinaryStream stream(a_path);
        return stream.good();
    }

    // The last head asked for had no head model (People shows a message).
    std::atomic_bool g_peopleNoHead{ false };

    // Smaller side of the People surface as the page last sized it. Until then the surface is the
    // 64 x 64 default, which once produced a 52-pixel portrait.
    std::atomic<double> g_peopleSurfaceSize{ 0.0 };
    constexpr double kMinPortraitSurface = 128.0;

    struct CompanionRow
    {
        std::string id;
        std::string name;
        std::string sourcePlugin;
        std::string formId;
        std::string race;
        std::int32_t level;
        std::string location;
        bool following;
        bool recruitable;
        bool essential;
        CompanionStat health;
        CompanionStat magicka;
        CompanionStat stamina;
        std::vector<std::pair<std::string, int>> equipment; // name, InventoryCategoryRank
        std::string portrait;
        bool portraitAuto = false;  // a saved FaceGen head, not a chosen picture
        // The reference and whether its 3D is loaded, for the full-body view Companions borrows from People.
        RE::FormID refId = 0;
        bool loaded = false;
    };

    bool IsSummonActor(const RE::Actor* actor, const RE::TESNPC* base);

    void RefreshCompanions(Host::View::ViewHandle view)
    {
        logger::info("DovahHub: companion refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: companion send failed because the Meridian view is invalid");
            return;
        }

        std::vector<CompanionRow> rows;

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            logger::warn("DovahHub: companions unavailable because the player reference is unavailable");
        } else {
            auto* dfc = DFC_API::RequestApi();
            RE::TESFaction* potentialFollowerFaction = nullptr;
            RE::TESFaction* currentFollowerFaction = nullptr;
            if (auto* defaultObjects = RE::BGSDefaultObjectManager::GetSingleton()) {
                potentialFollowerFaction =
                    defaultObjects->GetObject<RE::TESFaction>(RE::DEFAULT_OBJECT::kPotentialFollowerFaction);
            }
            if (auto* data = RE::TESDataHandler::GetSingleton()) {
                currentFollowerFaction = data->LookupForm<RE::TESFaction>(0x5C84E, "Skyrim.esm");
            }

            if (auto* processLists = RE::ProcessLists::GetSingleton()) {
                processLists->ForAllActors([&](RE::Actor* actor) {
                    if (!actor || actor == player || actor->IsDead() ||
                        IsSummonActor(actor, actor->GetActorBase())) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }

                    // Party only: teammate, DFC party, or CurrentFollowerFaction when DFC is absent.
                    const bool inDfc = dfc && dfc->IsInParty && dfc->IsInParty(actor->GetFormID());
                    const bool inFollowerFaction =
                        !dfc && currentFollowerFaction && actor->GetFactionRank(currentFollowerFaction, false) >= 0;
                    const bool following = actor->IsPlayerTeammate() || inDfc || inFollowerFaction;
                    if (!following) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    const bool recruitable =
                        potentialFollowerFaction && actor->IsInFaction(potentialFollowerFaction);

                    const char* name = PersonName(actor);
                    if (!name || name[0] == '\0') {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }

                    CompanionRow row;
                    row.name = name;
                    row.sourcePlugin = "Unknown";
                    if (auto* file = actor->GetFile(0)) {
                        row.sourcePlugin = std::string(file->GetFilename());
                    }
                    row.formId = HexFormId(actor->GetLocalFormID());
                    row.id = row.sourcePlugin + "|" + row.formId;
                    row.refId = actor->GetFormID();
                    row.loaded = actor->Get3D(false) != nullptr;

                    if (auto* race = actor->GetRace()) {
                        if (const char* raceName = race->GetName(); raceName && raceName[0] != '\0') {
                            row.race = raceName;
                        }
                    }
                    row.level = actor->GetLevel();
                    if (auto* location = actor->GetCurrentLocation()) {
                        if (const char* locationName = location->GetName();
                            locationName && locationName[0] != '\0') {
                            row.location = locationName;
                        }
                    }
                    row.following = following;
                    row.recruitable = recruitable;
                    row.essential = actor->IsEssential();

                    row.health = { actor->GetActorValue(RE::ActorValue::kHealth),
                        actor->GetActorValueMax(RE::ActorValue::kHealth) };
                    row.magicka = { actor->GetActorValue(RE::ActorValue::kMagicka),
                        actor->GetActorValueMax(RE::ActorValue::kMagicka) };
                    row.stamina = { actor->GetActorValue(RE::ActorValue::kStamina),
                        actor->GetActorValueMax(RE::ActorValue::kStamina) };

                    const auto inventory = actor->GetInventory();
                    const std::string missingName = GameSettingString("sMissingName", "Missing Name");
                    for (const auto& [object, entry] : inventory) {
                        // Same rows as the container screen: an entry with no count isn't really carried.
                        if (!object || entry.first <= 0 || !entry.second || !entry.second->IsWorn()) {
                            continue;
                        }
                        // Mods put hidden non-playable items on followers (body parts, effect holders); the game's
                        // menus never show them, so neither do we.
                        if (IsNonPlayableItem(object)) {
                            continue;
                        }
                        const char* itemName = entry.second->GetDisplayName();
                        // Nameless worn pieces (body skins) come back as "<Missing Name>": use the base name if there
                        // is one, else leave them out.
                        if (itemName && missingName == itemName) {
                            itemName = object->GetName();
                            if (!itemName || itemName[0] == '\0') {
                                logger::info("DovahHub: companion {} wears {:08X}, which has no name; not listed",
                                             row.name, object->GetFormID());
                                continue;
                            }
                        }
                        if (itemName && itemName[0] != '\0') {
                            row.equipment.emplace_back(itemName, InventoryCategoryRank(object));
                        }
                    }

                    if (const auto portraitIt = g_portraitMap.find(row.id); portraitIt != g_portraitMap.end()) {
                        row.portrait = "portraits/" + portraitIt->second;
                    } else if (auto saved = AutoPortraitFor(actor); !saved.empty()) {
                        row.portrait = std::move(saved);
                        row.portraitAuto = true;
                    }

                    logger::info("DovahHub: companion {} ({:08X}): third-person 3D {}, portrait {}",
                                 row.name, row.refId, row.loaded,
                                 row.portrait.empty() ? "none" : row.portraitAuto ? "automatic" : "chosen");
                    rows.push_back(std::move(row));
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
        }

        std::string script = "window.dovahhubSetCompanions({\"companions\":[";
        bool firstCompanion = true;
        for (const auto& row : rows) {
            if (!firstCompanion) {
                script.push_back(',');
            }
            script += "{\"id\":";
            script += EscapeJavaScriptString(row.id);
            script += ",\"name\":";
            script += EscapeJavaScriptString(row.name);
            script += ",\"sourcePlugin\":";
            script += EscapeJavaScriptString(row.sourcePlugin);
            script += ",\"formId\":";
            script += EscapeJavaScriptString(row.formId);
            script += ",\"race\":";
            script += EscapeJavaScriptString(row.race);
            script += ",\"level\":";
            script += std::to_string(row.level);
            script += ",\"location\":";
            script += EscapeJavaScriptString(row.location);
            script += ",\"following\":";
            script += (row.following ? "true" : "false");
            script += ",\"recruitable\":";
            script += (row.recruitable ? "true" : "false");
            script += ",\"essential\":";
            script += (row.essential ? "true" : "false");
            const auto safeNum = [](float v) { return std::isfinite(v) ? v : 0.0f; };
            script += ",\"health\":{\"current\":";
            script += std::to_string(safeNum(row.health.current));
            script += ",\"max\":";
            script += std::to_string(safeNum(row.health.max));
            script += '}';
            script += ",\"magicka\":{\"current\":";
            script += std::to_string(safeNum(row.magicka.current));
            script += ",\"max\":";
            script += std::to_string(safeNum(row.magicka.max));
            script += '}';
            script += ",\"stamina\":{\"current\":";
            script += std::to_string(safeNum(row.stamina.current));
            script += ",\"max\":";
            script += std::to_string(safeNum(row.stamina.max));
            script += '}';
            script += ",\"refId\":" + std::to_string(row.refId);
            script += row.loaded ? ",\"loaded\":true" : "";
            script += ",\"equipment\":[";
            bool firstItem = true;
            for (const auto& [itemName, categoryRank] : row.equipment) {
                if (!firstItem) {
                    script.push_back(',');
                }
                script += "{\"name\":";
                script += EscapeJavaScriptString(itemName);
                script += ",\"category\":";
                script += EscapeJavaScriptString(InventoryCategoryLabel(categoryRank));
                script += '}';
                firstItem = false;
            }
            script += "]";
            script += ",\"portrait\":";
            script += row.portrait.empty() ? "null" : EscapeJavaScriptString(row.portrait);
            script += row.portraitAuto ? ",\"portraitAuto\":true" : "";
            script += '}';
            firstCompanion = false;
        }
        script += "]});";

        logger::info("DovahHub: companion snapshot resolved with count {}", rows.size());
        if (rows.empty()) {
            logger::info("DovahHub: companion snapshot is empty");
        }

        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: companion snapshot sent");
        } else {
            logger::error("DovahHub: companion send failed because Meridian rejected the dispatch");
        }
    }

