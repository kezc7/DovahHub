    // --- Settings, in Data/SKSE/Plugins/DovahHub.ini: controller support, the controller open
    // combination (hold one control, press another) and the keyboard open key. Escape and the
    // controller's cancel always close. Only digital controls are offered for the combination. ---
    using InputControl = Host::Input::Control;

    struct DovahHubSettings
    {
        bool controllerEnabled = true;
        InputControl openModifier = InputControl::LeftShoulder;
        InputControl openButton = InputControl::South;
        std::uint32_t openScanCode = kDefaultOpenScanCode;
        std::string theme = "skyrim";
        std::string language = "en";
        std::string relationshipsLayout = "spotlight";
        // DHUB-230: the Wardrobe's Try it on after a try-on: before and after side by side, or the outfit only.
        std::string wardrobeBeforeAfter = "side";
        // Take over the crafting menu at "make things" stations. Off by default.
        bool craftingTakeover = false;
        // Which kinds of "make things" station are taken over (CraftStationType names). All by default.
        std::string takeoverStations = "forge,smelter,tanning,cooking,other";
        // Alchemy takeover test. Set by hand in DovahHub.ini only.
        bool alchemyProbe = false;
        bool containerTest = false;  // experimental
        bool barterTest = false;  // experimental
        bool improveTest = false;  // experimental
        bool alchemyScreen = false;  // experimental
        bool enchantTest = false;  // experimental
        bool giftTest = false;  // experimental
        // Legacy of the Dragonborn museum markers. Off by default.
        bool museumMarkers = false;
        // Count OStim Standalone encounters. On by default; does nothing without OStim.
        bool ostimEncounters = true;
        // Keep counting, but don't show the numbers on Relationships (for screenshots). Off by default.
        bool hideEncounterCounts = false;
        // Make portraits of people met since last time when People opens. On by default.
        bool autoPortraits = true;
        bool companionHud = false;
        // DHUB-221: how the Companion HUD looks and what it shows, the [CompanionHUD] section (CompanionHudModel.h).
        // Its switch stays companionHud above, [People] CompanionHUD.
        DovahHub::CompanionHudModel::Settings companionHudLook;
        bool peopleInventories = false;  // DHUB-125: [People] ShowInventories
        bool nativeItem3D = false;  // experimental
        // Copy a person's live 3D for full-body and loaded-head previews. On by default; 0 shows FaceGen heads
        // and portraits only, so a session can run with no live copies at all.
        bool liveBodyPreviews = true;
        // DHUB-224 to DHUB-228: [Preview] OwnViews, FreeBodyCopies, ViewBudgetMs (docs/OWN-PREVIEWS-DESIGN.md)
        bool ownViews = true;
        bool freeBodyCopies = true;
        float viewBudgetMs = 0.0f;
        bool pausedIdle = true;  // DHUB-231: [Preview] PausedIdle
        bool liveFaces = true;   // DHUB-229: [Preview] LiveFaces
        // DHUB-19: the light people previews are drawn in: neutral daylight (the default) or as the game lights it,
        // and a brightness for it (0.5 to 2).
        DovahHub::PreviewLight::Mode personLight = DovahHub::PreviewLight::Mode::Daylight;
        float personLightBrightness = DovahHub::PreviewLight::kDefaultBrightness;
        // DHUB-74 / DHUB-76: [Debug] bSelfTest (Settings > Diagnostics > Run self-test) and LockTracer. Both off by
        // default, so players never see them; written back under [Debug] so saving settings keeps them.
        DovahHub::DebugSettings::Values debug;
        // DovahHub in a web browser while the game runs. Off by default; the home network too.
        bool webAccess = false;
        std::uint16_t webPort = 8710;
        bool webNetwork = false;
        std::string webCode;  // six digits, for phones and tablets
        std::string webKey;   // DHUB-109: signs the browsers' pairing cookies; never shown
        std::string webDevices;  // DHUB-101: the paired devices (WebDevices.h), one line of JSON
        // Museum tab. Off by default.
        bool museumTab = false;
        // DHUB-213: [Features], the built-in features' switches (src/Features.h). A change applies at the next start;
        // what runs now is FeatureHost::Running().
        DovahHub::Features::Switches features;
    };

    // Theme: the Skyrim menu look in five highlight colours.
    bool IsKnownTheme(std::string_view theme)
    {
        return theme == "skyrim" || theme == "skyrim-red" || theme == "skyrim-pink" || theme == "skyrim-green" || theme == "skyrim-blue";
    }

    // The suite's language codes; modules are told DovahHub's (Core::LanguageCode, any thread).
    constexpr const char* kLanguageCodes[]{"en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko"};
    std::atomic<std::size_t> g_languageIndex{ 0 };

    bool IsKnownLanguage(std::string_view language)
    {
        return std::ranges::find(kLanguageCodes, language) != std::end(kLanguageCodes);
    }

    void NoteLanguage(std::string_view language)
    {
        const auto at = std::ranges::find(kLanguageCodes, language);
        g_languageIndex.store(at != std::end(kLanguageCodes) ? static_cast<std::size_t>(at - std::begin(kLanguageCodes)) : 0);
    }

    // Older theme names: plain colours keep their colour, everything else becomes the Skyrim look.
    std::string CurrentThemeName(std::string_view theme)
    {
        if (IsKnownTheme(theme)) return std::string(theme);
        if (theme == "plain-red") return "skyrim-red";
        if (theme == "plain-pink") return "skyrim-pink";
        if (theme == "plain-green") return "skyrim-green";
        if (theme == "plain-blue") return "skyrim-blue";
        return "skyrim";
    }

    // Relationships tab layout.
    bool IsKnownRelationshipsLayout(std::string_view layout)
    {
        return layout == "spotlight" || layout == "gallery" || layout == "circle";
    }

    // DHUB-230: the Wardrobe's before and after.
    bool IsKnownWardrobeBeforeAfter(std::string_view view)
    {
        return view == "side" || view == "outfit";
    }

    DovahHubSettings g_settings;
    // Copy of craftingTakeover for the menu sink.
    std::atomic_bool g_craftingTakeover{ false };
    // Station kinds ticked, as bits (kTakeoverKinds order).
    constexpr std::array<std::string_view, 5> kTakeoverKinds{ "forge", "smelter", "tanning", "cooking", "other" };
    std::atomic<std::uint32_t> g_takeoverStationMask{ 0x1F };

    // "forge,smelter" -> bits; unknown names are dropped.
    std::uint32_t TakeoverStationMask(std::string_view a_list)
    {
        std::uint32_t mask = 0;
        std::size_t start = 0;
        while (start <= a_list.size()) {
            const auto stop = (std::min)(a_list.find(',', start), a_list.size());
            const auto name = a_list.substr(start, stop - start);
            for (std::size_t i = 0; i < kTakeoverKinds.size(); ++i) {
                if (name == kTakeoverKinds[i]) {
                    mask |= 1u << i;
                }
            }
            start = stop + 1;
        }
        return mask;
    }

    std::string TakeoverStationList(std::uint32_t a_mask)
    {
        std::string list;
        for (std::size_t i = 0; i < kTakeoverKinds.size(); ++i) {
            if (a_mask & (1u << i)) {
                list += (list.empty() ? "" : ",") + std::string(kTakeoverKinds[i]);
            }
        }
        return list;
    }
    // Copy of alchemyProbe for the menu sink.
    std::atomic_bool g_alchemyProbe{ false };
    // ok | conflict | disabled | invalid | unavailable -- the live state of
    // the controller open shortcut, shown on the Settings page.
    const char* g_shortcutStatus = "unavailable";

    struct ControlName
    {
        InputControl control;
        const char* name; // the page helper's positional control names
    };

    constexpr ControlName kDigitalControls[] = {
        { InputControl::DpadUp, "dpadUp" },
        { InputControl::DpadDown, "dpadDown" },
        { InputControl::DpadLeft, "dpadLeft" },
        { InputControl::DpadRight, "dpadRight" },
        { InputControl::Start, "start" },
        { InputControl::Back, "back" },
        { InputControl::LeftThumb, "leftThumb" },
        { InputControl::RightThumb, "rightThumb" },
        { InputControl::LeftShoulder, "leftShoulder" },
        { InputControl::RightShoulder, "rightShoulder" },
        { InputControl::South, "south" },
        { InputControl::East, "east" },
        { InputControl::West, "west" },
        { InputControl::North, "north" }
    };

    const char* ControlToName(InputControl control)
    {
        for (const auto& entry : kDigitalControls) {
            if (entry.control == control) {
                return entry.name;
            }
        }
        return "none";
    }

    std::optional<InputControl> ControlFromName(std::string_view name)
    {
        for (const auto& entry : kDigitalControls) {
            if (name == entry.name) {
                return entry.control;
            }
        }
        return std::nullopt;
    }

    bool IsValidOpenChord(InputControl modifier, InputControl button)
    {
        return ControlFromName(ControlToName(modifier)) && ControlFromName(ControlToName(button)) && modifier != button;
    }

    // DHUB-253: LB + X, which the list of mod menus opens on by default.
    bool IsLbX(InputControl modifier, InputControl button)
    {
        return modifier == InputControl::LeftShoulder && button == InputControl::West;
    }

    // Letters, the number row and F1-F12, as DirectInput scan codes -- the
    // same codes the input sink compares against. Escape is never allowed.
    bool IsAllowedOpenScanCode(std::uint32_t code)
    {
        return (code >= 0x02 && code <= 0x0B) || // 1 .. 0
               (code >= 0x10 && code <= 0x19) || // Q .. P
               (code >= 0x1E && code <= 0x26) || // A .. L
               (code >= 0x2C && code <= 0x32) || // Z .. M
               (code >= 0x3B && code <= 0x44) || // F1 .. F10
               code == 0x57 || code == 0x58;     // F11, F12
    }

    // DHUB-195: GetSettingsPath is in src/PageFolders.cpp.
    std::string_view TrimSetting(std::string_view value)
    {
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) {
            value.remove_prefix(1);
        }
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) {
            value.remove_suffix(1);
        }
        return value;
    }

    // Missing file -> defaults. Unknown keys and bad values are skipped with a warning; a bad open
    // combination or key falls back to its default so the menu can always be opened.
    void LoadSettings()
    {
        DovahHubSettings loaded{};
        std::ifstream file(GetSettingsPath());
        if (!file.is_open()) {
            logger::info("DovahHub: no DovahHub.ini found; using default controls");
        } else {
            std::optional<InputControl> modifier;
            std::optional<InputControl> button;
            std::string line;
            // DHUB-221: every other key is matched by name wherever it sits, but [CompanionHUD]'s are read by section
            // (Scale, Show, Size...), so the same name elsewhere never moves the HUD and its keys never reach the rest.
            bool inCompanionHudLook = false;
            while (std::getline(file, line)) {
                const auto text = TrimSetting(line);
                if (text.empty() || text.front() == ';' || text.front() == '#' || text.front() == '[') {
                    if (!text.empty() && text.front() == '[') {
                        inCompanionHudLook = TrimSetting(text.substr(1, text.find(']') - 1)) == DovahHub::CompanionHudModel::kSection;
                    }
                    continue;
                }
                const auto equals = text.find('=');
                if (equals == std::string_view::npos) {
                    continue;
                }
                const auto key = TrimSetting(text.substr(0, equals));
                const auto value = TrimSetting(text.substr(equals + 1));
                if (inCompanionHudLook) {
                    std::vector<std::string> bad;
                    if (!DovahHub::CompanionHudModel::ReadSetting(loaded.companionHudLook, key, value, &bad)) {
                        logger::warn("DovahHub: DovahHub.ini [CompanionHUD] has no key {}; skipped", key);
                    } else if (!bad.empty()) {
                        logger::warn("DovahHub: DovahHub.ini [CompanionHUD] {}={} is out of range; using its default", key, value);
                    }
                    continue;
                }
                bool badFeature = false;
                if (DovahHub::Features::ReadKey(key, value, loaded.features, &badFeature)) {
                    if (badFeature) logger::warn("DovahHub: DovahHub.ini {} is not true or false; using its default", key);  // DHUB-233: Keepsakes' is off
                } else if (key == "ControllerEnabled") {
                    loaded.controllerEnabled = value == "true" || value == "1";
                } else if (key == "ControllerOpenModifier") {
                    modifier = ControlFromName(value);
                } else if (key == "ControllerOpenButton") {
                    button = ControlFromName(value);
                } else if (key.starts_with("Last")) {
                    for (const auto& stateKey : kViewStateKeys) {
                        if (key == stateKey.ini) {
                            g_viewState[stateKey.field] = CleanViewStateValue(std::string(value));
                        }
                    }
                } else if (key == "GiftTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.giftTest = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini GiftTest is not true or false; using false");
                    }
                } else if (key == "EnchantTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.enchantTest = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini EnchantTest is not true or false; using false");
                    }
                } else if (key == "AlchemyScreenTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.alchemyScreen = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini AlchemyScreenTest is not true or false; using false");
                    }
                } else if (key == "ImproveTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.improveTest = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini ImproveTest is not true or false; using false");
                    }
                } else if (key == "BarterTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.barterTest = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini BarterTest is not true or false; using false");
                    }
                } else if (key == "ContainerTest") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.containerTest = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini ContainerTest is not true or false; using false");
                    }
                } else if (key == "StationProbe" || key == "AlchemyProbe") {  // AlchemyProbe: older name
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.alchemyProbe = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini AlchemyProbe is not true or false; using false");
                    }
                } else if (key == "TakeOverStations") {
                    loaded.takeoverStations = TakeoverStationList(TakeoverStationMask(value));
                } else if (key == "TakeOver") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.craftingTakeover = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini TakeOver is not true or false; using false");
                    }
                } else if (key == "ShowMarkers") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.museumMarkers = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini ShowMarkers is not true or false; using false");
                    }
                } else if (key == "ShowTab") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.museumTab = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini ShowTab is not true or false; using false");
                    }
                } else if (key == "WebAccess" || key == "WebNetwork") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        (key == "WebAccess" ? loaded.webAccess : loaded.webNetwork) = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini {} is not true or false; using false", key);
                    }
                } else if (key == "WebPort") {
                    int port = 0;
                    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), port);
                    // DHUB-190: the whole value is the number; "8710abc" is refused, not read as 8710.
                    if (error == std::errc{} && end == value.data() + value.size() && port >= 1024 && port <= 65535) {
                        loaded.webPort = static_cast<std::uint16_t>(port);
                    } else {
                        logger::warn("DovahHub: DovahHub.ini WebPort is not 1024-65535; using 8710");
                    }
                } else if (key == "WebCode") {
                    if (value.size() == 6 && value.find_first_not_of("0123456789") == std::string::npos) {
                        loaded.webCode = value;
                    }
                } else if (key == "WebKey") {
                    if (DovahHub::Web::ValidKey(std::string(value))) {
                        loaded.webKey = value;
                    }
                } else if (key == "WebDevices") {
                    loaded.webDevices = std::string(value).substr(0, 16384);
                } else if (key == "GameRenderer") {  // DHUB-233: no longer written; the game draws every preview (below)
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.nativeItem3D = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini GameRenderer is not true or false; using false");
                    }
                } else if (key == "PersonLight") {
                    if (const auto mode = DovahHub::PreviewLight::ParseMode(value)) {
                        loaded.personLight = *mode;
                    } else {
                        logger::warn("DovahHub: DovahHub.ini PersonLight is not daylight or game; using daylight");
                    }
                } else if (key == "PersonLightBrightness") {
                    float brightness = 0.0f;
                    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), brightness);
                    if (error == std::errc{} && end == value.data() + value.size() && std::isfinite(brightness)) {
                        loaded.personLightBrightness = DovahHub::PreviewLight::ClampBrightness(brightness);
                    } else {
                        logger::warn("DovahHub: DovahHub.ini PersonLightBrightness is not a number; using 1.0");
                    }
                } else if (key == "OwnViews" || key == "FreeBodyCopies" || key == "PausedIdle" || key == "LiveFaces") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        (key == "OwnViews" ? loaded.ownViews : key == "FreeBodyCopies" ? loaded.freeBodyCopies : key == "PausedIdle" ? loaded.pausedIdle : loaded.liveFaces) =
                            value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini {} is not 1 or 0; using 1", key);
                    }
                } else if (key == "ViewBudgetMs") {
                    float budget = 0.0f;
                    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), budget);
                    if (error == std::errc{} && end == value.data() + value.size()) {
                        loaded.viewBudgetMs = static_cast<float>(DovahHub::PreviewViews::ClampBudgetMs(budget));
                    } else {
                        logger::warn("DovahHub: DovahHub.ini ViewBudgetMs is not a number; using 0 (by the game's state)");
                    }
                } else if (key == "LiveBodyPreviews") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.liveBodyPreviews = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini LiveBodyPreviews is not 1 or 0; using 1");
                    }
                } else if (const auto debug = DovahHub::DebugSettings::ReadKey(key, value, loaded.debug);
                           debug != DovahHub::DebugSettings::Read::NotOurs) {
                    if (debug == DovahHub::DebugSettings::Read::BadValue) {
                        logger::warn("DovahHub: DovahHub.ini {} is not 1 or 0; using 0", key);
                    }
                } else if (key == "ShowInventories") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.peopleInventories = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini ShowInventories is not true or false; using false");
                    }
                } else if (key == "CompanionHUD") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.companionHud = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini CompanionHUD is not true or false; using false");
                    }
                } else if (key == "AutoPortraits") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.autoPortraits = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini AutoPortraits is not true or false; using true");
                    }
                } else if (key == "HideCounts") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.hideEncounterCounts = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini HideCounts is not true or false; using false");
                    }
                } else if (key == "CountEncounters") {
                    if (value == "true" || value == "1" || value == "false" || value == "0") {
                        loaded.ostimEncounters = value == "true" || value == "1";
                    } else {
                        logger::warn("DovahHub: DovahHub.ini CountEncounters is not true or false; using true");
                    }
                } else if (key == "Language") {
                    if (IsKnownLanguage(value)) loaded.language = value;
                    else logger::warn("DovahHub: unknown interface language {}; using English", value);
                } else if (key == "Theme") {
                    loaded.theme = CurrentThemeName(value);
                    if (loaded.theme != value) {
                        logger::info("DovahHub: DovahHub.ini Theme {} is now {}", value, loaded.theme);
                    }
                } else if (key == "WardrobeBeforeAfter") {
                    if (IsKnownWardrobeBeforeAfter(value)) {
                        loaded.wardrobeBeforeAfter = std::string(value);
                    } else {
                        logger::warn("DovahHub: DovahHub.ini WardrobeBeforeAfter is not side or outfit; using side");
                    }
                } else if (key == "RelationshipsLayout") {
                    if (IsKnownRelationshipsLayout(value)) {
                        loaded.relationshipsLayout = std::string(value);
                    } else {
                        logger::warn("DovahHub: DovahHub.ini RelationshipsLayout is not spotlight, gallery or circle; using spotlight");
                    }
                } else if (key == "KeyboardOpenKey") {
                    std::uint32_t code = 0;
                    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), code);
                    if (error == std::errc{} && end == value.data() + value.size() && IsAllowedOpenScanCode(code)) {
                        loaded.openScanCode = code;
                    } else {
                        logger::warn("DovahHub: DovahHub.ini KeyboardOpenKey is not an allowed key; using N");
                    }
                }
            }
            if (modifier && button && IsValidOpenChord(*modifier, *button)) {
                loaded.openModifier = *modifier;
                loaded.openButton = *button;
            } else if (modifier || button) {
                logger::warn("DovahHub: DovahHub.ini controller open combination is invalid; using LB + A");
            }
        }

        // DHUB-233: the party card's key as the page would allow it: a letter, number or F key that isn't DovahHub's own
        // open key. A hand-edited one that clashes would take the open key's presses; it's dropped instead.
        if (const auto cardKey = loaded.companionHudLook.key;
            cardKey != 0 && (!IsAllowedOpenScanCode(static_cast<std::uint32_t>(cardKey)) || static_cast<std::uint32_t>(cardKey) == loaded.openScanCode)) {
            logger::warn("DovahHub: DovahHub.ini [CompanionHUD] Key={} is not a key the party card can use; it has no key", cardKey);
            loaded.companionHudLook.key = 0;
        }

        g_settings = loaded;
        NoteLanguage(g_settings.language);
        CompanionHud::SetLook(g_settings.companionHudLook, g_settings.language);
        g_openScanCode.store(g_settings.openScanCode);
        g_craftingTakeover.store(g_settings.craftingTakeover);
        g_takeoverStationMask.store(TakeoverStationMask(g_settings.takeoverStations));
        logger::info("DovahHub: crafting takeover {} ({})", g_settings.craftingTakeover ? "on" : "off",
                     g_settings.takeoverStations.empty() ? std::string("no stations") : g_settings.takeoverStations);
        g_alchemyProbe.store(g_settings.alchemyProbe);
        g_containerTest.store(g_settings.containerTest);
        g_barterTest.store(g_settings.barterTest);
        g_improveTest.store(g_settings.improveTest);
        g_alchemyScreen.store(g_settings.alchemyScreen);
        g_enchantTest.store(g_settings.enchantTest);
        g_giftTest.store(g_settings.giftTest);
        if (g_settings.alchemyProbe) {
            logger::info("DovahHub: station probe on (test build; changes nothing in the game)");
        }
        g_museumMarkers = g_settings.museumMarkers;
        logger::info("DovahHub: museum markers {}", g_settings.museumMarkers ? "on" : "off");
        g_ostimEncounters.store(g_settings.ostimEncounters);
        g_autoPortraitsOn.store(g_settings.autoPortraits);
        g_peopleInventories.store(g_settings.peopleInventories);
        g_liveBodyPreviews.store(g_settings.liveBodyPreviews);
        logger::info("DovahHub: live body previews {} (DovahHub.ini [Preview] LiveBodyPreviews={})", g_settings.liveBodyPreviews ? "on" : "off",
                     g_settings.liveBodyPreviews ? 1 : 0);
        g_ownViewsSetting.store(g_settings.ownViews);
        g_freeBodyCopiesSetting.store(g_settings.freeBodyCopies);
        g_viewBudgetSettingMs.store(g_settings.viewBudgetMs);
        g_pausedIdleSetting.store(g_settings.pausedIdle);
        logger::info("DovahHub: people previews {} while a page pauses the game (DovahHub.ini [Preview] PausedIdle={})",
                     g_settings.pausedIdle ? "keep playing their idle" : "hold the paused pose", g_settings.pausedIdle ? 1 : 0);
        g_liveFacesSetting.store(g_settings.liveFaces);
        logger::info("DovahHub: the Companions list shows {} (DovahHub.ini [Preview] LiveFaces={})",
                     g_settings.liveFaces ? "live faces where it can" : "portraits only", g_settings.liveFaces ? 1 : 0);
        logger::info("DovahHub: own person views {}, body copies {}, view budget {} (DovahHub.ini [Preview] OwnViews={}, FreeBodyCopies={}, ViewBudgetMs={:.1f})",
                     g_settings.ownViews ? "on where the host takes GPU images" : "off", g_settings.freeBodyCopies ? "let go when old" : "kept for the session",
                     g_settings.viewBudgetMs > 0.0f ? std::format("{:.1f} ms a frame", g_settings.viewBudgetMs) : std::string("by the game's state (4 ms running, 8 ms paused)"),
                     g_settings.ownViews ? 1 : 0, g_settings.freeBodyCopies ? 1 : 0, g_settings.viewBudgetMs);
        g_personLightMode.store(static_cast<int>(g_settings.personLight));
        g_personLightBrightness.store(g_settings.personLightBrightness);
        logger::info("DovahHub: people previews lit by {} (DovahHub.ini [Preview] PersonLight={}, PersonLightBrightness={:.2f})",
                     g_settings.personLight == DovahHub::PreviewLight::Mode::Daylight ? "neutral daylight" : "the game's inventory light",
                     DovahHub::PreviewLight::ModeName(g_settings.personLight), g_settings.personLightBrightness);
        DovahHub::SelfTestHost::SetEnabled(g_settings.debug.selfTest);
        logger::info("DovahHub: suite self-test {} (DovahHub.ini [Debug] bSelfTest={})", g_settings.debug.selfTest ? "shown under Settings > Diagnostics" : "hidden",
                     g_settings.debug.selfTest ? 1 : 0);
        // Under PrismaUI the game draws every preview.
        g_settings.nativeItem3D = true;
        g_nativeItem3D.store(true);
        logger::info("DovahHub: OStim encounter counting {}", g_settings.ostimEncounters ? "on" : "off");
        logger::info("DovahHub: controls loaded (controller {}, open {} + {}, key 0x{:02X})",
                     g_settings.controllerEnabled ? "on" : "off", ControlToName(g_settings.openModifier),
                     ControlToName(g_settings.openButton), g_settings.openScanCode);
    }

    bool WriteSettingsFile(const std::filesystem::path& a_path);

    // DHUB-190: written to DovahHub.ini.tmp and moved over the old file, so a crash or a full disk mid-write leaves the
    // last good settings instead of half a file (which read back as defaults: web access off, a new pairing code).
    bool SaveSettings()
    {
        const auto path = GetSettingsPath();
        auto temp = path;
        temp += L".tmp";
        if (!WriteSettingsFile(temp)) {
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            return false;
        }
        // API review L9: the new file's bytes reach the disk before the move. MOVEFILE_WRITE_THROUGH makes only the
        // rename durable, so a power cut just after could leave DovahHub.ini empty (read back as defaults).
        if (const HANDLE written = ::CreateFileW(temp.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            written != INVALID_HANDLE_VALUE) {
            if (!::FlushFileBuffers(written)) logger::warn("DovahHub: DovahHub.ini.tmp couldn't be flushed (error {}); moving it anyway", ::GetLastError());
            ::CloseHandle(written);
        } else {
            logger::warn("DovahHub: DovahHub.ini.tmp couldn't be opened to flush (error {}); moving it anyway", ::GetLastError());
        }
        if (!::MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            logger::error("DovahHub: DovahHub.ini could not be replaced (error {})", ::GetLastError());
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            return false;
        }
        return true;
    }

    bool WriteSettingsFile(const std::filesystem::path& a_path)
    {
        std::ofstream file(a_path, std::ios::trunc);
        if (!file.is_open()) {
            logger::error("DovahHub: DovahHub.ini could not be written");
            return false;
        }
        file << "; DovahHub settings -- edited from the Settings tab in game.\n"
             << DovahHub::Features::Section(g_settings.features)
             << "[Controls]\n"
             << "ControllerEnabled=" << (g_settings.controllerEnabled ? "true" : "false") << '\n'
             << "ControllerOpenModifier=" << ControlToName(g_settings.openModifier) << '\n'
             << "ControllerOpenButton=" << ControlToName(g_settings.openButton) << '\n'
             << "; DirectInput scan code (49 = N)\n"
             << "KeyboardOpenKey=" << g_settings.openScanCode << '\n'
             << "[Appearance]\n"
             << "; skyrim (the game's own menu look), or with a coloured highlight: skyrim-red, skyrim-pink, skyrim-green, skyrim-blue\n"
             << "Theme=" << g_settings.theme << '\n'
             << "; interface: en, fr, de, it, es, pl, tr, zh-CN, ja, ko\n"
             << "Language=" << g_settings.language << '\n'
             << "; the Relationships tab: spotlight, gallery or circle\n"
             << "RelationshipsLayout=" << g_settings.relationshipsLayout << '\n'
             << "; the Wardrobe after Try on: side (before and after side by side) or outfit (the outfit only)\n"
             << "WardrobeBeforeAfter=" << g_settings.wardrobeBeforeAfter << '\n'
             << "[Crafting]\n"
             << "; use DovahHub at crafting stations that make new items\n"
             << "TakeOver=" << (g_settings.craftingTakeover ? "true" : "false") << '\n'
             << "; which of those stations: forge, smelter, tanning, cooking, other\n"
             << "TakeOverStations=" << g_settings.takeoverStations << '\n';
        file << "; station test: alchemy lab, grindstone, armour workbench, arcane enchanter\n"
             << "; also switched in Settings > Crafting\n"
             << "StationProbe=" << (g_settings.alchemyProbe ? "true" : "false") << '\n'
             << "; containers through the game's own menu (experimental)\n"
             << "ContainerTest=" << (g_settings.containerTest ? "true" : "false") << '\n'
             << "; trading through the game's own menu (experimental)\n"
             << "BarterTest=" << (g_settings.barterTest ? "true" : "false") << '\n'
             << "; improving at the grindstone and workbench through the game's own menu (experimental)\n"
             << "ImproveTest=" << (g_settings.improveTest ? "true" : "false") << '\n'
             << "; brewing at the alchemy lab through the game's own menu (experimental)\n"
             << "AlchemyScreenTest=" << (g_settings.alchemyScreen ? "true" : "false") << '\n'
             << "; enchanting at the arcane enchanter through the game's own menu (experimental)\n"
             << "EnchantTest=" << (g_settings.enchantTest ? "true" : "false") << '\n'
             << "; giving gifts through the game's own menu (experimental)\n"
             << "GiftTest=" << (g_settings.giftTest ? "true" : "false") << '\n';
        file
             << "[Museum]\n"
             << "; show Legacy of the Dragonborn museum markers on items\n"
             << "ShowMarkers=" << (g_settings.museumMarkers ? "true" : "false") << '\n'
             << "; a Museum tab: on display, carried, found and still needed\n"
             << "ShowTab=" << (g_settings.museumTab ? "true" : "false") << '\n'
             << "[People]\n"
             << "; the party card: your party's portraits and vitals while playing (Magelight)\n"
             << "CompanionHUD=" << (g_settings.companionHud ? "true" : "false") << '\n'
             << "; make portraits of people met since last time when People opens\n"
             << "AutoPortraits=" << (g_settings.autoPortraits ? "true" : "false") << '\n'
             << "; show people's own inventories on People and in Find Item (look only)\n"
             << "ShowInventories=" << (g_settings.peopleInventories ? "true" : "false") << '\n'
             << DovahHub::CompanionHudModel::WriteSettings(g_settings.companionHudLook)
             << "[OStim]\n"
             << "; count OStim Standalone scenes with each person, for Relationships\n"
             << "CountEncounters=" << (g_settings.ostimEncounters ? "true" : "false") << '\n'
             << "; keep counting, but don't show the numbers on Relationships\n"
             << "HideCounts=" << (g_settings.hideEncounterCounts ? "true" : "false") << '\n'
             << "[Preview]\n"
             << "; 1: full-body and loaded-head previews copy the person's live 3D. 0: FaceGen heads and portraits only\n"
             << "LiveBodyPreviews=" << (g_settings.liveBodyPreviews ? "1" : "0") << '\n'
             << "; the light people previews are drawn in: daylight (neutral white, as hair and skin look in the world) or game\n"
             << "PersonLight=" << DovahHub::PreviewLight::ModeName(g_settings.personLight) << '\n'
             << "; how bright that daylight is, 0.5 to 2\n"
             << "PersonLightBrightness=" << std::format("{:.2f}", g_settings.personLightBrightness) << '\n'
             << "; 1: where the UI host takes GPU images, people are drawn into DovahHub's own textures. 0: always through the page's hole\n"
             << "OwnViews=" << (g_settings.ownViews ? "1" : "0") << '\n'
             << "; 1: old full-body copies are let go. 0: kept until the game closes\n"
             << "FreeBodyCopies=" << (g_settings.freeBodyCopies ? "1" : "0") << '\n'
             << "; CPU milliseconds a frame for the person views, 0.5 to 20; 0: 4 while the game runs, 8 while a page pauses it\n"
             << "ViewBudgetMs=" << std::format("{:.1f}", g_settings.viewBudgetMs) << '\n'
             << "; 1: while a page pauses the game, the person in a preview keeps playing the idle they were in. 0: they hold still\n"
             << "PausedIdle=" << (g_settings.pausedIdle ? "1" : "0") << '\n'
             << "; 1: the Companions list shows each companion's face drawn live, with their portrait when it can't. 0: portraits only\n"
             << "LiveFaces=" << (g_settings.liveFaces ? "1" : "0") << '\n'
             << "[Web]\n"
             << "; open DovahHub in a web browser while the game runs, on this port\n"
             << "WebAccess=" << (g_settings.webAccess ? "true" : "false") << '\n'
             << "WebPort=" << g_settings.webPort << '\n'
             << "; let phones and tablets on your home network connect, with this code\n"
             << "WebNetwork=" << (g_settings.webNetwork ? "true" : "false") << '\n'
             << "WebCode=" << g_settings.webCode << '\n'
             << "; signs the browsers that typed the code; delete it to make every browser pair again\n"
             << "WebKey=" << g_settings.webKey << '\n'
             << "; the phones and tablets paired with web access; Settings > Web access lists them, with Revoke\n"
             << "WebDevices=" << g_settings.webDevices << '\n'
             << DovahHub::DebugSettings::Section(g_settings.debug)
             << "[Session]\n"
             << "; where DovahHub was when it last closed\n";
        for (const auto& key : kViewStateKeys) {
            if (const auto it = g_viewState.find(key.field); it != g_viewState.end() && !it->second.empty()) {
                file << key.ini << '=' << it->second << '\n';
            }
        }
        file.close();  // closed here, so the move sees every byte
        if (file.fail()) {
            logger::error("DovahHub: DovahHub.ini write failed");
            return false;
        }
        return true;
    }

    // Controller open combo, checked from the game's own gamepad events and, DHUB-254, from XInput read straight from
    // the pad (PadChords.h): the first control held, the second pressed. The game still sees both presses.
    void ConfigureControllerInput() {}

    std::uint32_t GamepadCodeFor(InputControl a_control);

    void ApplyControllerSettings()
    {
        g_openComboArmed = g_settings.controllerEnabled && IsValidOpenChord(g_settings.openModifier, g_settings.openButton);
        // DHUB-253: the list of mod menus refuses LB+X while this chord is LB + X (PadChords.h)
        DovahHub::PadChords::g_hubLbX = g_openComboArmed && IsLbX(g_settings.openModifier, g_settings.openButton);
        // DHUB-254: the same chord for the XInput reader (the game's gamepad codes are XInput's button bits)
        DovahHub::PadChords::g_hubChord = g_openComboArmed ?
            (GamepadCodeFor(g_settings.openModifier) << 16 | GamepadCodeFor(g_settings.openButton)) : 0u;
        g_shortcutStatus = !g_settings.controllerEnabled ? "disabled" : (g_openComboArmed ? "ok" : "invalid");
        logger::info("DovahHub: controller open combo {} + {} ({})",
                     ControlToName(g_settings.openModifier), ControlToName(g_settings.openButton), g_shortcutStatus);
    }

    // The game's gamepad code for a control (RE::BSWin32GamepadDevice::Keys).
    std::uint32_t GamepadCodeFor(InputControl a_control)
    {
        using Keys = RE::BSWin32GamepadDevice::Keys;
        switch (a_control) {
        case InputControl::DpadUp: return Keys::kUp;
        case InputControl::DpadDown: return Keys::kDown;
        case InputControl::DpadLeft: return Keys::kLeft;
        case InputControl::DpadRight: return Keys::kRight;
        case InputControl::Start: return Keys::kStart;
        case InputControl::Back: return Keys::kBack;
        case InputControl::LeftThumb: return Keys::kLeftThumb;
        case InputControl::RightThumb: return Keys::kRightThumb;
        case InputControl::LeftShoulder: return Keys::kLeftShoulder;
        case InputControl::RightShoulder: return Keys::kRightShoulder;
        case InputControl::South: return Keys::kA;
        case InputControl::East: return Keys::kB;
        case InputControl::West: return Keys::kX;
        case InputControl::North: return Keys::kY;
        default: return 0;
        }
    }

    // DHUB-221: [CompanionHUD] as key and value, the way the section writes them (CompanionHudModel::WriteSettings): the
    // settings page shows these and sends back the keys it changes.
    std::map<std::string, std::string> PartyCardSettingsMap(const DovahHub::CompanionHudModel::Settings& a_look)
    {
        std::map<std::string, std::string> out;
        std::istringstream text(DovahHub::CompanionHudModel::WriteSettings(a_look));
        for (std::string line; std::getline(text, line);) {
            const auto eq = line.find('=');
            if (line.empty() || line.front() == ';' || line.front() == '[' || eq == std::string::npos) continue;
            out[line.substr(0, eq)] = line.substr(eq + 1);
        }
        return out;
    }

    nlohmann::json PartyCardSettingsJson(const DovahHub::CompanionHudModel::Settings& a_look)
    {
        return nlohmann::json(PartyCardSettingsMap(a_look));
    }

    // outcome: "" on open, else the result of a save -- saved | conflict |
    // invalid | saveFailed -- so the page can say what happened.
    void RefreshSettings(Host::View::ViewHandle view, const char* outcome)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            return;
        }
        std::string script = "window.dovahhubSetSettings({\"controllerAvailable\":";
        script += "true";  // PrismaUI gives every page the controller
        script += ",\"controllerEnabled\":";
        script += g_settings.controllerEnabled ? "true" : "false";
        script += ",\"openModifier\":";
        script += EscapeJavaScriptString(ControlToName(g_settings.openModifier));
        script += ",\"openButton\":";
        script += EscapeJavaScriptString(ControlToName(g_settings.openButton));
        script += ",\"openKey\":";
        script += std::to_string(g_settings.openScanCode);
        script += ",\"shortcutStatus\":";
        script += EscapeJavaScriptString(g_shortcutStatus);
        script += ",\"theme\":";
        script += EscapeJavaScriptString(g_settings.theme);
        script += ",\"language\":";
        script += EscapeJavaScriptString(g_settings.language);
        script += ",\"relationshipsLayout\":";
        script += EscapeJavaScriptString(g_settings.relationshipsLayout);
        script += ",\"wardrobeBeforeAfter\":";
        script += EscapeJavaScriptString(g_settings.wardrobeBeforeAfter);
        script += ",\"craftingTakeover\":";
        script += g_settings.craftingTakeover ? "true" : "false";
        script += ",\"takeoverStations\":";
        script += EscapeJavaScriptString(g_settings.takeoverStations);
        script += ",\"alchemyProbe\":";
        script += g_settings.alchemyProbe ? "true" : "false";
        script += ",\"containerTest\":";
        script += g_settings.containerTest ? "true" : "false";
        script += ",\"barterTest\":";
        script += g_settings.barterTest ? "true" : "false";
        script += ",\"improveTest\":";
        script += g_settings.improveTest ? "true" : "false";
        script += ",\"alchemyScreen\":";
        script += g_settings.alchemyScreen ? "true" : "false";
        script += ",\"enchantTest\":";
        script += g_settings.enchantTest ? "true" : "false";
        script += ",\"giftTest\":";
        script += g_settings.giftTest ? "true" : "false";
        script += ",\"museumMarkers\":";
        script += g_settings.museumMarkers ? "true" : "false";
        // null until the lists have been searched for this load.
        FindMuseumLists();  // the Museum tab shows when Legacy's lists are found
        script += ",\"museumTab\":";
        script += g_settings.museumTab ? "true" : "false";
        script += ",\"museumAvailable\":";
        script += g_museumLookup == MuseumLookup::kFound ? "true" : "false";
        script += ",\"museumListsFound\":";
        script += g_museumLookup == MuseumLookup::kNotSearched ? "null" : (g_museumLookup == MuseumLookup::kFound ? "true" : "false");
        script += ",\"ostimEncounters\":";
        script += g_settings.ostimEncounters ? "true" : "false";
        script += ",\"hideEncounterCounts\":";
        script += g_settings.hideEncounterCounts ? "true" : "false";
        script += ",\"version\":";
        script += EscapeJavaScriptString(std::string(Plugin::VERSION_TEXT));
        script += ",\"companionHudAvailable\":";
        script += CompanionHud::Available() ? "true" : "false";
        script += ",\"companionHud\":";
        script += g_settings.companionHud ? "true" : "false";
        // DHUB-221: the party card's settings page: [CompanionHUD] as the INI has it, and whether Damage runs (the
        // Damage line needs it)
        script += ",\"partyCard\":";
        script += PartyCardSettingsJson(g_settings.companionHudLook).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        script += ",\"loadoutKeys\":";
        script += nlohmann::json(LoadoutsImpl::BareKeys()).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        script += ",\"partyCardDamage\":";
        script += DovahHub::FeatureHost::DamageRunning() ? "true" : "false";
        script += ",\"autoPortraits\":";
        script += g_settings.autoPortraits ? "true" : "false";
        script += ",\"peopleInventories\":";
        script += g_settings.peopleInventories ? "true" : "false";
        script += ",\"features\":";  // DHUB-213
        script += DovahHub::FeatureHost::PageJson(g_settings.features);
        script += ",\"host\":";
        script += EscapeJavaScriptString(g_viewApi ? g_viewApi->Name() : "none");
        {
            const nlohmann::json web{ { "enabled", g_settings.webAccess }, { "port", g_settings.webPort },
                { "network", g_settings.webNetwork }, { "code", g_settings.webNetwork ? g_settings.webCode : std::string{} },
                { "running", DovahHub::Web::Running() }, { "problem", DovahHub::Web::Problem() },
                { "addresses", DovahHub::Web::Addresses() }, { "browsers", DovahHub::Web::Clients() } };
            script += ",\"web\":";
            script += web.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        }
        script += ",\"nativeItem3D\":";
        script += g_settings.nativeItem3D ? "true" : "false";
        script += ",\"modules\":";
        script += ModuleListJson();
        script += ",\"registeredModules\":";
        script += DovahHub::ModuleHost::PageJson();
        script += ",\"suite\":";
        script += DovahHub::ModuleHost::SuiteJson();
        script += ",\"selfTest\":";
        script += DovahHub::SelfTestHost::PageJson();
        script += ",\"ostimFound\":";
        script += g_ostimFound.load() ? "true" : "false";
        script += ",\"viewState\":{";
        bool firstState = true;
        for (const auto& key : kViewStateKeys) {
            const auto it = g_viewState.find(key.field);
            if (it == g_viewState.end() || it->second.empty()) {
                continue;
            }
            if (!firstState) {
                script.push_back(',');
            }
            firstState = false;
            script += EscapeJavaScriptString(key.field) + ":" + EscapeJavaScriptString(it->second);
        }
        script += '}';
        script += ",\"outcome\":";
        script += EscapeJavaScriptString(outcome ? outcome : "");
        script += "});";
        if (!g_viewApi->ExecuteJavaScript(view, script.c_str())) {
            logger::error("DovahHub: settings send failed because Meridian rejected the dispatch");
        }
    }

    void OnWebSaveSettings(const char* a_payload)
    {
        // CEF callback thread: copy the payload, apply on the game thread.
        const bool controllerEnabled = ExtractJsonBoolField(a_payload, "controllerEnabled", true);
        const auto modifier = ControlFromName(ExtractJsonStringField(a_payload, "openModifier"));
        const auto button = ControlFromName(ExtractJsonStringField(a_payload, "openButton"));
        const auto key = ExtractJsonNumberField(a_payload, "openKey");

        DovahHub::GameThread::Defer([controllerEnabled, modifier, button, key]() {
            // DHUB-233: never the party card's own key, whose presses come first
            const bool keyValid = key && std::isfinite(*key) && *key >= 0.0 && *key <= 255.0 &&
                                  *key == std::floor(*key) && IsAllowedOpenScanCode(static_cast<std::uint32_t>(*key)) &&
                                  static_cast<int>(*key) != g_settings.companionHudLook.key;
            if (!modifier || !button || !IsValidOpenChord(*modifier, *button) || !keyValid) {
                logger::warn("DovahHub: settings save rejected because the controls were invalid");
                RefreshSettings(g_view, "invalid");
                return;
            }
            if (controllerEnabled && IsLbX(*modifier, *button) && DovahHub::PadChords::g_menuLbX.load()) {
                // DHUB-253: the list of mod menus opens on LB + X; one press would open both.
                logger::warn("DovahHub: settings save rejected because DovahMenu's list opens on LB + X");
                RefreshSettings(g_view, "menuClash");
                return;
            }

            const auto previous = g_settings;
            g_settings.controllerEnabled = controllerEnabled;
            g_settings.openModifier = *modifier;
            g_settings.openButton = *button;
            g_settings.openScanCode = static_cast<std::uint32_t>(*key);
            ApplyControllerSettings();

            const char* outcome = "saved";
            const auto controlsBefore = previous;
            if (std::string_view(g_shortcutStatus) == "conflict") {
                // Another mod already owns an overlapping combination: keep the previous one rather than leave
                // no controller opener.
                logger::warn("DovahHub: requested controller open combination conflicts; keeping the previous one");
                g_settings.openModifier = previous.openModifier;
                g_settings.openButton = previous.openButton;
                ApplyControllerSettings();
                outcome = "conflict";
            }

            g_openScanCode.store(g_settings.openScanCode);
            DovahHub::ModuleHost::SetMenuHotkey(DovahHub::Core::OpenKeyName());
            const bool saved = SaveSettings();
            if (!saved) {
                outcome = "saveFailed";
            }
            // DHUB-135: each control the save covers, old and new, once.
            logger::info("{}", DovahHub::SettingsLog::Line("Controller", controlsBefore.controllerEnabled, g_settings.controllerEnabled, saved));
            logger::info("{}", DovahHub::SettingsLog::Line("Open with controller", std::string(ControlToName(controlsBefore.openModifier)) + " + " + ControlToName(controlsBefore.openButton),
                std::string(ControlToName(g_settings.openModifier)) + " + " + ControlToName(g_settings.openButton), saved));
            logger::info("{}", DovahHub::SettingsLog::Line("Open key", std::format("0x{:02X}", controlsBefore.openScanCode), std::format("0x{:02X}", g_settings.openScanCode), saved));
            RefreshSettings(g_view, outcome);
        });
    }

    // The theme is saved on its own, so choosing one never runs (or is blocked by) the controls
    // validation above.
    void OnWebSetTheme(const char* a_payload)
    {
        const std::string theme = ExtractJsonStringField(a_payload, "theme");
        DovahHub::GameThread::Defer([theme]() {
            if (!IsKnownTheme(theme)) {
                logger::warn("DovahHub: theme save rejected ({})", theme);
                RefreshSettings(g_view, "invalid");
                return;
            }
            const std::string before = g_settings.theme;
            g_settings.theme = theme;
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Theme", before, theme, saved));
            RefreshSettings(g_view, saved ? "themeSaved" : "saveFailed");
        });
    }

    void OnWebSetLanguage(const char* a_payload)
    {
        const auto language = ExtractJsonStringField(a_payload, "language");
        DovahHub::GameThread::Defer([language]() {
            if (!IsKnownLanguage(language)) {
                RefreshSettings(g_view, "invalid");
                return;
            }
            const std::string before = g_settings.language;
            g_settings.language = language;
            NoteLanguage(language);
            CompanionHud::SetLook(g_settings.companionHudLook, language);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Language", before, language, saved));
            RefreshSettings(g_view, saved ? "languageSaved" : "saveFailed");
        });
    }

    // Relationships layout, saved on its own like the theme.
    void OnWebSetRelationshipsLayout(const char* a_payload)
    {
        const std::string layout = ExtractJsonStringField(a_payload, "layout");
        DovahHub::GameThread::Defer([layout]() {
            if (!IsKnownRelationshipsLayout(layout)) {
                logger::warn("DovahHub: relationships layout save rejected ({})", layout);
                RefreshSettings(g_view, "invalid");
                return;
            }
            const std::string before = g_settings.relationshipsLayout;
            g_settings.relationshipsLayout = layout;
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Relationships layout", before, layout, saved));
            RefreshSettings(g_view, saved ? "relationshipsLayoutSaved" : "saveFailed");
        });
    }

    // DHUB-230: Side by side or Outfit only, chosen on the Wardrobe's chips; saved on its own, and kept for the next visit.
    void OnWebSetWardrobeBeforeAfter(const char* a_payload)
    {
        const std::string view = ExtractJsonStringField(a_payload, "view");
        DovahHub::GameThread::Defer([view]() {
            if (!IsKnownWardrobeBeforeAfter(view)) {
                logger::warn("DovahHub: wardrobe before and after save rejected ({})", view);
                return;
            }
            const std::string before = g_settings.wardrobeBeforeAfter;
            if (before == view) return;
            g_settings.wardrobeBeforeAfter = view;
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Wardrobe before and after", before, view, saved));
        });
    }

    // Crafting takeover switch, saved on its own. {on, stations?}: "stations" is the kinds ticked
    // ("forge,smelter,..."); unchanged when not sent.
    void OnWebSetCraftingTakeover(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        const bool hasStations = std::string_view(a_payload ? a_payload : "").find("\"stations\"") != std::string_view::npos;
        const std::string stations = TakeoverStationList(TakeoverStationMask(ExtractJsonStringField(a_payload, "stations")));
        DovahHub::GameThread::Defer([on, hasStations, stations]() {
            const bool before = g_settings.craftingTakeover;
            const std::string stationsBefore = g_settings.takeoverStations;
            g_settings.craftingTakeover = on;
            g_craftingTakeover.store(on);
            if (hasStations) {
                g_settings.takeoverStations = stations;
                g_takeoverStationMask.store(TakeoverStationMask(stations));
            }
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Crafting takeover", before, on, saved));
            if (hasStations) {
                logger::info("{}", DovahHub::SettingsLog::Line("Crafting takeover stations", stationsBefore, g_settings.takeoverStations, saved));
            }
            RefreshSettings(g_view, saved ? "craftingTakeoverSaved" : "saveFailed");
        });
    }

    // Alchemy test switch, saved on its own. Only affects the next alchemy-lab visit; a probe
    // already running finishes.
    void OnWebSetAlchemyProbe(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.alchemyProbe;
            g_settings.alchemyProbe = on;
            g_alchemyProbe.store(on);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Station probe", before, on, saved));
            RefreshSettings(g_view, saved ? "alchemyProbeSaved" : "saveFailed");
        });
    }

    // Museum markers switch, saved on its own. Turning it on resends the snapshots that carry
    // markers; turning it off is handled by the page.
    void OnWebSetMuseumMarkers(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.museumMarkers;
            g_settings.museumMarkers = on;
            g_museumMarkers = on;
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Museum markers", before, on, saved));
            if (on) {
                std::optional<InventoryMap> inventory;
                if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    inventory.emplace(player->GetInventory());
                }
                const InventoryMap* shared = inventory ? &*inventory : nullptr;
                RefreshInventory(g_view, shared);
                RefreshLoot(g_view, shared);
                RefreshCrafting(g_view);
            }
            RefreshSettings(g_view, saved ? "museumMarkersSaved" : "saveFailed");
        });
    }

    // Count OStim encounters switch, saved on its own. People is resent so Relationships shows or
    // hides the counts at once; saved counts are never cleared by it.
    void OnWebSetNativeItem3D(const char* a_payload)
    {
        // Always on under PrismaUI (the only renderer).
        const bool on = true;
        (void)a_payload;
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.nativeItem3D;
            g_settings.nativeItem3D = on;
            g_nativeItem3D.store(on);
            if (on && g_isOpen) {
                StartNativeItem3D();
            } else if (!on) {
                StopNativeItem3D();
            }
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Item preview game renderer", before, on, saved));
            RefreshSettings(g_view, saved ? "nativeItem3DSaved" : "saveFailed");
        });
    }

    // Museum tab switch, saved on its own.
    void OnWebSetMuseumTab(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.museumTab;
            g_settings.museumTab = on;
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Museum tab", before, on, saved));
            RefreshSettings(g_view, saved ? "museumTabSaved" : "saveFailed");
        });
    }

    void ApplyWebAccess()
    {
        // DHUB-109: the key that signs pairing cookies, made and saved the first time the home network is allowed.
        if (g_settings.webNetwork && !DovahHub::Web::ValidKey(g_settings.webKey)) {
            g_settings.webKey = DovahHub::Web::NewKey();
            if (!g_settings.webKey.empty()) {
                logger::info("DovahHub: web access pairing key made{}", SaveSettings() ? "" : " (save failed)");
            }
        }
        DovahHub::Web::Apply({ g_settings.webAccess, g_settings.webPort, g_settings.webNetwork, g_settings.webCode, g_settings.webKey, g_settings.webDevices });
    }

    // DHUB-101: the paired devices, for Settings > Web access (in game only).
    void SendWebDevices()
    {
        DovahHub::Core::RunScript("window.dovahhubSetWebDevices && window.dovahhubSetWebDevices(" + DovahHub::Web::DevicesJson() + ");");
    }

    void OnWebWebDevices(const char*)
    {
        DovahHub::GameThread::Defer([]() { SendWebDevices(); });
    }

    // {id, action: "revoke" | "actions", on}
    void OnWebWebDeviceChange(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) return;
        const auto id = DovahHub::JsonRead::Value(request, "id", std::string()).substr(0, 16);
        const auto action = DovahHub::JsonRead::Value(request, "action", std::string());
        const bool on = DovahHub::JsonRead::Value(request, "on", false);
        DovahHub::GameThread::Defer([id, action, on]() {
            const bool done = action == "revoke" ? DovahHub::Web::RevokeDevice(id) : action == "actions" ? DovahHub::Web::SetDeviceActions(id, on) : false;
            logger::info("DovahHub: web access device {} {}{}", id, action == "revoke" ? "revoked" : on ? "may act" : "can only look", done ? "" : " (no such device)");
            SendWebDevices();
        });
    }

    // DHUB-101: web access says the devices changed (any thread): saved to DovahHub.ini on the game thread.
    void WebDevicesChanged(const std::string& a_json)
    {
        DovahHub::GameThread::Defer([a_json]() {
            if (g_settings.webDevices == a_json) return;
            g_settings.webDevices = a_json;
            if (!SaveSettings()) logger::warn("DovahHub: web access devices couldn't be saved");
            SendWebDevices();
        });
    }

    // In game only (web access refuses it): turn web access on or off, change the port, let the
    // home network in, or make a new access code.
    void OnWebSetWebAccess(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        DovahHub::GameThread::Defer([request]() {
            const bool accessBefore = g_settings.webAccess, networkBefore = g_settings.webNetwork;
            const auto portBefore = g_settings.webPort;
            const std::string codeBefore = g_settings.webCode;
            if (request.contains("enabled") && request["enabled"].is_boolean()) {
                g_settings.webAccess = request["enabled"].get<bool>();
            }
            if (request.contains("network") && request["network"].is_boolean()) {
                g_settings.webNetwork = request["network"].get<bool>();
            }
            if (request.contains("port") && request["port"].is_number_unsigned()) {
                const auto port = request["port"].get<std::uint64_t>();
                if (port >= 1024 && port <= 65535) {
                    g_settings.webPort = static_cast<std::uint16_t>(port);
                }
            }
            if ((g_settings.webNetwork && g_settings.webCode.size() != 6) || DovahHub::JsonRead::Value(request, "newCode", false)) {
                g_settings.webCode = DovahHub::Web::NewCode();
            }
            const bool saved = SaveSettings();
            ApplyWebAccess();
            logger::info("{}", DovahHub::SettingsLog::Line("Web access", accessBefore, g_settings.webAccess, saved));
            logger::info("{}", DovahHub::SettingsLog::Line("Web access port", std::to_string(portBefore), std::to_string(g_settings.webPort), saved));
            logger::info("{}", DovahHub::SettingsLog::Line("Web access home network", networkBefore, g_settings.webNetwork, saved));
            if (codeBefore != g_settings.webCode) {
                logger::info("DovahHub: setting Web access code: a new code was made{}", saved ? "" : " (save failed)");  // never the code itself
            }
            RefreshSettings(g_view, saved ? "webSaved" : "saveFailed");
        });
    }

    void OnWebSetCompanionHud(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            if (!CompanionHud::Available()) {  // the host went away: untick the box again rather than leave it showing on
                RefreshSettings(g_view, "companionHudSaveFailed");
                return;
            }
            const bool before = g_settings.companionHud;
            g_settings.companionHud = on;
            const bool saved = SaveSettings();
            if (!saved) g_settings.companionHud = before;
            if (!g_settings.companionHud) CompanionHud::Hide();
            logger::info("{}", DovahHub::SettingsLog::Line("Party card", before, on, saved));
            RefreshSettings(g_view, saved ? "saved" : "companionHudSaveFailed");
        });
    }

    // DHUB-221: the party card's settings page and Move and size: {"changes": {"Scale": "110", ...}}, keys and values as
    // [CompanionHUD] writes them. Each goes through the section's own reader; one it refuses refuses the whole change,
    // and the page is sent the settings as they stand. Each key that changed is logged once with its old and new value.
    void OnWebSetPartyCard(const char* a_payload)
    {
        const std::string payload = a_payload ? a_payload : "";
        DovahHub::GameThread::Defer([payload]() {
            const auto json = nlohmann::json::parse(payload, nullptr, false);
            if (json.is_discarded() || !json.contains("changes") || !json["changes"].is_object()) {
                logger::warn("DovahHub: party card settings rejected: not a list of changes");
                RefreshSettings(g_view, "invalid");
                return;
            }
            auto next = g_settings.companionHudLook;
            std::vector<std::string> bad;
            for (const auto& [key, value] : json["changes"].items()) {
                const std::string text = value.is_string() ? value.get<std::string>() : value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                if (!DovahHub::CompanionHudModel::ReadSetting(next, key, text, &bad)) bad.push_back(key);
            }
            // the key: a letter, number or F key, and never DovahHub's own open key. Checked only when this change sets it
            // (DHUB-233), so a key that went bad some other way never blocks every other change.
            if (json["changes"].contains("Key") && next.key != 0 && (!IsAllowedOpenScanCode(static_cast<std::uint32_t>(next.key)) ||
                                  static_cast<std::uint32_t>(next.key) == g_settings.openScanCode)) {
                bad.push_back("Key");
            }
            if (!bad.empty()) {
                logger::warn("DovahHub: party card settings rejected: {} is not allowed", bad.front());
                RefreshSettings(g_view, "invalid");
                return;
            }
            if (json["changes"].contains("Key") && LoadoutsImpl::UsesBareKey(next.key)) {
                RefreshSettings(g_view, "conflict");
                return;
            }
            const auto beforeLook = g_settings.companionHudLook;
            const auto before = PartyCardSettingsMap(beforeLook);
            g_settings.companionHudLook = next;
            const bool saved = SaveSettings();
            if (!saved) g_settings.companionHudLook = beforeLook;
            CompanionHud::SetLook(g_settings.companionHudLook, g_settings.language);
            const auto after = PartyCardSettingsMap(next);
            for (const auto& [key, value] : after) {
                const auto old = before.find(key);
                if (old == before.end() || old->second != value) {
                    logger::info("{}", DovahHub::SettingsLog::Line("Party card " + key, old == before.end() ? std::string() : old->second, value, saved));
                }
            }
            RefreshSettings(g_view, saved ? "saved" : "companionHudSaveFailed");
        });
    }

    // DHUB-221: the card's state now, for the settings page's preview and Move and size, sent back to DovahHub's page
    // as window.dovahhubPartyCardNow(state, look) (a name of its own: the page can't define the call it makes).
    void OnWebPartyCardState(const char*)
    {
        DovahHub::GameThread::Defer([]() {
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) return;
            const auto script = "window.dovahhubPartyCardNow && window.dovahhubPartyCardNow(" + CompanionHud::PageState() + "," +
                                CompanionHud::LookJsonText() + ");";
            g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        });
    }

    void OnWebSetAutoPortraits(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", true);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.autoPortraits;
            g_settings.autoPortraits = on;
            g_autoPortraitsOn.store(on);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Automatic portraits", before, on, saved));
            RefreshSettings(g_view, saved ? "autoPortraitsSaved" : "saveFailed");
        });
    }

    // DHUB-213: Settings > Features: a built-in feature's switch, {name: "damage" | "damageNumbers" | "menu" (DHUB-214) | "heraldry" (DHUB-215), on}. Saved to DovahHub.ini
    // [Features]; it applies at the next start (FeatureHost.h), and the page says so.
    void OnWebSetFeature(const char* a_payload)
    {
        const auto name = ExtractJsonStringField(a_payload, "name");
        const bool on = ExtractJsonBoolField(a_payload, "on", true);
        if (name != "damage" && name != "damageNumbers" && name != "menu" && name != "heraldry") {
            logger::warn("DovahHub: Settings > Features: no feature called {}", name);
            return;
        }
        DovahHub::GameThread::Defer([name, on]() {
            bool& value = name == "damage" ? g_settings.features.damage : name == "menu" ? g_settings.features.menu :
                          name == "heraldry" ? g_settings.features.heraldry : g_settings.features.damageNumbers;
            const bool before = value;
            value = on;
            const bool saved = SaveSettings();
            // DHUB-233: each switch under its own name
            logger::info("{}", DovahHub::SettingsLog::Line(name == "damage" ? "Damage feature (next start)" : name == "menu" ? "Mod menus feature (next start)" :
                                                           name == "heraldry" ? "Heraldry feature (next start)" : "Damage numbers (next start)",
                                                           before, on, saved));
            RefreshSettings(g_view, saved ? "featureSaved" : "saveFailed");
        });
    }

    // DHUB-125: people's own inventories, look only, on People and in Find Item.
    void OnWebSetPeopleInventories(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.peopleInventories;
            g_settings.peopleInventories = on;
            g_peopleInventories.store(on);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("People's inventories", before, on, saved));
            RefreshSettings(g_view, saved ? "peopleInventoriesSaved" : "saveFailed");
        });
    }

    // The page has offered these people a portrait (or found them there already, the first time).
    void OnWebMarkPortraitsKnown(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        const auto list = [&request](const char* a_key) {
            std::vector<std::uint32_t> ids;
            if (!request.contains(a_key) || !request[a_key].is_array() || request[a_key].size() > kMaxPortraitKnown) {
                return ids;
            }
            for (const auto& value : request[a_key]) {
                if (value.is_number_unsigned() && value.get<std::uint64_t>() <= UINT32_MAX) {
                    ids.push_back(static_cast<std::uint32_t>(value.get<std::uint64_t>()));
                }
            }
            return ids;
        };
        DovahHub::GameThread::Defer([ids = list("refIds"), failed = list("failed")]() { MarkPortraitKnown(ids, failed); });
    }

    // Remake all: every saved head goes, here and in the backup, and the page's studio makes them again.
    void OnWebClearAutoPortraits(const char*)
    {
        DovahHub::GameThread::Defer([]() {
            std::size_t removed = 0;
            for (const auto& folder : { GetPortraitDirectory(), GetPortraitStore() }) {
                std::error_code ec;
                if (folder.empty() || !std::filesystem::is_directory(folder, ec)) {
                    continue;
                }
                std::vector<std::filesystem::path> heads;
                for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
                    if (IsAutoHeadName(entry.path().filename().string())) {
                        heads.push_back(entry.path());
                    }
                }
                for (const auto& path : heads) {
                    std::error_code removeError;
                    removed += std::filesystem::remove(path, removeError) ? 1 : 0;
                }
            }
            g_autoPortraits.clear();
            logger::info("DovahHub: {} saved head(s) removed for a remake", removed);
            if (g_viewApi && g_viewApi->IsValid(g_view)) {
                RefreshPeople(g_view);
                RefreshCompanions(g_view);
                RefreshFamily(g_view);
                g_viewApi->ExecuteJavaScript(g_view, std::format("window.dovahhubAutoPortraitsCleared && window.dovahhubAutoPortraitsCleared({{\"removed\":{}}});", removed).c_str());
            }
        });
    }

    void OnWebSetHideEncounterCounts(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", false);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.hideEncounterCounts;
            g_settings.hideEncounterCounts = on;
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("Hide OStim encounter counts", before, on, saved));
            RefreshSettings(g_view, saved ? "ostimEncountersSaved" : "saveFailed");
        });
    }

    void OnWebSetOStimEncounters(const char* a_payload)
    {
        const bool on = ExtractJsonBoolField(a_payload, "on", true);
        DovahHub::GameThread::Defer([on]() {
            const bool before = g_settings.ostimEncounters;
            g_settings.ostimEncounters = on;
            g_ostimEncounters.store(on);
            const bool saved = SaveSettings();
            logger::info("{}", DovahHub::SettingsLog::Line("OStim encounter counting", before, on, saved));
            RefreshPeople(g_view);
            RefreshSettings(g_view, saved ? "ostimEncountersSaved" : "saveFailed");
        });
    }

