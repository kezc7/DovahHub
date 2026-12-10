#include "SelfTest.h"

#include "GameThread.h"
#include "Hub.h"
#include "HubLink.h"
#include "Input.h"
#include "Launcher.h"
#include "Settings.h"
#include "features/menu/core/Keys.h"
#include "features/menu/core/Relay.h"
#include "features/menu/core/SelfTest.h"

#include <chrono>

namespace DovahMenu::SelfTest
{
    namespace
    {
        namespace ST = DovahMenu::Core::SelfTest;
        namespace Keys = DovahMenu::Core::Keys;
        using ST::Result;
        using Clock = std::chrono::steady_clock;
        using DovahMenu::Core::Entry;
        using DovahMenu::Core::OpenMethod;
        using Settle = DovahMenu::Core::Relay::Settle;

        // Magelight's own menu while a page holds its UI mode. DovahMenu's lingers a few frames after it
        // closes (DMN-28), so it alone is not taken as the launched mod's menu.
        constexpr std::string_view kMagelightFocus = "MagelightFocus";

        // Timings in ms, and in input intervals (25 ms) for the waits that need the game clear in a row.
        constexpr int kOpenMs = 3000;      // DovahMenu takes UI mode and its page is ready
        // The launch's outcome: the launcher answers (release 2 s, launcher 5 s, relay wait 1.5 s), then DovahMenu
        // watches 3 s for the menu (DMN-30, the same check a pick from the list gets).
        constexpr int kOutcomeMs = 13000;
        constexpr int kCloseMs = 6000;     // the Esc press, or the second toggle through the launcher (5 s)
        constexpr int kSettleTicks = 600;  // 15 s for the game to be clear before the run
        constexpr int kBackTicks = ST::kCloseWaitMs / 25;  // 5 s for the game to have its input back after closing (DMN-32)
        constexpr int kStrayTicks = 80;    // 2 s for a menu the step closed itself to go
        constexpr int kFinalTicks = 120;   // 3 s after DovahMenu's own close
        constexpr int kKeyMs = 6000;       // DMN-35: release 2 s, then up to 1.5 s for the game to be clear, then two frames

        enum class Phase
        {
            Delay,       // after a load, before anything
            Settle,      // nothing in front of the game
            WaitOpen,    // DovahMenu opening
            WaitLaunch,  // the launch's outcome: the launcher's answer, then whether a menu came up
            WaitClose,   // the Esc press, or the second toggle
            WaitBack,    // the game clear again
            WaitStrays,  // menus the step closed itself going (DMN-32)
            WaitFinal,   // DovahMenu's own close (the close step)
            WaitKey,     // DMN-35: the hotkey step's press, and the listener
        };

        struct Run
        {
            std::string why;
            bool hosted = false;
            int delayMs = 0;
            Clock::time_point begun = Clock::now();
            Clock::time_point phaseAt = begun;
            Clock::time_point closeAt = begun;   // closing began
            Phase phase = Phase::Delay;
            ST::Report report;
            std::vector<ST::PlannedStep> plan;
            std::vector<Entry> listed;
            std::size_t index = 0;
            bool opened = false;    // the open step passed
            std::string blocked;    // a menu that would not close: the later launches can't run
            Entry entry;            // the mod being launched
            ST::ModRun mod;
            int escPresses = 0;
            std::vector<std::string> before;  // the menus open just before this mod's launch (DMN-32)
            std::uint64_t token = 0;  // callbacks from an earlier mod's step are ignored
            std::optional<Hub::LaunchOutcome> answer;  // the launch's outcome
            std::optional<bool> closed;  // the Esc press, or the second toggle, finished
            ST::KeyRun key;              // DMN-35: the hotkey step
            Settle settle{ 3, kSettleTicks };
        };

        std::unique_ptr<Run> g_run;  // game thread
        bool g_ranFromIni = false;

        void Next();

        int Ms(Clock::time_point a_since)
        {
            return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - a_since).count());
        }

        bool WorldLoaded()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui || ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
                return false;
            }
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->Is3DLoaded();
        }

        // What is in front of the game: another mod's Magelight page, or a menu that pauses the game or shows
        // a cursor. a_withFocus: Magelight's focus menu counts too.
        std::string InFront(bool a_withFocus)
        {
            if (Hub::OtherOwnsUIMode()) {
                return "another mod's Magelight page";
            }
            return Input::MenuInFront(a_withFocus ? std::string_view{} : kMagelightFocus);
        }

        // Nothing is open in front of the game, DovahMenu's included, and no launch is waiting.
        bool GameClear()
        {
            return InFront(true).empty() && !Hub::IsOpen() && !Hub::OwnsUIMode() && !Hub::Busy() && !Launcher::Busy();
        }

        void Enter(Phase a_phase)
        {
            g_run->phase = a_phase;
            g_run->phaseAt = Clock::now();
        }

        void StartSettle(Phase a_phase, int a_ticks)
        {
            g_run->settle = Settle(3, a_ticks);
            g_run->settle.Begin();
            Enter(a_phase);
        }

        void Report(std::string_view a_step, Result a_result, std::string_view a_detail)
        {
            logger::info("{}", g_run->report.Add(a_step, a_result, a_detail));
            if (g_run->hosted) {
                HubLink::ReportSelfTestStep(ST::Report::StepJson(g_run->report.Steps().back()));
            }
        }

        void Finish()
        {
            logger::info("{}", g_run->report.Done(static_cast<std::uint64_t>(Ms(g_run->begun))));
            const bool hosted = g_run->hosted;
            g_run.reset();
            Hub::DropLaunchObserver();
            Input::WatchKey(0, {});  // DMN-53: a run aborted during the hotkey step leaves no key watch behind
            if (hosted) {
                HubLink::FinishSelfTest();
            }
        }

        const ST::PlannedStep& Current() { return g_run->plan[g_run->index]; }

        void Advance()
        {
            ++g_run->index;
            Next();
        }

        // ---- one mod --------------------------------------------------------------------------

        void FinishMod()
        {
            auto& run = *g_run;
            const auto verdict = ST::Judge(run.mod);
            Report(Current().name, verdict.result, verdict.detail);
            if (!run.mod.stillOpen.empty()) {
                run.blocked = run.mod.stillOpen;
            }
            Advance();
        }

        void StartBack() { StartSettle(Phase::WaitBack, kBackTicks); }

        // What is still in front of the game when the step has to stop, for the verdict.
        std::string StillOpen()
        {
            const auto inFront = InFront(true);
            return !inFront.empty() ? inFront : Hub::IsOpen() ? std::string("DovahMenu") : std::string("a launch that never finished");
        }

        // DMN-32: a step never ends with a menu open that wasn't open before the launch, other than the mod's own
        // (the Journal a late Esc opens). Such a menu is closed through the game's UI message queue, never a key,
        // and the verdict says so. a_clear: the game was already clear of menus in front.
        void SweepStrays(bool a_clear)
        {
            auto& run = *g_run;
            auto strays = ST::Strays(run.before, Input::OpenMenus(), run.mod.opened);
            if (strays.empty() || !run.mod.closedStrays.empty()) {
                if (!a_clear) {
                    run.mod.stillOpen = StillOpen();
                }
                FinishMod();
                return;
            }
            for (const auto& menu : strays) {
                logger::warn("DovahMenu: self-test: {} is open after the {} step and wasn't before it; closing it", menu, run.entry.id);
                Input::HideMenu(menu);
            }
            run.mod.closedStrays = std::move(strays);
            StartSettle(Phase::WaitStrays, kStrayTicks);
        }

        void PressEsc()
        {
            auto& run = *g_run;
            ++run.escPresses;
            run.closed.reset();
            const auto token = run.token;
            if (!Input::PressKey(Keys::kEscape, [token](bool a_ok) {
                    if (g_run && g_run->token == token) {
                        g_run->closed = a_ok;
                    }
                })) {
                logger::warn("DovahMenu: self-test: could not press Esc (the game window is not in front, or a key is being pressed)");
                StartBack();
                return;
            }
            Enter(Phase::WaitClose);
        }

        // DMN-36: how a launcher-checked route entry was closed: the mod's own close calls, or Magelight's for a view.
        std::string ClosedByRoute(const DovahMenu::Core::Entry& a_entry)
        {
            const auto* routeEntry = DovahMenu::Core::FindRouteEntry(a_entry.route);
            return routeEntry && !routeEntry->viewName.empty() ? "Magelight's ReleaseUIMode and ShowView" : "its own close calls";
        }

        void BeginClose()
        {
            auto& run = *g_run;
            run.closeAt = Clock::now();
            run.closed.reset();
            if (run.mod.method == OpenMethod::PapyrusRoute && run.mod.checkedByLauncher && run.mod.accepted) {
                // DMN-34: an overlay (Devotion's Book of Days) isn't a menu Esc can reach: the mod's own close calls,
                // then its own check that it's gone.
                const auto token = run.token;
                Launcher::Close(run.entry, [token](bool a_ok, std::string) {
                    if (g_run && g_run->token == token) {
                        g_run->closed = a_ok;
                    }
                });
                Enter(Phase::WaitClose);
                return;
            }
            if (run.mod.method == OpenMethod::MagelightToggleVisible && run.mod.accepted) {
                // A HUD view: the launcher toggles it back and checks Magelight's IsVisible again.
                const auto token = run.token;
                Launcher::Launch(run.entry, false, [token](bool a_ok, std::string) {
                    if (g_run && g_run->token == token) {
                        g_run->closed = a_ok;
                    }
                });
                Enter(Phase::WaitClose);
                return;
            }
            if (InFront(false).empty()) {
                StartBack();  // nothing to close (or only DovahMenu's own focus menu, which goes by itself)
                return;
            }
            PressEsc();
        }

        void StartLaunch()
        {
            auto& run = *g_run;
            ++run.token;
            run.mod = {};
            run.mod.method = run.entry.method;
            run.mod.checkedByLauncher = DovahMenu::Core::CheckedByLauncher(run.entry);
            run.mod.relay = run.entry.relay.empty() ? std::string() : Keys::ChordName(run.entry.relay);
            run.answer.reset();
            run.closed.reset();
            run.escPresses = 0;
            run.before = Input::OpenMenus();
            const auto token = run.token;
            if (!Hub::LaunchForTest(run.entry.id, [token](Hub::LaunchOutcome a_outcome) {
                    if (g_run && g_run->token == token) {
                        g_run->answer = std::move(a_outcome);
                    }
                })) {
                Report(Current().name, Result::Fail, "DovahMenu could not start the launch (a launch was already waiting, or the mod left the list)");
                Advance();
                return;
            }
            Enter(Phase::WaitLaunch);
        }

        // ---- DMN-35: a hotkey, pressed as a pick from the Hotkeys section --------------------------

        void FinishKey()
        {
            auto& run = *g_run;
            Input::WatchKey(0, {});
            run.key.waitedMs = Ms(run.phaseAt);
            const auto verdict = ST::JudgeKey(run.key);
            Report("hotkey", verdict.result, verdict.detail);
            Advance();
        }

        void StartKey()
        {
            auto& run = *g_run;
            ++run.token;
            run.key = {};
            run.closeAt = Clock::now();
            const auto token = run.token;
            Input::WatchKey(ST::kTestKey, [token](std::string a_inFront) {
                if (g_run && g_run->token == token) {
                    g_run->key.seen = true;
                    g_run->key.inFront = std::move(a_inFront);
                    g_run->key.seenMs = Ms(g_run->closeAt);
                }
            });
            run.key.started = Hub::PressKeyForTest(ST::kTestKey, [token](bool a_sent, std::string a_detail) {
                if (g_run && g_run->token == token) {
                    g_run->key.answered = true;
                    g_run->key.sent = a_sent;
                    g_run->key.detail = std::move(a_detail);
                }
            });
            Enter(Phase::WaitKey);
            if (!run.key.started) {
                FinishKey();
            }
        }

        // ---- DovahMenu itself -----------------------------------------------------------------

        void Opened()
        {
            auto& run = *g_run;
            const auto& step = Current();
            if (step.name == "open") {
                run.opened = true;
                Report("open", Result::Pass,
                       std::format("the page is on screen, ready, with {} mods listed, and holds Magelight's UI mode ({} ms)", run.listed.size(),
                                   Ms(run.phaseAt)));
                Advance();
            } else if (step.name == "close") {
                run.closeAt = Clock::now();
                Hub::Close();
                StartSettle(Phase::WaitFinal, kFinalTicks);
            } else if (step.name == "hotkey") {
                StartKey();
            } else {
                StartLaunch();
            }
        }

        void OpenFailed(const std::string& a_why)
        {
            const auto& step = Current();
            Report(step.name, Result::Fail, (step.name == "open" ? "DovahMenu did not open: " : "DovahMenu did not open again first: ") + a_why);
            if (Hub::IsOpen()) {
                Hub::Close();
            }
            Advance();
        }

        void BeginOpen()
        {
            g_run->phaseAt = Clock::now();
            if (Hub::IsOpen() && Hub::OwnsUIMode() && Hub::PageReady()) {
                Opened();
                return;
            }
            switch (Hub::Open()) {
            case DOVAHMENU_API::Result::Ok:
                Enter(Phase::WaitOpen);
                return;
            case DOVAHMENU_API::Result::Busy:
                OpenFailed("another mod holds Magelight's UI mode");
                return;
            default:
                OpenFailed(Hub::Available() ? "Magelight did not take the request, or no game is loaded (see the line above)" :
                                              "there is no DovahMenu page (Magelight UI is missing, or its overlay stopped)");
                return;
            }
        }

        void PadStep()
        {
            if (!Input::ControllerAvailable()) {
                Report("pad", Result::Skip, "DovahMenu's controller hook is not installed (see \"input dispatch call\" at load), so there is no combo state");
            } else if (Input::PadHeld()) {
                Report("pad", Result::Fail, "the controller combo is still holding a button back from the game");
            } else {
                const auto& combo = Settings::Get().controllerCombo;
                Report("pad", Result::Pass,
                       combo == "Off" ? std::string("the combo is off and holds no button back from the game") :
                                        std::format("the {} combo holds no button back from the game", combo));
            }
        }

        // The next step, in plan order. Steps decided without the game are reported here at once.
        void Next()
        {
            while (g_run) {
                auto& run = *g_run;
                if (run.index >= run.plan.size()) {
                    Finish();
                    return;
                }
                const auto& step = run.plan[run.index];
                if (step.name == "open") {
                    BeginOpen();
                    return;
                }
                if (step.name == "pad") {
                    PadStep();
                    ++run.index;
                    continue;
                }
                std::string skip = step.skip;
                if (skip.empty() && !run.opened) {
                    skip = "DovahMenu did not open";
                } else if (skip.empty() && !run.blocked.empty()) {
                    skip = run.blocked + " is still open from an earlier step";
                } else if (skip.empty() && step.name != "close" && Ms(run.begun) > ST::kBudgetMs) {
                    skip = std::format("out of time: no launch starts after {} s, so the run ends within DovahHub's 180 s", ST::kBudgetMs / 1000);
                }
                if (!skip.empty()) {
                    Report(step.name, Result::Skip, skip);
                    ++run.index;
                    continue;
                }
                if (step.name != "close" && step.name != "hotkey") {
                    const auto found = std::find_if(run.listed.begin(), run.listed.end(), [&](const Entry& a_entry) { return a_entry.id == step.entryId; });
                    if (found == run.listed.end()) {
                        Report(step.name, Result::Fail, "it is no longer in the list");
                        ++run.index;
                        continue;
                    }
                    run.entry = *found;
                }
                BeginOpen();
                return;
            }
        }
    }

    bool Start(const char* a_why, bool a_hosted, int a_delayMs)
    {
        GameThread::Check("starting the self-test");
        const std::string why = a_why ? a_why : "?";
        if (g_run) {
            logger::info("DovahMenu: self-test: {} asked for a run, but one is going", why);
            return false;
        }
        g_run = std::make_unique<Run>();
        g_run->why = why;
        g_run->hosted = a_hosted;
        g_run->delayMs = a_delayMs > 0 ? a_delayMs : 0;
        Enter(Phase::Delay);
        logger::info("DovahMenu: self-test started ({}){}; it opens every mod in the list in turn", why,
                     a_delayMs > 0 ? std::format(", beginning in {} s", a_delayMs / 1000) : std::string());
        Input::Wake();
        return true;
    }

    void Abort(const char* a_why)
    {
        if (g_run) {
            Report("run", Result::Fail, std::format("{} during the run, so its later steps could not run", a_why ? a_why : "a load"));
            Finish();
        }
    }

    void GameLoaded(const char* a_why)
    {
        Abort(a_why);
        if (Settings::Get().selfTest && !g_ranFromIni) {
            g_ranFromIni = true;
            Settings::ClearSelfTest();
            Start("[Debug] SelfTest=true in DovahHub-Menu.ini, now set back to false", false, 5000);
        }
    }

    bool Busy() { return g_run != nullptr; }

    void Tick()
    {
        if (!g_run) {
            return;
        }
        GameThread::Check("the self-test");
        auto& run = *g_run;
        switch (run.phase) {
        case Phase::Delay:
            if (Ms(run.phaseAt) >= run.delayMs) {
                StartSettle(Phase::Settle, kSettleTicks);
            }
            return;
        case Phase::Settle: {
            const bool foreground = Input::GameIsForeground();
            const bool world = WorldLoaded();
            const auto step = run.settle.Tick(world && foreground && GameClear());
            if (step == Settle::Step::Waiting) {
                return;
            }
            run.listed = Hub::Listed();
            run.plan = ST::Plan(run.listed, { run.hosted, Hub::RouteAbsences(),
                                              Input::ControllerAvailable() ? std::string() : std::string("DovahMenu's input hook isn't installed, so it can't press keys") });
            run.index = 0;
            logger::info("DovahMenu: self-test: {} mods listed, {} steps", run.listed.size(), run.plan.size());
            if (step == Settle::Step::TimedOut) {
                const auto inFront = InFront(true);
                const std::string why = !world ? std::string("no game was loaded") :
                                        !foreground ? std::string("the game window was not in front") :
                                        !inFront.empty() ? inFront + " stayed in front of the game" :
                                                           std::string("a launch was still waiting");
                Report("open", Result::Fail, std::format("DovahMenu was not opened: {} for {} s", why, kSettleTicks / 40));
                ++run.index;
            }
            Next();
            return;
        }
        case Phase::WaitOpen:
            if (Hub::IsOpen() && Hub::OwnsUIMode() && Hub::PageReady()) {
                Opened();
            } else if (Ms(run.phaseAt) > kOpenMs) {
                OpenFailed(Hub::IsOpen() ? "it took UI mode, but its page did not say it was ready within 3 s" :
                                           "Magelight did not give it UI mode within 3 s");
            }
            return;
        case Phase::WaitKey:
            if (run.key.answered || Ms(run.phaseAt) > kKeyMs) {
                FinishKey();
            }
            return;
        case Phase::WaitLaunch:
            // The hub watched for the menu itself (DMN-30); the outcome comes once it opened or the watch gave up.
            if (run.answer) {
                run.mod.answered = true;
                run.mod.accepted = run.answer->accepted;
                run.mod.code = run.answer->code;
                run.mod.why = run.answer->why;
                run.mod.opened = run.answer->opened;
                run.mod.openedMs = run.answer->openedMs;
                run.mod.waitedMs = run.answer->waitedMs;
                BeginClose();
            } else if (Ms(run.phaseAt) > kOutcomeMs) {
                Hub::DropLaunchObserver();
                BeginClose();
            }
            return;
        case Phase::WaitClose:
            if (run.closed.has_value() || Ms(run.phaseAt) > kCloseMs) {
                if (run.closed.value_or(false)) {
                    run.mod.closedBy = run.mod.method == OpenMethod::MagelightToggleVisible ? "toggling it again" :
                                       run.mod.checkedByLauncher                         ? ClosedByRoute(run.entry) :
                                       run.escPresses == 1                                ? "Esc" :
                                                                                            "Esc twice";
                }
                StartBack();
            }
            return;
        case Phase::WaitBack: {
            const auto step = run.settle.Tick(GameClear());
            if (step == Settle::Step::Waiting) {
                return;
            }
            if (step == Settle::Step::Ready) {
                run.mod.backMs = Ms(run.closeAt);
                SweepStrays(true);
                return;
            }
            // Esc once more only while the menu the launch opened is itself still open (DMN-32): pressed after
            // it has gone, Esc opens the Journal.
            if (!run.mod.checkedByLauncher &&
                ST::PressEscAgain(run.escPresses, run.mod.opened, DovahMenu::Core::OpenCheck::Seen{ Input::OpenMenus(), Hub::OtherOwnsUIMode() })) {
                logger::info("DovahMenu: self-test: {} is still open {} ms after Esc; pressing Esc once more", run.mod.opened, Ms(run.closeAt));
                PressEsc();
                return;
            }
            SweepStrays(false);
            return;
        }
        case Phase::WaitStrays: {
            const auto step = run.settle.Tick(GameClear());
            if (step == Settle::Step::Waiting) {
                return;
            }
            if (step == Settle::Step::Ready) {
                if (run.mod.backMs < 0) {
                    run.mod.backMs = Ms(run.closeAt);
                }
            } else {
                run.mod.backMs = -1;
                run.mod.stillOpen = StillOpen();
            }
            FinishMod();
            return;
        }
        case Phase::WaitFinal: {
            const auto step = run.settle.Tick(!Hub::IsOpen() && !Hub::OwnsUIMode() && InFront(true).empty());
            if (step == Settle::Step::Waiting) {
                return;
            }
            if (step == Settle::Step::Ready) {
                Report("close", Result::Pass,
                       std::format("DovahMenu closed, gave Magelight's UI mode back, and no menu was in front of the game {} ms later", Ms(run.closeAt)));
            } else {
                const auto inFront = InFront(true);
                Report("close", Result::Fail,
                       Hub::IsOpen()      ? std::string("DovahMenu still counted itself open 3 s after closing") :
                       Hub::OwnsUIMode()  ? std::string("DovahMenu still held Magelight's UI mode 3 s after closing") :
                                            inFront + " was still in front of the game 3 s after DovahMenu closed");
            }
            Advance();
            return;
        }
        }
    }
}
