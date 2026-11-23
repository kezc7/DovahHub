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
    // DHUB-100: the Now snapshot for browsers (hub/Now.inc).
    namespace NowImpl
    {
        void Tick();
        void Reset();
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

    std::string ResolvePlayerName()
    {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return "Unknown";
        }

        const auto* name = player->GetName();
        if (!name || *name == '\0') {
            return "Unknown";
        }

        return name;
    }

    // In-game clock and date from RE::Calendar, shared by the bottom-bar
    // player summary and the Loot history so both word them the same way.
    std::string FormatGameClock(float hour)
    {
        if (!std::isfinite(hour) || hour < 0.0f) {
            return {};
        }
        const auto totalMinutes = static_cast<int>(hour * 60.0f) % (24 * 60);
        const int hours24 = totalMinutes / 60;
        const int minutes = totalMinutes % 60;
        const int hours12 = hours24 % 12 == 0 ? 12 : hours24 % 12;
        char buffer[16]{};
        std::snprintf(buffer, sizeof(buffer), "%d:%02d %s", hours12, minutes, hours24 < 12 ? "AM" : "PM");
        return buffer;
    }

    // The game's localised GMST string, or the fallback. Checked on purpose: CommonLib's
    // Calendar::GetMonthName and GetOrdinalSuffix dereference the same lookups unchecked.
    std::string GameSettingString(const char* name, const char* fallback)
    {
        auto* gmst = RE::GameSettingCollection::GetSingleton();
        auto* setting = gmst ? gmst->GetSetting(name) : nullptr;
        if (setting && setting->GetType() == RE::Setting::Type::kString) {
            if (const char* value = setting->GetString(); value && value[0] != '\0') {
                return value;
            }
        }
        return fallback;
    }

    std::string FormatGameDateFields(std::uint32_t a_dayOfWeek, std::uint32_t a_month, int a_day);

    // e.g. "Morndas, 17th of Last Seed". Day of week follows RE::Calendar's
    // own rule (whole days passed, mod 7, Sundas first).
    std::string FormatGameDate(const RE::Calendar& calendar)
    {
        return FormatGameDateFields(calendar.GetDayOfWeek() % 7, calendar.GetMonth() % 12, static_cast<int>(calendar.GetDay()));
    }

    // The date a_days (days passed, as the calendar counts them) fell on: counted back from today,
    // with the game's month lengths.
    std::string FormatGameDateOfDays(const RE::Calendar& calendar, double a_days)
    {
        static constexpr int kMonthDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        const auto back = static_cast<int>(std::floor(calendar.GetDaysPassed()) - std::floor(a_days));
        int month = static_cast<int>(calendar.GetMonth() % 12);
        int day = static_cast<int>(calendar.GetDay());
        for (int i = 0; i < back && i < 400 * 365; ++i) {
            if (--day < 1) {
                month = (month + 11) % 12;
                day = kMonthDays[month];
            }
        }
        const int dayOfWeek = ((static_cast<int>(calendar.GetDayOfWeek() % 7) - back) % 7 + 7) % 7;
        return FormatGameDateFields(static_cast<std::uint32_t>(dayOfWeek), static_cast<std::uint32_t>(month), day);
    }

    std::string FormatGameDateFields(std::uint32_t a_dayOfWeek, std::uint32_t a_month, int a_day)
    {
        static constexpr const char* kDays[7][2] = {
            { "sDaySunday", "Sundas" }, { "sDayMonday", "Morndas" }, { "sDayTuesday", "Tirdas" },
            { "sDayWednesday", "Middas" }, { "sDayThursday", "Turdas" }, { "sDayFriday", "Fredas" },
            { "sDaySaturday", "Loredas" }
        };
        static constexpr const char* kMonths[12][2] = {
            { "sMonthJanuary", "Morning Star" }, { "sMonthFebruary", "Sun's Dawn" }, { "sMonthMarch", "First Seed" },
            { "sMonthApril", "Rain's Hand" }, { "sMonthMay", "Second Seed" }, { "sMonthJune", "Midyear" },
            { "sMonthJuly", "Sun's Height" }, { "sMonthAugust", "Last Seed" }, { "sMonthSeptember", "Hearthfire" },
            { "sMonthOctober", "Frostfall" }, { "sMonthNovember", "Sun's Dusk" }, { "sMonthDecember", "Evening Star" }
        };

        const auto dayOfWeek = a_dayOfWeek % 7;
        const auto month = a_month % 12;
        const int day = a_day;
        const char* suffixSetting = "sDefaultOrdSuffix";
        const char* suffixFallback = "th";
        if (day == 1 || day == 21 || day == 31) {
            suffixSetting = "sFirstOrdSuffix";
            suffixFallback = "st";
        } else if (day == 2 || day == 22) {
            suffixSetting = "sSecondOrdSuffix";
            suffixFallback = "nd";
        } else if (day == 3 || day == 23) {
            suffixSetting = "sThirdOrdSuffix";
            suffixFallback = "rd";
        }

        return GameSettingString(kDays[dayOfWeek][0], kDays[dayOfWeek][1]) + ", " + std::to_string(day) +
               GameSettingString(suffixSetting, suffixFallback) + " of " +
               GameSettingString(kMonths[month][0], kMonths[month][1]);
    }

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

    // Hard-coded match to vanilla's inventory categories: Weapons, Apparel, Potions (poisons
    // included), Scrolls, Food, Ingredients, Books, Keys, then Misc. Only used to order the
    // snapshot sent to the page.
    int InventoryCategoryRank(RE::TESBoundObject* object)
    {
        if (!object) {
            return 8;
        }

        switch (object->GetFormType()) {
        case RE::FormType::Weapon:
        case RE::FormType::Ammo:  // arrows and bolts sit under Weapons in the game's menu
            return 0;
        case RE::FormType::Armor:
            return 1;
        case RE::FormType::AlchemyItem:
            if (const auto* alchemy = object->As<RE::AlchemyItem>(); alchemy && alchemy->IsFood()) {
                return 4;
            }
            return 2;
        case RE::FormType::Scroll:
            return 3;
        case RE::FormType::Ingredient:
            return 5;
        case RE::FormType::Book:
        case RE::FormType::Note:
            return 6;
        case RE::FormType::KeyMaster:
            return 7;
        default:
            return 8;
        }
    }

    // Labels matching the ranks returned by InventoryCategoryRank above.
    // Kept as a fixed lookup, not a generic category registry.
    const char* InventoryCategoryLabel(int categoryRank)
    {
        switch (categoryRank) {
        case 0:
            return "Weapons";
        case 1:
            return "Apparel";
        case 2:
            return "Potions";
        case 3:
            return "Scrolls";
        case 4:
            return "Food";
        case 5:
            return "Ingredients";
        case 6:
            return "Books";
        case 7:
            return "Keys";
        default:
            return "Misc";
        }
    }

