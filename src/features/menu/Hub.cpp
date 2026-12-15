#include "Hub.h"

#include "GameThread.h"
#include "Launcher.h"
#include "Registry.h"
#include "Settings.h"
#include "Input.h"
#include "features/menu/core/Catalog.h"
#include "features/menu/core/Hotkeys.h"
#include "features/menu/core/Keys.h"
#include "features/menu/core/Lists.h"
#include "features/menu/core/OpenCheck.h"
#include "features/menu/core/PageLoads.h"
#include "MenuVersion.h"

#include "Feature.h"
#include "features/menu/core/ModSettings.h"
#include "host/MagelightShared.h"
#include "host/magelight/MagelightUI_API.h"
#include <chrono>

namespace DovahMenu::Hub
{
    namespace
    {
        namespace ML = MAGELIGHT_API;
        namespace API = DOVAHMENU_API;
        using DovahMenu::Core::Entry;

        // DHUB-214: the list is a view of DovahHub's own Magelight mod, which needs Magelight 1.5 (host/MagelightView.cpp)

        const ML::MagelightApi4* g_api = nullptr;
        ML::ModId g_mod = 0;
        ML::ViewId g_view = 0;
        std::atomic<bool> g_ready{ false };  // DOM ready
        std::atomic<bool> g_open{ false };   // we hold UI mode
        std::atomic<bool> g_dead{ false };
        std::atomic<bool> g_pad{ false };    // the last key or button went down on the controller
        std::uint32_t g_boundKey = 0;        // the scancode Magelight has bound to the panel, 0 = none
        bool g_busy = false;
        std::atomic<bool> g_dirty{ true };
        std::atomic<bool> g_refreshQueued{ false };
        // The line under the list after a failed launch (DMN-36: with the {name} in it). DMN-42: sent with every push
        // while the menu is open, so a page Magelight loads again shows it too.
        DovahMenu::Core::PageMessage g_message;
        DovahMenu::Core::PageLoads g_loads;  // DMN-42: the page's loads, to tell a reload from the first one
        std::chrono::steady_clock::time_point g_releaseDeadline;

        std::mutex g_catalogMutex;
        std::vector<Entry> g_catalog;

        std::optional<Entry> g_pending;  // game thread only: launch once UI mode is released
        // DHUB-214: a row's "Settings" was picked: DovahHub opens on the Mods tab at this MCM once UI mode is released
        std::optional<std::string> g_pendingSettings;
        // DMN-35: other mods' hotkeys (the Hotkeys section), under g_catalogMutex; and one chosen, pressed once UI
        // mode is released (game thread), with the self-test's observer for it.
        std::vector<DovahMenu::Core::Hotkeys::Hotkey> g_hotkeys;
        std::optional<DovahMenu::Core::Hotkeys::Hotkey> g_pendingKey;
        std::function<void(bool, std::string)> g_keyObserver;
        std::string g_hotkeysLogged;  // the last hotkey summary and skip lines written to the log
        bool g_gameSeen = false;         // a save has loaded or a new game began this session
        std::string g_relayedLogged;     // the last "opened by a key press" list written to the log
        std::string g_skippedLogged;     // DMN-33: the last list of folders left out, as written to the log
        std::string g_routedLogged;      // DMN-33: the last list of mods opened through a direct route
        std::vector<std::string> g_folders;        // DMN-34: the folder ids the last scan found (under g_catalogMutex)
        std::vector<std::string> g_loadedRoutes;   // DMN-34: MergeOptions::routes of the last Rebuild (under g_catalogMutex)

        // DMN-33: the known direct routes whose plugin is loaded, lower-case.
        std::vector<std::string> LoadedRoutes()
        {
            std::vector<std::string> routes;
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) {
                return routes;
            }
            for (const auto& route : DovahMenu::Core::KnownRoutes()) {
                if (data->LookupLoadedModByName(route.plugin) || data->LookupLoadedLightModByName(route.plugin)) {
                    routes.push_back(DovahMenu::Core::ToLower(route.id));
                }
            }
            return routes;
        }
        std::function<void(LaunchOutcome)> g_launchObserver;  // the self-test's, for the next launch only

        // Drops the pick waiting for UI mode to be released. DMN-53: the self-test's observer of that pick hears why at
        // once, rather than waiting out its own limit.
        void ClearPending(const std::string& a_why)
        {
            const bool launch = g_pending.has_value();
            const bool key = g_pendingKey.has_value();
            g_pending.reset();
            g_pendingKey.reset();
            if (launch && g_launchObserver) {
                auto observer = std::move(g_launchObserver);
                g_launchObserver = {};
                observer(LaunchOutcome{ false, "error.launch", {}, -1, 0, a_why });
            }
            if (key && g_keyObserver) {
                auto observer = std::move(g_keyObserver);
                g_keyObserver = {};
                observer(false, a_why);
            }
        }

        // DMN-53: back to the list with one line, as after a failed launch. If DovahMenu can't open now (another mod
        // holds Magelight's UI mode), the line isn't kept for a later, unrelated opening.
        void Reopen(std::string a_key, std::string a_name = {})
        {
            g_message.Set(std::move(a_key), std::move(a_name));
            if (Open() != API::Result::Ok) {
                g_message.Withdraw();
            }
        }

        // DMN-30: after an accepted launch, watch for the mod's menu. Game thread.
        struct Watching
        {
            Entry entry;
            std::string code;
            DovahMenu::Core::OpenCheck::Watch watch{ 3000 };
            std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
        };
        std::optional<Watching> g_watch;

        // Magelight 1.7.1 opens a page at the main menu when UI mode is asked for there. DovahMenu lists the
        // menus of a running game, so it stays shut until a save is loaded.
        bool WorldLoaded()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui || ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
                return false;
            }
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->Is3DLoaded();
        }

        std::string PagePath()
        {
            // DHUB-214: the list is DovahHub's second Magelight view; its page is beside DovahHub's own (web/menu). UTF-8,
            // as Magelight reads every path.
            const auto utf8 = (Settings::DataPath() / L"PrismaUI" / L"views" / L"DovahHub" / L"menu" / L"index.html").u8string();
            return std::string(utf8.begin(), utf8.end());
        }

        std::optional<Entry> FindEntry(std::string_view a_id)
        {
            const std::string key = DovahMenu::Core::ToLower(a_id);
            const std::lock_guard lock{ g_catalogMutex };
            for (const auto& entry : g_catalog) {
                if (DovahMenu::Core::ToLower(entry.id) == key) {
                    return entry;
                }
            }
            return std::nullopt;
        }

        void Script(const std::string& a_script)
        {
            if (g_api && g_view && g_ready.load() && !g_dead.load()) {
                g_api->InvokeJS(g_view, a_script.c_str());
            }
        }

        // Send the page the list, the language, the device and any message. Game thread.
        void Push()
        {
            if (!g_api || !g_view || !g_ready.load() || g_dead.load()) {
                return;
            }
            GameThread::Check("sending the page its state");
            DovahMenu::Core::Json::Object state;
            {
                const std::lock_guard lock{ g_catalogMutex };
                state["entries"] = DovahMenu::Core::ToJson(g_catalog);
                state["hotkeys"] = DovahMenu::Core::Hotkeys::ToJson(g_hotkeys, Settings::Get().hiddenHotkeys);
            }
            // DMN-59, DMN-60: the player's pins, in order, and the mods they hid ("mod:<id>", "hotkey:<id>"; lower-case).
            DovahMenu::Core::Json::Array pinned, hiddenMods;
            for (const auto& key : Settings::Get().pinned) {
                pinned.push_back(DovahMenu::Core::Json(key));
            }
            for (const auto& id : Settings::Get().hiddenMods) {
                hiddenMods.push_back(DovahMenu::Core::Json(id));
            }
            // DHUB-214: the rows whose mod has an MCM DovahHub's Mods tab reads get "Settings" ([{id, mod}])
            DovahMenu::Core::Json::Array settings;
            if (const auto& names = Feature::Hooks().mcmNames) {
                std::vector<Entry> entries;
                {
                    const std::lock_guard lock{ g_catalogMutex };
                    entries = g_catalog;
                }
                for (const auto& target : DovahMenu::Core::ModSettings::Match(entries, names())) {
                    DovahMenu::Core::Json::Object row;
                    row["id"] = target.id;
                    row["mod"] = target.mod;
                    settings.push_back(DovahMenu::Core::Json(std::move(row)));
                }
            }
            state["settings"] = DovahMenu::Core::Json(std::move(settings));
            state["pinned"] = DovahMenu::Core::Json(std::move(pinned));
            state["hiddenMods"] = DovahMenu::Core::Json(std::move(hiddenMods));
            state["locale"] = Settings::Get().locale;
            state["pad"] = g_pad.load();
            const auto& message = g_message.Take();
            state["message"] = message.key;
            if (!message.name.empty()) {
                DovahMenu::Core::Json::Object values;
                values["name"] = message.name;
                state["messageValues"] = DovahMenu::Core::Json(std::move(values));
            }
            Script("window.dovahmenu && window.dovahmenu.setState(" + DovahMenu::Core::Json(std::move(state)).dump() + ");");
        }

        void Hide()
        {
            if (g_api && g_view) {
                g_api->ShowView(g_view, false);
            }
        }

        // DMN-35: the chosen hotkey goes to the game once nothing is in front of it (Input::PressGameKey).
        void PressPendingKey()
        {
            const auto key = *g_pendingKey;
            g_pendingKey.reset();
            if (g_watch) {
                logger::info("DovahMenu: no longer watching for \"{}\"'s menu: a hotkey was picked", g_watch->entry.id);
                g_watch.reset();
            }
            std::string shared;
            for (const auto& who : key.shared) {
                shared += (shared.empty() ? "" : ", ") + who;
            }
            logger::info("DovahMenu: pressing {} for {}: \"{}\" once the game has its input back{}", DovahMenu::Core::Hotkeys::KeyText(key), key.mod,
                         key.label, shared.empty() ? std::string() : "; the same press also reaches " + shared);
            const auto done = [key](bool a_ok, std::string a_detail) {
                g_busy = false;
                if (a_ok) {
                    logger::info("DovahMenu: pressed {} for {}: \"{}\" ({})", DovahMenu::Core::Hotkeys::KeyText(key), key.mod, key.label, a_detail);
                } else {
                    logger::warn("DovahMenu: {} for {}: \"{}\" wasn't pressed: {}", DovahMenu::Core::Hotkeys::KeyText(key), key.mod, key.label, a_detail);
                }
                if (g_keyObserver) {
                    auto observer = std::move(g_keyObserver);
                    g_keyObserver = {};
                    observer(a_ok, std::move(a_detail));
                    return;
                }
                if (!a_ok && Input::GameIsForeground()) {
                    Reopen("error.hotkey");
                }
            };
            bool started = true;
            if (key.modifiers.empty()) {
                started = Input::PressGameKey(key.code, done);
            } else {
                // DMN-61: Shift+X and the like, held and pressed in order once the game has its input back (DMN-28).
                Input::SendChord(DovahMenu::Core::Keys::Chord{ key.modifiers, key.code }, [done](bool a_ok) {
                    done(a_ok, a_ok ? std::string("the keys went to the game in order") : std::string("the keys could not be sent"));
                });
            }
            if (!started) {
                g_busy = false;
                const std::string why = Input::ControllerAvailable() ? "a key is already being pressed" : "DovahMenu's input hook isn't installed";
                logger::warn("DovahMenu: {} for {} wasn't pressed: {}", DovahMenu::Core::Hotkeys::KeyText(key), key.mod, why);
                if (g_keyObserver) {
                    auto observer = std::move(g_keyObserver);
                    g_keyObserver = {};
                    observer(false, why);
                } else if (Input::GameIsForeground()) {
                    // DMN-52: back to the list with one line saying so, as when a press that started fails.
                    Reopen("error.hotkey");
                }
            }
        }

        void RunPending()
        {
            if (g_pendingSettings) {
                const auto mod = std::move(*g_pendingSettings);
                g_pendingSettings.reset();
                g_busy = false;
                const auto& open = Feature::Hooks().openModSettings;
                const bool opened = open && open(mod);
                logger::info("DovahMenu: \"{}\": DovahHub's Mods tab {}", mod, opened ? "opened at its settings" : "could not be opened");
                return;
            }
            if (g_pendingKey) {
                PressPendingKey();
                return;
            }
            if (!g_pending) {
                return;
            }
            const Entry entry = *g_pending;
            g_pending.reset();
            if (g_watch) {
                logger::info("DovahMenu: no longer watching for \"{}\"'s menu: another mod was picked", g_watch->entry.id);
                g_watch.reset();
            }
            logger::info("DovahMenu: launching \"{}\" ({})", entry.id, Core::MethodName(entry.method));
            // The menus open now, before the launch: a callback can open its menu inside the launch itself.
            auto before = Input::OpenMenus();
            Launcher::Launch(entry, true, [entry, before = std::move(before)](bool ok, std::string code) mutable {
                logger::info("DovahMenu: launch of \"{}\" {} ({})", entry.id, ok ? "accepted" : "failed", code);
                g_busy = false;
                // A HUD view or an overlay route entry (DMN-34) opens no menu: the launcher checked it itself.
                if (ok && !Core::CheckedByLauncher(entry)) {
                    // DMN-30: accepted only means DovahMenu did its part. Watch for the menu (Tick).
                    g_watch.emplace();
                    g_watch->entry = entry;
                    g_watch->code = std::move(code);
                    g_watch->watch.Begin(std::move(before));
                    Input::Wake();
                    return;
                }
                if (g_launchObserver) {
                    // The self-test reports the result itself; no reopen. A HUD view opens no menu: the
                    // launcher has already read Magelight's IsVisible.
                    auto observer = std::move(g_launchObserver);
                    g_launchObserver = {};
                    observer(LaunchOutcome{ ok, std::move(code), {}, -1, 0, ok ? std::string() : Launcher::LastFailure() });
                    return;
                }
                if (!ok && Input::GameIsForeground()) {
                    // Back to the list with one line saying so, rather than nothing on screen. DMN-36: a direct
                    // route names the screen, and DovahHub.log says why.
                    if (code == "error.notOpened") {
                        Reopen(code, entry.name.empty() ? entry.id : entry.name);
                    } else {
                        Reopen("error.launch");
                    }
                }
            });
        }

        // Game thread: the page asked to open an entry.
        bool BeginLaunch(const std::string& a_id)
        {
            if (g_busy || !g_open.load()) {
                return false;
            }
            const auto entry = FindEntry(a_id);
            if (!entry) {
                logger::warn("DovahMenu: the page asked for \"{}\", which is not in the list", a_id);
                return false;
            }
            if (entry->method == DovahMenu::Core::OpenMethod::MagelightListed) {
                // DHUB-214: the page says where it opens and never asks; nothing here can open it, so the list stays.
                logger::info("DovahMenu: \"{}\" opens only from Magelight's own list (PageUp); nothing to launch", a_id);
                return false;
            }
            g_pending = *entry;
            g_busy = true;
            g_releaseDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            Input::Wake();  // the release deadline is checked on the tick
            Close();        // UIModeExited runs the launch, once the host has handed the game its input back
            return true;
        }

        // DMN-35, game thread: the page chose one of the Hotkeys section's entries.
        bool BeginHotkey(const std::string& a_id)
        {
            if (g_busy || !g_open.load()) {
                return false;
            }
            std::optional<DovahMenu::Core::Hotkeys::Hotkey> key;
            {
                const std::lock_guard lock{ g_catalogMutex };
                for (const auto& hotkey : g_hotkeys) {
                    if (DovahMenu::Core::ToLower(hotkey.id) == DovahMenu::Core::ToLower(a_id)) {
                        key = hotkey;
                    }
                }
            }
            if (!key) {
                logger::warn("DovahMenu: the page asked for hotkey \"{}\", which is not in the list", a_id);
                return false;
            }
            g_pendingKey = std::move(key);
            g_busy = true;
            g_releaseDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            Input::Wake();
            Close();  // UIModeExited presses it, once the host has handed the game its input back
            return true;
        }

        // A Magelight event, copied: its detail text is valid only for the callback.
        struct Event
        {
            ML::Event type;
            ML::ViewId view;
            std::int32_t x;
            std::string detail;
        };

        void HandleEvent(const Event& a_event)
        {
            switch (a_event.type) {
            case ML::Event::ViewDomReady:
                // DMN-42: every load of the page, the first and each one after Magelight released it (it does that
                // to hidden views when the game runs short of video memory). A new page has lost what it was sent,
                // so it gets the whole state again. Only that: a reload never opens or shows the menu.
                g_ready = true;
                if (a_event.view == g_view && g_loads.Loaded()) {
                    logger::info("DovahMenu: Magelight loaded the page again (reload {} this session); its mods, hotkeys, language and "
                                 "device are sent again, {}",
                                 g_loads.Reloads(), g_open.load() ? "and the menu stays open" : "and the menu stays closed");
                }
                Push();
                break;
            case ML::Event::ViewReloaded:
                // A ReloadView or Navigate landed; its ViewDomReady has already sent the state, but once more is harmless.
                g_ready = true;
                Push();
                break;
            case ML::Event::ViewLoadFailed:
                g_ready = false;
                ClearPending("Magelight could not load DovahMenu's page");
                g_busy = false;
                Close();
                logger::error("DovahMenu: Magelight could not load the page: {}", a_event.detail);
                break;
            case ML::Event::UIModeEntered:
                g_open = true;
                if (!WorldLoaded()) {
                    // The host's own hotkey can enter UI mode without asking us first (Magelight 1.7.1 at the
                    // main menu); give it straight back.
                    logger::info("DovahMenu: opened before a game was loaded; closing it again");
                    ClearPending("DovahMenu opened before a game was loaded");
                    Close();
                    break;
                }
                logger::info("DovahMenu: opened ({})", g_pad.load() ? "controller" : "keyboard and mouse");
                // DHUB-214: the MCM names again, for the rows' "Settings" (the page updates when they arrive)
                if (const auto& read = Feature::Hooks().readMcmNames) {
                    read();
                }
                if (g_dirty.load()) {
                    Rebuild("the opening");
                }
                Push();
                break;
            case ML::Event::UIModeRefused:
                g_open = false;
                g_message.Closed();
                g_message.Withdraw();  // DMN-53: the opening it was set for didn't happen
                logger::warn("DovahMenu: Magelight refused UI mode: {}", a_event.detail);
                Hide();
                ClearPending("Magelight refused UI mode");
                g_busy = false;
                break;
            case ML::Event::UIModeExited:
                g_open = false;
                g_message.Closed();  // before RunPending, which may set the next opening's message
                logger::info("DovahMenu: closed{}", g_pending ? ", opening the chosen mod" : g_pendingKey ? ", pressing the chosen hotkey" : "");
                Hide();
                RunPending();
                break;
            case ML::Event::ConsoleMessage:
                if (a_event.x >= 2) {
                    logger::warn("DovahMenu: page: {}", a_event.detail);
                }
                break;
            case ML::Event::RenderDead:
                g_dead = true;
                ClearPending("Magelight's overlay stopped");
                g_busy = false;
                Close();
                logger::error("DovahMenu: Magelight's overlay has stopped for this session; DovahMenu is gone until restart");
                break;
            default:
                break;
            }
        }

        // Magelight delivers these as SKSE tasks, which may run off the game thread in some load orders. DHUB-214: DovahHub's
        // mod gets them and passes the list's on (host/MagelightView.cpp).
        void OnListEvent(const ML::EventData* a_event)
        {
            if (!a_event) {
                return;
            }
            Event event{ a_event->type, a_event->view, a_event->x, a_event->detail ? a_event->detail : "" };
            GameThread::Run("a Magelight event", [event = std::move(event)] { HandleEvent(event); });
        }

        // Page listeners arrive on Magelight's render thread; every one is forwarded to the game thread.
        struct PageCall
        {
            std::string name;
            std::string argument;
        };

        void HandlePageCall(const PageCall* a_call)
        {
            if (a_call->name == "ready") {
                g_ready = true;
                Push();
            } else if (a_call->name == "open") {
                BeginLaunch(a_call->argument);
            } else if (a_call->name == "close") {
                Close();
            } else if (a_call->name == "settings") {
                // DHUB-214: "<entry id>": that row's mod's settings, on DovahHub's Mods tab, once the list has closed
                std::vector<Entry> entries;
                {
                    const std::lock_guard lock{ g_catalogMutex };
                    entries = g_catalog;
                }
                const auto& names = Feature::Hooks().mcmNames;
                std::optional<std::string> mod;
                for (const auto& target : DovahMenu::Core::ModSettings::Match(entries, names ? names() : std::vector<std::string>{})) {
                    if (target.id == a_call->argument) {
                        mod = target.mod;
                    }
                }
                if (!mod) {
                    logger::warn("DovahMenu: the page asked for the settings of \"{}\", which has none DovahHub's Mods tab reads", a_call->argument);
                } else if (!g_busy) {
                    logger::info("DovahMenu: \"{}\": opening its settings ({}) on DovahHub's Mods tab once the list has closed", a_call->argument, *mod);
                    g_pendingSettings = std::move(mod);
                    g_busy = true;
                    g_releaseDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                    Input::Wake();
                    Close();
                }
            } else if (a_call->name == "hotkey") {
                BeginHotkey(a_call->argument);
            } else if (a_call->name == "hide") {
                // "<id>\n1" hides, "<id>\n0" shows it again (DMN-35). One log line per change, with the old and the new
                // value (DMN-41).
                const auto newline = a_call->argument.rfind('\n');
                if (newline != std::string::npos) {
                    const auto id = a_call->argument.substr(0, newline);
                    const bool hide = a_call->argument.substr(newline + 1) == "1";
                    const bool was = Settings::Get().hiddenHotkeys.contains(DovahMenu::Core::ToLower(id));
                    if (Settings::SetHotkeyHidden(id, hide)) {
                        if (hide) {
                            Settings::SetPinned(DovahMenu::Core::Lists::PinKey("hotkey", id), false);  // DMN-59: a hidden row isn't pinned
                        }
                        logger::info("DovahMenu: hotkey \"{}\": {} -> {} ([HiddenHotkeys] in DovahHub-Menu.ini)", id, was ? "hidden" : "shown",
                                     hide ? "hidden" : "shown");
                    } else {
                        logger::warn("DovahMenu: hotkey \"{}\" stays {}: it couldn't be saved in DovahHub-Menu.ini", id, was ? "hidden" : "shown");
                        g_message.Set("error.write");  // DMN-52: the line under the list says so
                    }
                }
                Push();
            } else if (a_call->name == "pin") {
                // DMN-59: "<mod|hotkey>:<id>\n1" pins a row to the top, "...\n0" unpins it ([Pinned] in DovahHub-Menu.ini).
                const auto newline = a_call->argument.rfind('\n');
                if (newline != std::string::npos) {
                    const auto key = a_call->argument.substr(0, newline);
                    const bool pin = a_call->argument.substr(newline + 1) == "1";
                    switch (Settings::SetPinned(key, pin)) {
                    case Settings::PinResult::Saved:
                        logger::info("DovahMenu: {} {} ([Pinned] in DovahHub-Menu.ini, {} pinned)", pin ? "pinned" : "unpinned", key, Settings::Get().pinned.size());
                        break;
                    case Settings::PinResult::Full:
                        logger::info("DovahMenu: {} not pinned: {} are pinned already, the most", key, DovahMenu::Core::Lists::kMaxPins);
                        g_message.Set("error.pinsFull");
                        break;
                    default:
                        logger::warn("DovahMenu: {} stays {}: it couldn't be saved in DovahHub-Menu.ini", key, pin ? "unpinned" : "pinned");
                        g_message.Set("error.write");
                        break;
                    }
                }
                Push();
            } else if (a_call->name == "hidemod") {
                // DMN-60: "<id>\n1" hides a mod from the list, "<id>\n0" shows it again ([HiddenMods] in DovahHub-Menu.ini).
                const auto newline = a_call->argument.rfind('\n');
                if (newline != std::string::npos) {
                    const auto id = a_call->argument.substr(0, newline);
                    const bool hide = a_call->argument.substr(newline + 1) == "1";
                    const bool was = Settings::Get().hiddenMods.contains(DovahMenu::Core::ToLower(id));
                    if (Settings::SetModHidden(id, hide)) {
                        logger::info("DovahMenu: mod \"{}\": {} -> {} ([HiddenMods] in DovahHub-Menu.ini)", id, was ? "hidden" : "shown", hide ? "hidden" : "shown");
                    } else {
                        logger::warn("DovahMenu: mod \"{}\" stays {}: it couldn't be saved in DovahHub-Menu.ini", id, was ? "hidden" : "shown");
                        g_message.Set("error.write");
                    }
                }
                Push();
            } else if (a_call->name == "input") {
                // DMN-45: the page switched to Enter / Esc when the mouse moved. Recorded without a push, so the
                // next pad press switches it back (NoteInput) and later pushes don't undo it.
                if (a_call->argument == "mouse") {
                    g_pad = false;
                }
            } else if (a_call->name == "log") {
                // How the page was used: "Enter on DovahStable", "click on MiniPets".
                logger::info("DovahMenu: page: {}", a_call->argument.substr(0, 200));
            }
        }

        // PostGameTask lands on SKSE's task lane, which may be off the game thread in some load orders.
        void RunPageCall(void* a_user)
        {
            std::shared_ptr<PageCall> call(static_cast<PageCall*>(a_user));
            GameThread::Run("a page message", [call] { HandlePageCall(call.get()); });
        }

        void Forward(const char* a_name, const char* a_argument)
        {
            auto* call = new PageCall{ a_name, a_argument ? a_argument : "" };
            if (!g_api || g_api->PostGameTask(&RunPageCall, call) != ML::Result::Ok) {
                delete call;
            }
        }

        void OnPageReady(ML::ViewId, const char* a_argument, void*) { Forward("ready", a_argument); }
        void OnPageOpen(ML::ViewId, const char* a_argument, void*) { Forward("open", a_argument); }
        void OnPageClose(ML::ViewId, const char* a_argument, void*) { Forward("close", a_argument); }
        void OnPageLog(ML::ViewId, const char* a_argument, void*) { Forward("log", a_argument); }
        void OnPageHotkey(ML::ViewId, const char* a_argument, void*) { Forward("hotkey", a_argument); }
        void OnPageHide(ML::ViewId, const char* a_argument, void*) { Forward("hide", a_argument); }
        void OnPageInput(ML::ViewId, const char* a_argument, void*) { Forward("input", a_argument); }
        void OnPagePin(ML::ViewId, const char* a_argument, void*) { Forward("pin", a_argument); }
        void OnPageHideMod(ML::ViewId, const char* a_argument, void*) { Forward("hidemod", a_argument); }
        void OnPageSettings(ML::ViewId, const char* a_argument, void*) { Forward("settings", a_argument); }
    }

    void Rebuild(const char* a_why)
    {
        // DMN-56: how long each part takes, for a decision on caching or a worker thread from real numbers.
        using Clock = std::chrono::steady_clock;
        const auto ms = [](Clock::time_point a_from, Clock::time_point a_to) {
            return std::chrono::duration_cast<std::chrono::microseconds>(a_to - a_from).count() / 1000.0;
        };
        const auto begun = Clock::now();
        std::vector<std::string> problems;
        std::vector<std::string> skipped;
        const auto data = Settings::DataPath();
        auto magelight = DovahMenu::Core::ScanMagelight(data / L"Magelight", &problems, &skipped);
        const auto magelightDone = Clock::now();
        auto prisma = DovahMenu::Core::ScanPrisma(data / L"PrismaUI" / L"views", &problems, &skipped);
        const auto prismaDone = Clock::now();
        auto registered = Registry::Snapshot();
        const auto counts = std::format("{} registered, {} Magelight folders, {} PrismaUI views", registered.size(), magelight.size(), prisma.size());
        auto options = Settings::Get().merge;
        options.routes = LoadedRoutes();
        std::vector<std::string> folders;
        for (const auto* scan : { &magelight, &prisma }) {
            for (const auto& entry : *scan) {
                folders.push_back(entry.id);
            }
        }
        auto merged = DovahMenu::Core::Merge(std::move(registered), std::move(magelight), std::move(prisma), options, &skipped);
        // DMN-35: other mods' MCM Helper hotkeys, read again each time so a key changed in a mod's MCM shows.
        std::vector<std::string> hotkeySkipped;
        const auto mergeDone = Clock::now();
        auto hotkeys = DovahMenu::Core::Hotkeys::Scan(data, Settings::GameLanguageName(), &hotkeySkipped);
        // DMN-61: [CustomHotkeys], among the others.
        for (const auto& custom : Settings::Get().customHotkeys) {
            hotkeys.push_back(custom);
        }
        DovahMenu::Core::Hotkeys::SortByMod(hotkeys);
        const auto hotkeysDone = Clock::now();
        // DMN-52: without DovahMenu's input hook no hotkey can be pressed, so none is listed. Judged once a game has
        // loaded: the first rebuild, at data loaded, runs before the hook is installed.
        if (g_gameSeen && !Input::ControllerAvailable() && !hotkeys.empty()) {
            hotkeySkipped.push_back(std::format("all {}: DovahMenu's input hook isn't installed, so it can't press them", hotkeys.size()));
            hotkeys.clear();
        }
        {
            // DMN-49: in DovahMenu's language, and every listed mod's own single key, not only the keys DovahMenu
            // presses (a registered mod such as DovahHub on N has its key in entry.hotkey).
            std::vector<std::pair<std::uint32_t, std::string>> others{ { Settings::Get().hotkey, Settings::Text("hotkeys.sharedMenu") } };
            const auto pressed = Settings::Text("hotkeys.sharedRelay");
            for (const auto& entry : merged) {
                const auto key = DovahMenu::Core::KeyOf(entry);
                if (key && key->modifiers.empty()) {
                    const auto& name = entry.name.empty() ? entry.id : entry.name;
                    others.emplace_back(key->key, entry.relay.empty() ? name : DovahMenu::Core::OpenCheck::Notice(pressed, name));
                }
            }
            DovahMenu::Core::Hotkeys::MarkShared(hotkeys, others);
        }
        for (const auto& line : problems) {
            logger::warn("DovahMenu: {}", line);
        }
        logger::info("DovahMenu: catalog: {} mods to open (looked at {})", merged.size(), counts);
        logger::info("DovahMenu: catalog rebuilt for {} in {:.1f} ms: Magelight folders {:.1f} ms, PrismaUI views {:.1f} ms, merge {:.1f} ms, "
                     "MCM Helper hotkeys {:.1f} ms", a_why, ms(begun, Clock::now()), ms(begun, magelightDone), ms(magelightDone, prismaDone),
                     ms(prismaDone, mergeDone), ms(mergeDone, hotkeysDone));
        // DMN-31: the mods still opened by a key press, once a game is loaded (every mod has registered by
        // then) and again whenever that list changes.
        if (g_gameSeen) {
            auto relayed = DovahMenu::Core::RelayedSummary(merged, Settings::Get().merge);
            if (relayed.empty()) {
                relayed = "-";  // none
            }
            if (relayed != g_relayedLogged) {
                if (relayed == "-") {
                    logger::info("DovahMenu: every listed mod opens through its own callback or Magelight; DovahMenu presses no keys for any");
                } else {
                    logger::info("DovahMenu: opened by a key press, not their own callback: {}", relayed);
                }
                g_relayedLogged = std::move(relayed);
            }
            // DMN-33: every folder or registration not listed, with the reason, once per change.
            std::string joined;
            for (const auto& line : skipped) {
                joined += line + "\n";
            }
            if (joined != g_skippedLogged) {
                if (skipped.empty()) {
                    logger::info("DovahMenu: every PrismaUI view and Magelight folder found is listed");
                }
                for (const auto& line : skipped) {
                    logger::info("DovahMenu: not listed: {}", line);
                }
                g_skippedLogged = std::move(joined);
            }
            // DMN-35: the hotkeys found and every one left out, once per change.
            std::string hotkeyLines = DovahMenu::Core::Hotkeys::Summary(hotkeys, hotkeySkipped.size());
            for (const auto& line : hotkeySkipped) {
                hotkeyLines += "\n" + line;
            }
            if (hotkeyLines != g_hotkeysLogged) {
                logger::info("DovahMenu: Hotkeys section: {}", DovahMenu::Core::Hotkeys::Summary(hotkeys, hotkeySkipped.size()));
                for (const auto& line : hotkeySkipped) {
                    logger::info("DovahMenu: hotkey left out: {}", line);
                }
                g_hotkeysLogged = std::move(hotkeyLines);
            }
            // DMN-33/34: each route's listed entries and the calls that open them, once per change.
            auto routed = DovahMenu::Core::RouteSummary(merged);
            if (routed != g_routedLogged) {
                if (!routed.empty()) {
                    logger::info("DovahMenu: opened directly through their own Papyrus calls (no registration, no key): {}", routed);
                }
                g_routedLogged = std::move(routed);
            }
        }
        const std::lock_guard lock{ g_catalogMutex };
        g_folders = std::move(folders);
        g_hotkeys = std::move(hotkeys);
        g_loadedRoutes = std::move(options.routes);
        g_catalog = std::move(merged);
        g_dirty = false;
    }

    void CatalogChanged()
    {
        g_dirty = true;
        if (!g_open.load()) {
            return;
        }
        // One refresh queued at a time, however many registrations arrive meanwhile. DMN-44: always at the next
        // frame, never inline on the caller's stack, even on the game thread.
        if (g_refreshQueued.exchange(true)) {
            return;
        }
        GameThread::Queue("a catalog refresh", [] {
            g_refreshQueued = false;
            if (g_open.load()) {
                Rebuild("a changed registration, with the menu open");
                Push();
            }
        });
    }

    std::string KeyOwner(std::string_view a_chord)
    {
        const auto chord = DovahMenu::Core::Keys::ParseChord(a_chord);
        if (!chord || chord->empty()) {
            return {};
        }
        Rebuild("another mod's key question");
        const std::lock_guard lock{ g_catalogMutex };
        return DovahMenu::Core::FindKeyOwner(g_catalog, *chord, Settings::Get().merge);
    }

    bool Rebind(std::uint32_t a_scancode, std::string* a_error)
    {
        namespace Keys = DovahMenu::Core::Keys;
        if (!g_api || !g_view) {
            return true;  // no page: the INI change is all there is
        }
        if (a_scancode == g_boundKey) {
            return true;
        }
        const auto old = g_boundKey;
        g_api->BindHotkey(g_view, 0, ML::kHotkeyActionUnbind);  // scancode 0: every binding of the view
        g_boundKey = 0;
        if (g_api->BindHotkey(g_view, a_scancode, ML::kHotkeyActionToggleUIModePaused) == ML::Result::Ok) {
            g_boundKey = a_scancode;
            logger::info("DovahMenu: {} now opens DovahMenu (was {})", Keys::ToName(a_scancode), old ? Keys::ToName(old) : std::string("nothing"));
            return true;
        }
        const std::string why = g_api->GetLastErrorMessage(g_mod);
        logger::warn("DovahMenu: could not bind {}: {}; keeping {}", Keys::ToName(a_scancode), why, old ? Keys::ToName(old) : std::string("nothing"));
        bool restoreFailed = false;
        if (old && g_api->BindHotkey(g_view, old, ML::kHotkeyActionToggleUIModePaused) == ML::Result::Ok) {
            g_boundKey = old;
        } else if (old) {
            restoreFailed = true;
            logger::error("DovahMenu: failed to restore the previous key");
        }
        if (a_error) {
            *a_error = (restoreFailed ? "rollback:" : "") + (why.empty() ? std::string("Magelight refused the key") : why);
        }
        return false;
    }

    void GameLoaded(const char* a_why)
    {
        if (!g_gameSeen) {
            g_gameSeen = true;
            Rebuild(a_why);  // logs which mods are still opened by a key press (DMN-31)
        }
        g_message.Clear();
        if (g_api && g_view && g_ready.load() && !g_dead.load()) {
            Script("window.dovahmenu && window.dovahmenu.reset();");
            logger::info("DovahMenu: page reset for {} (the selection is back at the top)", a_why);
        }
    }

    void NoteInput(bool a_pad)
    {
        if (g_pad.exchange(a_pad) == a_pad || !g_open.load()) {
            return;
        }
        GameThread::Run("a change of input device", [a_pad] { Script(std::string("window.dovahmenu && window.dovahmenu.setPad(") + (a_pad ? "true" : "false") + ");"); });
    }

    bool IsOpen() { return g_open.load(); }
    bool Available() { return g_api && g_view && !g_dead.load(); }

    bool PageReady() { return g_ready.load() && !g_dead.load(); }
    // DHUB-214: the list shares DovahHub's mod, so "DovahMenu holds UI mode" is the list's view holding it, and DovahHub's
    // own page holding it counts as another page.
    bool OwnsUIMode() { return g_api && g_mod && DovahHub::MagelightShared::ListHoldsMode(); }
    bool OtherOwnsUIMode()
    {
        if (!g_api) {
            return false;
        }
        return g_api->GetUIModeOwner() != 0 && !DovahHub::MagelightShared::ListHoldsMode();
    }

    std::vector<Entry> Listed()
    {
        if (g_dirty.load()) {
            Rebuild("the self-test's list");
        }
        const std::lock_guard lock{ g_catalogMutex };
        return g_catalog;
    }

    std::vector<std::pair<std::string, std::string>> RouteAbsences()
    {
        if (g_dirty.load()) {
            Rebuild("the self-test's routes");
        }
        const std::lock_guard lock{ g_catalogMutex };
        return DovahMenu::Core::RouteAbsences(g_catalog, g_folders, g_loadedRoutes);
    }

    bool LaunchForTest(const std::string& a_id, std::function<void(LaunchOutcome)> a_done)
    {
        GameThread::Check("a self-test launch");
        if (g_busy || !g_open.load() || !FindEntry(a_id)) {
            return false;
        }
        logger::info("DovahMenu: page: self-test picks {}", a_id);
        g_launchObserver = std::move(a_done);
        if (!BeginLaunch(a_id)) {
            g_launchObserver = {};
            return false;
        }
        return true;
    }

    void DropLaunchObserver() { g_launchObserver = {}; }
    void Refresh()
    {
        Rebuild("a language or settings change");
        Push();
    }
    namespace
    {
        // The game's corner notification (Debug.Notification). This CommonLib build has no wrapper for it; the
        // address IDs are the ones CommonLibSSE-NG's RE::DebugNotification uses (SE 52050, AE 52933), the call
        // DovahStable makes. Game thread.
        void Notify(const char* a_text)
        {
            using Fn = void(const char*, const char*, bool);
            static REL::Relocation<Fn> notification{ RELOCATION_ID(52050, 52933) };
            notification(a_text, nullptr, true);
        }

        // DMN-30: one look at the game after an accepted launch. A new menu, or another mod's Magelight page,
        // means the mod opened; nothing within 3 s gets a notice in the game's corner. Game thread.
        void WatchTick()
        {
            auto& watching = *g_watch;
            if (g_open.load()) {
                logger::info("DovahMenu: no longer watching for \"{}\"'s menu: DovahMenu was opened again", watching.entry.id);
                g_watch.reset();
                return;
            }
            namespace OC = DovahMenu::Core::OpenCheck;
            const auto elapsed = static_cast<int>(
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - watching.since).count());
            const auto step = watching.watch.Tick(OC::Seen{ Input::OpenMenus(), OtherOwnsUIMode() }, elapsed);
            if (step == OC::Watch::Step::Waiting) {
                return;
            }
            const Watching done = std::move(watching);
            g_watch.reset();
            LaunchOutcome outcome{ true, done.code, done.watch.Opened(), -1, done.watch.Ms() };
            if (step == OC::Watch::Step::Opened) {
                outcome.openedMs = done.watch.Ms();
                logger::info("DovahMenu: \"{}\" opened: {} came up {} ms after the launch", done.entry.id, outcome.opened, outcome.openedMs);
            } else {
                const std::string how = done.entry.method == Core::OpenMethod::RelayKey && !done.entry.relay.empty() ?
                                            "DovahMenu pressed " + Core::Keys::ChordName(done.entry.relay) :
                                        done.entry.method == Core::OpenMethod::Callback ? std::string("its callback ran") :
                                        done.entry.method == Core::OpenMethod::PapyrusRoute ? std::string("its own open calls ran") :
                                                                                         std::string("Magelight gave its page UI mode");
                logger::warn("DovahMenu: \"{}\" didn't open: {} ({}), but no new menu came up and no Magelight page took UI mode within {} ms "
                             "(a window that isn't a game menu can't be seen this way)",
                             done.entry.id, how, done.code, done.watch.LimitMs());
            }
            if (g_launchObserver) {
                auto observer = std::move(g_launchObserver);
                g_launchObserver = {};
                observer(std::move(outcome));
                return;
            }
            if (step == OC::Watch::Step::Missing) {
                const auto text = OC::Notice(Settings::GameText("notice.notOpened"), done.entry.name.empty() ? done.entry.id : done.entry.name);
                Notify(text.c_str());
                logger::info("DovahMenu: notice shown: {}", text);
            }
        }
    }

    bool Busy() { return g_pending.has_value() || g_pendingKey.has_value() || g_watch.has_value(); }

    bool PressKeyForTest(std::uint32_t a_code, std::function<void(bool, std::string)> a_done)
    {
        GameThread::Check("a self-test key press");
        if (g_busy || !g_open.load()) {
            return false;
        }
        DovahMenu::Core::Hotkeys::Hotkey key;
        key.id = "DovahMenu:selftest";
        key.mod = "DovahMenu";
        key.label = "the self-test's key";
        key.code = a_code;
        g_pendingKey = std::move(key);
        g_keyObserver = std::move(a_done);
        g_busy = true;
        g_releaseDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        Input::Wake();
        Close();
        return true;
    }

    void Tick()
    {
        if (g_watch) {
            WatchTick();
        }
        if ((g_pending || g_pendingKey) && std::chrono::steady_clock::now() > g_releaseDeadline) {
            logger::warn("DovahMenu: UI mode was not released in time; \"{}\" was not {}", g_pending ? g_pending->id : g_pendingKey->id,
                         g_pending ? "opened" : "pressed");
            ClearPending("DovahMenu didn't close within 2 s");  // DMN-53: a launch's observer hears it too
            g_busy = false;
        }
    }

    API::Result Open()
    {
        if (!g_api || !g_view || g_dead.load()) {
            return API::Result::NotReady;
        }
        if (g_open.load()) {
            return API::Result::Ok;
        }
        GameThread::Check("opening DovahMenu");
        if (!WorldLoaded()) {
            logger::info("DovahMenu: cannot open: no game is loaded (main menu or loading screen)");
            return API::Result::NotReady;
        }
        if (g_dirty.load()) {
            Rebuild("the opening");
        }
        g_api->ShowView(g_view, true);
        switch (DovahHub::MagelightShared::RequestUIMode(g_view, ML::kUIModeFlagPause)) {
        case ML::Result::Ok:
            return API::Result::Ok;  // UIModeEntered confirms
        case ML::Result::Busy:
            logger::info("DovahMenu: cannot open: another mod holds Magelight's UI mode");
            Hide();
            return API::Result::Busy;
        default:
            logger::warn("DovahMenu: UI mode request failed: {}", g_api->GetLastErrorMessage(g_mod));
            Hide();
            return API::Result::NotReady;
        }
    }

    API::Result Close()
    {
        if (!g_api || !g_view) {
            return API::Result::NotReady;
        }
        // A request the host has not run yet is withdrawn; otherwise the mode is given back. DHUB-214: only the list's own,
        // never DovahHub's page's (the same mod).
        const bool listHolds = DovahHub::MagelightShared::ListHoldsMode();
        if (!listHolds && !DovahHub::MagelightShared::PageHoldsMode() && g_api->CancelUIModeRequest(g_mod) == ML::Result::Ok) {
            g_open = false;
            g_message.Closed();  // DMN-53: as UIModeExited, before RunPending
            Hide();
            RunPending();
            return API::Result::Ok;
        }
        if (listHolds) {
            g_api->ReleaseUIMode(g_mod);  // UIModeExited follows and runs any pending launch
        } else {
            g_open = false;
            g_message.Closed();
            Hide();
            RunPending();
        }
        return API::Result::Ok;
    }

    void Init()
    {
        // DHUB-214: the list is the second view of DovahHub's own Magelight mod ("DovahHub"), not a mod of its own
        // (MERGE-DESIGN P2-M1); host/MagelightView.cpp sends it its view's events and its UI-mode events.
        const auto* api = DovahHub::MagelightShared::Api();
        const auto mod = DovahHub::MagelightShared::Mod();
        if (!api || !mod) {
            logger::warn("DovahMenu: DovahHub isn't on Magelight UI (1.5 or later), so there is no list. The DovahMenu API still accepts registrations.");
            return;
        }
        g_api = api;
        g_mod = mod;

        const std::string page = PagePath();
        ML::ViewDesc view{};
        view.size = sizeof(view);
        view.name = "list";
        view.htmlPath = page.c_str();
        view.anchor = ML::Anchor::TopLeft;
        view.fullscreen = true;
        view.clickThrough = false;
        view.startVisible = false;
        view.layer = ML::Layer::Panel;
        view.uiScale = 0.0f;
        view.onDomReady = nullptr;  // the ViewDomReady event arrives on the game thread instead
        ML::ViewId id = 0;
        if (const auto result = g_api->CreateViewEx(g_mod, &view, &id); result != ML::Result::Ok || !id) {
            logger::error("DovahMenu: Magelight refused the view ({}): {} [{}]", static_cast<int>(result), g_api->GetLastErrorMessage(g_mod), page);
            return;
        }
        g_view = id;
        DovahHub::MagelightShared::SetListView(g_view, &OnListEvent);
        g_api->SetEscapeCapture(g_view, true);
        if (g_api->QueryCapability("sound") == 1) {
            g_api->SetViewSounds(g_view, "open", "close");
        }
        if (g_api->QueryCapability("prepaint") == 1) {
            g_api->SetViewPrepaint(g_view, true);  // painted while hidden, so the first open is instant
        }
        g_api->RegisterJSListenerEx(g_view, "dovahmenu_ready", &OnPageReady, nullptr);
        g_api->RegisterJSListenerEx(g_view, "dovahmenu_open", &OnPageOpen, nullptr);
        g_api->RegisterJSListenerEx(g_view, "dovahmenu_close", &OnPageClose, nullptr);
        g_api->RegisterJSListenerEx(g_view, "dovahmenu_log", &OnPageLog, nullptr);
        g_api->RegisterJSListenerEx(g_view, "dovahmenu_hotkey", &OnPageHotkey, nullptr);
        g_api->RegisterJSListenerEx(g_view, "dovahmenu_hide", &OnPageHide, nullptr);
        g_api->RegisterJSListenerEx(g_view, "dovahmenu_input", &OnPageInput, nullptr);
        g_api->RegisterJSListenerEx(g_view, "dovahmenu_pin", &OnPagePin, nullptr);
        g_api->RegisterJSListenerEx(g_view, "dovahmenu_hidemod", &OnPageHideMod, nullptr);
        g_api->RegisterJSListenerEx(g_view, "dovahmenu_settings", &OnPageSettings, nullptr);

        // Magelight 1.6.0+ hands the pad to the page while it holds UI mode, typed as keys: the d-pad and left
        // stick are the arrows, A is Enter, B is Escape, the right stick scrolls.
        if (g_api->hostVersionNumber >= ML::PackVersion(1, 6, 0) && g_api->QueryCapability("gamepad") == 1) {
            ML::GamepadConfig pad{};
            pad.size = sizeof(pad);
            pad.enabled = true;
            pad.style = ML::kGamepadStyleKeys;
            pad.allowCursor = false;
            pad.startInCursorMode = false;
            if (const auto result = g_api->SetViewGamepad(g_view, &pad); result == ML::Result::Ok) {
                logger::info("DovahMenu: controller: d-pad moves, A opens, B closes");
            } else {
                logger::warn("DovahMenu: Magelight refused the gamepad layer ({}): {}", static_cast<int>(result), g_api->GetLastErrorMessage(g_mod));
            }
        } else {
            logger::info("DovahMenu: no controller in the list (needs Magelight 1.6.0 on flat Skyrim with its gamepad layer on)");
        }

        const auto hotkey = Settings::Get().hotkey;
        if (const auto bound = g_api->BindHotkey(g_view, hotkey, ML::kHotkeyActionToggleUIModePaused); bound == ML::Result::Ok) {
            g_boundKey = hotkey;
            logger::info("DovahMenu: {} opens DovahMenu (Magelight {}, view {}, page {})", DovahMenu::Core::Keys::ToName(hotkey),
                         g_api->hostVersion ? g_api->hostVersion : "?", g_view, page);
        } else {
            logger::error("DovahMenu: could not bind {} ({}): {}. Change Hotkey= in DovahHub-Menu.ini.", DovahMenu::Core::Keys::ToName(hotkey),
                          static_cast<int>(bound), g_api->GetLastErrorMessage(g_mod));
        }
    }
}
