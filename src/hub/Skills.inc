    // --- Skills. View-only: the 18 vanilla skills (actor values, PlayerSkills progress,
    // legendary counts, the game's perk trees) and every Custom Skills Framework skill. CSF has
    // no C++ API, but its skills are data: SKSE/Plugins/CustomSkills/*.json names the globals
    // for each skill's level, progress, legendary count and perk points, and its perk tree.
    // Nothing here changes the game. ---
    struct CustomSkillNode
    {
        std::string id;
        RE::FormID perk = 0;
        float x = 0.0f;
        float y = 0.0f;
        std::vector<std::string> links;
    };

    struct CustomSkillDef
    {
        std::string file;
        std::string id;
        std::string name;
        std::string description;
        RE::FormID level = 0;
        RE::FormID ratio = 0;
        RE::FormID legendary = 0;
        RE::FormID perkPoints = 0;
        std::vector<CustomSkillNode> nodes;
    };

    std::vector<CustomSkillDef> g_customSkills;

    // A plugin's form by its local ID -> the runtime FormID, or 0.
    RE::FormID LookupPluginForm(const std::string& plugin, std::uint32_t local)
    {
        if (plugin.empty() || local == 0) {
            return 0;
        }
        auto* handler = RE::TESDataHandler::GetSingleton();
        auto* form = handler ? handler->LookupForm(local & 0xFFFFFF, plugin) : nullptr;
        return form ? form->GetFormID() : 0;
    }

    // "Plugin.esp|4949B" -> the form's runtime FormID, or 0.
    RE::FormID ResolveFormRef(const nlohmann::json& value)
    {
        if (!value.is_string()) {
            return 0;
        }
        const auto text = value.get<std::string>();
        const auto bar = text.find('|');
        if (bar == std::string::npos || bar == 0 || bar + 1 >= text.size()) {
            return 0;
        }
        std::uint32_t local = 0;
        const char* begin = text.data() + bar + 1;
        const char* end = text.data() + text.size();
        if (begin + 2 <= end && begin[0] == '0' && (begin[1] == 'x' || begin[1] == 'X')) {
            begin += 2;
        }
        const auto [stop, error] = std::from_chars(begin, end, local, 16);
        if (error != std::errc{} || stop != end) {
            return 0;
        }
        return LookupPluginForm(text.substr(0, bar), local);
    }

    // CSF's JSON skills. Files that don't parse or aren't CSF format
    // version 1 are logged and skipped.
    void LoadCustomSkillsJson()
    {
        const auto folder = GetDovahHubModuleDirectory() / "CustomSkills";
        std::error_code error;
        if (!std::filesystem::is_directory(folder, error)) {
            return;
        }
        std::vector<std::filesystem::path> files;
        try {
            for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
                std::error_code fileError;
                if (entry.is_regular_file(fileError) && entry.path().extension() == ".json") {
                    files.push_back(entry.path());
                }
            }
        } catch (const std::exception&) {
        }
        std::sort(files.begin(), files.end());

        for (const auto& path : files) {
            const auto fileName = path.filename().string();
            std::ifstream in(path, std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            const auto root = nlohmann::json::parse(text, nullptr, false, true);
            if (root.is_discarded() || !root.is_object() || DovahHub::JsonRead::Value(root, "version", 0) != 1 || !root.contains("skills") ||
                !root["skills"].is_array()) {
                logger::warn("DovahHub: custom skills file {} skipped (not Custom Skills Framework version 1 JSON)", fileName);
                continue;
            }
            const auto perkPoints = root.contains("perkPoints") ? ResolveFormRef(root["perkPoints"]) : 0;
            for (const auto& skill : root["skills"]) {
                if (!skill.is_object()) {
                    continue;
                }
                CustomSkillDef def;
                def.file = fileName;
                def.id = DovahHub::JsonRead::Value(skill, "id", std::string());
                def.name = skill.contains("name") && skill["name"].is_string() ? skill["name"].get<std::string>() : def.id;
                def.description = skill.contains("description") && skill["description"].is_string() ? skill["description"].get<std::string>() : "";
                def.level = skill.contains("level") ? ResolveFormRef(skill["level"]) : 0;
                def.ratio = skill.contains("ratio") ? ResolveFormRef(skill["ratio"]) : 0;
                def.legendary = skill.contains("legendary") ? ResolveFormRef(skill["legendary"]) : 0;
                def.perkPoints = perkPoints;
                if (skill.contains("nodes") && skill["nodes"].is_array()) {
                    for (const auto& node : skill["nodes"]) {
                        if (!node.is_object()) {
                            continue;
                        }
                        CustomSkillNode entry;
                        entry.id = DovahHub::JsonRead::Value(node, "id", std::string());
                        entry.perk = node.contains("perk") ? ResolveFormRef(node["perk"]) : 0;
                        entry.x = node.contains("x") && node["x"].is_number() ? node["x"].get<float>() : 0.0f;
                        entry.y = node.contains("y") && node["y"].is_number() ? node["y"].get<float>() : 0.0f;
                        if (node.contains("links") && node["links"].is_array()) {
                            for (const auto& link : node["links"]) {
                                if (link.is_string()) {
                                    entry.links.push_back(link.get<std::string>());
                                }
                            }
                        }
                        def.nodes.push_back(std::move(entry));
                    }
                }
                if (def.id.empty()) {
                    continue;
                }
                logger::info("DovahHub: custom skill {} from {} ({} tree nodes)", def.id, fileName, def.nodes.size());
                g_customSkills.push_back(std::move(def));
            }
        }
    }

    // CSF legacy skills: the older Custom Skills Menu format CSF still reads,
    // CustomSkill.<id>.config.txt in NetScriptFramework/Plugins (or SKSE/Plugins). Flat
    // `Key = value` lines with # comments. Node0 is the perk-less root. A JSON skill with the
    // same id wins.
    std::string TrimConfigText(std::string_view text)
    {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string_view::npos) {
            return {};
        }
        const auto last = text.find_last_not_of(" \t\r\n");
        return std::string(text.substr(first, last - first + 1));
    }

    std::unordered_map<std::string, std::string> ReadLegacySkillConfig(const std::filesystem::path& path)
    {
        std::unordered_map<std::string, std::string> values;
        std::ifstream in(path, std::ios::binary);
        std::string line;
        bool firstLine = true;
        while (std::getline(in, line)) {
            if (firstLine && line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
            firstLine = false;
            const auto trimmed = TrimConfigText(line);
            if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') {
                continue;
            }
            const auto equals = trimmed.find('=');
            if (equals == std::string::npos) {
                continue;
            }
            auto key = TrimConfigText(std::string_view(trimmed).substr(0, equals));
            auto value = TrimConfigText(std::string_view(trimmed).substr(equals + 1));
            if (value.size() >= 2 && value.front() == '"') {
                const auto close = value.find('"', 1);
                value = close == std::string::npos ? value.substr(1) : value.substr(1, close - 1);
            } else if (const auto hash = value.find('#'); hash != std::string::npos) {
                value = TrimConfigText(std::string_view(value).substr(0, hash));
            }
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            values[key] = value;
        }
        return values;
    }

    // "0x800" (hex) or "2048" (decimal) -> the number, or 0.
    std::uint32_t ParseConfigFormId(const std::string& text)
    {
        const char* begin = text.data();
        const char* end = text.data() + text.size();
        int base = 10;
        if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
            begin += 2;
            base = 16;
        }
        std::uint32_t value = 0;
        const auto [stop, error] = std::from_chars(begin, end, value, base);
        return error == std::errc{} && stop == end ? value : 0;
    }

    float ParseConfigFloat(const std::string& text)
    {
        float value = 0.0f;
        const auto [stop, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc{} && std::isfinite(value) ? value : 0.0f;
    }

    void LoadCustomSkillsLegacy()
    {
        const auto data = GetDovahHubModuleDirectory().parent_path().parent_path();
        std::vector<std::filesystem::path> files;
        for (const auto& folder : { data / "NetScriptFramework" / "Plugins", data / "SKSE" / "Plugins" }) {
            std::error_code error;
            if (!std::filesystem::is_directory(folder, error)) {
                continue;
            }
            try {
                for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
                    std::error_code fileError;
                    const auto name = entry.path().filename().string();
                    if (entry.is_regular_file(fileError) && name.size() > 23 && name.starts_with("CustomSkill.") &&
                        name.ends_with(".config.txt")) {
                        files.push_back(entry.path());
                    }
                }
            } catch (const std::exception&) {
            }
        }

        for (const auto& path : files) {
            const auto fileName = path.filename().string();
            const auto id = fileName.substr(12, fileName.size() - 12 - 11);
            if (std::any_of(g_customSkills.begin(), g_customSkills.end(), [&](const CustomSkillDef& d) { return d.id == id; })) {
                continue;
            }
            const auto values = ReadLegacySkillConfig(path);
            const auto get = [&](const std::string& key) {
                const auto it = values.find(key);
                return it == values.end() ? std::string() : it->second;
            };
            const auto form = [&](const std::string& prefix) {
                return LookupPluginForm(get(prefix + "file"), ParseConfigFormId(get(prefix + "id")));
            };
            CustomSkillDef def;
            def.file = fileName;
            def.id = id;
            def.name = get("name").empty() ? id : get("name");
            def.description = get("description");
            def.level = form("level");
            def.ratio = form("ratio");
            def.legendary = form("legendary");
            def.perkPoints = form("perkpoints");
            // Node numbers aren't guaranteed contiguous, so every NodeN.Enable
            // key found is a node.
            std::vector<int> numbers;
            for (const auto& [key, value] : values) {
                if (key.starts_with("node") && key.ends_with(".enable")) {
                    int number = -1;
                    const auto digits = std::string_view(key).substr(4, key.size() - 4 - 7);
                    const auto [stop, error] = std::from_chars(digits.data(), digits.data() + digits.size(), number);
                    if (error == std::errc{} && stop == digits.data() + digits.size() && number >= 0) {
                        numbers.push_back(number);
                    }
                }
            }
            std::sort(numbers.begin(), numbers.end());
            for (const int number : numbers) {
                const auto prefix = "node" + std::to_string(number) + ".";
                auto enabled = get(prefix + "enable");
                std::transform(enabled.begin(), enabled.end(), enabled.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (enabled != "true" && enabled != "1") {
                    continue;
                }
                CustomSkillNode entry;
                entry.id = std::to_string(number);
                entry.perk = LookupPluginForm(get(prefix + "perkfile"), ParseConfigFormId(get(prefix + "perkid")));
                entry.x = ParseConfigFloat(get(prefix + "gridx")) + ParseConfigFloat(get(prefix + "x"));
                entry.y = ParseConfigFloat(get(prefix + "gridy")) + ParseConfigFloat(get(prefix + "y"));
                std::istringstream links(get(prefix + "links"));
                std::string link;
                while (links >> link) {
                    entry.links.push_back(link);
                }
                def.nodes.push_back(std::move(entry));
            }
            logger::info("DovahHub: custom skill {} from legacy config {} ({} tree nodes)", def.id, fileName, def.nodes.size());
            g_customSkills.push_back(std::move(def));
        }
    }

    // Once at data load (forms exist by then).
    void LoadCustomSkills()
    {
        g_customSkills.clear();
        LoadCustomSkillsJson();
        LoadCustomSkillsLegacy();
        logger::info("DovahHub: {} Custom Skills Framework skills loaded", g_customSkills.size());
    }

    // A "$Key" name through the game's translation table (the one CSF and the menus use);
    // anything else as is. Loose translation files (Data\Interface\Translations, UTF-16 LE
    // "$key<TAB>text" lines) are read once, keyed lower-case.
    const std::unordered_map<std::wstring, std::wstring>& LooseTranslations()
    {
        static std::unordered_map<std::wstring, std::wstring> table;
        static std::once_flag once;
        std::call_once(once, []() {
            std::string language = "ENGLISH";
            if (auto* ini = RE::INISettingCollection::GetSingleton()) {
                if (auto* setting = ini->GetSetting("sLanguage:General"); setting && setting->GetString() && *setting->GetString()) {
                    language = setting->GetString();
                }
            }
            std::transform(language.begin(), language.end(), language.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            std::error_code ec;
            for (const auto& file : std::filesystem::directory_iterator("Data/Interface/Translations", ec)) {
                auto name = file.path().filename().string();
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                if (!name.ends_with("_" + language + ".TXT")) {
                    continue;
                }
                std::ifstream in(file.path(), std::ios::binary);
                const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (bytes.size() < 2 || static_cast<unsigned char>(bytes[0]) != 0xFF || static_cast<unsigned char>(bytes[1]) != 0xFE) {
                    continue;
                }
                std::wstring content((bytes.size() - 2) / 2, L'\0');
                std::memcpy(content.data(), bytes.data() + 2, content.size() * 2);
                std::size_t start = 0;
                while (start < content.size()) {
                    auto stop = content.find(L'\n', start);
                    if (stop == std::wstring::npos) {
                        stop = content.size();
                    }
                    std::wstring line = content.substr(start, stop - start);
                    start = stop + 1;
                    if (!line.empty() && line.back() == L'\r') {
                        line.pop_back();
                    }
                    const auto tab = line.find(L'\t');
                    if (tab == std::wstring::npos || line.empty() || line[0] != L'$') {
                        continue;
                    }
                    std::wstring key = line.substr(0, tab);
                    for (auto& c : key) {
                        c = static_cast<wchar_t>(std::towlower(c));
                    }
                    table.emplace(std::move(key), line.substr(tab + 1));
                }
            }
            logger::info("DovahHub: translations: {} strings from loose {} files", table.size(), language);
        });
        return table;
    }

    // "$Key" -> the text the game shows. First the game's own translator, called the way its
    // text fields call it (GFxTranslator::Translate into a stack buffer, so nothing is allocated
    // across modules); this works whatever translator is installed. Then a case-insensitive walk
    // of the BSScaleformTranslator table if there is one (its find() misses keys), then the
    // loose files.
    std::string TranslateUiText(const std::string& text)
    {
        if (text.empty() || text[0] != '$') {
            return text;
        }
        const int wideLength = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring wide(static_cast<std::size_t>((std::max)(wideLength, 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), wideLength);
        const auto lower = [](std::wstring a_text) {
            for (auto& c : a_text) {
                c = static_cast<wchar_t>(std::towlower(c));
            }
            return a_text;
        };
        const auto toUtf8 = [](std::wstring_view a_value) {
            const int length = WideCharToMultiByte(CP_UTF8, 0, a_value.data(), static_cast<int>(a_value.size()), nullptr, 0, nullptr, nullptr);
            std::string out(static_cast<std::size_t>((std::max)(length, 0)), '\0');
            WideCharToMultiByte(CP_UTF8, 0, a_value.data(), static_cast<int>(a_value.size()), out.data(), length, nullptr, nullptr);
            return out;
        };

        auto* manager = RE::BSScaleformManager::GetSingleton();
        auto* loader = manager ? manager->loader : nullptr;
        auto* translator = loader ? loader->GetStateAddRef<RE::GFxTranslator>(RE::GFxState::StateType::kTranslator) : nullptr;
        std::wstring found;
        if (translator) {
            static RE::GFxWStringBuffer::Reserve<4096> reserve;  // game thread only
            static std::mutex translateMutex;
            const std::lock_guard lock{ translateMutex };
            RE::GFxWStringBuffer buffer(reserve);
            RE::GFxTranslator::TranslateInfo info;
            info.key = wide.c_str();
            info.result = &buffer;
            translator->Translate(&info);
            if (buffer.c_str() && buffer.length() > 0 && buffer.length() < 4096) {
                const std::wstring result(buffer.c_str(), buffer.length());
                if (result != wide) {
                    found = result;
                }
            }
            static bool logged = false;
            if (!logged) {
                logged = true;
                logger::info("DovahHub: translations: the game's translator {} ({} -> {})",
                             skyrim_cast<RE::BSScaleformTranslator*>(translator) ? "is the game's own" : "is another kind",
                             text, found.empty() ? std::string("(nothing)") : toUtf8(found));
            }
        }
        if (found.empty()) {
            if (auto* scaleform = translator ? skyrim_cast<RE::BSScaleformTranslator*>(translator) : nullptr) {
                static std::unordered_map<std::wstring, std::wstring> cache;
                static std::size_t cachedFrom = 0;
                static std::mutex cacheMutex;
                const std::lock_guard lock{ cacheMutex };
                const auto size = scaleform->translator.translationMap.size();
                if (size != cachedFrom) {
                    cache.clear();
                    for (const auto& [key, entry] : scaleform->translator.translationMap) {
                        if (key.c_str() && entry.c_str()) {
                            cache.emplace(lower(key.c_str()), entry.c_str());
                        }
                    }
                    cachedFrom = size;
                }
                if (const auto it = cache.find(lower(wide)); it != cache.end()) {
                    found = it->second;
                }
            }
        }
        if (translator) {
            translator->Release();
        }
        if (found.empty()) {
            const auto& loose = LooseTranslations();
            if (const auto it = loose.find(lower(wide)); it != loose.end()) {
                found = it->second;
            }
        }
        return found.empty() ? text.substr(1) : toUtf8(found);
    }

    std::optional<float> GlobalFormValue(RE::FormID id)
    {
        if (auto* global = id ? RE::TESForm::LookupByID<RE::TESGlobal>(id) : nullptr) {
            return global->value;
        }
        return std::nullopt;
    }

    // "Smithing 30" from a perk's conditions when they are plain
    // GetBaseActorValue >= N checks on skills; anything else is "other".
    std::string PerkRequirementText(const RE::BGSPerk* perk, bool& hasOther)
    {
        hasOther = false;
        std::string text;
        for (auto* item = perk->perkConditions.head; item; item = item->next) {
            const auto& data = item->data;
            const auto function = data.functionData.function.get();
            const auto av = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(data.functionData.params[0]));
            const bool skillCheck = function == RE::FUNCTION_DATA::FunctionID::kGetBaseActorValue && !data.flags.global &&
                                    data.flags.opCode == RE::CONDITION_ITEM_DATA::OpCode::kGreaterThanOrEqualTo &&
                                    av >= static_cast<std::uint32_t>(RE::ActorValue::kOneHanded) &&
                                    av <= static_cast<std::uint32_t>(RE::ActorValue::kEnchanting);
            const auto* info = skillCheck ? RE::ActorValueList::GetActorValueInfo(static_cast<RE::ActorValue>(av)) : nullptr;
            const char* skillName = info ? info->GetFullName() : nullptr;
            if (!skillName || skillName[0] == '\0') {
                hasOther = true;
                continue;
            }
            if (!text.empty()) {
                text += ", ";
            }
            text += std::string(skillName) + " " + std::to_string(static_cast<int>(std::lround(data.comparisonValue.f)));
        }
        return text;
    }

    // One perk tree node: ranks through the nextPerk chain, how many the
    // player has, and whether the next rank's own conditions pass now.
    nlohmann::json PerkNodeJson(RE::PlayerCharacter* player, RE::BGSPerk* first, const std::string& id, float x, float y,
                                const std::vector<std::string>& links, bool parentsTaken, int& takenRanks, int& totalRanks)
    {
        std::vector<RE::BGSPerk*> ranks;
        for (auto* perk = first; perk && ranks.size() < 16; perk = perk->nextPerk) {
            if (std::find(ranks.begin(), ranks.end(), perk) != ranks.end()) {
                break;
            }
            ranks.push_back(perk);
        }
        int taken = 0;
        for (auto* perk : ranks) {
            if (player->HasPerk(perk)) {
                ++taken;
            }
        }
        takenRanks = taken;
        totalRanks = static_cast<int>(ranks.size());
        auto* shown = taken < totalRanks ? ranks[static_cast<std::size_t>(taken)] : ranks.back();
        const bool conditionsMet = taken < totalRanks && shown->perkConditions.IsTrue(player, player);
        bool hasOther = false;
        const auto requirement = taken < totalRanks ? PerkRequirementText(shown, hasOther) : std::string();
        const char* name = first->GetFullName();

        nlohmann::json node;
        node["id"] = id;
        node["name"] = name && name[0] != '\0' ? name : "Perk";
        node["description"] = DescriptionOf(shown, shown);
        node["x"] = x;
        node["y"] = y;
        node["links"] = links;
        node["ranks"] = totalRanks;
        node["taken"] = taken;
        node["state"] = taken >= totalRanks ? "taken" : (conditionsMet && parentsTaken ? "available" : (taken > 0 ? "partial" : "locked"));
        node["requirement"] = requirement;
        node["otherRequirements"] = hasOther;
        return node;
    }

    const char* VanillaSkillCategory(RE::ActorValue av)
    {
        switch (av) {
        case RE::ActorValue::kOneHanded:
        case RE::ActorValue::kTwoHanded:
        case RE::ActorValue::kArchery:
        case RE::ActorValue::kBlock:
        case RE::ActorValue::kSmithing:
        case RE::ActorValue::kHeavyArmor:
            return "Combat";
        case RE::ActorValue::kAlteration:
        case RE::ActorValue::kConjuration:
        case RE::ActorValue::kDestruction:
        case RE::ActorValue::kIllusion:
        case RE::ActorValue::kRestoration:
        case RE::ActorValue::kEnchanting:
            return "Magic";
        default:
            return "Stealth";
        }
    }

    void RefreshSkills(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        nlohmann::json payload;
        payload["available"] = false;
        payload["skills"] = nlohmann::json::array();
        auto* skillData = player ? player->GetPlayerRuntimeData().skills : nullptr;
        if (player && player->Is3DLoaded() && skillData && skillData->data) {
            auto* data = skillData->data;
            payload["available"] = true;
            payload["character"] = {
                { "level", player->GetLevel() },
                { "xp", std::isfinite(data->xp) ? data->xp : 0.0f },
                { "threshold", std::isfinite(data->levelThreshold) ? data->levelThreshold : 0.0f },
                { "perkPoints", player->GetPlayerRuntimeData().perkCount }
            };

            // Vanilla: actor values 6 (One-Handed) to 23 (Enchanting) match
            // PlayerSkills slots 0-17.
            for (auto av = static_cast<std::uint32_t>(RE::ActorValue::kOneHanded); av <= static_cast<std::uint32_t>(RE::ActorValue::kEnchanting); ++av) {
                const auto value = static_cast<RE::ActorValue>(av);
                auto* info = RE::ActorValueList::GetActorValueInfo(value);
                if (!info) {
                    continue;
                }
                const auto slot = av - static_cast<std::uint32_t>(RE::ActorValue::kOneHanded);
                const auto& progress = data->skills[slot];
                nlohmann::json skill;
                const char* name = info->GetFullName();
                skill["id"] = "av:" + std::to_string(av);
                skill["name"] = name && name[0] != '\0' ? name : "Skill";
                skill["category"] = VanillaSkillCategory(value);
                skill["source"] = "Skyrim";
                skill["description"] = DescriptionOf(info, info);
                skill["level"] = player->AsActorValueOwner()->GetBaseActorValue(value);
                skill["current"] = player->AsActorValueOwner()->GetActorValue(value);
                skill["progress"] = progress.levelThreshold > 0.0f && std::isfinite(progress.xp) ? (std::clamp)(progress.xp / progress.levelThreshold, 0.0f, 1.0f) : 0.0f;
                skill["legendary"] = data->legendaryLevels[slot];

                // The game's own tree: walk from the (perk-less) root.
                nlohmann::json nodes = nlohmann::json::array();
                int perksTaken = 0;
                int perksTotal = 0;
                std::vector<RE::BGSSkillPerkTreeNode*> queue;
                std::unordered_set<RE::BGSSkillPerkTreeNode*> seen;
                if (info->perkTree) {
                    queue.push_back(info->perkTree);
                    seen.insert(info->perkTree);
                }
                for (std::size_t i = 0; i < queue.size() && queue.size() < 512; ++i) {
                    auto* node = queue[i];
                    std::vector<std::string> links;
                    for (auto* child : node->children) {
                        if (!child) {
                            continue;
                        }
                        if (child->perk) {
                            links.push_back(std::to_string(child->index));
                        }
                        if (seen.insert(child).second) {
                            queue.push_back(child);
                        }
                    }
                    if (!node->perk) {
                        continue;
                    }
                    bool rootLevel = true;
                    bool parentTaken = false;
                    for (auto* parent : node->parents) {
                        if (parent && parent->perk) {
                            rootLevel = false;
                            parentTaken = parentTaken || player->HasPerk(parent->perk);
                        }
                    }
                    int taken = 0;
                    int total = 0;
                    nodes.push_back(PerkNodeJson(player, node->perk, std::to_string(node->index),
                        static_cast<float>(node->perkGridX) + node->horizontalPosition,
                        static_cast<float>(node->perkGridY) + node->verticalPosition,
                        links, rootLevel || parentTaken, taken, total));
                    perksTaken += taken > 0 ? 1 : 0;
                    ++perksTotal;
                }
                skill["nodes"] = std::move(nodes);
                skill["perksTaken"] = perksTaken;
                skill["perksTotal"] = perksTotal;
                payload["skills"].push_back(std::move(skill));
            }

            // Custom Skills Framework.
            for (const auto& def : g_customSkills) {
                nlohmann::json skill;
                skill["id"] = "csf:" + def.id;
                skill["name"] = TranslateUiText(def.name);
                skill["category"] = "Custom";
                skill["source"] = def.file;
                skill["description"] = TranslateUiText(def.description);
                const auto level = GlobalFormValue(def.level);
                const auto ratio = GlobalFormValue(def.ratio);
                const auto legendary = GlobalFormValue(def.legendary);
                const auto points = GlobalFormValue(def.perkPoints);
                skill["level"] = level ? nlohmann::json(*level) : nlohmann::json(nullptr);
                skill["current"] = skill["level"];
                skill["progress"] = ratio && std::isfinite(*ratio) ? nlohmann::json((std::clamp)(*ratio, 0.0f, 1.0f)) : nlohmann::json(nullptr);
                skill["legendary"] = legendary ? nlohmann::json(static_cast<int>(*legendary)) : nlohmann::json(nullptr);
                skill["perkPoints"] = points ? nlohmann::json(static_cast<int>(*points)) : nlohmann::json(nullptr);

                // Parents come from the other nodes' links.
                std::unordered_map<std::string, std::vector<const CustomSkillNode*>> parents;
                for (const auto& node : def.nodes) {
                    for (const auto& link : node.links) {
                        parents[link].push_back(&node);
                    }
                }
                nlohmann::json nodes = nlohmann::json::array();
                int perksTaken = 0;
                int perksTotal = 0;
                for (const auto& node : def.nodes) {
                    auto* perk = node.perk ? RE::TESForm::LookupByID<RE::BGSPerk>(node.perk) : nullptr;
                    if (!perk) {
                        continue;
                    }
                    bool rootLevel = true;
                    bool parentTaken = false;
                    if (const auto it = parents.find(node.id); it != parents.end()) {
                        for (const auto* parent : it->second) {
                            auto* parentPerk = parent->perk ? RE::TESForm::LookupByID<RE::BGSPerk>(parent->perk) : nullptr;
                            if (parentPerk) {
                                rootLevel = false;
                                parentTaken = parentTaken || player->HasPerk(parentPerk);
                            }
                        }
                    }
                    int taken = 0;
                    int total = 0;
                    nodes.push_back(PerkNodeJson(player, perk, node.id, node.x, node.y, node.links, rootLevel || parentTaken, taken, total));
                    perksTaken += taken > 0 ? 1 : 0;
                    ++perksTotal;
                }
                skill["nodes"] = std::move(nodes);
                skill["perksTaken"] = perksTaken;
                skill["perksTotal"] = perksTotal;
                payload["skills"].push_back(std::move(skill));
            }
        }

        const std::string script = "window.dovahhubSetSkills(" +
                                   payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
        logger::info("DovahHub: skills resolved ({} skills, {} custom)", payload["skills"].size(), g_customSkills.size());
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: skills send failed because Meridian rejected the dispatch");
        }
    }

    std::string SanitizeFilenameComponent(std::string_view value)
    {
        std::string result;
        result.reserve(value.size());
        for (const char character : value) {
            if (std::isalnum(static_cast<unsigned char>(character)) || character == '.' ||
                character == '_' || character == '-') {
                result.push_back(character);
            } else {
                result.push_back('_');
            }
        }
        if (result.empty()) {
            return "companion";
        }

        // Belt and braces: a sanitised component is always one path segment, so ".." can't
        // traverse anyway, but collapse runs of dots too.
        std::string collapsed;
        collapsed.reserve(result.size());
        for (std::size_t i = 0; i < result.size(); ++i) {
            if (result[i] == '.' && i + 1 < result.size() && result[i + 1] == '.') {
                collapsed.push_back('_');
                while (i + 1 < result.size() && result[i + 1] == '.') {
                    ++i;
                }
            } else {
                collapsed.push_back(result[i]);
            }
        }
        return collapsed;
    }

    // DHUB-179: a portrait's file is a plain name inside portraits/ (as the page asks for them): letters, digits, '.',
    // '_' and '-', never a folder, a drive or "..". A line naming anything else is skipped, so a removal can't reach
    // outside the folder.
    bool SafePortraitName(std::string_view a_name)
    {
        if (a_name.empty() || a_name.size() > 200 || a_name.front() == '.' || a_name.find("..") != std::string_view::npos) return false;
        return std::all_of(a_name.begin(), a_name.end(), [](unsigned char c) { return std::isalnum(c) || c == '.' || c == '_' || c == '-'; });
    }

    void LoadPortraitMetadata()
    {
        g_portraitMap.clear();

        std::ifstream file(GetPortraitDirectory() / "portraits.txt");
        if (!file.is_open()) {
            return;
        }

        std::string line;
        while (std::getline(file, line)) {
            const auto tab = line.find('\t');
            if (tab == std::string::npos) {
                continue;
            }
            std::string id = line.substr(0, tab);
            std::string filename = line.substr(tab + 1);
            if (!filename.empty() && filename.back() == '\r') filename.pop_back();
            if (!id.empty() && SafePortraitName(filename)) {
                g_portraitMap[id] = filename;
            } else if (!id.empty() && !filename.empty()) {
                logger::warn("DovahHub: portraits.txt names a file that isn't a plain name in portraits/; skipped");
            }
        }

        if (file.bad()) {
            logger::error("DovahHub: portrait metadata load failed; continuing with empty metadata");
            g_portraitMap.clear();
        }
    }

    void SavePortraitMetadata()
    {
        const auto dir = GetPortraitDirectory();
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec) {
            logger::error("DovahHub: portrait metadata save failed because the portrait directory could not be created");
            return;
        }

        std::ofstream file(dir / "portraits.txt", std::ios::trunc);
        if (!file.is_open()) {
            logger::error("DovahHub: portrait metadata save failed");
            return;
        }

        for (const auto& [id, filename] : g_portraitMap) {
            file << id << '\t' << filename << '\n';
        }
        file.close();
        BackUpPortraitFile("portraits.txt");
    }

