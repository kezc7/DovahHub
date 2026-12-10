#include "Launcher.h"
#include "GameThread.h"
#include "Input.h"
#include "Papyrus.h"
#include "Registry.h"
#include "Settings.h"
#include "features/menu/core/Hotkeys.h"
#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace DovahMenu::Launcher
{
    namespace
    {
        using Core::Entry;
        using Core::OpenMethod;
        struct Request {
            Entry entry;
            Done done;
            bool finished = false;
            bool relaying = false;
            std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            // DMN-33/34: a route's calls, made in order, then the "showing" check until it says r->wantShowing.
            bool closing = false;                     // Close(): no key fallback, a failure is just a failure
            std::string plugin;
            std::vector<Core::PapyrusCall> calls;
            std::vector<Core::PapyrusCall> showing;
            bool wantShowing = true;
            std::optional<std::chrono::steady_clock::time_point> recheckAt;  // asking "showing" again then
            std::string lastWhy;                      // what the last "showing" answer was, for a timeout
            // DMN-36: a route that presses the mod's own key on its Magelight view.
            Core::PropertyRead key;
            std::string viewMod, viewName, knownIssue;
            std::int32_t view = 0;                    // the view FindView found
            bool pressed = false;                     // the key went
            std::string waiting;                      // a Papyrus call that hasn't answered yet, for a timeout
        };
        std::shared_ptr<Request> g_active;
        std::string g_lastFailure;
        bool Live(const std::shared_ptr<Request>& r) { return !r->finished && !r->relaying; }
        void Finish(const std::shared_ptr<Request>& r, bool ok, std::string code)
        {
            if (r->finished) { return; }
            r->finished = true;
            if (g_active == r) { g_active.reset(); }
            auto done = std::move(r->done);
            done(ok, std::move(code));
        }
        void Relay(const std::shared_ptr<Request>& r, std::string_view why)
        {
            if (!Live(r)) { return; }
            logger::warn("DovahMenu: {}: {}", r->entry.id, why);
            g_lastFailure = std::string(why);
            // DMN-47: what the route was waiting for no longer matters, and the key press gets its own 5 s, so a
            // fallback that starts near the deadline isn't timed out while its key is still being pressed.
            r->waiting.clear();
            r->recheckAt.reset();
            if (r->entry.relay.empty()) {
                // DMN-36: a direct route says the screen didn't open, and DovahHub.log has why.
                Finish(r, false, r->entry.method == OpenMethod::PapyrusRoute ? "error.notOpened" : "error.launch");
                return;
            }
            r->relaying = true;
            r->deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            Input::SendChord(r->entry.relay, [r](bool ok) { Finish(r, ok, ok ? "launch.relay" : "error.input"); });
        }
        void VerifyHud(const std::shared_ptr<Request>& r, std::int32_t view, bool desired)
        {
            if (!Papyrus::CallStatic("Magelight", "IsVisible", [r, desired](const Papyrus::Value& value) {
                if (!Live(r)) { return; }
                if (value.isBool && value.b == desired) { Finish(r, true, "launch.accepted"); }
                else { Relay(r, "HUD visibility did not change"); }
            }, view)) { Relay(r, "IsVisible verification dispatch failed"); }
        }
        void OpenMagelight(const std::shared_ptr<Request>& r, bool pause)
        {
            if (!Papyrus::CallStatic("Magelight", "FindView", [r, pause](const Papyrus::Value& value) {
                if (!Live(r)) { return; }
                if (!value.isInt || value.i == 0) { Relay(r, "FindView returned no view"); return; }
                const auto view = value.i;
                if (r->entry.method == OpenMethod::MagelightUIMode) {
                    if (!Papyrus::CallStatic("Magelight", "RequestUIMode", [r](const Papyrus::Value& ok) {
                        if (!Live(r)) { return; }
                        if (ok.isBool && ok.b) { Finish(r, true, "launch.accepted"); return; }
                        if (!Papyrus::CallStatic("Magelight", "GetLastError", [r](const Papyrus::Value& error) {
                            if (Live(r)) { Relay(r, error.isString ? error.s : "UI mode refused"); }
                        }, RE::BSFixedString(r->entry.modId))) { Relay(r, "GetLastError dispatch failed"); }
                    }, view, pause || r->entry.viewPauses)) { Relay(r, "RequestUIMode dispatch failed"); }
                } else {
                    if (!Papyrus::CallStatic("Magelight", "IsVisible", [r, view](const Papyrus::Value& visible) {
                        if (!Live(r)) { return; }
                        if (!visible.isBool) { Relay(r, "IsVisible returned an invalid result"); return; }
                        const bool desired = !visible.b;
                        if (!Papyrus::CallStatic("Magelight", "ShowView", [r, view, desired](const Papyrus::Value&) {
                            if (Live(r)) { VerifyHud(r, view, desired); }
                        }, view, desired)) { Relay(r, "ShowView dispatch failed"); }
                    }, view)) { Relay(r, "IsVisible dispatch failed"); }
                }
            }, RE::BSFixedString(r->entry.modId), RE::BSFixedString(r->entry.viewName))) { Relay(r, "FindView dispatch failed"); }
        }

        // A route call that didn't work: an open falls back to the player's key, a close just fails. a_known: the
        // route's known issue may be why (DMN-36), so the log says it too.
        void Fail(const std::shared_ptr<Request>& r, const std::string& a_why, bool a_known = false)
        {
            if (!Live(r)) { return; }
            const std::string why = a_known && !r->knownIssue.empty() ? a_why + ". " + r->knownIssue : a_why;
            if (r->closing) {
                logger::warn("DovahMenu: closing \"{}\": {}", r->entry.id, why);
                Finish(r, false, "error.close");
                return;
            }
            Relay(r, why);
        }

        std::string What(const Core::PapyrusCall& a_call) { return a_call.script + "." + a_call.function; }

        // One call of a route; false (with a_why) when it couldn't be started.
        bool Dispatch(const std::shared_ptr<Request>& r, const Core::PapyrusCall& a_call, Papyrus::Done a_next, std::string& a_why)
        {
            bool started = false;
            if (a_call.formId != 0) {
                auto* data = RE::TESDataHandler::GetSingleton();
                auto* form = data ? data->LookupForm(a_call.formId, r->plugin) : nullptr;
                if (!form) {
                    a_why = std::format("{} has no form {:06X}", r->plugin, a_call.formId);
                    return false;
                }
                started = a_call.boolArgument ? Papyrus::CallMethod(form, a_call.script.c_str(), a_call.function.c_str(), std::move(a_next), a_call.boolValue)
                                              : Papyrus::CallMethod(form, a_call.script.c_str(), a_call.function.c_str(), std::move(a_next));
            } else {
                started = a_call.boolArgument ? Papyrus::CallStatic(a_call.script.c_str(), a_call.function.c_str(), std::move(a_next), a_call.boolValue)
                                              : Papyrus::CallStatic(a_call.script.c_str(), a_call.function.c_str(), std::move(a_next));
            }
            if (!started) {
                a_why = What(a_call) + " could not be started";
            }
            return started;
        }

        // DMN-34: ask the mod whether the screen is up (or gone, for a close); asked again every 250 ms until the
        // answer is the wanted one or the deadline passes. DMN-36: for a Magelight view, Magelight's IsVisible.
        void CheckShowing(const std::shared_ptr<Request>& r)
        {
            if (!Live(r)) { return; }
            r->recheckAt.reset();
            if (r->view != 0) {
                const auto what = std::format("Magelight.IsVisible({}/{})", r->viewMod, r->viewName);
                // DMN-47: a wait that runs out while this call is on the VM says so, with the route's known issue.
                r->waiting = what;
                if (!Papyrus::CallStatic("Magelight", "IsVisible", [r, what](const Papyrus::Value& value) {
                        if (!Live(r)) { return; }
                        r->waiting.clear();
                        if (value.isBool && value.b == r->wantShowing) {
                            Finish(r, true, r->closing ? "close.done" : "launch.accepted");
                            return;
                        }
                        r->lastWhy = what + (value.isBool ? std::format(" still says {}", value.b ? "true" : "false") : std::string(" returned no Bool"));
                        if (r->pressed) {
                            r->lastWhy = "its key was pressed, but " + r->lastWhy;
                        }
                        r->recheckAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
                        Input::Wake();
                    }, r->view)) {
                    Fail(r, what + " could not be started");
                }
                return;
            }
            if (r->showing.empty()) {
                Finish(r, true, r->closing ? "close.done" : "launch.accepted");
                return;
            }
            const auto call = r->showing.front();
            std::string why;
            r->waiting = What(call) + "()";
            if (!Dispatch(r, call, [r, call](const Papyrus::Value& value) {
                    if (!Live(r)) { return; }
                    r->waiting.clear();
                    if (value.isBool && value.b == r->wantShowing) {
                        Finish(r, true, r->closing ? "close.done" : "launch.accepted");
                        return;
                    }
                    r->lastWhy = What(call) + (value.isBool ? std::format(" still says {}", value.b ? "true" : "false") : std::string(" returned no Bool"));
                    r->recheckAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
                    Input::Wake();
                }, why)) {
                Fail(r, why);
            }
        }

        void AfterCalls(const std::shared_ptr<Request>& r);

        // DMN-33/34: the route's calls, one after another. A call marked "decides" must return true.
        void RunCalls(const std::shared_ptr<Request>& r, std::size_t a_step)
        {
            if (!Live(r)) { return; }
            if (a_step >= r->calls.size()) {
                AfterCalls(r);
                return;
            }
            const auto call = r->calls[a_step];
            std::string why;
            r->waiting = What(call) + "()";
            if (!Dispatch(r, call, [r, a_step, call](const Papyrus::Value& value) {
                    if (!Live(r)) { return; }
                    r->waiting.clear();
                    if (call.decides && !(value.isBool && value.b)) {
                        Fail(r, What(call) + (value.isBool ? " returned false" : " returned no Bool"));
                        return;
                    }
                    RunCalls(r, a_step + 1);
                }, why)) {
                Fail(r, why);
            }
        }

        // DMN-36: the mod's key, read from its script, pressed once nothing is in front of the game; then the view's
        // IsVisible until it's up.
        void PressRouteKey(const std::shared_ptr<Request>& r)
        {
            const auto where = std::format("{}.{}", r->key.script, r->key.property);
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* form = data ? data->LookupForm(r->key.formId, r->plugin) : nullptr;
            if (!form) {
                Fail(r, std::format("{} has no form {:06X}, where {} is", r->plugin, r->key.formId, where));
                return;
            }
            std::string why;
            const auto code = Papyrus::ReadInt(form, r->key.script.c_str(), r->key.property.c_str(), why);
            if (!code) {
                Fail(r, std::format("couldn't read the key in {}: {}", where, why));
                return;
            }
            if (const auto problem = Core::RouteKeyProblem(*code, Settings::Get().hotkey); !problem.empty()) {
                Fail(r, std::format("{} holds {}: {}", where, *code, problem));
                return;
            }
            const auto key = static_cast<std::uint32_t>(*code);
            const auto name = Core::Hotkeys::KeyName(key);
            logger::info("DovahMenu: \"{}\": pressing its key, {} (from {}), once nothing is in front of the game", r->entry.id, name, where);
            if (!Input::PressGameKey(key, [r, name](bool a_ok, std::string a_detail) {
                    if (!Live(r)) { return; }
                    if (!a_ok) {
                        Fail(r, std::format("{} wasn't pressed: {}", name, a_detail));
                        return;
                    }
                    logger::info("DovahMenu: \"{}\": pressed {} ({}); waiting for its view to show", r->entry.id, name, a_detail);
                    r->pressed = true;
                    CheckShowing(r);
                })) {
                Fail(r, std::format("{} wasn't pressed: {}", name,
                                    Input::GameKeyBusy() ? "a key is already being pressed" : "DovahMenu's input hook isn't installed"));
            }
        }

        // DMN-36: Magelight's own way to close another mod's view: hand back its UI mode, hide the view.
        void CloseView(const std::shared_ptr<Request>& r)
        {
            r->waiting = "Magelight.ReleaseUIMode()";
            if (!Papyrus::CallStatic("Magelight", "ReleaseUIMode", [r](const Papyrus::Value&) {
                    if (!Live(r)) { return; }
                    r->waiting = "Magelight.ShowView()";
                    if (!Papyrus::CallStatic("Magelight", "ShowView", [r](const Papyrus::Value&) {
                            if (!Live(r)) { return; }
                            r->waiting.clear();
                            CheckShowing(r);
                        }, r->view, false)) {
                        Fail(r, "Magelight.ShowView could not be started");
                    }
                }, RE::BSFixedString(r->viewMod))) {
                Fail(r, "Magelight.ReleaseUIMode could not be started");
            }
        }

        // After the route's calls: DMN-36's view and key, then the "showing" check.
        void AfterCalls(const std::shared_ptr<Request>& r)
        {
            if (!Live(r)) { return; }
            if (!r->viewName.empty() && r->view == 0) {
                r->waiting = std::format("Magelight.FindView({}/{})", r->viewMod, r->viewName);
                if (!Papyrus::CallStatic("Magelight", "FindView", [r](const Papyrus::Value& value) {
                        if (!Live(r)) { return; }
                        r->waiting.clear();
                        if (!value.isInt || value.i == 0) {
                            Fail(r, std::format("Magelight has no view {}/{}: the mod's own setup hasn't created it", r->viewMod, r->viewName),
                                 true);
                            return;
                        }
                        r->view = value.i;
                        AfterCalls(r);
                    }, RE::BSFixedString(r->viewMod), RE::BSFixedString(r->viewName))) {
                    Fail(r, "Magelight.FindView could not be started");
                }
                return;
            }
            if (r->closing && r->view != 0) {
                CloseView(r);
                return;
            }
            if (!r->closing && !r->key.property.empty() && !r->pressed) {
                PressRouteKey(r);
                return;
            }
            CheckShowing(r);
        }

        // Fills r from the entry's route; false when it has none (or none for a close).
        bool LoadRoute(const std::shared_ptr<Request>& r)
        {
            const Core::Route* route = nullptr;
            const auto* routeEntry = Core::FindRouteEntry(r->entry.route, &route);
            if (!routeEntry || !route) {
                return false;
            }
            r->plugin = route->plugin;
            r->calls = r->closing ? routeEntry->close : routeEntry->open;
            r->showing = routeEntry->showing;
            r->wantShowing = !r->closing;
            r->key = routeEntry->key;
            r->viewMod = routeEntry->viewMod;
            r->viewName = routeEntry->viewName;
            r->knownIssue = routeEntry->knownIssue;
            const bool view = !r->viewName.empty();
            if (r->calls.empty() && !view && (r->closing || r->key.property.empty())) {
                return false;
            }
            std::string all;
            for (const auto& c : r->calls) { all += (all.empty() ? "" : " then ") + What(c) + "()"; }
            if (view) {
                all += (all.empty() ? "" : " then ") + std::format("Magelight.FindView({}/{})", r->viewMod, r->viewName);
                if (r->closing) {
                    all += " then Magelight.ReleaseUIMode then Magelight.ShowView(false)";
                } else if (!r->key.property.empty()) {
                    all += std::format(" then the key in {}.{}", r->key.script, r->key.property);
                }
                all += std::string(", until Magelight.IsVisible says ") + (r->wantShowing ? "true" : "false");
            } else if (!r->showing.empty()) {
                all += ", until " + What(r->showing.front()) + "() says " + (r->wantShowing ? "true" : "false");
            }
            logger::info("DovahMenu: {} \"{}\" directly: {}, {}", r->closing ? "closing" : "opening", r->entry.id,
                         r->closing ? std::string("its own close calls") : routeEntry->why, all);
            return true;
        }
    }
    void Launch(const Entry& entry, bool pause, Done done)
    {
        GameThread::Check("launching a menu");
        if (g_active) { done(false, "error.busy"); return; }
        auto r = std::make_shared<Request>();
        r->entry = entry; r->done = std::move(done); g_active = r;
        g_lastFailure.clear();
        // DMN-33: a direct route runs the mod's own Papyrus, which can be slow on a busy VM. 8 s, plus DMN-30's
        // 3 s watch, still ends inside the self-test's 13 s wait for an outcome.
        if (entry.method == OpenMethod::PapyrusRoute) { r->deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8); }
        Input::Wake();  // the deadline is checked on the tick
        switch (entry.method) {
        case OpenMethod::Callback:
            if (Registry::Invoke(entry.callbackEntry)) { Finish(r, true, "launch.accepted"); }
            else { Finish(r, false, "error.unavailable"); }
            break;
        case OpenMethod::MagelightUIMode:
        case OpenMethod::MagelightToggleVisible: OpenMagelight(r, pause); break;
        case OpenMethod::RelayKey: Relay(r, "using the configured opening key"); break;
        case OpenMethod::PapyrusRoute:
            if (LoadRoute(r)) { RunCalls(r, 0); }
            else { Relay(r, "no direct route for it"); }
            break;
        default: Finish(r, false, "error.unavailable"); break;
        }
    }
    void Close(const Entry& entry, Done done)
    {
        GameThread::Check("closing a screen");
        if (g_active) { done(false, "error.busy"); return; }
        auto r = std::make_shared<Request>();
        r->entry = entry; r->done = std::move(done); r->closing = true;
        r->deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        if (entry.method != OpenMethod::PapyrusRoute || !LoadRoute(r)) {
            auto d = std::move(r->done);
            d(false, "error.unavailable");
            return;
        }
        g_active = r;
        Input::Wake();
        RunCalls(r, 0);
    }

    bool Busy() { return g_active != nullptr; }
    std::string LastFailure() { return g_lastFailure; }

    void Tick()
    {
        if (!g_active) {
            return;
        }
        const auto request = g_active;
        const auto now = std::chrono::steady_clock::now();
        if (now > request->deadline) {
            if (request->recheckAt) {
                // The screen never said it was up (or gone): the open falls back to the key, if there is one.
                request->recheckAt.reset();
                // DMN-36: a key that went but no view: the route's known issue may be why.
                Fail(request, request->lastWhy + " when the wait ran out", request->pressed);
                return;
            }
            if (!request->waiting.empty()) {
                // DMN-36: say which call never answered (a script stuck on the VM), not just that the launch timed out.
                Fail(request, request->waiting + " never answered", true);
                return;
            }
            g_lastFailure = "the launch timed out";
            Finish(request, false, "error.timeout");
            return;
        }
        if (request->recheckAt && now >= *request->recheckAt) {
            CheckShowing(request);
        }
    }
}
