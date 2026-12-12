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
            std::function<void(const std::string&)> onDrop;
            std::chrono::steady_clock::time_point queued;
            std::uint64_t generation = 0;
            std::string lastWhy;
        };
        std::mutex mutex;  // devices queue from the web server's threads
        std::deque<Job> jobs;
        std::atomic<bool> draining{ false };
        constexpr std::size_t kMaxJobs = 32;

        void Tell(bool a_ok, const std::string& a_message)
        {
            const Json result{ { "ok", a_ok }, { "message", a_message } };
            const auto script = "window.dovahhubRemoteResult && window.dovahhubRemoteResult(" + result.dump(-1, ' ', false, Json::error_handler_t::replace) + ");";
            DovahHub::Web::BrowsersOnly(true);
            DovahHub::Core::RunScript(script);
            DovahHub::Web::BrowsersOnly(false);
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
            for (;;) {
                Job job;
                bool hasJob = false;
                bool isExpired = false;
                bool wrongGen = false;
                const auto why = Why();
                const auto gen = g_characterGeneration.load();
                {
                    const std::lock_guard lock{ mutex };
                    if (jobs.empty()) break;
                    const auto now = std::chrono::steady_clock::now();
                    auto& front = jobs.front();
                    if (front.generation != gen) {
                        wrongGen = true;
                    } else if (why.empty()) {
                        hasJob = true;
                    } else if (now - front.queued >= kExpiry) {
                        front.lastWhy = why;
                        isExpired = true;
                    } else {
                        break;  // in order: the rest wait behind it
                    }
                    job = std::move(front);
                    jobs.pop_front();
                }
                if (wrongGen) {
                    const auto msg = DovahHub::Ui("{0} didn't work.", job.title);
                    if (job.onDrop) job.onDrop(msg);
                    Tell(false, msg);
                    continue;
                }
                if (isExpired) {
                    logger::info("DovahHub: remote action {} from {} dropped: {}", job.title, job.device, job.lastWhy);
                    const auto msg = DovahHub::Ui("{0} didn't run: {1} for 5 seconds.", job.title, job.lastWhy);
                    if (job.onDrop) job.onDrop(msg);
                    Tell(false, msg);
                    continue;
                }
                if (hasJob) {
                    logger::info("DovahHub: remote action {} from {}", job.title, job.device);
                    try {
                        job.run();
                    } catch (const std::exception& e) {
                        logger::error("DovahHub: remote action {} threw: {}", job.title, e.what());
                        const auto msg = DovahHub::Ui("{0} didn't work.", job.title);
                        if (job.onDrop) job.onDrop(msg);
                        Tell(false, msg);
                    } catch (...) {
                        const auto msg = DovahHub::Ui("{0} didn't work.", job.title);
                        if (job.onDrop) job.onDrop(msg);
                        Tell(false, msg);
                    }
                }
            }
            bool more = false;
            {
                const std::lock_guard lock{ mutex };
                more = !jobs.empty();
            }
            if (more) Schedule();
        }

        void Reset()
        {
            std::deque<Job> dropped;
            {
                const std::lock_guard lock{ mutex };
                dropped.swap(jobs);
            }
            if (dropped.empty()) return;
            DovahHub::GameThread::Run([dropped = std::move(dropped)]() {
                for (const auto& job : dropped) {
                    const auto msg = DovahHub::Ui("{0} didn't work.", job.title);
                    if (job.onDrop) job.onDrop(msg);
                    Tell(false, msg);
                }
            });
        }

        // Any thread.
        bool Enqueue(std::string a_title, std::string a_device, std::function<void()> a_run,
                     std::function<void(const std::string&)> a_onDrop = {})
        {
            {
                const std::lock_guard lock{ mutex };
                if (jobs.size() >= kMaxJobs) return false;
                jobs.push_back({ std::move(a_title), std::move(a_device), std::move(a_run), std::move(a_onDrop),
                                 std::chrono::steady_clock::now(), g_characterGeneration.load(), {} });
            }
            DovahHub::GameThread::Defer([]() { Drain(); });
            return true;
        }

        // Web access's hook: a device's call that changes something (DHUB-101 already refused it without Actions).
        void WebCall(Host::View::ListenerCallback a_callback, std::string a_payload, std::string a_name, std::string a_device)
        {
            const auto title = a_name.starts_with("dovahhub") ? a_name.substr(8) : a_name;
            if (!Enqueue(title, a_device, [a_callback, a_payload]() { a_callback(a_payload.c_str()); })) {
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
                    out.push_back({ { "id", "loadout." + std::to_string(loadout.id) }, { "title", loadout.name }, { "available", !LoadoutsImpl::working } });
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

        // dovahhubRemoteAction {id, confirmed} + origin/actions/device from the server.
        void OnAction(const char* a_payload)
        {
            const auto request = Json::parse(a_payload ? a_payload : "", nullptr, false);
            if (!request.is_object()) return;
            const auto text = [&](const char* a_key) {
                return request.contains(a_key) && request[a_key].is_string() ? request[a_key].get<std::string>() : std::string();
            };
            const auto id = text("id").substr(0, 100);
            const bool actions = request.contains("actions") && request["actions"].is_boolean() && request["actions"].get<bool>();
            const bool mayAct = text("origin") != "remote" || actions;
            const auto device = text("device").substr(0, 40);
            const bool confirmed = request.contains("confirmed") && request["confirmed"].is_boolean() && request["confirmed"].get<bool>();
            const auto generation = g_characterGeneration.load();
            DovahHub::GameThread::Defer([id, mayAct, device, confirmed, generation]() {
                if (!g_saveReady.load() || generation != g_characterGeneration.load()) {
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
                    if (!Enqueue(name, device, [number]() {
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
                        })) {
                        Tell(false, DovahHub::Ui("{0} didn't run: too many actions are waiting.", name));
                    }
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
                if (!Enqueue(title, device, [moduleId, requestName, title, body = payload.dump(-1, ' ', false, Json::error_handler_t::replace)]() {
                        const auto found = DovahHub::Modules::Modules().FindAndEnterCall(moduleId);
                        if (!found || !found->onRequest) {
                            Tell(false, DovahHub::Ui("{0} didn't work.", title));
                            return;
                        }
                        const char* raw = found->onRequest(requestName.c_str(), body.c_str(), found->user);
                        const auto reply = Json::parse(raw ? std::string_view(raw, strnlen(raw, DovahHub::Modules::kMaxPushBytes)) : std::string_view("{}"), nullptr, false);
                        const bool failed = reply.is_object() && reply.contains("error");
                        const char* key = failed ? "error" : "message";
                        const auto said = reply.is_object() && reply.contains(key) && reply[key].is_string() ? reply[key].get<std::string>() : std::string();
                        if (!said.empty()) Tell(!failed, said);
                        else if (failed) Tell(false, DovahHub::Ui("{0} didn't work.", title));
                        else Tell(true, DovahHub::Ui("{0}: done.", title));
                    })) {
                    Tell(false, DovahHub::Ui("{0} didn't run: too many actions are waiting.", title));
                }
            });
        }
    }

    void OnWebRemoteAction(const char* a_payload) { RemoteImpl::OnAction(a_payload); }
