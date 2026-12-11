    // The passive Magelight view stays local to the game, outside the browser relay.
    // DHUB-221: the party card, as players know it (Settings > People > Show party card). The code keeps DHUB-201's
    // Companion HUD names. Its rules that don't need the game are CompanionHudModel.h's, tested on their own; this is
    // the game's side: who is in the party (the roster), what each of them shows (a beat), and what the page is sent.
    namespace CompanionHud
    {
        namespace Model = DovahHub::CompanionHudModel;

        Host::View::IViewAPI* host = nullptr;
        // Atomic: the menu sink hides the view at once from whatever thread sends the menu event (HideNow).
        std::atomic<Host::View::ViewHandle> view{ Host::View::INVALID_VIEW_HANDLE };
        std::atomic<bool> visible{ false };  // queried by the menu event sink
        bool triedCreate = false;
        std::optional<std::uint64_t> portraitEpoch;

        // Any thread: a DFC party message or a load asks for the roster again on the next beat; the page loading again
        // asks for everything again; the portrait studio saving a picture bumps every face's version.
        std::atomic<bool> rosterDue{ true };
        std::atomic<bool> pageFresh{ true };
        std::atomic<std::uint32_t> faceSaves{ 0 };

        // Game thread from here on.
        Model::Settings look;           // [CompanionHUD], given by Settings.inc
        std::string language = "en";
        std::string sentLook;           // the settings the page has
        bool sessionHidden = false;     // the show or hide key, for this session

        struct Roster
        {
            std::vector<RE::FormID> members;                          // the party's order
            std::unordered_map<RE::FormID, RE::FormID> horses;        // rider: horse (DFC's, which DovahStable registers)
            std::unordered_map<RE::FormID, Model::Activity> activity;  // DFC's waiting, relaxing, home
            std::set<RE::FormID> fallen;                              // died while in the party; until the player changes cell
            RE::TESObjectCELL* cell = nullptr;
        };
        Roster roster;
        Model::JoinOrder joinOrder;
        Model::Visibility visibility;

        // This fight's damage, per member, from Damage's running totals (DovahDamage_API.h GetActor).
        struct Fight
        {
            double baseDealt = 0.0;
            std::uint32_t baseKills = 0;
            Model::DamageWindow window;
            std::optional<double> endedAt;
            bool started = false;
        };
        std::unordered_map<RE::FormID, Fight> fights;
        inline constexpr double kDamageLinger = 5.0;  // the line goes 5 seconds after the fight

        std::vector<Model::Row> lastRows;
        std::string lastFrame;
        std::uint32_t beat = 0;
        bool lastBusy = true;           // a fight, or a bar moved on the last beat: read every beat
        std::optional<double> calmSince;
        inline constexpr std::uint32_t kRosterBeats = 7;  // the walk of loaded actors: about every 2 s
        inline constexpr std::uint32_t kCalmBeats = 3;    // calm: every third beat (900 ms)
        inline constexpr double kIdleSeconds = 10.0;
        inline constexpr int kIdleHealth = 90;

        // What the page drew last (dovahhubHudDrawn): its size after Auto and the hard limit, and the screen it's on.
        Model::Size drawnSize = Model::Size::Full;
        float screenWidth = 1920.0f, screenHeight = 1080.0f;
        std::vector<std::uint32_t> shownIds;
        std::vector<std::uint32_t> facesWanted;

        double Now()
        {
            return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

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
                host->ExecuteJavaScript(view, "window.dovahhubHudPatch && window.dovahhubHudPatch({\"reset\":true});");
            }
            lastRows.clear();
            lastFrame.clear();
            facesWanted.clear();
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

        // DFC's party messages (joined, left, orders, riding) arrive on the game thread: the roster is read again on the
        // next beat rather than waiting for the walk. Registered at kPostPostLoad (main.cpp).
        void OnDfcMessage(SKSE::MessagingInterface::Message* a_message)
        {
            if (!a_message) return;
            switch (a_message->type) {
            case DFC_API::kMsgJoined:
            case DFC_API::kMsgLeft:
            case DFC_API::kMsgOrderChanged:
            case DFC_API::kMsgRide:
                rosterDue = true;
                break;
            default:
                break;
            }
        }

        // At kPostPostLoad: DFC's messages, when DFC is loaded (sender "DovahFollowerControl").
        void ListenToDfc()
        {
            if (!::GetModuleHandleW(L"DovahFollowerControl.dll")) return;
            const bool connected = SKSE::GetMessagingInterface()->RegisterListener("DovahFollowerControl", OnDfcMessage);
            logger::info("DovahHub: party card: DFC's party messages {}", connected ? "connected" : "unavailable");
        }

        // A new save: nobody's join order, fight or fall carries over.
        void OnLoad()
        {
            rosterDue = true;
            DovahHub::GameThread::Defer([]() {
                joinOrder.Clear();
                visibility.Reset();
                fights.clear();
                roster = {};
                sessionHidden = false;
            });
        }

        // The host may call this from a worker thread (its events arrive as SKSE tasks): everything goes to the page
        // again on the next beat.
        void OnDomReady(Host::View::ViewHandle)
        {
            pageFresh = true;
            DovahHub::GameThread::Defer([]() { sentLook.clear(); });
        }

        void OnImageRequest(const char* a_payload)
        {
            DovahHub::Pictures::RequestImage(a_payload, [requestedView = view.load()](const char* script) {
                if (requestedView == view && host->IsValid(view)) host->ExecuteJavaScript(view, script);
            });
        }

        // The page says how it drew the card: the size after Auto and the hard limit, and its screen. Faces are wanted
        // only for rows drawn Full (FacesWanted), at the slot's size on this screen (FacePixels).
        void OnDrawn(const char* a_payload)
        {
            const std::string size = ExtractJsonStringField(a_payload, "size");
            const auto width = ExtractJsonNumberField(a_payload, "width");
            const auto height = ExtractJsonNumberField(a_payload, "height");
            DovahHub::GameThread::Defer([size, width, height]() {
                drawnSize = size == "compact" ? Model::Size::Compact : size == "minimal" ? Model::Size::Minimal : Model::Size::Full;
                if (width && height && *width >= 320.0 && *height >= 200.0 && *width <= 16384.0 && *height <= 16384.0) {
                    screenWidth = static_cast<float>(*width);
                    screenHeight = static_cast<float>(*height);
                }
                facesWanted = Model::FacesWanted(shownIds, drawnSize, look.portraits, visible.load());
            });
        }

        // DHUB-229 (live faces): who wants a face on screen now, and the slot's side in pixels. Game thread.
        const std::vector<std::uint32_t>& FacesWanted() { return facesWanted; }
        int FacePixels() { return Model::FacePixels(look.place.scale, screenWidth, screenHeight); }

        // DHUB-221: one actor as the model's Sample (CompanionHudModel.h), read on the game thread: vitals and their
        // maximums, level, fight, bleedout, distance and where from the camera.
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

        // The one place a member's face is chosen: the portrait the player chose, else the automatic one, else none (the
        // page shows the name's first letter). DHUB-229's live faces plug in here, ahead of the stills.
        std::string FaceFor(RE::Actor* a_actor)
        {
            const auto* file = a_actor->GetFile(0);
            const std::string plugin = file ? std::string(file->GetFilename()) : "Unknown";
            const auto chosen = g_portraitMap.find(plugin + "|" + HexFormId(a_actor->GetLocalFormID()));
            const auto picture = chosen != g_portraitMap.end() ? chosen->second : CachedAutoPortraitNameFor(a_actor);
            return picture.empty() ? std::string() : "portraits/" + picture;
        }

        RE::Actor* ActorById(RE::FormID a_id)
        {
            return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr;
        }

        // DFC's activity for its members, from GetPartyJson (game thread, so only at roster time).
        void ReadDfcActivity(const DFC_API::DFCApi1* a_dfc)
        {
            roster.activity.clear();
            const char* text = a_dfc && a_dfc->GetPartyJson ? a_dfc->GetPartyJson() : nullptr;
            if (!text || !*text) return;
            const auto party = nlohmann::json::parse(text, nullptr, false);
            if (party.is_discarded() || !party.contains("members") || !party["members"].is_array()) return;
            for (const auto& member : party["members"]) {
                if (!member.is_object() || !member.contains("id") || !member["id"].is_string()) continue;
                const auto id = static_cast<RE::FormID>(std::strtoul(member["id"].get<std::string>().c_str(), nullptr, 16));
                if (!id) continue;
                const bool home = member.contains("home") && member["home"].is_boolean() && member["home"].get<bool>();
                const std::string activity = member.contains("activity") && member["activity"].is_string() ? member["activity"].get<std::string>() : "";
                const auto kind = home ? Model::Activity::Home : Model::ActivityFromDfc(activity);
                if (kind != Model::Activity::None) roster.activity[id] = kind;
            }
        }

        // The roster: who is in the party, in its order. The walk of loaded actors (DHUB-201's every beat) runs here, every
        // seventh beat, on a DFC party message and after a load; with DFC its members list adds members who aren't loaded.
        void ReadRoster(RE::PlayerCharacter* a_player)
        {
            auto* cell = a_player->GetParentCell();
            if (cell != roster.cell) {
                roster.fallen.clear();  // a fallen member leaves the card when the player changes cell
                roster.cell = cell;
            }
            const std::set<RE::FormID> before(roster.members.begin(), roster.members.end());
            std::vector<RE::FormID> members;
            std::set<RE::FormID> seen;
            const auto add = [&](RE::FormID a_id) {
                if (seen.insert(a_id).second) members.push_back(a_id);
            };
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                lists->ForAllActors([&](RE::Actor* actor) {
                    if (!actor || actor == a_player) return RE::BSContainer::ForEachResult::kContinue;
                    if (actor->IsDead()) {
                        // someone in the party a moment ago who died here: Fallen while the body is near
                        if (before.contains(actor->GetFormID()) && actor->Is3DLoaded()) roster.fallen.insert(actor->GetFormID());
                    } else if (!actor->IsCommandedActor() && InPlayerParty(actor)) {
                        add(actor->GetFormID());
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            std::vector<std::uint32_t> slots;
            const auto* dfc = DFC_API::RequestApi();
            if (dfc && dfc->GetMembers) {
                slots.resize(dfc->GetMembers(nullptr, 0));
                slots.resize(dfc->GetMembers(slots.data(), static_cast<std::uint32_t>(slots.size())));
                for (const auto id : slots) {
                    // DFC's members who aren't loaded: away, with their activity
                    auto* actor = ActorById(id);
                    if (actor && actor != a_player && !actor->IsDead()) add(id);
                }
            }
            for (const auto id : roster.fallen) add(id);
            joinOrder.See(members);
            roster.members = Model::Order(std::move(members), slots, joinOrder);
            roster.horses.clear();
            if (const auto* dfc3 = DFC_API::RequestApi3(); dfc3 && dfc3->GetMemberHorse) {
                for (const auto id : roster.members) {
                    if (const auto horse = dfc3->GetMemberHorse(id)) roster.horses[id] = horse;
                }
            }
            ReadDfcActivity(dfc);
        }

        // What one beat shows: the rows drawn (the player's, the members shown and their summons and horses), the members
        // folded into "+N more", the away line, and the fight and hurt that drive Show.
        struct State
        {
            std::vector<Model::Row> rows;
            std::vector<std::uint32_t> shown;  // members drawn, in order, the player's row first
            std::vector<Model::Row> more;      // folded away: the "+N more" line
            std::vector<Model::Row> away;      // the away line
            Model::Size size = Model::Size::Full;
            std::size_t count = 0;             // the party, the player not counted
            bool anyCombat = false;
            bool anyHurt = false;
            bool idle = false;
        };

        Model::Row RowFor(RE::Actor* a_actor, RE::PlayerCharacter* a_player, Model::Kind a_kind, std::uint32_t a_owner)
        {
            auto sample = ReadSample(a_actor, a_player);
            if (sample.name.empty()) sample.name = a_actor->GetName() ? a_actor->GetName() : "";
            sample.kind = a_kind;
            sample.owner = a_owner;
            if (a_kind == Model::Kind::Member) {
                if (roster.fallen.contains(sample.id)) sample.dead = true;
                if (const auto it = roster.activity.find(sample.id); it != roster.activity.end()) sample.activity = it->second;
            }
            if (a_kind == Model::Kind::Player) sample.distance = 0.0f;
            auto row = Model::MakeRow(sample, look.lowPercent);
            if (!look.direction) row.arrow = -1;
            return row;
        }

        // A summon or a raised thrall under its owner, with the seconds its spell has left.
        void AddSummons(RE::Actor* a_owner, RE::PlayerCharacter* a_player, std::vector<Model::Row>& a_rows)
        {
            const auto* process = a_owner->GetMiddleHighProcess();
            if (!process) return;
            for (const auto& data : process->commandedActors) {
                const auto summon = data.commandedActor.get();
                if (!summon || summon->IsDead() || !summon->Is3DLoaded()) continue;
                auto row = RowFor(summon.get(), a_player, Model::Kind::Summon, a_owner->GetFormID());
                if (const auto* effect = data.activeEffect; effect && effect->duration > 0.0f) {
                    row.secondsLeft = static_cast<int>(std::ceil((std::max)(0.0f, effect->duration - effect->elapsedSeconds)));
                }
                if (!row.name.empty()) a_rows.push_back(std::move(row));
            }
        }

        // A horse on its rider's row while the rider is on it or it fights.
        void AddMount(RE::Actor* a_rider, RE::Actor* a_horse, RE::PlayerCharacter* a_player, std::vector<Model::Row>& a_rows)
        {
            if (!a_horse || a_horse->IsDead() || !a_horse->Is3DLoaded()) return;
            if (!a_rider->IsOnMount() && !a_horse->IsInCombat()) return;
            auto row = RowFor(a_horse, a_player, Model::Kind::Mount, a_rider->GetFormID());
            row.arrow = -1;
            if (!row.name.empty()) a_rows.push_back(std::move(row));
        }

        // This fight's damage for a member: noted when they start fighting, shown while they fight and 5 seconds after.
        void AddDamage(Model::Row& a_row, double a_now)
        {
            auto& fight = fights[a_row.id];
            const auto* damage = look.damageLine ? DovahHub::FeatureHost::DamageApi2() : nullptr;
            if (!damage || !damage->GetActor) {
                fights.erase(a_row.id);
                return;
            }
            DOVAHDAMAGE_API::ActorStats stats{};
            stats.size = sizeof(stats);
            const bool known = damage->GetActor(a_row.id, &stats) == DOVAHDAMAGE_API::Result::Ok;
            const double dealt = known ? stats.dealt : 0.0;
            const std::uint32_t kills = known ? stats.kills : 0;
            if (a_row.inCombat) {
                if (!fight.started || fight.endedAt) {
                    if (!fight.started || (fight.endedAt && a_now - *fight.endedAt >= kDamageLinger)) {
                        fight.baseDealt = dealt;
                        fight.baseKills = kills;
                        fight.window.Clear();
                    }
                    fight.started = true;
                    fight.endedAt.reset();
                }
                fight.window.Add(a_now, dealt);
            } else if (fight.started) {
                if (!fight.endedAt) fight.endedAt = a_now;
                if (a_now - *fight.endedAt >= kDamageLinger) {
                    fights.erase(a_row.id);
                    return;
                }
            } else {
                return;
            }
            a_row.dealt = static_cast<int>(std::lround((std::max)(0.0, dealt - fight.baseDealt)));
            a_row.kills = static_cast<int>(kills >= fight.baseKills ? kills - fight.baseKills : 0);
            a_row.perSecond = a_row.inCombat ? fight.window.PerSecond() : 0;
        }

        State Build(RE::PlayerCharacter* a_player, double a_now)
        {
            State state;
            const auto saves = faceSaves.load();
            std::vector<Model::Row> members;
            std::unordered_map<std::uint32_t, RE::Actor*> actors;
            for (const auto id : roster.members) {
                auto* actor = ActorById(id);
                if (!actor || actor == a_player) continue;
                auto row = RowFor(actor, a_player, Model::Kind::Member, 0);
                if (row.name.empty()) continue;
                ++state.count;
                if (row.state == Model::State::Away) {
                    if (look.away) state.away.push_back(std::move(row));
                    continue;
                }
                row.face = FaceFor(actor);
                row.faceVersion = saves;
                if (row.state == Model::State::Active || row.state == Model::State::Down) AddDamage(row, a_now);
                state.anyCombat = state.anyCombat || row.inCombat;
                state.anyHurt = state.anyHurt || Model::InDanger(row);
                actors[row.id] = actor;
                members.push_back(std::move(row));
            }
            state.anyCombat = state.anyCombat || a_player->IsInCombat();

            // The fold: Most rows, the player's own row counted, with the danger rule.
            std::vector<Model::FoldRow> weighed;
            for (const auto& row : members) weighed.push_back({ row.id, Model::InDanger(row) });
            const auto folded = Model::Fold(weighed, look.mostRows - (look.showSelf ? 1 : 0));
            const std::set<std::uint32_t> hidden(folded.hidden.begin(), folded.hidden.end());

            if (look.showSelf) {
                auto self = RowFor(a_player, a_player, Model::Kind::Player, 0);
                self.face = FaceFor(a_player);
                self.faceVersion = saves;
                state.anyHurt = state.anyHurt || Model::InDanger(self);
                state.shown.push_back(self.id);
                state.rows.push_back(std::move(self));
            }
            for (auto& row : members) {
                if (hidden.contains(row.id)) {
                    state.more.push_back(std::move(row));
                    continue;
                }
                state.shown.push_back(row.id);
                const auto id = row.id;
                state.rows.push_back(std::move(row));
                auto* actor = actors[id];
                if (look.summons) AddSummons(actor, a_player, state.rows);
                if (look.mounts) {
                    if (const auto horse = roster.horses.find(id); horse != roster.horses.end()) AddMount(actor, ActorById(horse->second), a_player, state.rows);
                }
            }
            // The player's summons and horse: under the player's row, or on lines of their own at the bottom.
            if (look.summons) AddSummons(a_player, a_player, state.rows);
            if (look.mounts && a_player->IsOnMount()) {
                RE::NiPointer<RE::Actor> horse;
                if (a_player->GetMount(horse) && horse) AddMount(a_player, horse.get(), a_player, state.rows);
            }
            state.size = Model::ChooseSize(look.size, state.shown.size());

            // Fade when idle: out of a fight, with the whole party above 90%, for 10 seconds.
            bool calm = !state.anyCombat;
            for (const auto& row : state.rows) {
                if (row.kind != Model::Kind::Summon && row.kind != Model::Kind::Mount && row.state == Model::State::Active && row.health < kIdleHealth) calm = false;
            }
            if (!calm) calmSince.reset();
            else if (!calmSince) calmSince = a_now;
            state.idle = look.fadeIdle && calmSince && a_now - *calmSince >= kIdleSeconds;
            return state;
        }

        nlohmann::json RowJson(const Model::Row& a_row)
        {
            nlohmann::json row{ { "id", a_row.id }, { "kind", Model::KindKey(a_row.kind) }, { "name", a_row.name },
                                { "level", a_row.level }, { "health", a_row.health }, { "magicka", a_row.magicka },
                                { "stamina", a_row.stamina }, { "state", Model::StateKey(a_row.state) } };
            if (a_row.owner) row["owner"] = a_row.owner;
            if (a_row.activity != Model::Activity::None) row["activity"] = Model::ActivityKey(a_row.activity);
            if (a_row.inCombat) row["combat"] = true;
            if (a_row.low) row["low"] = true;
            if (a_row.arrow >= 0) {
                row["arrow"] = a_row.arrow;
                row["metres"] = a_row.metres;
            }
            if (a_row.secondsLeft >= 0) row["seconds"] = a_row.secondsLeft;
            if (!a_row.face.empty()) {
                row["face"] = a_row.face;
                row["faceVersion"] = a_row.faceVersion;
            }
            if (a_row.dealt >= 0) row["damage"] = { a_row.dealt, a_row.kills, a_row.perSecond };
            return row;
        }

        nlohmann::json FrameJson(const State& a_state)
        {
            nlohmann::json more = nlohmann::json::array(), away = nlohmann::json::array();
            for (const auto& row : a_state.more) {
                more.push_back({ { "id", row.id }, { "name", row.name }, { "health", row.health }, { "danger", Model::InDanger(row) } });
            }
            for (const auto& row : a_state.away) {
                nlohmann::json one{ { "id", row.id }, { "name", row.name } };
                if (row.activity != Model::Activity::None) one["activity"] = Model::ActivityKey(row.activity);
                away.push_back(std::move(one));
            }
            return { { "order", a_state.shown }, { "more", std::move(more) }, { "away", std::move(away) },
                     { "size", Model::SizeKey(a_state.size) }, { "count", a_state.count }, { "fight", a_state.anyCombat },
                     { "idle", a_state.idle } };
        }

        // The page's whole state at once, for DovahHub's own page (the settings page's preview and Move and size) and a
        // page that loaded again.
        nlohmann::json StateJson(const State& a_state)
        {
            nlohmann::json rows = nlohmann::json::array();
            for (const auto& row : a_state.rows) rows.push_back(RowJson(row));
            return { { "reset", true }, { "rows", std::move(rows) }, { "frame", FrameJson(a_state) } };
        }

        // The settings the page draws with: the look, the switches it honours, and the language for its few words.
        nlohmann::json LookJson()
        {
            return { { "anchor", Model::AnchorKey(look.place.anchor) }, { "x", look.place.x }, { "y", look.place.y },
                     { "scale", look.place.scale }, { "horizontal", look.horizontal }, { "opacity", look.opacity },
                     { "mostRows", look.mostRows }, { "portraits", look.portraits }, { "level", look.level },
                     { "combatState", look.combatState }, { "lowWarning", look.lowWarning }, { "direction", look.direction },
                     { "damageLine", look.damageLine }, { "language", language } };
        }

        // Settings.inc: at load, and on every change from the settings page or the language.
        void SetLook(const Model::Settings& a_look, const std::string& a_language)
        {
            look = a_look;
            language = a_language.empty() ? "en" : a_language;
            lastBusy = true;
        }

        void SendLook()
        {
            auto text = LookJson().dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
            if (text == sentLook) return;
            const auto script = "window.dovahhubHudSettings && window.dovahhubHudSettings(" + text + ");";
            if (host->ExecuteJavaScript(view, script.c_str())) sentLook = std::move(text);
        }

        void Send(const State& a_state)
        {
            if (pageFresh.exchange(false)) {
                lastRows.clear();
                lastFrame.clear();
                sentLook.clear();
            }
            SendLook();
            const auto frame = FrameJson(a_state).dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
            const auto diff = Model::Compare(lastRows, a_state.rows);
            lastBusy = a_state.anyCombat || !diff.changed.empty();
            if (diff.Empty() && frame == lastFrame) return;
            nlohmann::json patch;
            if (lastRows.empty() && lastFrame.empty()) patch["reset"] = true;
            nlohmann::json rows = nlohmann::json::array();
            for (const auto& row : diff.changed) rows.push_back(RowJson(row));
            patch["rows"] = std::move(rows);
            patch["removed"] = diff.removed;
            if (frame != lastFrame) patch["frame"] = nlohmann::json::parse(frame);
            const auto script = "window.dovahhubHudPatch && window.dovahhubHudPatch(" + patch.dump(-1, ' ', true, nlohmann::json::error_handler_t::replace) + ");";
            if (host->ExecuteJavaScript(view, script.c_str())) {
                lastRows = a_state.rows;
                lastFrame = frame;
            }
        }

        void Tick(bool a_enabled)
        {
            if (!a_enabled) {
                triedCreate = false;
                visibility.Reset();
            }
            if (!a_enabled || sessionHidden || !Available() || !CanShow()) {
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
                rosterDue = true;
            }

            ++beat;
            if (rosterDue.exchange(false) || beat % kRosterBeats == 0 || player->GetParentCell() != roster.cell) ReadRoster(player);
            // Calm, and showing: every third beat. A fight, a bar that moved, a page to fill: every beat.
            if (visible.load() && !lastBusy && !pageFresh.load() && beat % kCalmBeats != 0) return;

            const double now = Now();
            const auto state = Build(player, now);
            const bool wanted = visibility.Update(look.show, state.anyCombat, state.anyHurt, now);
            if (!wanted || (state.rows.empty() && state.away.empty() && state.more.empty())) {
                lastBusy = state.anyCombat;
                Hide();
                return;
            }

            if (!host->IsValid(view)) {
                Hide();
                if (triedCreate) return;
                triedCreate = true;
                const Host::View::ViewCreateInfo info{ "DovahHub/companion-hud.html", false, OnDomReady };
                view = host->CreateHudView(&info);
                logger::info("DovahHub: party card view {}", view ? "created" : "not created");
                if (!view) return;
                host->RegisterListener(view, "dovahhubHudImage", OnImageRequest);
                host->RegisterListener(view, "dovahhubHudDrawn", OnDrawn);
            }
            if (host->IsReady(view)) Send(state);
            shownIds = state.shown;
            // Show also starts the page on a host that loads a hidden view on demand.
            if (!visible.load()) visible = host->Show(view);
            facesWanted = Model::FacesWanted(shownIds, drawnSize, look.portraits, visible.load());
        }

        // DovahHub's own page: the card's state now, for the settings page's preview and Move and size. Built from the
        // same roster and beat, whether the card is on or not; an empty party is the page's to fill with a sample.
        std::string PageState()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !g_saveReady.load()) return "{\"reset\":true,\"rows\":[],\"frame\":{\"order\":[],\"more\":[],\"away\":[],\"count\":0}}";
            ReadRoster(player);
            const auto state = Build(player, Now());
            return StateJson(state).dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
        }

        // The show or hide key, for this session (Gifts.inc's input handler).
        void ToggleForSession()
        {
            sessionHidden = !sessionHidden;
            logger::info("DovahHub: party card {} for this session (its key)", sessionHidden ? "hidden" : "shown");
            if (sessionHidden) Hide();
            lastBusy = true;
        }

        std::string LookJsonText() { return LookJson().dump(-1, ' ', true, nlohmann::json::error_handler_t::replace); }
    }
