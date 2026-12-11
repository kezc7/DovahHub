    // --- Library. Every book, journal and note the player has read, from the game's own "has
    // been read" flag (kept in the save), so older reading counts and nothing needs to be
    // carried. Spell tomes are left out. Text is only read from disk when the page asks. ---
    struct LibraryBook
    {
        RE::FormID formId = 0;
        std::string name;
        std::string category; // Books, Skill Books, Recipes, Journals or Notes
        std::string skill;
        std::string source;
        const char* museum = nullptr;  // Legacy museum state, if marked
    };

    // Skyrim has no journal flag; its journals and diaries are books (or
    // notes) named that way, so the name decides.
    bool IsJournalName(std::string name)
    {
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name.find("journal") != std::string::npos || name.find("diary") != std::string::npos;
    }

    // Recipes are named that way too ("Baking Recipe: ...", "Recipe - ..."); no flag marks them.
    bool IsRecipeName(std::string name)
    {
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name.find("recipe") != std::string::npos;
    }

    // Skyrim marks no note as a note (every one in Skyrim.esm is typed book/tome, so IsNoteScroll()
    // never matches). Notes and journals are told apart by model instead (note01.nif,
    // notetornpaper.nif, journallowpoly01.nif under clutter/books).
    std::string LibraryModelName(RE::TESObjectBOOK* book)
    {
        const char* path = book ? book->GetModel() : nullptr;
        std::string name = path ? path : "";
        if (const auto slash = name.find_last_of("\\/"); slash != std::string::npos) {
            name.erase(0, slash + 1);
        }
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name;
    }

    // Some quest books name an alias ("<Alias=Husband>'s Journal"). There's no quest-instance
    // context here, but the alias key itself makes a readable title.
    std::string LibraryDisplayName(std::string_view a_name)
    {
        constexpr std::string_view prefix = "<Alias=";
        if (a_name.find(prefix) == std::string_view::npos) {
            return std::string(a_name);
        }

        std::string result;
        std::size_t cursor = 0;
        while (cursor < a_name.size()) {
            const auto aliasStart = a_name.find(prefix, cursor);
            if (aliasStart == std::string_view::npos) {
                result.append(a_name.substr(cursor));
                break;
            }
            const auto nameStart = aliasStart + prefix.size();
            const auto aliasEnd = a_name.find('>', nameStart);
            if (aliasEnd == std::string_view::npos || aliasEnd == nameStart) {
                result.append(a_name.substr(cursor));
                break;
            }
            result.append(a_name.substr(cursor, aliasStart - cursor));
            result.append(a_name.substr(nameStart, aliasEnd - nameStart));
            cursor = aliasEnd + 1;
        }
        return result;
    }

    RE::TESObjectBOOK* LibraryBookFor(RE::FormID formId)
    {
        auto* book = RE::TESForm::LookupByID<RE::TESObjectBOOK>(formId);
        if (!book || !book->IsRead() || book->TeachesSpell()) {
            return nullptr;
        }
        return book;
    }

    void RefreshLibrary(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: library send failed because the Meridian view is invalid");
            return;
        }
        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!dataHandler) {
            logger::error("DovahHub: library send failed because the data handler is unavailable");
            return;
        }

        // Some books exist twice under one name (skill copy and plain copy); list them once, skill copy
        // first. Notes are often all called "Note", so those are kept.
        std::vector<LibraryBook> books;
        std::unordered_map<std::string, std::size_t> byName;
        const auto museum = BuildMuseumStates();
        for (auto* book : dataHandler->GetFormArray<RE::TESObjectBOOK>()) {
            if (!book || book->IsDeleted() || !book->IsRead() || book->TeachesSpell()) {
                continue;
            }
            const char* fullName = book->GetName();
            if (!fullName || !*fullName) {
                continue;
            }
            LibraryBook entry;
            entry.formId = book->GetFormID();
            entry.name = LibraryDisplayName(fullName);
            const char* skill = book->TeachesSkill() ? SkillName(book->GetSkill()) : nullptr;
            if (skill) {
                entry.category = "Skill Books";
                entry.skill = skill;
            } else if (IsRecipeName(entry.name)) {
                entry.category = "Recipes";
            } else if (const auto model = LibraryModelName(book);
                       IsJournalName(entry.name) || model.find("journal") != std::string::npos) {
                entry.category = "Journals";
            } else if (book->IsNoteScroll() || model.rfind("note", 0) == 0 || model.find("letter") != std::string::npos) {
                entry.category = "Notes";
            } else {
                entry.category = "Books";
            }
            if (auto* file = book->GetFile(0)) {
                entry.source = std::string(file->GetFilename());
            }
            if (const auto state = museum.find(entry.formId); state != museum.end()) {
                entry.museum = state->second;
            }
            if (entry.category != "Notes") {
                if (const auto it = byName.find(entry.name); it != byName.end()) {
                    // One row per name: it keeps a museum mark either copy has.
                    const char* mark = books[it->second].museum ? books[it->second].museum : entry.museum;
                    if (skill && books[it->second].category != "Skill Books") {
                        books[it->second] = std::move(entry);
                    }
                    books[it->second].museum = mark;
                    continue;
                }
                byName.emplace(entry.name, books.size());
            }
            books.push_back(std::move(entry));
        }

        std::string script = "window.dovahhubSetLibrary({\"books\":[";
        for (std::size_t i = 0; i < books.size(); ++i) {
            const auto& book = books[i];
            if (i) {
                script.push_back(',');
            }
            script += "{\"formId\":" + EscapeJavaScriptString(std::to_string(book.formId));
            script += ",\"name\":" + EscapeJavaScriptString(book.name);
            script += ",\"category\":" + EscapeJavaScriptString(book.category);
            script += ",\"skill\":" + EscapeJavaScriptString(book.skill);
            script += ",\"source\":" + EscapeJavaScriptString(book.source);
            script += ",\"museum\":" + (book.museum ? EscapeJavaScriptString(book.museum) : std::string("null"));
            script += '}';
        }
        script += "]";
        {
            // A module's own entries, for the Keepsakes shelf.
            nlohmann::json entries = nlohmann::json::array();
            const std::lock_guard lock{ g_moduleLibraryMutex };
            for (const auto& entry : g_moduleLibrary) {
                entries.push_back({ { "module", entry.module }, { "key", entry.key }, { "title", entry.title }, { "kind", entry.kind }, { "days", entry.days } });
            }
            script += ",\"keepsakes\":" + entries.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        }
        script += "});";

        logger::info("DovahHub: library resolved with {} read books", books.size());
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: library send failed because Meridian rejected the dispatch");
        }
    }

    // {formId, action}: "text" returns the text for the preview; "read" closes the menu and opens
    // the game's book screen, like Inventory's Read. Only books already read are accepted.
    void OnWebLibraryAction(const char* a_payload)
    {
        const std::string formIdText = ExtractJsonStringField(a_payload, "formId");
        const std::string action = ExtractJsonStringField(a_payload, "action");
        RE::FormID formId = 0;
        const auto [end, error] = std::from_chars(formIdText.data(), formIdText.data() + formIdText.size(), formId);
        if (error != std::errc{} || end != formIdText.data() + formIdText.size() || formId == 0 || (action != "text" && action != "read")) {
            logger::warn("DovahHub: library action rejected because the payload was malformed");
            return;
        }

        DovahHub::GameThread::Defer([formId, action]() {
            auto* book = LibraryBookFor(formId);
            if (!book) {
                logger::warn("DovahHub: library {} on {:08X} refused because it is not a read book", action, formId);
                return;
            }
            if (action == "text") {
                const std::string text = DescriptionOf(book, book);
                const std::string script = "window.dovahhubSetLibraryText({\"formId\":" + EscapeJavaScriptString(std::to_string(formId)) +
                                           ",\"text\":" + EscapeJavaScriptString(text) + "});";
                if (!g_viewApi || !g_viewApi->IsValid(g_view) || !g_viewApi->ExecuteJavaScript(g_view, script.c_str())) {
                    logger::error("DovahHub: library text send failed for {:08X}", formId);
                }
                return;
            }

            auto* ui = RE::UI::GetSingleton();
            if (!g_isOpen || g_closePending || !ui || ui->IsMenuOpen(RE::BookMenu::MENU_NAME)) {
                logger::info("DovahHub: library read ignored outside the open view or while a book is open");
                return;
            }
            logger::info("DovahHub: library read requested for {:08X}", formId);
            CloseView();
            const auto token = g_libraryBookReturn.Begin(formId);
            DovahHub::GameThread::Defer([formId, token]() {
                if (!g_libraryBookReturn.Matches(token)) return;
                auto* book = LibraryBookFor(formId);
                auto* ui = RE::UI::GetSingleton();
                if (!book || !ui || ui->IsMenuOpen(RE::BookMenu::MENU_NAME)) {
                    logger::warn("DovahHub: library read {:08X} skipped because the book/menu was unavailable", formId);
                    DovahHub::GameThread::Defer([token]() {
                        if (g_libraryBookReturn.Matches(token)) g_libraryBookReturn.Cancel();
                    });
                    return;
                }
                RE::BookMenu::OpenMenuFromBaseForm(book);
                logger::info("DovahHub: book menu opened from the library for {:08X}", formId);
            });
        });
    }

    // a_screen: "container", "barter" or "crafting" when we open in place of a game menu. The page
    // switches to that screen before it's shown, a_first sends its data first, and other tabs
    // aren't refreshed (they can't be reached from there, and resending everything made the main
    // page flash up). The next normal open refreshes everything.
    // Everything the menu shows, sent fresh: on opening, and when a browser connects. Game thread.
    void RefreshEverything(Host::View::ViewHandle view)
    {
        LogPlayerExtraLock("open (before refreshes)");
        // Notes (People, plus location and quest notes) and portraits are read from disk once here;
        // after that our own saves keep them current.
        LoadNotes();
        LoadPersonPrefs();
        LoadPortraitMetadata();
        std::optional<InventoryMap> inventory;
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            inventory.emplace(player->GetInventory());
        }
        const InventoryMap* shared = inventory ? &*inventory : nullptr;
        LogPlayerExtraLock("inventory read");
        RefreshPlayerName(view, shared);
        LogPlayerExtraLock("RefreshPlayerName");
        // Only installed modules.
        if (ModuleOn(Module::Inventory)) {
            RefreshInventory(view, shared);
            LogPlayerExtraLock("RefreshInventory");
        }
        if (ModuleOn(Module::Magic)) {
            RefreshSpells(view);
            LogPlayerExtraLock("RefreshSpells");
        }
        if (ModuleOn(Module::Map)) {
            RefreshMap(view);
            LogPlayerExtraLock("RefreshMap");
        }
        if (ModuleOn(Module::Quests)) {
            RefreshQuests(view);
            LogPlayerExtraLock("RefreshQuests");
        }
        RefreshCompanions(view);
        LogPlayerExtraLock("RefreshCompanions");
        RefreshPeople(view);
        LogPlayerExtraLock("RefreshPeople");
        RefreshFamily(view);
        RefreshLoot(view, shared);
        LogPlayerExtraLock("RefreshLoot");
        RefreshCharacter(view, shared);
        LogPlayerExtraLock("RefreshCharacter");
        RefreshBestiary(view);
        RefreshStats(view);
        RefreshLibrary(view);
        if (ModuleOn(Module::Crafting)) {
            RefreshAlchemy(view, shared);
        }
        RefreshJourney(view);
        if (ModuleOn(Module::Skills)) {
            RefreshSkills(view);
            LogPlayerExtraLock("RefreshSkills");
        }
        if (ModuleOn(Module::Crafting)) {
            RefreshCrafting(view);
        }
        RefreshSettings(view, "");
        LogPlayerExtraLock("RefreshSettings");
        // Read the player wardrobe on every open; reading it only on tab entry kept whatever the main
        // menu saw.
        SendPlayerOutfitState();
    }

    // A game is loaded and the player is in the world: not the main menu (where a host can open
    // pages before any game, and which comes back after quitting with no SKSE message), not a load.
    bool InGame()
    {
        auto* ui = RE::UI::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        return g_saveReady.load() && ui && player && player->GetParentCell() &&
               !ui->IsMenuOpen(RE::MainMenu::MENU_NAME) && !ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME);
    }

    // DHUB-139: what the last open sent the page, so a page the host loads again while DovahHub is open gets the same
    // open. Game thread.
    std::string g_openScreen;
    std::function<void(Host::View::ViewHandle)> g_openFirst;

    // True when the host gave focus (or already had it).
    bool OpenView(std::string_view a_screen = {}, std::function<void(Host::View::ViewHandle)> a_first = {})
    {
        logger::info("DovahHub: N/open request{}{}", a_screen.empty() ? "" : " for ", a_screen);

        if (!InGame()) {
            logger::info("DovahHub: open refused: no game loaded yet (main menu or loading)");
            return false;
        }

        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            logger::warn("DovahHub: open ignored because the PrismaUI view is invalid");
            return false;
        }

        if (g_isOpen || g_closePending) {
            logger::info("DovahHub: open ignored because the view is already open");
            return false;
        }

        // A manual open supersedes any older Library handoff.
        g_libraryBookReturn.Cancel();
        g_surfacesAllowed = true;
        {
            const std::string script = std::format("window.dovahhubOpening && window.dovahhubOpening({});",
                                                   EscapeJavaScriptString(std::string(a_screen)));
            g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        }
        const bool shown = g_viewApi->Show(g_view);
        logger::info("DovahHub: Show result ({})", shown ? "true" : "false");

        const auto focusResult = g_viewApi->TryFocus(
            g_view, Host::View::FocusMode::PauseGame);
        logger::info("DovahHub: focus result ({})",
                     static_cast<std::uint32_t>(focusResult));

        if (focusResult == Host::View::FocusResult::Granted ||
            focusResult == Host::View::FocusResult::AlreadyFocused) {
            g_isOpen = true;
            DovahHub::ModuleHost::SetOpen(true);
            g_openScreen = std::string(a_screen);
            g_openFirst = a_first;
            Host::Textures::Available("DovahHub opens");  // DHUB-224: asked at every open, logged when it changes
            g_viewApi->ExecuteJavaScript(g_view,"window.dovahhubStoryResume && window.dovahhubStoryResume();");
            logger::info("DovahHub: TEST view open");
            DovahHub::GameThread::Defer([]() { DovahHub::Together::Checkpoint(); });
            SetHudHiddenForDovahHub(true);
            DovahHub::GameThread::Defer([]() { StartNativeItem3D(); });
            const auto view = g_view;
            const auto generation = g_characterGeneration.load();
            if (!a_screen.empty()) {
                DovahHub::GameThread::Defer([view, first = std::move(a_first), screen = std::string(a_screen), generation]() {
                    if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                    if (first) {
                        first(view);
                    }
                    RefreshSettings(view, "");
                    RefreshPlayerName(view);
                    logger::info("DovahHub: opened for the {} screen; other tabs not refreshed", screen);
                });
                return true;
            }
            DovahHub::GameThread::Defer([view, generation]() {
                if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
                RefreshEverything(view);
            });
            return true;
        }
        g_surfacesAllowed = false;
        CloseOwnViews("DovahHub's page didn't get focus");  // DHUB-228: before the page hides
        const bool hidden = g_viewApi->Hide(g_view);
        logger::warn("DovahHub: focus failed; view hidden ({})",
                     hidden ? "true" : "false");
        return false;
    }

    // DHUB-139: a page the host loads again while DovahHub is open (Magelight loads a page it released when it's next
    // shown) gets the open again, as OpenView sent it: the screen (the pad's poll back on, an add-on tab told it's
    // shown), the story resumed, and the open's refresh. Settings, modules and the player's name came with the
    // first-load calls just before. Game thread.
    void ReplayOpen(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_isOpen || g_closePending) {
            return;
        }
        const std::string script = std::format("window.dovahhubOpening && window.dovahhubOpening({});", EscapeJavaScriptString(g_openScreen));
        g_viewApi->ExecuteJavaScript(view, script.c_str());
        g_viewApi->ExecuteJavaScript(view, "window.dovahhubStoryResume && window.dovahhubStoryResume();");
        if (!g_saveReady.load()) {
            return;
        }
        if (!g_openScreen.empty()) {
            if (g_openFirst) {
                g_openFirst(view);
            }
            logger::info("DovahHub: the page loaded again was opened for the {} screen again", g_openScreen);
            return;
        }
        RefreshEverything(view);
        logger::info("DovahHub: the page loaded again was opened again and refreshed");
    }

