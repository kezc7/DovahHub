    // The passive Magelight view stays local to the game, outside the browser relay.
    namespace CompanionHud
    {
        Host::View::IViewAPI* host = nullptr;
        // Atomic: the menu sink hides the view at once from whatever thread sends the menu event (HideNow).
        std::atomic<Host::View::ViewHandle> view{ Host::View::INVALID_VIEW_HANDLE };
        std::atomic<bool> visible{ false };  // queried by the menu event sink
        bool triedCreate = false;
        std::optional<std::uint64_t> portraitEpoch;
        std::string lastSnapshot;

        bool Available()
        {
            return host && host->SupportsHudView();
        }

        // A load or a fade is starting: take the strip off the screen now, from any thread (the host's show and hide are
        // any-thread), without waiting for the pump, which may not run again until the load is over. Hide() still runs
        // on the game thread for the rest.
        void HideNow()
        {
            const auto shown = view.load();
            if (host && visible.load() && shown != Host::View::INVALID_VIEW_HANDLE) host->Hide(shown);
        }

        void Hide()
        {
            if (!visible.exchange(false)) return;
            host->Hide(view);
            // Clear the page while hidden so a previous party cannot flash on a later show.
            if (host->IsReady(view)) {
                host->ExecuteJavaScript(view, "window.dovahhubHudUpdate([]);");
            }
            lastSnapshot.clear();
        }

        bool CanShow()
        {
            if (!g_saveReady.load() || g_isOpen || g_closePending || host->HasAnyFocus()) return false;
            auto* ui = RE::UI::GetSingleton();
            if (!ui || !ui->IsShowingMenus() || ui->GameIsPaused() || ui->IsApplicationMenuOpen() ||
                ui->IsItemMenuOpen() || ui->IsModalMenuOpen() || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::FaderMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::Console::MENU_NAME)) return false;
            const auto hud = ui->GetMenu(RE::HUDMenu::MENU_NAME);
            return hud && hud->uiMovie && hud->uiMovie->GetVisible() && std::none_of(ui->menuStack.begin(), ui->menuStack.end(),
                [&hud](const auto& menu) { return menu && menu.get() != hud.get() && menu->UsesMenuContext(); });
        }

        class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && a_event->opening && visible.load()) {
                    if (a_event->menuName == RE::LoadingMenu::MENU_NAME || a_event->menuName == RE::FaderMenu::MENU_NAME) HideNow();
                    DovahHub::GameThread::Defer([]() {
                        if (visible.load() && !CanShow()) Hide();
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void RegisterMenuSink(RE::UI* a_ui)
        {
            static MenuSink sink;
            a_ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
        }

        // The host may call this from a worker thread (its events arrive as SKSE tasks), and Tick reads lastSnapshot on
        // the game thread: so the clear goes there.
        void OnDomReady(Host::View::ViewHandle)
        {
            DovahHub::GameThread::Defer([]() { lastSnapshot.clear(); });
        }

        void OnImageRequest(const char* a_payload)
        {
            DovahHub::Pictures::RequestImage(a_payload, [requestedView = view.load()](const char* script) {
                if (requestedView == view && host->IsValid(view)) host->ExecuteJavaScript(view, script);
            });
        }

        // DHUB-221: one actor as the model's Sample (CompanionHudModel.h), read on the game thread. The strip sends its
        // three vitals from it today, rounded by the model's Percent, which is the arithmetic it always used; the rest
        // (level, fight, bleedout, distance, where from the camera) is read for the upgrade.
        DovahHub::CompanionHudModel::Sample ReadSample(RE::Actor* a_actor, RE::PlayerCharacter* a_player)
        {
            DovahHub::CompanionHudModel::Sample sample;
            sample.id = a_actor->GetFormID();
            if (const char* name = PersonName(a_actor)) sample.name = name;
            sample.level = a_actor->GetLevel();
            sample.health = a_actor->GetActorValue(RE::ActorValue::kHealth);
            sample.healthMax = a_actor->GetActorValueMax(RE::ActorValue::kHealth);
            sample.magicka = a_actor->GetActorValue(RE::ActorValue::kMagicka);
            sample.magickaMax = a_actor->GetActorValueMax(RE::ActorValue::kMagicka);
            sample.stamina = a_actor->GetActorValue(RE::ActorValue::kStamina);
            sample.staminaMax = a_actor->GetActorValueMax(RE::ActorValue::kStamina);
            sample.loaded = a_actor->Is3DLoaded();
            sample.dead = a_actor->IsDead();
            const auto* state = a_actor->AsActorState();
            sample.bleedout = state && state->IsBleedingOut();
            sample.inCombat = a_actor->IsInCombat();
            const auto at = a_actor->GetPosition();
            sample.distance = a_player->GetPosition().GetDistance(at);
            // the camera looks along its node's +Y (as Keepsakes' placement reads it)
            if (const auto* camera = RE::PlayerCamera::GetSingleton(); camera && camera->cameraRoot) {
                const auto& frame = camera->cameraRoot->world;
                sample.bearing = DovahHub::CompanionHudModel::Bearing(frame.rotate.entry[0][1], frame.rotate.entry[1][1],
                    frame.translate.x, frame.translate.y, at.x, at.y);
            }
            return sample;
        }

        nlohmann::json Snapshot(RE::PlayerCharacter* a_player)
        {
            nlohmann::json rows = nlohmann::json::array();
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) return rows;

            // Sort by reference ID, so process-list order and changing vitals never move a row.
            std::map<RE::FormID, RE::Actor*> followers;
            lists->ForAllActors([&](RE::Actor* actor) {
                if (actor && actor != a_player && actor->Is3DLoaded() && !actor->IsDead() && InPlayerParty(actor)) {
                    followers.try_emplace(actor->GetFormID(), actor);
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });

            for (const auto& [id, actor] : followers) {
                const auto sample = ReadSample(actor, a_player);
                if (sample.name.empty()) continue;
                const auto* file = actor->GetFile(0);
                const std::string plugin = file ? std::string(file->GetFilename()) : "Unknown";
                const auto chosen = g_portraitMap.find(plugin + "|" + HexFormId(actor->GetLocalFormID()));
                const auto picture = chosen != g_portraitMap.end() ? chosen->second : CachedAutoPortraitNameFor(actor);
                using DovahHub::CompanionHudModel::Percent;
                rows.push_back({
                    { "id", id }, { "name", sample.name }, { "portrait", picture.empty() ? "" : "portraits/" + picture },
                    { "health", Percent(sample.health, sample.healthMax) },
                    { "magicka", Percent(sample.magicka, sample.magickaMax) },
                    { "stamina", Percent(sample.stamina, sample.staminaMax) }
                });
            }
            return rows;
        }

        void Tick(bool a_enabled)
        {
            if (!a_enabled) triedCreate = false;
            if (!a_enabled || !Available() || !CanShow()) {
                Hide();
                return;
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded() || player->IsDead()) {  // nothing to show over the death camera
                Hide();
                return;
            }

            const auto epoch = g_characterGeneration.load();
            if (portraitEpoch != epoch) {
                Hide();
                LoadPortraitMetadata();
                portraitEpoch = epoch;
            }
            const auto rows = Snapshot(player);
            if (rows.empty()) {
                Hide();
                return;
            }

            if (!host->IsValid(view)) {
                Hide();
                if (triedCreate) return;
                triedCreate = true;
                const Host::View::ViewCreateInfo info{ "DovahHub/companion-hud.html", false, OnDomReady };
                view = host->CreateHudView(&info);
                if (!view) return;
                host->RegisterListener(view, "dovahhubHudImage", OnImageRequest);
            }
            if (host->IsReady(view)) {
                auto snapshot = rows.dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
                if (snapshot != lastSnapshot) {
                    const auto script = "window.dovahhubHudUpdate(" + snapshot + ");";
                    if (host->ExecuteJavaScript(view, script.c_str())) lastSnapshot = std::move(snapshot);
                }
            }
            // Show also starts the page on a host that loads a hidden view on demand.
            if (!visible.load()) visible = host->Show(view);
        }
    }
