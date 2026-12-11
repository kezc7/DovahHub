    // --- Session state: the open tab and each tab's selection, as the page's own keys. Written
    // to DovahHub.ini ([Session]) on close and handed back at DOM-ready, so a new session reopens
    // where you were. Main-thread only. ---
    struct ViewStateKey
    {
        const char* field; // the page's JSON field
        const char* ini;   // the DovahHub.ini key
    };

    constexpr ViewStateKey kViewStateKeys[] = {
        { "route", "LastTab" }, { "integration", "LastIntegration" }, { "inventory", "LastInventory" }, { "magic", "LastMagic" },
        { "map", "LastMap" }, { "quests", "LastQuest" }, { "people", "LastPerson" },
        { "companions", "LastCompanion" }, { "alchemy", "LastAlchemy" }, { "alchemyMode", "LastAlchemyMode" },
        { "bestiary", "LastBestiary" }, { "library", "LastLibrary" }
    };
    constexpr std::size_t kMaxViewStateValue = 256;

    std::unordered_map<std::string, std::string> g_viewState;
    bool g_viewStateDirty = false;

    // One line in the ini: no line breaks, bounded length.
    std::string CleanViewStateValue(std::string value)
    {
        value.erase(std::remove_if(value.begin(), value.end(), [](char c) { return c == '\r' || c == '\n'; }), value.end());
        if (value.size() > kMaxViewStateValue) {
            value.clear();
        }
        return value;
    }

    void OnWebSaveViewState(const char* a_payload)
    {
        std::vector<std::pair<std::string, std::string>> values;
        for (const auto& key : kViewStateKeys) {
            values.emplace_back(key.field, CleanViewStateValue(ExtractJsonStringField(a_payload, key.field)));
        }
        DovahHub::GameThread::Defer([values]() {
            for (const auto& [field, value] : values) {
                auto& slot = g_viewState[field];
                if (slot != value) {
                    slot = value;
                    g_viewStateDirty = true;
                }
                if (field == "route") {
                    DovahHub::ModuleHost::OnActiveRoute(value);
                }
            }
        });
    }

    // The alchemy test hides the game's alchemy screen while we're shown over it. Every close
    // shows it again; if that menu has already closed there's nothing to do.
    bool g_alchemyProbeHidden = false;

    void RestoreAlchemyProbeMenu()
    {
        if (!g_alchemyProbeHidden) {
            return;
        }
        g_alchemyProbeHidden = false;
        DovahHub::GameThread::Defer([]() {
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : RE::GPtr<RE::CraftingMenu>{};
            if (!menu || !menu->uiMovie) {
                logger::info("DovahHub: station probe: game menu already closed; nothing to show again");
                return;
            }
            menu->uiMovie->SetVisible(true);
            logger::info("DovahHub: station probe: game menu screen shown again");
        });
    }

    // Hide the HUD while open, as the game's menus do; HUD-based minimaps otherwise show through
    // the item preview's see-through box. Only a HUD that was visible is hidden and restored.
    bool g_hudHiddenByDovahHub = false;

    void SetHudHiddenForDovahHub(bool a_hide)
    {
        DovahHub::GameThread::Defer([a_hide]() {
            if (a_hide) CompanionHud::Hide();
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui ? ui->GetMenu(RE::HUDMenu::MENU_NAME) : RE::GPtr<RE::IMenu>{};
            if (!menu || !menu->uiMovie) {
                g_hudHiddenByDovahHub = false;
                return;
            }
            if (a_hide) {
                if (!g_hudHiddenByDovahHub && menu->uiMovie->GetVisible()) {
                    menu->uiMovie->SetVisible(false);
                    g_hudHiddenByDovahHub = true;
                }
            } else if (g_hudHiddenByDovahHub) {
                menu->uiMovie->SetVisible(true);
                g_hudHiddenByDovahHub = false;
            }
        });
    }

    void RestoreContainerMenu();  // below
    void RestoreBarterMenu();  // below
    void RestoreImproveMenu();  // below
    void RestoreGiftMenu();  // below

    void CloseView()
    {
        // DHUB-150: a view that died (Magelight's RenderDead) still closes DovahHub: the HUD, the game's menus, the 3D
        // and the open state are put back whatever state the view is in; only the calls into the view need it valid.
        if (!g_isOpen || g_closePending) {
            return;
        }
        const bool viewValid = g_viewApi && g_viewApi->IsValid(g_view);
        if (!viewValid) {
            logger::warn("DovahHub: closing with the view gone; putting the game back without it");
        }

        g_closePending = true;
        ++g_obodyPresetRequest;
        ++g_storyUiRequest;
        g_isOpen = false;
        g_surfacesAllowed = false;
        DovahHub::ModuleHost::SetOpen(false);
        DovahHub::GameThread::Defer([]() { DropModulePreviews("DovahHub closed"); });

        // The station test hands the game's menu back open.
        const bool gameMenuStays = g_alchemyProbeHidden;
        RestoreAlchemyProbeMenu();
        RestoreContainerMenu();
        RestoreBarterMenu();
        RestoreImproveMenu();
        RestoreGiftMenu();
        SetHudHiddenForDovahHub(false);
        DovahHub::GameThread::Defer([]() { CloseOwnViews("DovahHub closes"); });  // DHUB-228: before the page hides
        DovahHub::GameThread::Defer([gameMenuStays]() { StopNativeItem3D(!gameMenuStays); });

        // The open mod menu closes with us.
        CloseMcmMod("DovahHub closed");

        // The taken-over station is never used after a close.
        if (g_craftStation) {
            logger::info("DovahHub: crafting station {} released", g_craftStation->name);
            g_craftStation.reset();
        }

        if (g_viewStateDirty) {
            g_viewStateDirty = false;
            SaveSettings();
            logger::info("DovahHub: last tab and selections saved ({})", g_viewState["route"]);
        }

        // The item-preview surface is a separate compositor layer, independent of the view's own
        // show/hide; it would keep rendering after Escape unless hidden here.
        if (g_renderLayerApi && g_previewSurface != Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            g_renderLayerApi->SetVisible(g_previewSurface, false);
        }
        if (g_renderLayerApi && g_peopleSurface != Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            g_renderLayerApi->SetVisible(g_peopleSurface, false);
        }

        // The page's gamepad poll stops until the next open.
        if (viewValid) {
            g_viewApi->ExecuteJavaScript(g_view, "window.dovahhubClosed && window.dovahhubClosed();");
            logger::info("DovahHub: Unfocus requested");
            g_viewApi->Unfocus(g_view);
        }
        logger::info("DovahHub: deferred hide queued");

        DovahHub::GameThread::Defer([]() {
            if (!g_closePending) {
                return;
            }

            g_closePending = false;
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
                logger::warn("DovahHub: deferred hide skipped because the Meridian view is invalid");
                return;
            }

            const bool hidden = g_viewApi->Hide(g_view);
            logger::info("DovahHub: hide completed ({})", hidden ? "true" : "false");
            logger::info("DovahHub: close complete");
            LogPlayerExtraLock("close");
        });
    }

