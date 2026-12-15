    // ---- DHUB-102: the action queue for phones and tablets -------------------------------------------------------------
    // Every action a device asks for (a core call that changes something, a module's listed action, a quick action) waits
    // here until the game allows it: a save loaded and not loading, no game menu open (they own the player), not in
    // dialogue. One that can't run within 5 seconds is dropped and the devices are told why. Drained on the game thread by
    // the pump, every 100 ms while anything waits.
    namespace RemoteImpl
    {
        using Json = nlohmann::json;
        constexpr auto kExpiry = std::chrono::seconds(5);

        struct Job
        {
            std::string title, device;
            std::function<void()> run;
            std::uint64_t generation;
            std::chrono::steady_clock::time_point queued;
            std::string lastWhy;
            std::function<void(const std::string&)> drop;  // DHUB-187: told why, when it never runs
        };
        std::mutex mutex;  // devices queue from the web server's threads
        std::deque<Job> jobs;
        std::atomic<bool> draining{ false };
        constexpr std::size_t kMaxJobs = 32;
        std::uint64_t RequestGeneration()
        {
            const auto generation = DovahHub::SaveLifecycle::Lifecycle().OriginEpoch();
            return g_saveReady.load() ? generation : 0;
        }

        bool SameSave(std::uint64_t a_generation)
        {
            return a_generation != 0 && a_generation == g_characterGeneration.load();
        }

        void Tell(bool a_ok, const std::string& a_message)
        {
            const Json result{ { "ok", a_ok }, { "message", a_message } };
            const auto script = "window.dovahhubRemoteResult && window.dovahhubRemoteResult(" + result.dump(-1, ' ', false, Json::error_handler_t::replace) + ");";
            DovahHub::Web::BrowsersOnly(true);
            DovahHub::Core::RunScript(script);
            DovahHub::Web::BrowsersOnly(false);
        }

        void DropForSaveChange(const Job& a_job)
        {
            logger::info("DovahHub: remote action {} from {} dropped: save changed", a_job.title, a_job.device);
            const auto message = DovahHub::Ui("Wait for the game to finish loading.");
            Tell(false, message);
            if (a_job.drop) a_job.drop(message);
        }

        // Why the game can't take an action now, or "".
        std::string Why()
        {
            auto* ui = RE::UI::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!g_saveReady.load() || !player || !player->Is3DLoaded() || (ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME))) return DovahHub::Ui("the game was loading");
            if (ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) return DovahHub::Ui("you were in dialogue");
            if (ui && ui->GameIsPaused()) return DovahHub::Ui("a game menu was open");
            return {};
        }

        void Drain();

        void Schedule()
        {
            if (draining.exchange(true)) return;
            DovahHub::GameThread::After(std::chrono::milliseconds(100), []() { Drain(); });
        }

        void Drain()
        {
            draining = false;
            const auto why = Why();
            std::vector<Job> ready, expired, stale;
            {
                const std::lock_guard lock{ mutex };
                const auto now = std::chrono::steady_clock::now();
                while (!jobs.empty()) {
                    auto& job = jobs.front();
                    if (!SameSave(job.generation)) {
                        stale.push_back(std::move(job));
                    } else if (now - job.queued >= kExpiry) {
                        if (!why.empty()) job.lastWhy = why;
                        expired.push_back(std::move(job));
                    } else if (why.empty()) {
                        ready.push_back(std::move(job));
                    } else {
                        break;  // in order: the rest wait behind it
                    }
                    jobs.pop_front();
                }
            }
            for (const auto& job : stale) DropForSaveChange(job);
            for (std::size_t i = 0; i < ready.size(); ++i) {
                auto& job = ready[i];
                if (!SameSave(job.generation) || !g_saveReady.load()) {
                    DropForSaveChange(job);
                    continue;
                }
                if (std::chrono::steady_clock::now() - job.queued >= kExpiry) {
                    expired.push_back(std::move(job));
                    continue;
                }
                // DHUB-268: the action before may have opened a menu or started a conversation: the game is asked
                // again for each one, and this one and the rest wait at the front, in order.
                if (i > 0 && !Why().empty()) {
                    const std::lock_guard lock{ mutex };
                    for (auto back = ready.size(); back-- > i;) jobs.push_front(std::move(ready[back]));
                    break;
                }
                logger::info("DovahHub: remote action {} from {}", job.title, job.device);
                if (!DovahHub::Boundary::Run("a phone action", job.run)) Tell(false, DovahHub::Ui("{0} didn't work.", job.title));  // DHUB-268
            }
            for (auto& job : expired) {
                logger::info("DovahHub: remote action {} from {} dropped: {}", job.title, job.device, job.lastWhy);
                const auto message = job.lastWhy.empty() ? DovahHub::Ui("The game is busy — try again in a moment.") :
                                     DovahHub::Ui("{0} didn't run: {1} for 5 seconds.", job.title, job.lastWhy);
                Tell(false, message);
                if (job.drop) job.drop(message);
            }
            bool more = false;
            {
                const std::lock_guard lock{ mutex };
                more = !jobs.empty();
            }
            if (more) Schedule();
        }

        // Any thread. Revert has already advanced the character generation.
        void Revert()
        {
            DovahHub::GameThread::Defer([]() { Drain(); });
        }

        // Any thread.
        bool Enqueue(std::uint64_t a_generation, std::string a_title, std::string a_device, std::function<void()> a_run,
            std::function<void(const std::string&)> a_drop = {})
        {
            {
                const std::lock_guard lock{ mutex };
                if (jobs.size() >= kMaxJobs) return false;
                jobs.push_back({ std::move(a_title), std::move(a_device), std::move(a_run), a_generation,
                    std::chrono::steady_clock::now(), {}, std::move(a_drop) });
            }
            DovahHub::GameThread::Defer([]() { Drain(); });
            return true;
        }

        // Web access's hook: a device's call that changes something (DHUB-101 already refused it without Actions).
        void WebCall(Host::View::ListenerCallback a_callback, std::string a_payload, std::string a_name, std::string a_device)
        {
            const auto generation = RequestGeneration();
            const auto title = a_name.starts_with("dovahhub") ? a_name.substr(8) : a_name;
            if (!Enqueue(generation, title, a_device, [a_callback, a_payload]() { a_callback(a_payload.c_str()); })) {
                DovahHub::GameThread::Defer([title]() { Tell(false, DovahHub::Ui("{0} didn't run: too many actions are waiting.", title)); });
            }
        }

        // ---- quick actions: the Now page's buttons ---------------------------------------------------------------------
        // Equip each loadout, and every module action listed as quick. Ids: "loadout.<id>", "<module>.<request>".
        Json QuickActions()
        {
            Json out = Json::array();
            {
                const std::lock_guard lock{ LoadoutsImpl::mutex };
                for (const auto& loadout : LoadoutsImpl::state.loadouts) {
                    out.push_back({ { "id", "loadout." + std::to_string(loadout.id) }, { "title", loadout.name }, { "available", !LoadoutsImpl::Working() } });
                }
            }
            for (const auto& module : DovahHub::Modules::Modules().List()) {
                for (const auto& action : module.remote.actions) {
                    if (!action.quick) continue;
                    Json row{ { "id", module.id + "." + action.request }, { "title", action.title }, { "module", module.id } };
                    if (action.confirm) {
                        row["confirm"] = true;
                        if (!action.confirmText.empty()) row["confirmText"] = action.confirmText;
                    }
                    out.push_back(std::move(row));
                }
            }
            return out;
        }

        // dovahhubRemoteAction {id, confirmed, save} + origin/actions/device/saveGeneration from the server. save is the
        // save the phone's Now page showed (0 from an older page); one that isn't this save is refused (DHUB-199).
        void OnAction(const char* a_payload)
        {
            const auto request = Json::parse(a_payload ? a_payload : "", nullptr, false);
            if (!request.is_object()) return;
            const auto generation = DovahHub::JsonRead::Value(request, "saveGeneration", RequestGeneration());
            const auto id = DovahHub::JsonRead::Value(request, "id", std::string()).substr(0, 100);
            const bool mayAct = DovahHub::JsonRead::Value(request, "origin", std::string()) != "remote" || DovahHub::JsonRead::Value(request, "actions", false);
            const auto device = DovahHub::JsonRead::Value(request, "device", std::string()).substr(0, 40);
            const bool confirmed = DovahHub::JsonRead::Value(request, "confirmed", false);
            const auto shown = DovahHub::JsonRead::Value(request, "save", std::uint64_t{ 0 });
            DovahHub::GameThread::Defer([id, mayAct, device, confirmed, generation, shown]() {
                if (!SameSave(generation) || (shown != 0 && shown != generation) || !g_saveReady.load()) {
                    Tell(false, DovahHub::Ui("Wait for the game to finish loading."));
                    return;
                }
                if (!mayAct) {
                    Tell(false, DovahHub::Ui("This device can only look. Turn on its Actions in DovahHub's Settings in the game."));
                    return;
                }
                if (id.starts_with("loadout.")) {
                    std::uint32_t number = 0;
                    try {
                        number = static_cast<std::uint32_t>(std::stoul(id.substr(8)));
                    } catch (const std::exception&) {
                        return;
                    }
                    std::string name;
                    {
                        const std::lock_guard lock{ LoadoutsImpl::mutex };
                        const auto* found = DovahHub::Loadouts::Find(LoadoutsImpl::state, number);
                        if (found) name = found->name;
                    }
                    if (name.empty()) {
                        Tell(false, DovahHub::Ui("That loadout no longer exists."));
                        return;
                    }
                    if (!Enqueue(generation, name, device, [number]() {
                        DovahHub::Loadouts::Loadout loadout;
                        {
                            const std::lock_guard lock{ LoadoutsImpl::mutex };
                            const auto* found = DovahHub::Loadouts::Find(LoadoutsImpl::state, number);
                            if (!found) return;
                            loadout = *found;
                        }
                        std::string why;
                        const auto result = LoadoutsImpl::Start(loadout, "remote", [](bool a_ok, const std::string& a_message) { Tell(a_ok, a_message); }, &why);
                        if (result != DOVAHHUB_API::Result::Ok) Tell(false, why.empty() ? DovahHub::Ui("Load a save first.") : why);
                    })) Tell(false, DovahHub::Ui("{0} didn't run: too many actions are waiting.", name));
                    return;
                }
                const auto dot = id.find('.');
                if (dot == std::string::npos) return;
                const auto moduleId = id.substr(0, dot), requestName = id.substr(dot + 1);
                const auto module = DovahHub::Modules::Modules().Find(moduleId);
                if (!module) return;
                const auto action = std::find_if(module->remote.actions.begin(), module->remote.actions.end(), [&](const auto& a) { return a.request == requestName; });
                if (action == module->remote.actions.end()) return;
                if (action->confirm && !confirmed) {
                    Tell(false, DovahHub::Ui("{0} needs a confirm tap.", action->title));
                    return;
                }
                auto payload = Json::parse(action->payload, nullptr, false);
                if (!payload.is_object()) payload = Json::object();
                payload["origin"] = "remote";
                payload["language"] = DovahHub::Core::LanguageCode();
                const auto title = action->title;
                if (!Enqueue(generation, title, device, [moduleId, requestName, title, body = payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)]() {
                    // DHUB-268: a module gone since the tap is told as "didn't work", never as silence or "done".
                    const auto found = DovahHub::Modules::Modules().Find(moduleId);
                    if (!found || !found->onRequest) { Tell(false, DovahHub::Ui("{0} didn't work.", title)); return; }
                    const DovahHub::Modules::Registry::Call call{ DovahHub::Modules::Modules(), found->handle };  // DHUB-159
                    if (!call) { Tell(false, DovahHub::Ui("{0} didn't work.", title)); return; }
                    const char* raw = found->onRequest(requestName.c_str(), body.c_str(), found->user);
                    const auto reply = Json::parse(raw ? std::string_view(raw, strnlen(raw, DovahHub::Modules::kMaxPushBytes)) : std::string_view("{}"), nullptr, false);
                    const bool failed = reply.is_object() && reply.contains("error") && !reply["error"].is_null() &&
                        (!reply["error"].is_boolean() || reply["error"].get<bool>());
                    const auto said = reply.is_object() ? DovahHub::JsonRead::Value(reply, failed ? "error" : "message", std::string()) : std::string();
                    if (!said.empty()) Tell(!failed, said);
                    else if (failed) Tell(false, DovahHub::Ui("{0} didn't work.", title));
                    else Tell(true, DovahHub::Ui("{0}: done.", title));
                })) Tell(false, DovahHub::Ui("{0} didn't run: too many actions are waiting.", title));
            });
        }
    }

    void OnWebRemoteAction(const char* a_payload) { RemoteImpl::OnAction(a_payload); }
