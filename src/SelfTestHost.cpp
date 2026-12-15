#include "pch.h"
#include "SelfTestHost.h"

#include "GameThread.h"
#include "ModuleHost.h"
#include "ModuleRegistry.h"
#include "plugin.h"
#include "third_party/nlohmann/json.hpp"

#include <atomic>
#include <chrono>
#include <ctime>
#include <memory>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <thread>

namespace DovahHub::SelfTestHost
{
    namespace
    {
        using DOVAHHUB_API::Result;
        using Json = nlohmann::json;

        SelfTest::Runner g_runner;
        std::atomic_bool g_enabled{ false };
        std::atomic_bool g_ticking{ false };
        std::atomic<std::uint64_t> g_runs{ 0 };      // counts runs; DovahHub's own checks hold the one they belong to
        std::atomic<std::uint64_t> g_hostTurn{ 0 };  // that run while DovahHub's own checks are on, else 0

        std::mutex g_fileLock;
        std::ofstream g_file;  // the run's own log, flushed line by line so a crash keeps every line before it
        std::filesystem::path g_path;
        std::string g_fileName;

        // DHUB-114, game thread only: the menus open when the run started, the menus closed after a turn and when
        // that's checked, and how long the next turn waits for them to go.
        std::vector<std::string> g_atStart;
        std::vector<std::string> g_closing;
        std::int64_t g_closingUntil = 0;
        constexpr std::int64_t kCloseWaitMs = 300;

        // DHUB-115, game thread only: the wait for a fight to end before the next turn.
        SelfTest::CombatGate g_combat;

        std::int64_t Now()
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        Result ToResult(SelfTest::Status a_status)
        {
            switch (a_status) {
            case SelfTest::Status::Ok: return Result::Ok;
            case SelfTest::Status::InvalidArgument: return Result::InvalidArgument;
            case SelfTest::Status::InvalidModule: return Result::InvalidModule;
            case SelfTest::Status::Duplicate: return Result::Duplicate;
            default: return Result::NotReady;
            }
        }

        void WriteLine(const std::string& a_line)
        {
            logger::info("{}", a_line);
            const std::lock_guard lock(g_fileLock);
            if (g_file.is_open()) {
                g_file << a_line << '\n';
                g_file.flush();
            }
        }

        void PushPage(std::string a_script)
        {
            if (!ModuleHost::IsOpen()) return;  // the page asks for the whole list when Settings opens
            GameThread::Run([script = std::move(a_script)]() { Core::RunScript(script); });
        }

        void PushState()
        {
            PushPage("window.dovahhubSelfTestState && window.dovahhubSelfTestState(" + PageJson() + ");");
        }

        // Lines out to the file and DovahHub.log, rows to the page.
        void Emit(const std::vector<SelfTest::Record>& a_records)
        {
            for (const auto& record : a_records) {
                WriteLine(record.line);
                PushPage("window.dovahhubSelfTestRow && window.dovahhubSelfTestRow(" + record.row.dump(-1, ' ', false, Json::error_handler_t::replace) + ");");
            }
        }

        // Every game menu open now, and whether it pauses the game.
        std::vector<SelfTest::OpenMenu> OpenMenus()
        {
            std::vector<SelfTest::OpenMenu> out;
            auto* ui = RE::UI::GetSingleton();
            if (!ui) return out;
            for (const auto& [name, entry] : ui->menuMap) {
                const std::string_view text = name.c_str() ? std::string_view(name.c_str()) : std::string_view{};
                if (text.empty() || !entry.menu || !ui->IsMenuOpen(text)) continue;
                out.push_back(SelfTest::OpenMenu{ std::string(text), entry.menu->PausesGame() });
            }
            return out;
        }

        std::string MenuNames(const std::vector<std::string>& a_names)
        {
            std::string out;
            for (const auto& name : a_names) out += (out.empty() ? "" : ", ") + name;
            return out.empty() ? std::string("none") : out;
        }

        // A turn is over and its settle time is up: close what the module left open, count it against that module,
        // and hold the next turn until the menus are gone. False while the next turn should wait.
        bool CheckMenus(std::int64_t a_now)
        {
            if (!g_closing.empty()) {
                if (a_now < g_closingUntil) return false;
                for (const auto& menu : g_closing) {
                    auto* ui = RE::UI::GetSingleton();
                    if (ui && ui->IsMenuOpen(menu)) {
                        // Counted once against the module that left it; the modules after it aren't blamed too.
                        logger::warn("DovahHub: self-test: {} didn't close; it stays open for the rest of the run", menu);
                        g_atStart.push_back(menu);
                    }
                }
                g_closing.clear();
            }
            const auto who = g_runner.MenuCheckDue(a_now);
            if (!who) return true;
            const auto left = SelfTest::LeftOpen(g_atStart, OpenMenus());
            auto* queue = RE::UIMessageQueue::GetSingleton();
            for (const auto& menu : left) {
                logger::warn("DovahHub: self-test: module {} left {} open; closing it before the next module", *who, menu);
                if (queue) queue->AddMessage(RE::BSFixedString(menu), RE::UI_MESSAGE_TYPE::kHide, nullptr);
            }
            Emit(g_runner.CloseTurn(left));
            if (left.empty()) return true;
            g_closing = left;
            g_closingUntil = a_now + kCloseWaitMs;
            return false;
        }

        // Who is in combat now: the player, then each follower (the game's teammate flag) that is alive.
        std::vector<std::string> Fighting()
        {
            std::vector<std::string> out;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return out;
            if (player->IsInCombat()) out.emplace_back("the player");
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                lists->ForAllActors([&](RE::Actor* a_actor) {
                    if (!a_actor || a_actor == player || !a_actor->IsPlayerTeammate() || a_actor->IsDead() || !a_actor->IsInCombat()) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    const char* name = a_actor->GetDisplayFullName();
                    out.emplace_back(name && *name ? name : std::format("{:08X}", a_actor->GetFormID()));
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            return out;
        }

        // Before the next turn: wait while the player or a follower is fighting, up to 10 s. False while it waits.
        // The lines go to the run's file as notes ("# ...") and to DovahHub.log.
        bool CombatClear(std::int64_t a_now)
        {
            const auto upcoming = g_runner.Upcoming();
            if (!upcoming) return true;
            auto* ui = RE::UI::GetSingleton();
            std::vector<std::string> lines;
            const bool clear = g_combat.Clear(Fighting(), g_runner.LastTurn(), *upcoming, ui && ui->GameIsPaused(), a_now, lines);
            for (const auto& line : lines) {
                logger::warn("DovahHub: self-test: {}", line);
                const std::lock_guard lock(g_fileLock);
                if (g_file.is_open()) {
                    g_file << "# " << line << '\n';
                    g_file.flush();
                }
            }
            return clear;
        }

        std::string RunJson(const std::string& a_runId)
        {
            const Json run{ { "runId", a_runId }, { "lang", Core::LanguageCode() }, { "host", std::string(Plugin::VERSION_TEXT) },
                            { "hubOpen", ModuleHost::IsOpen() } };
            return run.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        }

        void HostStart(const char* a_runJson, void*)
        {
            SelfTestChecks::Start(g_hostTurn.load(), a_runJson ? a_runJson : "{}");
        }

        void EndRun()
        {
            const auto summary = g_runner.Summarise(Now());
            const auto line = SelfTest::Runner::SummaryLine(summary);
            WriteLine(line);
            std::filesystem::path path;  // DHUB-282: the file's path and name are read under its lock, as they are written
            {
                const std::lock_guard lock(g_fileLock);
                if (g_file.is_open()) g_file.close();
                path = g_path;
            }
            logger::info("DovahHub: self-test {} finished: {} passed, {} failed, {} skipped; written to {}", summary.runId, summary.totals.pass,
                         summary.totals.fail, summary.totals.skip, path.string());
            PushState();
        }

        // Every 100 ms while a run is on (the ticker below posts it): the time-out, then the next module's turn.
        void Tick()
        {
            if (!g_ticking.load()) return;  // DHUB-262: a Tick posted before the run ended (or was aborted) does nothing
            const auto now = Now();
            const auto timedOut = g_runner.Tick(now);
            if (!timedOut.empty()) {
                if (timedOut.front().module == SelfTest::kHostName) g_hostTurn.store(0);
                Emit(timedOut);
            }
            if (!CheckMenus(now)) return;
            if (!CombatClear(now)) return;
            if (const auto next = g_runner.Next(now)) {
                const auto runJson = RunJson(g_runner.RunId());
                if (next->id == SelfTest::kHostModule) g_hostTurn.store(g_runs.load());
                logger::info("DovahHub: self-test: {}'s turn ({})", next->name, runJson);
                PushState();
                // API review L3: a module's start runs inside the registry's call guard, as every other callback does,
                // so UnregisterModule waits for it, and a module unregistered since its turn came is never called.
                std::optional<Modules::Registry::Call> call;
                if (next->id != SelfTest::kHostModule) {
                    call.emplace(Modules::Modules(), next->id);
                    if (!*call) {
                        logger::info("DovahHub: self-test: {} was unregistered before its turn; skipped", next->name);
                        std::vector<SelfTest::Record> records;
                        std::string why;
                        g_runner.Report(next->id, R"({"step":"start","result":"skip","detail":"unregistered before its turn"})", why, records);
                        g_runner.Finish(next->id, Now(), records);
                        Emit(records);
                        if (!g_runner.Running() && g_ticking.exchange(false)) EndRun();
                        return;
                    }
                }
                try {
                    next->start(runJson.c_str(), next->user);
                } catch (...) {
                    logger::error("DovahHub: self-test: {}'s start threw", next->name);
                    std::vector<SelfTest::Record> records;
                    std::string why;
                    const auto id = next->id;
                    g_runner.Report(id, R"({"step":"start","result":"fail","detail":"its start threw an exception"})", why, records);
                    g_runner.Finish(id, Now(), records);
                    Emit(records);
                }
            }
            if (!g_runner.Running() && g_ticking.exchange(false)) EndRun();
        }

        // Every 100 ms while a run is on it posts Tick to the game thread, so no task queues itself again. DHUB-193: on the
        // timer thread, not a sleeping thread of its own; it stops itself when the run ends.
        void StartTicker()
        {
            // DHUB-262: one ticker at a time: a new run's cancels the last run's, and each one cancels only its own id, so
            // a run started just after one ended can't leave the old one repeating.
            static std::atomic<DovahHub::Timer::Id> ticker{ 0 };
            if (const auto last = ticker.exchange(0)) DovahHub::Timer::Shared().Cancel(last);
            auto own = std::make_shared<std::atomic<DovahHub::Timer::Id>>(0);
            const auto id = DovahHub::Timer::Shared().Every(std::chrono::milliseconds(100), [own]() {
                if (!g_ticking.load()) {
                    DovahHub::Timer::Shared().Cancel(own->load());
                    return;
                }
                GameThread::Defer([]() { Tick(); });
            }, DovahHub::Timer::LogName("the self-test ticker"));
            own->store(id);
            ticker = id;
        }
    }

    Result Register(DOVAHHUB_API::ModuleId a_module, std::string_view a_name, DOVAHHUB_API::SelfTestStartFn a_start, void* a_user)
    {
        const auto status = g_runner.Register(a_module, a_name, a_start, a_user);
        if (status == SelfTest::Status::Ok) {
            logger::info("DovahHub: module {} registered a self-test", a_name);
        } else {
            logger::warn("DovahHub: module {} self-test not registered ({})", a_name, status == SelfTest::Status::Duplicate ? "Duplicate" : "InvalidArgument");
        }
        return ToResult(status);
    }

    Result Report(DOVAHHUB_API::ModuleId a_module, const char* a_stepJson)
    {
        if (!a_stepJson) return Result::InvalidArgument;
        std::vector<SelfTest::Record> records;
        std::string why;
        const auto status = g_runner.Report(a_module, std::string_view(a_stepJson, strnlen(a_stepJson, 4096)), why, records);
        if (status == SelfTest::Status::InvalidArgument) logger::warn("DovahHub: self-test step refused (InvalidArgument): {}", why);
        Emit(records);
        return ToResult(status);
    }

    Result Finish(DOVAHHUB_API::ModuleId a_module)
    {
        std::vector<SelfTest::Record> records;
        const auto status = g_runner.Finish(a_module, Now(), records);
        Emit(records);
        return ToResult(status);
    }

    void Forget(DOVAHHUB_API::ModuleId a_module)
    {
        Emit(g_runner.Forget(a_module, Now()));
    }

    // DHUB-262: a load or a new game ends a run that is on: the turn running is written as a FAIL and the run's summary
    // as it stands. Game thread (the lifecycle's PreLoad and NewGame steps).
    void Abort(std::string_view a_why)
    {
        if (!g_ticking.exchange(false)) return;
        g_hostTurn.store(0);
        logger::info("DovahHub: self-test aborted: {}", a_why);
        Emit(g_runner.Abort(a_why, Now()));
        EndRun();
    }

    void SetEnabled(bool a_enabled) { g_enabled.store(a_enabled); }
    bool Enabled() { return g_enabled.load(); }

    std::string Start()
    {
        if (!g_enabled.load()) return "off";
        if (g_ticking.load()) return "running";
        std::time_t now = std::time(nullptr);
        std::tm local{};
        localtime_s(&local, &now);
        std::string runId = SelfTest::RunId(local);
        const auto logs = SKSE::log::log_directory();
        const auto folder = logs ? *logs : std::filesystem::path(".");
        std::error_code error;
        for (int n = 2; std::filesystem::exists(folder / ("DovahSuite-SelfTest-" + runId + ".log"), error) && n < 100; ++n) {
            runId = SelfTest::RunId(local) + "-" + std::to_string(n);
        }

        std::vector<std::string> without;
        for (const auto& id : ModuleHost::RegisteredIds()) {
            const auto module = Modules::Modules().Find(id);
            if (!module || !g_runner.HasTest(module->handle)) without.push_back(id);
        }
        const SelfTest::Entry host{ SelfTest::kHostModule, std::string(SelfTest::kHostName), &HostStart, nullptr };
        g_runner.SetMenuCheck(true);
        if (!g_runner.Begin(runId, host, without, Now())) return "running";
        g_atStart.clear();
        for (const auto& menu : OpenMenus()) g_atStart.push_back(menu.name);
        g_closing.clear();
        g_combat.Reset();
        g_runs.fetch_add(1);
        std::filesystem::path path;
        bool opened = false;
        {
            const std::lock_guard lock(g_fileLock);
            g_fileName = "DovahSuite-SelfTest-" + runId + ".log";
            g_path = folder / g_fileName;
            if (g_file.is_open()) g_file.close();
            g_file.open(g_path, std::ios::out | std::ios::trunc);
            path = g_path;
            opened = g_file.is_open();
        }
        if (!opened) logger::warn("DovahHub: self-test: {} couldn't be opened; the lines go to DovahHub.log only", path.string());
        WriteLine(std::format("# DovahSuite self-test {}: DovahHub {} on {}, language {}", runId, Plugin::VERSION_TEXT, Core::HostName(), Core::LanguageCode()));
        logger::info("DovahHub: self-test {} started; writing {}", runId, path.string());
        logger::info("DovahHub: self-test: menus open at the start, never counted as left open: {}", MenuNames(g_atStart));
        g_ticking.store(true);
        PushState();
        StartTicker();
        return {};
    }

    std::string PageJson()
    {
        const auto summary = g_runner.Summarise(Now());
        std::string file;
        {
            const std::lock_guard lock(g_fileLock);
            file = g_fileName;
        }
        Json out{ { "enabled", g_enabled.load() }, { "running", summary.running }, { "finished", summary.finished }, { "runId", summary.runId },
                  { "current", summary.current }, { "file", file }, { "rows", summary.rows }, { "without", summary.without },
                  { "timedOut", summary.timedOut },
                  { "totals", { { "pass", summary.totals.pass }, { "fail", summary.totals.fail }, { "skip", summary.totals.skip } } },
                  { "modules", summary.modules }, { "ms", summary.ms } };
        return out.dump(-1, ' ', false, Json::error_handler_t::replace);
    }

    void ReportHost(std::string_view a_step, SelfTest::Outcome a_outcome, std::string_view a_detail)
    {
        const Json step{ { "step", std::string(a_step) },
                         { "result", a_outcome == SelfTest::Outcome::Pass ? "pass" : a_outcome == SelfTest::Outcome::Fail ? "fail" : "skip" },
                         { "detail", SelfTest::CleanDetail(a_detail) } };
        std::vector<SelfTest::Record> records;
        std::string why;
        if (g_runner.Report(SelfTest::kHostModule, step.dump(-1, ' ', false, Json::error_handler_t::replace), why, records) == SelfTest::Status::InvalidArgument) {
            logger::warn("DovahHub: self-test: DovahHub's own step {} refused: {}", a_step, why);
        }
        Emit(records);
    }

    void FinishHost()
    {
        g_hostTurn.store(0);
        Finish(SelfTest::kHostModule);
    }

    std::uint64_t HostTurn() { return g_hostTurn.load(); }
}
