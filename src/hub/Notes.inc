    // --- Per-person notes. Flat text beside portraits.txt: one `id<TAB>note` line per person,
    // with backslash, tab and newline escaped. Main-thread only; a missing file is a first run;
    // corruption is logged and treated as empty. ---

    constexpr std::size_t kMaxNoteBytes = 4000;

    std::string EscapeNote(std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        for (const char c : text) {
            switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': break;
            default: out.push_back(c); break;
            }
        }
        return out;
    }

    std::string UnescapeNote(std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] != '\\' || i + 1 >= text.size()) {
                out.push_back(text[i]);
                continue;
            }
            const char next = text[++i];
            out.push_back(next == 'n' ? '\n' : next == 't' ? '\t' : next);
        }
        return out;
    }

    void LoadNotes()
    {
        g_noteMap.clear();

        std::ifstream file(GetPortraitDirectory() / "notes.txt");
        if (!file.is_open()) {
            return;
        }

        std::string line;
        while (std::getline(file, line)) {
            const auto tab = line.find('\t');
            if (tab == std::string::npos || tab == 0) {
                continue;
            }
            std::string note = UnescapeNote(std::string_view(line).substr(tab + 1));
            if (!note.empty()) {
                g_noteMap[line.substr(0, tab)] = std::move(note);
            }
        }

        if (file.bad()) {
            logger::error("DovahHub: notes load failed; continuing with empty notes");
            g_noteMap.clear();
        }
    }

    void SaveNotes()
    {
        const auto dir = GetPortraitDirectory();
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec) {
            logger::error("DovahHub: notes save failed because the portrait directory could not be created");
            return;
        }

        std::ofstream file(dir / "notes.txt", std::ios::trunc);
        if (!file.is_open()) {
            logger::error("DovahHub: notes save failed");
            return;
        }

        for (const auto& [id, note] : g_noteMap) {
            file << id << '\t' << EscapeNote(note) << '\n';
        }
        file.close();
        BackUpPortraitFile("notes.txt");
    }

    void OnWebSetNote(const char* a_payload)
    {
        const std::string id = ExtractJsonStringField(a_payload, "id");
        if (id.empty() || id.find_first_of("\t\r\n") != std::string::npos) {
            logger::warn("DovahHub: note save rejected because the id was missing or malformed");
            return;
        }
        std::string note = ExtractJsonStringField(a_payload, "note");
        if (note.size() > kMaxNoteBytes) {
            note.resize(kMaxNoteBytes);
        }

        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([id, note, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            LoadNotes();
            if (note.empty()) {
                g_noteMap.erase(id);
            } else {
                g_noteMap[id] = note;
            }
            SaveNotes();
            logger::info("DovahHub: note saved for {}", id);
        });
    }


    // Per-person choices: `id<TAB>rank<TAB>excluded` lines in ranks.txt (rank may be empty;
    // excluded is 1 or 0), kept and backed up like notes.txt.
    bool IsRelationshipRankName(std::string_view a_rank)
    {
        for (const char* name : { "Lover", "Ally", "Confidant", "Friend", "Acquaintance", "Rival", "Foe", "Enemy", "Archnemesis" }) {
            if (a_rank == name) {
                return true;
            }
        }
        return false;
    }

    // A custom rank name: 1-40 bytes, no control characters, not a game rank or filter name.
    bool IsValidCustomRankName(std::string_view a_rank)
    {
        if (a_rank.empty() || a_rank.size() > 40 || a_rank.front() == '#' || a_rank.front() == ' ' || a_rank.back() == ' ' ||
            IsRelationshipRankName(a_rank)) {
            return false;
        }
        if (std::ranges::any_of(a_rank, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; })) {
            return false;
        }
        std::string lowered(a_rank);
        std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return lowered != "all" && lowered != "other" && lowered != "hidden";
    }

    bool IsKnownRank(std::string_view a_rank)
    {
        return IsRelationshipRankName(a_rank) || std::ranges::find(g_customRanks, a_rank) != g_customRanks.end();
    }

    void SavePersonPrefs();

    void LoadPersonPrefs()
    {
        g_personPrefs.clear();
        g_customRanks.clear();
        g_rankOrder.clear();
        std::istringstream file(SaveChoices().ranks);
        std::string line;
        std::vector<std::pair<std::string, PersonPrefs>> people;
        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            const auto tab = line.find('\t');
            if (tab == std::string::npos || tab == 0) {
                continue;
            }
            const auto tab2 = line.find('\t', tab + 1);
            PersonPrefs prefs;
            prefs.rank = line.substr(tab + 1, tab2 == std::string::npos ? std::string::npos : tab2 - tab - 1);
            prefs.excluded = tab2 != std::string::npos && line.substr(tab2 + 1) == "1";
            if (line.compare(0, tab, "#rank") == 0) {
                if (std::ranges::find(g_rankOrder, prefs.rank) != g_rankOrder.end()) {
                    continue;
                }
                if (IsValidCustomRankName(prefs.rank)) {
                    g_customRanks.push_back(prefs.rank);
                    g_rankOrder.push_back(prefs.rank);
                } else if (IsRelationshipRankName(prefs.rank)) {
                    g_rankOrder.push_back(prefs.rank);
                }
                continue;
            }
            people.emplace_back(line.substr(0, tab), std::move(prefs));
        }
        for (auto& [id, prefs] : people) {
            if (!IsKnownRank(prefs.rank)) {
                prefs.rank.clear();
            }
            if (!prefs.rank.empty() || prefs.excluded) {
                g_personPrefs[id] = std::move(prefs);
            }
        }
        // DHUB-128: a save whose order lost a built-in rank (Lover) gets it back, kept from now on.
        if (const auto added = DovahHub::PeopleRoles::RepairRankOrder(g_rankOrder); !added.empty()) {
            std::string names;
            for (const auto& rank : added) names += (names.empty() ? "" : ", ") + rank;
            logger::warn("DovahHub: rank order repaired: {} put back (a custom rank never replaces the game's)", names);
            SavePersonPrefs();
        }
    }

    void SavePersonPrefs()
    {
        std::ostringstream file;
        for (const auto& name : g_rankOrder.empty() ? g_customRanks : g_rankOrder) {
            file << "#rank\t" << name << "\t0\n";
        }
        for (const auto& [id, prefs] : g_personPrefs) {
            file << id << '\t' << prefs.rank << '\t' << (prefs.excluded ? '1' : '0') << '\n';
        }
        const std::lock_guard lock{ g_saveChoicesMutex };
        g_saveRanks = file.str();
    }

    // Page: {id, rank} (rank "" goes back to the game's own) and/or
    // {id, excluded}. Fields not sent are left as they are.
    void OnWebSetPersonPrefs(const char* a_payload)
    {
        const std::string id = ExtractJsonStringField(a_payload, "id");
        const bool hasRank = std::string_view(a_payload ? a_payload : "").find("\"rank\"") != std::string_view::npos;
        const std::string rank = ExtractJsonStringField(a_payload, "rank");
        const bool hasExcluded = std::string_view(a_payload ? a_payload : "").find("\"excluded\"") != std::string_view::npos;
        const bool excluded = ExtractJsonBoolField(a_payload, "excluded", false);
        // DHUB-128: where the save came from: a click, a key, a controller press, or the page on its own.
        std::string source = ExtractJsonStringField(a_payload, "source");
        if (source != "click" && source != "keyboard" && source != "controller" && source != "page") source = "unknown";
        if (id.empty() || id.front() == '#' || id.find_first_of("\t\r\n") != std::string::npos ||
            (!rank.empty() && !IsRelationshipRankName(rank) && !IsValidCustomRankName(rank))) {
            logger::warn("DovahHub: person choice rejected (id or rank malformed)");
            return;
        }
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([id, hasRank, rank, hasExcluded, excluded, generation, source]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            LoadPersonPrefs();
            if (hasRank && !rank.empty() && !IsKnownRank(rank)) {
                logger::warn("DovahHub: {}: relationship '{}' is not a rank (yet); ignored", id, rank);
                return;
            }
            auto prefs = g_personPrefs[id];
            if (hasRank) {
                prefs.rank = rank;
            }
            if (hasExcluded) {
                prefs.excluded = excluded;
            }
            if (prefs.rank.empty() && !prefs.excluded) {
                g_personPrefs.erase(id);
            } else {
                g_personPrefs[id] = prefs;
            }
            SavePersonPrefs();
            logger::info("DovahHub: {}: relationship {}, {} (from {})", id, prefs.rank.empty() ? "the game's own" : prefs.rank,
                         prefs.excluded ? "excluded" : "listed", source);
        });
    }

    // Page: {names: "A\nB"}, the whole rank order, highest first (custom names and game ranks).
    // Anyone given a name that's no longer listed goes back to the default.
    void OnWebSetCustomRanks(const char* a_payload)
    {
        const std::string joined = ExtractJsonStringField(a_payload, "names");
        std::vector<std::string> order;
        std::vector<std::string> names;
        std::size_t start = 0;
        while (start <= joined.size()) {
            const auto stop = (std::min)(joined.find('\n', start), joined.size());
            const std::string name = joined.substr(start, stop - start);
            start = stop + 1;
            if (std::ranges::find(order, name) != order.end()) {
                continue;
            }
            if (IsValidCustomRankName(name) && names.size() < 32) {
                names.push_back(name);
                order.push_back(name);
            } else if (IsRelationshipRankName(name)) {
                order.push_back(name);
            }
        }
        // DHUB-128: a new order never drops one of the game's ranks.
        if (const auto added = DovahHub::PeopleRoles::RepairRankOrder(order); !added.empty()) {
            logger::warn("DovahHub: the page's rank order left out {} game rank(s); kept", added.size());
        }
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([names, order, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            LoadPersonPrefs();
            g_customRanks = names;
            g_rankOrder = order;
            std::size_t cleared = 0;
            for (auto it = g_personPrefs.begin(); it != g_personPrefs.end();) {
                if (!it->second.rank.empty() && !IsKnownRank(it->second.rank)) {
                    it->second.rank.clear();
                    ++cleared;
                }
                it = it->second.rank.empty() && !it->second.excluded ? g_personPrefs.erase(it) : std::next(it);
            }
            SavePersonPrefs();
            logger::info("DovahHub: rank order now {} rank(s), {} of them yours ({} person choice(s) back to the default)",
                         g_rankOrder.size(), g_customRanks.size(), cleared);
        });
    }

    void RefreshCompanions(Host::View::ViewHandle view);
    void RefreshPeople(Host::View::ViewHandle view);
    void RefreshFamily(Host::View::ViewHandle view);

    void ImportPortrait(const std::string& companionId, const std::wstring& sourcePath)
    {
        if (sourcePath.empty()) {
            logger::info("DovahHub: portrait picker cancelled");
            return;
        }

        namespace fs = std::filesystem;
        const fs::path source(sourcePath);
        std::error_code ec;
        if (!fs::exists(source, ec) || ec) {
            logger::error("DovahHub: portrait import failed because the source file does not exist");
            return;
        }

        std::string extension = source.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        if (extension != ".png" && extension != ".jpg" && extension != ".jpeg") {
            logger::error("DovahHub: portrait import failed because the file type is not supported");
            return;
        }

        const fs::path portraitDir = GetPortraitDirectory();
        fs::create_directories(portraitDir, ec);
        if (ec) {
            logger::error("DovahHub: portrait import failed because the portrait directory could not be created");
            return;
        }

        const std::string filename = SanitizeFilenameComponent(companionId) + extension;
        fs::copy_file(source, portraitDir / filename, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            logger::error("DovahHub: portrait import failed while copying the file");
            return;
        }
        BackUpPortraitFile(filename);

        logger::info("DovahHub: portrait imported for {}", companionId);

        LoadPortraitMetadata();
        g_portraitMap[companionId] = filename;
        SavePortraitMetadata();
        logger::info("DovahHub: portrait mapping saved");

        if (g_viewApi && g_viewApi->IsValid(g_view)) {
            RefreshCompanions(g_view);
            RefreshPeople(g_view);
            RefreshFamily(g_view);
        }
    }

    void RemovePortrait(const std::string& companionId)
    {
        LoadPortraitMetadata();
        const auto it = g_portraitMap.find(companionId);
        if (it == g_portraitMap.end()) {
            logger::info("DovahHub: portrait remove requested but no mapping existed for {}", companionId);
            return;
        }

        std::error_code ec;
        if (SafePortraitName(it->second)) std::filesystem::remove(GetPortraitDirectory() / it->second, ec);  // DHUB-179

        g_portraitMap.erase(it);
        SavePortraitMetadata();
        logger::info("DovahHub: portrait removed for {}", companionId);

        if (g_viewApi && g_viewApi->IsValid(g_view)) {
            RefreshCompanions(g_view);
            RefreshPeople(g_view);
            RefreshFamily(g_view);
        }
    }

    // Own thread so the game keeps running while the OS dialog is open. Only the chosen path
    // (empty on cancel) crosses back, as one AddTask; the real work stays on the main thread.
    void OpenPortraitPicker(std::string companionId)
    {
        bool expected = false;
        if (!g_portraitPickerOpen.compare_exchange_strong(expected, true)) {
            logger::info("DovahHub: portrait picker already open, ignoring request");
            return;
        }

        logger::info("DovahHub: portrait picker opened");

        const auto generation = g_characterGeneration.load();
        std::thread([companionId = std::move(companionId), generation]() mutable {
            std::wstring chosenPath;
            const HRESULT coInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (SUCCEEDED(coInit) || coInit == RPC_E_CHANGED_MODE) {
                IFileOpenDialog* dialog = nullptr;
                if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                        IID_IFileOpenDialog, reinterpret_cast<void**>(&dialog)))) {
                    static COMDLG_FILTERSPEC filters[] = {
                        { L"Image files (*.png, *.jpg, *.jpeg)", L"*.png;*.jpg;*.jpeg" }
                    };
                    dialog->SetFileTypes(1, filters);
                    dialog->SetTitle(L"Select Companion Portrait");

                    if (SUCCEEDED(dialog->Show(nullptr))) {
                        IShellItem* item = nullptr;
                        if (SUCCEEDED(dialog->GetResult(&item))) {
                            PWSTR path = nullptr;
                            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                                chosenPath = path;
                                CoTaskMemFree(path);
                            }
                            item->Release();
                        }
                    }
                    dialog->Release();
                }
                if (SUCCEEDED(coInit)) {
                    CoUninitialize();
                }
            }

            DovahHub::GameThread::Defer([companionId = std::move(companionId), chosenPath, generation]() {
                g_portraitPickerOpen.store(false);
                if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                ImportPortrait(companionId, chosenPath);
            });
        }).detach();
    }

    void OnWebSetPortrait(const char* a_payload)
    {
        const std::string id = ExtractJsonStringField(a_payload, "id");
        if (id.empty()) {
            logger::warn("DovahHub: set-portrait request had no companion id");
            return;
        }
        logger::info("DovahHub: portrait picker requested for {}", id);
        OpenPortraitPicker(id);
    }

    void OnWebRemovePortrait(const char* a_payload)
    {
        const std::string id = ExtractJsonStringField(a_payload, "id");
        if (id.empty()) {
            logger::warn("DovahHub: remove-portrait request had no companion id");
            return;
        }
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([id, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            RemovePortrait(id);
        });
    }

