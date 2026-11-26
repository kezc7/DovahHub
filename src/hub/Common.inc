    constexpr std::uint32_t kDefaultOpenScanCode = 0x31; // N
    constexpr std::uint32_t kEscapeScanCode = 0x01;

    // DHUB-195: the page's view, whether it's open and whether a save is ready are in src/HubView.cpp.
    using DovahHub::HubView::g_viewApi;
    using DovahHub::HubView::g_view;
    using DovahHub::HubView::g_isOpen;
    using DovahHub::HubView::g_saveReady;
    // The page is on screen somewhere: the in-game menu, or a browser connected to web access.
    bool PageShowing() { return g_isOpen || DovahHub::Web::Clients() > 0; }
    // The page may only show a 3D surface between the start of an open and the start of a close;
    // a late request could otherwise leave a model drawn over the game after closing.
    std::atomic<bool> g_surfacesAllowed{ false };
    bool g_closePending = false;
    std::atomic<bool> g_personBoxVisible{ false };
    DovahHub::LibraryBookReturn g_libraryBookReturn;
    std::atomic<std::uint64_t> g_obodyPresetRequest{ 0 };
    std::atomic<std::uint64_t> g_storyUiRequest{0};
    // Goes up on every save change, so work queued for the last character is dropped.
    // DHUB-192: the save epoch, kept by SaveLifecycle.h; the steps in hub/Lifecycle.inc move it on.
    std::atomic<std::uint64_t>& g_characterGeneration = DovahHub::SaveLifecycle::Lifecycle().Epoch();

    void ClearCharacterFileState();
    void RunSavePhase(DovahHub::SaveLifecycle::Phase a_phase);  // DHUB-192: hub/Lifecycle.inc
    // DHUB-91/92: loadouts (hub/Loadouts.inc), called from the co-save, the keys and the wardrobe's poll.
    namespace LoadoutsImpl
    {
        void Save(SKSE::SerializationInterface* a_intfc);
        void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
        void Revert();
        bool OnKey(std::uint32_t a_code);
        void Tick();
        void AfterLoad();  // a save loaded or a new game began: DovahWheel's slices (DHUB-93)
    }
    // DHUB-104..107: the Ledger (hub/Ledger.inc).
    namespace LedgerImpl
    {
        void Save(SKSE::SerializationInterface* a_intfc);
        void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
        void Revert();
        void AfterLoad();
        void Tick();
        void Register();
    }
    // DHUB-100: the Now snapshot for browsers. DHUB-195: in src/NowImpl.cpp, under the same name.
    namespace NowImpl = DovahHub::NowImpl;
    // DHUB-102: the remote action queue (hub/Remote.inc).
    namespace RemoteImpl
    {
        void Revert();
    }
    // DHUB-95..98: the Map's layers and the trail (hub/Atlas.inc).
    namespace AtlasImpl
    {
        void Save(SKSE::SerializationInterface* a_intfc);
        void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
        void Revert();
        void AfterLoad();
        void Tick();
        void NoteKill(RE::Actor* a_victim);  // DHUB-98
    }
    // This character's choices, kept in the co-save. Written by game-thread work (rank and wardrobe
    // saves from the page's tasks and the module API, which refuses other threads, and the legacy
    // import) and by the co-save load and revert callbacks; read by those and the save callback.
    // SKSE runs the co-save callbacks on the thread the game saves or loads on, which need not be
    // the game thread, so every access takes g_saveChoicesMutex.
    std::mutex g_saveChoicesMutex;
    std::string g_saveWardrobe = "{}";
    std::string g_saveRanks;
    // The last choices record that encoded (read from this save or written by the last save).
    std::string g_lastGoodChoices;
    DovahHub::CharacterChoices::State SaveChoices()
    {
        const std::lock_guard lock{ g_saveChoicesMutex };
        return { g_saveWardrobe, g_saveRanks };
    }
    void SetSaveWardrobe(std::string a_wardrobe)
    {
        const std::lock_guard lock{ g_saveChoicesMutex };
        g_saveWardrobe = std::move(a_wardrobe);
    }
    constexpr std::uint32_t kChoicesRecord = 'CHCS';
    constexpr std::size_t kMaxChoicesBytes = 4 * 1024 * 1024;

    // Native item-preview rendering. Both extensions are optional; without them the page shows
    // its own placeholder.
    Meridian::UI::RenderLayer::IRenderLayerAPI* g_renderLayerApi = nullptr;
    Meridian::UI::NifView::INifViewAPI* g_nifViewApi = nullptr;
    Meridian::UI::RenderLayer::SurfaceHandle g_previewSurface = Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE;

    // Second surface for the People page's live 3D portrait (Meridian.NifScene/4, optional).
    Meridian::UI::NifScene::INifSceneAPI4* g_nifSceneApi = nullptr;
    // Meridian.NifScene/5 (forked): item previews by form, so alternate textures (book covers
    // etc.) apply. Null on stock Meridian, where the preview falls back to the bare .nif.
    Meridian::UI::NifScene::INifSceneAPI5* g_nifSceneApi5 = nullptr;
    // Meridian.NifScene/6 (forked): save a surface to PNG, used for FaceGen portraits. Null elsewhere.
    Meridian::UI::NifScene::INifSceneAPI6* g_nifSceneApi6 = nullptr;
    Meridian::UI::RenderLayer::SurfaceHandle g_peopleSurface = Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE;

    // Controller support through Meridian.Input/1 (optional; without it the menu is
    // keyboard/mouse only) and the open controls. The keyboard key is read by the input sink on
    // the game thread, hence atomic; so is the controller combo, read from the game's gamepad events.
    bool g_openComboArmed = false;
    std::atomic<std::uint32_t> g_openScanCode{ kDefaultOpenScanCode };

    // Portrait metadata (id -> filename in the portrait directory), shared by Companions and
    // People. Loaded and saved only from the main-thread task queue.
    std::unordered_map<std::string, std::string> g_portraitMap;
    std::atomic<bool> g_portraitPickerOpen{ false };

    // Per-person notes (id -> text). Main-thread only, like the portraits.
    std::unordered_map<std::string, std::string> g_noteMap;
    // Player's own choices per person (the game is never changed): a relationship rank shown
    // instead of the game's, and people excluded from People and Relationships. Saved to
    // ranks.txt beside notes.txt.
    struct PersonPrefs
    {
        std::string rank;
        bool excluded = false;
    };
    std::unordered_map<std::string, PersonPrefs> g_personPrefs;
    // Custom rank names ("#rank<TAB>name" lines first in ranks.txt, so they're backed up with
    // the choices).
    std::vector<std::string> g_customRanks;
    // Rank order, highest first: the "#rank" lines in file order, game ranks among them.
    // Empty means the default: custom ranks above the game's ladder.
    std::vector<std::string> g_rankOrder;

    using DovahHub::JsEscape::EscapeJavaScriptString;

    // DHUB-185: a number for a script built by hand. std::to_string writes nan or inf for a broken value (a modded actor
    // value), which made the whole update a syntax error; those are 0 here, and finite numbers read as before.
    template <class T>
        requires std::is_floating_point_v<T>
    std::string JsNumber(T a_value)
    {
        return std::isfinite(a_value) ? std::to_string(a_value) : std::string("0");
    }

    // DHUB-191: call a page function with JSON arguments (PageBridge.h): the page runs it only if it has the function,
    // numbers that aren't finite arrive as null, and text that isn't valid UTF-8 can't throw. False when there is no
    // view or the name isn't a plain dotted identifier (logged).
    bool EmitToPage(std::string_view a_function, std::initializer_list<nlohmann::json> a_args)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) return false;
        const auto script = DovahHub::PageBridge::Call(a_function, a_args);
        if (script.empty()) {
            logger::warn("DovahHub: page call {} not sent: not a function name", std::string(a_function.substr(0, 64)));
            return false;
        }
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        return true;
    }



    // DHUB-195: the JSON text helpers for small flat payloads are in src/JsonText.cpp.
    using DovahHub::JsonText::FindJsonFieldValue;
    using DovahHub::JsonText::ExtractJsonStringField;
    using DovahHub::JsonText::ExtractJsonNumberField;
    using DovahHub::JsonText::ExtractJsonBoolField;

    using DovahHub::PeopleFacts::ResolvePlayerName;  // DHUB-195: src/PeopleFacts.cpp

    // DHUB-195: the game clock and dates are in src/GameClock.cpp.
    using DovahHub::GameClock::FormatGameClock;
    using DovahHub::GameClock::GameSettingString;
    using DovahHub::GameClock::FormatGameDate;
    using DovahHub::GameClock::FormatGameDateOfDays;
    using DovahHub::GameClock::FormatGameDateFields;

    // One inventory read shared by refreshes that run together (on open and after an action).
    // A refresh given none reads its own.
    using InventoryMap = RE::TESObjectREFR::InventoryItemMap;

    const InventoryMap& InventoryOf(RE::PlayerCharacter* player, const InventoryMap* shared, std::optional<InventoryMap>& own)
    {
        return shared ? *shared : own.emplace(player->GetInventory());
    }

    std::string JsonNumber(float value);  // defined with the character sheet below

    void RefreshPlayerName(Host::View::ViewHandle view, const InventoryMap* sharedInventory = nullptr)
    {
        logger::info("DovahHub: player name refresh requested");

        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            logger::error("DovahHub: player name send failed because the Meridian view is invalid");
            return;
        }

        const auto playerName = ResolvePlayerName();
        logger::info("DovahHub: player name resolved ({})", playerName);

        // Level and gold for the bottom bar, read only once the player is in the world (this also
        // runs at the main menu before any save loads).
        std::string level = "null";
        std::string gold = "null";
        std::string carry = "null";
        std::string time = "null";
        std::string date = "null";
        if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Is3DLoaded()) {
            level = std::to_string(player->GetLevel());
            // Not Actor::GetGoldAmount(): in this CommonLib it dereferences
            // BGSDefaultObjectManager::GetObject<TESObjectMISC>(kGold) unchecked, and that lookup returns
            // null on AE 1.6.1170, which crashed on open. Summing gold entries from GetInventory() is safe.
            std::int64_t goldCount = 0;
            std::optional<InventoryMap> ownInventory;
            for (const auto& [object, entry] : InventoryOf(player, sharedInventory, ownInventory)) {
                if (object && object->IsGold() && entry.first > 0) {
                    goldCount += entry.first;
                }
            }
            gold = std::to_string(goldCount);
            // Carried and maximum weight, the same actor values the Character tab shows.
            carry = "{\"current\":" + JsonNumber(player->GetActorValue(RE::ActorValue::kInventoryWeight)) +
                    ",\"max\":" + JsonNumber(player->GetActorValue(RE::ActorValue::kCarryWeight)) + "}";
            logger::info("DovahHub: player level {} and gold {} resolved", level, gold);
            if (auto* calendar = RE::Calendar::GetSingleton()) {
                time = EscapeJavaScriptString(FormatGameClock(calendar->GetHour()));
                date = EscapeJavaScriptString(FormatGameDate(*calendar));
            }
        }

        const auto script =
            std::string("window.dovahhubSetPlayer({\"name\":") +
            EscapeJavaScriptString(playerName) + ",\"level\":" + level + ",\"carry\":" + carry + ",\"gold\":" + gold +
            ",\"time\":" + time + ",\"date\":" + date + "});";
        if (g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::info("DovahHub: player name sent to page");
        } else {
            logger::error("DovahHub: player name send failed because Meridian rejected the dispatch");
        }
    }

    // DHUB-195: the inventory categories are in src/ItemCategories.cpp.
    using DovahHub::ItemCategories::InventoryCategoryRank;
    using DovahHub::ItemCategories::InventoryCategoryLabel;

