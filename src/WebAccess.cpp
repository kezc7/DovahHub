#include "WebAccess.h"
#include "SaveLifecycle.h"
#include "UiText.h"
#include "NativeText.h"
#include "third_party/nlohmann/json.hpp"
#include "JsonRead.h"
#include "third_party/httplib/httplib.h"
#include "WebPairing.h"
#include "WebDevices.h"
#include <iphlpapi.h>
#pragma comment(lib, "iphlpapi.lib")
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <thread>

#ifdef DOVAHHUB_WEB_TEST
#    include <iostream>
namespace logger
{
    template <class... A> void info(std::format_string<A...> a_fmt, A&&... a_args) { std::cout << std::format(a_fmt, std::forward<A>(a_args)...) << '\n'; }
    template <class... A> void warn(std::format_string<A...> a_fmt, A&&... a_args) { std::cout << std::format(a_fmt, std::forward<A>(a_args)...) << '\n'; }
}
#endif

namespace DovahHub::Web
{
    namespace
    {
        using Json = nlohmann::json;
        using Clock = std::chrono::steady_clock;

        // Calls a browser can't make: they draw in the game's 3D view, open in-game menus or file
        // pickers, drive the crafting / container / trade screens, or change the game-only HUD and web access.
        const std::set<std::string, std::less<>> kInGameOnly = {
            "dovahhubClose", "dovahhubGetPreviewStatus", "dovahhubLoadPreviewModel", "dovahhubSetPreviewCamera",
            "dovahhubSetPreviewRect", "dovahhubGetPeopleStatus", "dovahhubLoadPersonPortrait", "dovahhubSavePersonPortrait",
            "dovahhubSetPeopleCamera", "dovahhubSetPeopleRect", "dovahhubSetPersonFace", "dovahhubSetPersonBefore", "dovahhubSetWardrobeBeforeAfter", "dovahhubSetItem3DBox", "dovahhubSetItem3DPose",
            "dovahhubRotateItem3D", "dovahhubOpenWorldMap", "dovahhubOpenGameMenu", "dovahhubOpenMod", "dovahhubOpenModPage",
            "dovahhubHighlightModOption", "dovahhubCloseMod", "dovahhubModAction", "dovahhubAlchemyBrew", "dovahhubAlchemyPick",
            "dovahhubBarterAction", "dovahhubContainerAction", "dovahhubCraftItem", "dovahhubEnchantCraft", "dovahhubEnchantPick",
            "dovahhubEnchantRename", "dovahhubEnchantStrength", "dovahhubGiftAction", "dovahhubImproveItem",
            "dovahhubAnswerGameQuestion", "dovahhubSaveViewState", "dovahhubWardrobePreview", "dovahhubWardrobeCancel",
            "dovahhubSetPortrait", "dovahhubCardPicture", "dovahhubSaveCard", "dovahhubSetWebAccess",
            "dovahhubClearAutoPortraits", "dovahhubDismissCompanion", "dovahhubSetCutout", "dovahhubSetCompanionHud",
            // DHUB-221: the party card is on the game's screen: set at the game, never from a phone.
            "dovahhubSetPartyCard", "dovahhubPartyCardState",
            // DHUB-74: the self-test changes the save and draws in the game's 3D view.
            "dovahhubSelfTestRun", "dovahhubSelfTestPage",
            // DHUB-213: which built-in features start with the game: the player's choice at the game, never a phone's.
            "dovahhubSetFeature",
            // DHUB-75: a module's preview is built, drawn and captured in the game's 3D view, and counts against the
            // module's limits for the session.
            "dovahhubRequestModulePreview", "dovahhubLoadModulePreview", "dovahhubCaptureModulePreview",
            // DHUB-101: the device list is managed from the game only; a phone can't revoke the others or let itself act.
            "dovahhubWebDevices", "dovahhubWebDeviceChange",
            // DHUB-174: the page's text for DovahMenu's entries, which changes DovahMenu's own list.
            "dovahhubMenuText",
        };

        // DHUB-101: what a device whose Actions are off may still call: reading pages. Everything else a browser may
        // call changes something and needs the device's Actions on (this PC's own browser always may). The module relay
        // is judged per request by the module's own list (DHUB-102, ModuleHost.cpp).
        const std::set<std::string, std::less<>> kBrowserReads = {
            "dovahhubAtlasGet", "dovahhubFamilyGet", "dovahhubFamilySearch", "dovahhubGetArms", "dovahhubGetHomes", "dovahhubGetImage",
            "dovahhubGetMods", "dovahhubGetMuseum", "dovahhubGetOBodyPreset", "dovahhubGetPersonGoods", "dovahhubFindItem", "dovahhubGetStats", "dovahhubGetStory", "dovahhubGetTalk",
            "dovahhubGetTogether", "dovahhubItemDetail", "dovahhubItemIcon", "dovahhubKeyOwner", "dovahhubLedgerGet", "dovahhubLoadoutsGet",
            "dovahhubLog", "dovahhubModuleCall", "dovahhubModuleFiles", "dovahhubModuleSections", "dovahhubMuseumPage",
            "dovahhubPingNative", "dovahhubPlayerOutfitsGet", "dovahhubRemoteAction", "dovahhubWardrobeGet", "dovahhubWardrobeSearch",
            "dovahhubWheelGet",
        };

        // The in-game menu's own opening and closing; a browser page keeps running regardless.
        constexpr std::string_view kNotForBrowsers[] = {
            "window.dovahhubOpening", "window.dovahhubClosed", "window.dovahhubInputPaused",
            "window.dovahhubStoryResume", "window.dovahhubStoryClosed",
        };

        // --- Browsers listening for page updates.
        using Frame = std::shared_ptr<const std::string>;
        // DHUB-100: a frame of the Now snapshot is marked, so a browser that hasn't taken the last one gets a full
        // snapshot in its place instead of a pile of diffs.
        struct Item
        {
            Frame frame;
            bool now = false;
        };
        // remote: another device (this PC's browsers aren't). generation: the security state it was let in under.
        struct Client
        {
            std::mutex mutex;
            std::condition_variable wake;
            std::deque<Item> queue;
            std::size_t bytes = 0;
            bool closed = false;
            bool remote = false;
            std::string device;  // the paired device's id; empty for this PC
            std::uint64_t generation = 0;
            // DHUB-156: set when its server stops; a stream that started as it stopped ends too.
            std::shared_ptr<const std::atomic<bool>> stopping;
        };
        constexpr std::size_t kMaxBacklog = 64 * 1024 * 1024;  // a browser this far behind is dropped
        constexpr std::size_t kMaxClients = 24;                  // each holds a server thread
        constexpr std::size_t kPoolThreads = 32;
        thread_local bool browsersOnly = false;

        std::mutex clientsMutex;
        std::vector<std::shared_ptr<Client>> clients;
        std::atomic<std::size_t> clientCount{ 0 };

        void Close(Client& a_client)
        {
            const std::lock_guard lock{ a_client.mutex };
            a_client.closed = true;
            a_client.queue.clear();
            a_client.wake.notify_all();
        }

        // DHUB-124: one more each time who may read changes: a device signed out, a new access code or key, a device
        // pushed out by a new pairing, the home network turned off. A remote stream let in under an older one sends
        // nothing more; reconnecting needs the current pairing. Bumped before anything is closed, and an atomic, so
        // it can be bumped under the access lock.
        std::atomic<std::uint64_t> securityGeneration{ 0 };

        bool Stale(const Client& a_client)
        {
            return (a_client.stopping && a_client.stopping->load()) || (a_client.remote && a_client.generation != securityGeneration.load());
        }

        // Closes every other device's stream (this PC's stay). Never under the access lock: it takes the clients'.
        void CloseRemote(const char* a_why)
        {
            std::size_t closed = 0;
            {
                const std::lock_guard lock{ clientsMutex };
                for (const auto& client : clients) {
                    if (!client->remote) continue;
                    Close(*client);
                    ++closed;
                }
            }
            if (closed) logger::info("DovahHub: web access: {}; closed {} stream(s) from other devices", a_why, closed);
        }

        void SecurityChanged(const char* a_why)
        {
            securityGeneration.fetch_add(1);
            CloseRemote(a_why);
        }

        // One server-sent event: every line of the script is a "data:" line.
        Frame MakeFrame(std::string_view a_script)
        {
            auto frame = std::make_shared<std::string>();
            frame->reserve(a_script.size() + 16);
            *frame += "data: ";
            for (const char c : a_script) {
                if (c == '\n') {
                    *frame += "\ndata: ";
                } else if (c != '\r') {
                    *frame += c;
                }
            }
            *frame += "\n\n";
            return frame;
        }

        // DHUB-100: the last Now snapshot. Builders swap the pointer under this lock, held for the swap alone;
        // the HTTP threads only read it.
        std::mutex nowMutex;
        Frame nowFull;

        // Queues a frame per client (none where a_frame gives none). Under the clients' lock, then each client's.
        template <class F>
        void Push(F&& a_frame)
        {
            const std::lock_guard lock{ clientsMutex };
            for (const auto& client : clients) {
                const std::lock_guard clientLock{ client->mutex };
                if (client->closed) {
                    continue;
                }
                const Frame frame = a_frame(*client);
                if (!frame) {
                    continue;
                }
                if (client->bytes + frame->size() > kMaxBacklog) {
                    client->closed = true;
                    client->queue.clear();
                } else {
                    client->bytes += frame->size();
                    client->queue.push_back({ frame, false });
                }
                client->wake.notify_all();
            }
        }

        void Broadcast(const char* a_script)
        {
            if (!a_script || !clientCount.load()) {
                return;
            }
            const std::string_view script(a_script);
            for (const auto prefix : kNotForBrowsers) {
                if (script.starts_with(prefix)) {
                    return;
                }
            }
            // API review L1: other devices get neither the device list nor the access code; a paired phone (even one
            // that may only look) could otherwise read the code and pair more devices. This PC's browsers get both.
            const auto forRemote = Pairing::ForOtherDevices(script);
            const Frame shared = MakeFrame(script);
            const Frame remoteFrame = !forRemote.send ? Frame{} : forRemote.changed ? MakeFrame(*forRemote.changed) : shared;
            Push([&](const Client& a_client) { return a_client.remote ? remoteFrame : shared; });
        }

        // --- Calls from browsers, made one at a time like the in-game page makes them.
        std::mutex listenersMutex;
        std::map<std::string, Host::View::ListenerCallback, std::less<>> listeners;

        std::mutex callsMutex;
        std::condition_variable callsWake;
        struct BrowserCall
        {
            Host::View::ListenerCallback callback;
            Host::View::ListenerCallback stale;
            std::uint64_t epoch;
            std::string payload;
        };
        std::deque<BrowserCall> calls;
        std::once_flag dispatcherStarted;
        constexpr std::size_t kMaxQueuedCalls = 256;

        void Dispatch()
        {
            for (;;) {
                BrowserCall call{};
                {
                    std::unique_lock lock{ callsMutex };
                    callsWake.wait(lock, [] { return !calls.empty(); });
                    call = std::move(calls.front());
                    calls.pop_front();
                }
                try {
                    const auto deliver = SaveLifecycle::Lifecycle().AcceptPage(call.epoch) ? call.callback : call.stale;
                    if (deliver) {
                        const SaveLifecycle::PageCall scope(call.epoch);
                        deliver(call.payload.c_str());
                    }
                } catch (const std::exception& e) {
                    logger::warn("DovahHub: web call failed: {}", e.what());
                } catch (...) {
                    logger::warn("DovahHub: web call failed");  // API review I2: nothing may end this thread
                }
            }
        }

        bool Queue(std::string_view a_name, std::string a_payload, std::uint64_t a_epoch, Host::View::ListenerCallback a_stale)
        {
            Host::View::ListenerCallback callback = nullptr;
            {
                const std::lock_guard lock{ listenersMutex };
                const auto it = listeners.find(a_name);
                if (it == listeners.end() || kInGameOnly.contains(a_name)) {
                    return false;
                }
                callback = it->second;
            }
            std::call_once(dispatcherStarted, [] { std::thread(Dispatch).detach(); });
            const std::lock_guard lock{ callsMutex };
            if (calls.size() >= kMaxQueuedCalls) {
                return false;
            }
            calls.push_back({ callback, a_stale, a_epoch, std::move(a_payload) });
            callsWake.notify_one();
            return true;
        }

        std::vector<std::string> BrowserCalls()
        {
            std::vector<std::string> names;
            const std::lock_guard lock{ listenersMutex };
            for (const auto& [name, callback] : listeners) {
                if (!kInGameOnly.contains(name)) {
                    names.push_back(name);
                }
            }
            return names;
        }

        // --- The view API, passed through.
        class TeeView final : public Host::View::IViewAPI
        {
        public:
            Host::View::IViewAPI* real = nullptr;

            Host::View::ViewHandle CreateView(const Host::View::ViewCreateInfo* a_info) override { return real->CreateView(a_info); }
            void DestroyView(Host::View::ViewHandle a_view) override { real->DestroyView(a_view); }
            bool IsValid(Host::View::ViewHandle a_view) const override { return real->IsValid(a_view); }
            bool IsReady(Host::View::ViewHandle a_view) const override { return real->IsReady(a_view); }
            bool RegisterListener(Host::View::ViewHandle a_view, const char* a_name, Host::View::ListenerCallback a_callback) override
            {
                if (a_name && a_callback) {
                    const std::lock_guard lock{ listenersMutex };
                    listeners[a_name] = a_callback;
                }
                return real->RegisterListener(a_view, a_name, a_callback);
            }
            bool ExecuteJavaScript(Host::View::ViewHandle a_view, const char* a_script) override
            {
                // Texts native built since the last script go first, so the page knows them by the time
                // this script shows them.
                const auto learned = UiText::TakeScript();
                if (!learned.empty()) {
                    const auto script = learned + (a_script ? a_script : "");
                    // Two frames, in order: the texts, then the script, which Broadcast then knows by its name.
                    Broadcast(learned.c_str());
                    Broadcast(a_script);
                    if (browsersOnly) {
                        // DHUB-174: the script is for browsers only, but the texts are the in-game page's too: taken
                        // here, they'd otherwise never reach it.
                        real->ExecuteJavaScript(a_view, learned.c_str());
                        return true;
                    }
                    return real->ExecuteJavaScript(a_view, script.c_str());
                }
                Broadcast(a_script);
                return browsersOnly || real->ExecuteJavaScript(a_view, a_script);
            }
            bool Show(Host::View::ViewHandle a_view) override { return real->Show(a_view); }
            bool Hide(Host::View::ViewHandle a_view) override { return real->Hide(a_view); }
            Host::View::FocusResult TryFocus(Host::View::ViewHandle a_view, Host::View::FocusMode a_mode) override { return real->TryFocus(a_view, a_mode); }
            void Unfocus(Host::View::ViewHandle a_view) override { real->Unfocus(a_view); }
            bool HasFocus(Host::View::ViewHandle a_view) const override { return real->HasFocus(a_view); }
            bool HasAnyFocus() const override { return real->HasAnyFocus(); }
            bool SetConsoleListener(Host::View::ViewHandle a_view, Host::View::ConsoleCallback a_callback) override { return real->SetConsoleListener(a_view, a_callback); }
            void SetFocusLostListener(Host::View::FocusLostCallback a_callback) override { real->SetFocusLostListener(a_callback); }
            const char* FocusMenuName() const override { return real->FocusMenuName(); }
            bool FeedsGamepad() const override { return real->FeedsGamepad(); }
            void PushGamepad(Host::View::ViewHandle a_view, const char* a_json) override { real->PushGamepad(a_view, a_json); }
            bool SetCutout(Host::View::ViewHandle a_view, int a_x, int a_y, int a_w, int a_h) override { return real->SetCutout(a_view, a_x, a_y, a_w, a_h); }
            const char* Name() const override { return real->Name(); }
        };
        TeeView tee;

        // --- The server.
        Hooks hooks;
        std::mutex serverMutex;
        httplib::Server* server = nullptr;  // deleted in StopLocked once its thread is done; never at exit
        std::shared_ptr<std::atomic<bool>> serverDone;
        std::shared_ptr<std::atomic<bool>> serverStopping;  // DHUB-156: the running server's stop flag
        // DHUB-155: the pairing form and a refresh carry a few bytes; every other body is capped at 4 MiB, both before
        // they are read (the server's own limit and the declared length).
        constexpr std::size_t kSmallBody = 4 * 1024;
        constexpr std::size_t kMaxBody = 4 * 1024 * 1024;
        constexpr std::uintmax_t kMaxServedFile = 32 * 1024 * 1024;  // DHUB-157: a page file, picture or font
        Settings current;
        bool running = false;
        std::string problem;
        std::mutex addressesMutex;
        std::vector<std::string> addresses;  // found when the server starts

        std::mutex accessMutex;  // the code, key, network flag, failed pairing attempts and refused addresses
        bool networkAllowed = false;
        std::string accessCode;
        std::string accessKey;           // signs the pairing cookies (DHUB-109)
        std::set<std::string> refused;   // addresses already logged as refused, at most 16
        std::vector<Devices::Device> devices;  // DHUB-101
        bool devicesLoaded = false;
        Pairing::Failures failures;  // API review L2: per address and overall
        // Steady-clock ticks until pairing opens again after too many wrong codes; read by Problem() without the access lock.
        std::atomic<std::int64_t> pairingPausedUntil{ 0 };

        std::mutex refreshMutex;
        Clock::time_point lastRefresh{};
        bool refreshDue = false;  // DHUB-269: a refresh waits for the 5 s to pass (refreshMutex)

        const std::string& Token()
        {
            static const std::string token = [] {
                std::random_device random;
                std::string text;
                for (int i = 0; i < 4; ++i) {
                    text += std::format("{:08x}", random());
                }
                return text;
            }();
            return token;
        }

        // DHUB-269: the refresh that waited out the 5 s, for the browsers still connected.
        void RefreshDue()
        {
            {
                const std::lock_guard lock{ refreshMutex };
                refreshDue = false;
                lastRefresh = Clock::now();
            }
            if (clientCount.load() && hooks.refresh) {
                hooks.refresh();
            }
        }

        void Refresh()
        {
            std::chrono::milliseconds wait{ 0 };
            {
                const std::lock_guard lock{ refreshMutex };
                const auto since = Clock::now() - lastRefresh;
                if (since < std::chrono::seconds(5)) {
                    // DHUB-269: one asked for within 5 s of the last (a second browser connecting) runs when they are
                    // up, once however many ask, instead of never.
                    if (refreshDue || !hooks.after) {
                        return;
                    }
                    refreshDue = true;
                    wait = std::chrono::ceil<std::chrono::milliseconds>(std::chrono::seconds(5) - since);
                } else {
                    lastRefresh = Clock::now();
                }
            }
            if (wait.count() > 0) {
                hooks.after(wait, [] { RefreshDue(); });
                return;
            }
            if (hooks.refresh) {
                hooks.refresh();
            }
        }

        bool IsLocal(const httplib::Request& a_req)
        {
#ifdef DOVAHHUB_WEB_TEST
            if (a_req.has_header("X-Test-Device")) return false;  // the tests pair over loopback as a phone would
#endif
            return a_req.remote_addr == "127.0.0.1" || a_req.remote_addr == "::1" || a_req.remote_addr == "::ffff:127.0.0.1";
        }

        // Only addresses, never names: a website can point its own name at this PC and then
        // read the page as if it were us.
        bool AllowedHost(const httplib::Request& a_req, bool a_network)
        {
            std::string host = a_req.get_header_value("Host");
            if (host.starts_with('[')) {
                // DHUB-188: "[address]" or "[address]:port", the address a real IPv6 one.
                const auto close = host.find(']');
                if (close == std::string::npos) return false;
                const auto rest = std::string_view(host).substr(close + 1);
                if (!rest.empty() && (rest[0] != ':' || rest.size() == 1 || rest.substr(1).find_first_not_of("0123456789") != std::string_view::npos)) return false;
                const auto literal = host.substr(1, close - 1);
                in6_addr parsed{};
                if (literal.empty() || inet_pton(AF_INET6, literal.c_str(), &parsed) != 1) return false;
                return literal == "::1" || a_network;
            }
            if (const auto colon = host.find(':'); colon != std::string::npos) {
                host.resize(colon);
            }
            if (host == "localhost" || host == "127.0.0.1") {
                return true;
            }
            return a_network && !host.empty() && host.find_first_not_of("0123456789.") == std::string::npos;
        }

        // DHUB-109: a paired browser carries a signed random value, never the code (WebPairing.h).
        std::int64_t Now()
        {
            return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        }

        // DHUB-172: several threads report a change; each list is encoded and handed on under one more lock, in turn, so
        // the game thread (which writes them in the order it gets them) writes the newest last. An older list written
        // after a revoke brought the revoked device back on the next start.
        std::mutex devicesOrderMutex;
        void DevicesChanged()
        {
            const std::lock_guard order{ devicesOrderMutex };
            std::string saved;
            {
                const std::lock_guard lock{ accessMutex };
                saved = Devices::Encode(devices);
            }
            if (hooks.devicesChanged) hooks.devicesChanged(saved);
        }

        // Who is calling: this PC (anything), a paired device (reads; more with its Actions on), or nobody.
        struct Caller
        {
            bool paired = false, local = false, actions = false;
            std::string name;
            std::string id;  // the device's id; empty for this PC
        };

        // DHUB-173: a cookie from DovahHub 0.98.8 and older (made from the access code) isn't taken any more. Every visit
        // with one moved it to a device of its own from 0.99.0 on; one kept after its device was revoked could pair again
        // (revoking changes neither the code nor the key) and push the others out. Such a device pairs again with the code.
        Caller Identify(const httplib::Request& a_req, httplib::Response* = nullptr)
        {
            if (IsLocal(a_req)) {
                return { true, true, true, "this PC" };
            }
            const auto cookie = Pairing::CookieValue(a_req.get_header_value("Cookie"), Pairing::kCookie);
            bool save = false;
            Caller caller;
            {
                const std::lock_guard lock{ accessMutex };
                if (!networkAllowed) return {};
                if (auto* device = Devices::Find(devices, accessKey, cookie)) {
                    save = Devices::Seen(*device, a_req.remote_addr, Now());
                    caller = { true, false, device->actions, device->name, device->id };
                }
            }
            if (save) DevicesChanged();
            return caller;
        }

        bool Paired(const httplib::Request& a_req, httplib::Response* a_res = nullptr)
        {
            return Identify(a_req, a_res).paired;
        }

        std::string ContentType(const std::filesystem::path& a_file)
        {
            auto ext = a_file.extension().string();
            std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            static const std::map<std::string, std::string, std::less<>> types = {
                { ".html", "text/html; charset=utf-8" }, { ".js", "text/javascript; charset=utf-8" },
                { ".css", "text/css; charset=utf-8" }, { ".json", "application/json" }, { ".txt", "text/plain; charset=utf-8" },
                { ".png", "image/png" }, { ".jpg", "image/jpeg" }, { ".jpeg", "image/jpeg" }, { ".webp", "image/webp" },
                { ".gif", "image/gif" }, { ".svg", "image/svg+xml" }, { ".ico", "image/x-icon" },
                { ".webmanifest", "application/manifest+json" }, { ".woff2", "font/woff2" }, { ".woff", "font/woff" }, { ".ttf", "font/ttf" }, { ".otf", "font/otf" },
            };
            const auto it = types.find(ext);
            return it != types.end() ? it->second : std::string{};
        }

        constexpr std::string_view kPairPage = R"(<!doctype html><html lang="%LANG%"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>DovahHub</title>
<style>body{margin:0;min-height:100vh;display:grid;place-items:center;background:#0c0c0d;color:#e9e6df;font:16px system-ui,sans-serif}
form{display:grid;gap:14px;padding:28px;border:1px solid #3a3836;max-width:320px;margin:16px}h1{margin:0;font-size:20px;letter-spacing:.3em}
p{margin:0;color:#a9a49b;line-height:1.5}input{font:28px monospace;letter-spacing:.3em;padding:10px;background:#141416;color:#fff;border:1px solid #57534d;text-align:center}
button{font:600 14px system-ui;letter-spacing:.2em;text-transform:uppercase;padding:12px;background:#e9e6df;color:#111;border:0;cursor:pointer}.bad{color:#e0645a}
input.name{font:18px system-ui;letter-spacing:normal;text-align:left}</style></head>
<body><form method="post" action="/pair"><h1>DOVAHHUB</h1><p>%PROMPT%</p>
<input name="code" inputmode="numeric" autocomplete="off" maxlength="6" autofocus><p>%NAMEPROMPT%</p><input name="name" class="name" maxlength="40" autocomplete="off" value="%NAME%">%MESSAGE%<p>%READONLY%</p><button>%CONNECT%</button></form></body></html>)";

        // The pairing page comes before DovahHub's page and its catalogue: its lines are the catalogue's,
        // in DovahHub's language, read natively (NativeText.h).
        std::string HtmlText(std::string_view a_text)
        {
            std::string out;
            for (const char c : a_text) {
                switch (c) {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                case '"': out += "&quot;"; break;
                default: out += c;
                }
            }
            return out;
        }

        std::string PairPage(const char* a_message, std::string_view a_name = {})
        {
            const auto line = [](const char* a_english) { return HtmlText(NativeText::Phrase(a_english)); };
            std::string page(kPairPage);
            const auto put = [&](std::string_view a_field, const std::string& a_value) {
                if (const auto at = page.find(a_field); at != std::string::npos) page.replace(at, a_field.size(), a_value);
            };
            put("%LANG%", NativeText::Language());
            put("%PROMPT%", line("Enter the access code shown in DovahHub's Settings in the game."));
            put("%MESSAGE%", a_message ? "<p class=\"bad\">" + line(a_message) + "</p>" : std::string{});
            put("%NAMEPROMPT%", line("Name this device"));
            put("%NAME%", HtmlText(a_name));
            put("%READONLY%", line("It can look at DovahHub. To use quick actions from it, turn on its Actions in DovahHub's Settings."));
            put("%CONNECT%", line("Connect"));
            return page;
        }

        void ServeFile(const httplib::Request& a_req, httplib::Response& a_res)
        {
            const auto root = hooks.root ? hooks.root() : std::filesystem::path{};
            std::string rel = a_req.path;
            while (!rel.empty() && rel.front() == '/') {
                rel.erase(rel.begin());
            }
            if (rel.empty()) {
                rel = "index.html";
            }
            // DHUB-157: no control byte either. A decoded %00 stayed in the path: the type was read after it while
            // Windows opened the name before it, so a file of any type could be asked for as .txt.
            const bool control = std::ranges::any_of(rel, [](unsigned char c) { return c < 0x20 || c == 0x7F; });
            if (root.empty() || control || rel.find("..") != std::string::npos || rel.find('\\') != std::string::npos || rel.find(':') != std::string::npos) {
                a_res.status = 404;
                return;
            }
            const auto file = root / std::filesystem::path(std::u8string(rel.begin(), rel.end()));
            const auto type = ContentType(file);
            // DHUB-157: the file as Windows resolves it (links and junctions followed) must still be inside the page
            // folder as resolved, and not over kMaxServedFile.
            std::error_code error;
            const auto realRoot = std::filesystem::weakly_canonical(root, error);
            const auto realFile = error ? std::filesystem::path{} : std::filesystem::weakly_canonical(file, error);
            const auto inside = !error && std::mismatch(realRoot.begin(), realRoot.end(), realFile.begin(), realFile.end()).first == realRoot.end();
            const auto size = inside ? std::filesystem::file_size(realFile, error) : 0;
            if (type.empty() || !inside || error || size > kMaxServedFile) {
                a_res.status = 404;
                return;
            }
            std::ifstream in(realFile, std::ios::binary);
            if (!in) {
                a_res.status = 404;
                return;
            }
            std::ostringstream body;
            body << in.rdbuf();
            std::string content = body.str();
            // DHUB-269: the page however its name is typed (/INDEX.HTML is the same file on Windows) gets the bridge.
            if (realFile.parent_path() == realRoot && _wcsicmp(realFile.filename().c_str(), L"index.html") == 0) {
                // The bridge and what it needs: the session token and the calls it may make.
                // DHUB-102: whether this device may act, so the Now page greys its quick actions when it can't.
                const Json config{ { "token", Token() }, { "calls", BrowserCalls() }, { "canAct", Identify(a_req).actions } };
                const auto inject = "<script>window.__dovahhubWeb=" + config.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ";</script><script src=\"web-bridge.js\"></script>";
                const auto head = content.find("<head>");
                content.insert(head == std::string::npos ? 0 : head + 6, inject);
            }
            const bool page = type.starts_with("text/");
            a_res.set_header("Cache-Control", page ? "no-cache" : "max-age=60");
            a_res.set_content(std::move(content), type);
        }

        void Routes(httplib::Server& a_server, std::shared_ptr<const std::atomic<bool>> a_stopping)
        {
            a_server.set_pre_routing_handler([](const httplib::Request& a_req, httplib::Response& a_res) {
                bool network = false;
                {
                    const std::lock_guard lock{ accessMutex };
                    network = networkAllowed;
                }
                if (!AllowedHost(a_req, network) || (!IsLocal(a_req) && !network)) {
                    a_res.status = 403;
                    return httplib::Server::HandlerResponse::Handled;
                }
                // DHUB-109: the home network only. Anything from outside it is refused before pairing.
                if (!IsLocal(a_req) && !Pairing::PrivateAddress(a_req.remote_addr)) {
                    bool first = false;
                    {
                        const std::lock_guard lock{ accessMutex };
                        first = refused.size() < 16 && refused.insert(a_req.remote_addr).second;
                    }
                    if (first) {
                        logger::warn("DovahHub: web access: refused {}, which isn't on the home network", a_req.remote_addr);
                    }
                    a_res.status = 403;
                    return httplib::Server::HandlerResponse::Handled;
                }
                // DHUB-155: refused before the body is read. The library reads a body in full before a handler runs;
                // these two take next to nothing, and chunked bodies have no length to check here.
                if (a_req.method == "POST" && (a_req.path == "/pair" || a_req.path == "/api/refresh") &&
                    (a_req.get_header_value_u64("Content-Length") > kSmallBody || a_req.has_header("Transfer-Encoding"))) {
                    a_res.status = 413;
                    return httplib::Server::HandlerResponse::Handled;
                }
                if (a_req.get_header_value_u64("Content-Length") > kMaxBody) {
                    a_res.status = 413;
                    return httplib::Server::HandlerResponse::Handled;
                }
                if (a_req.path == "/pair" || Paired(a_req, &a_res)) {
                    return httplib::Server::HandlerResponse::Unhandled;
                }
                if (a_req.method == "GET" && !a_req.path.starts_with("/api/")) {
                    a_res.set_redirect("/pair");
                } else {
                    a_res.status = 401;
                }
                return httplib::Server::HandlerResponse::Handled;
            });

            a_server.Get("/pair", [](const httplib::Request&, httplib::Response& a_res) {
                a_res.set_content(PairPage(nullptr), "text/html; charset=utf-8");
            });
            a_server.Post("/pair", [](const httplib::Request& a_req, httplib::Response& a_res) {
                const auto code = a_req.get_param_value("code");
                const std::lock_guard lock{ accessMutex };
                const auto now = Pairing::Failures::Clock::now();
                if (failures.Blocked(a_req.remote_addr, now)) {
                    a_res.set_content(PairPage("Too many tries. Wait a minute.", a_req.get_param_value("name")), "text/html; charset=utf-8");
                    return;
                }
                if (!networkAllowed || accessCode.empty() || !Pairing::SameSecret(code, accessCode)) {  // DHUB-188
                    const bool paused = failures.Fail(a_req.remote_addr, now);
                    logger::info("DovahHub: web access: a wrong pairing code from {}", a_req.remote_addr);
                    if (paused) {
                        pairingPausedUntil = failures.PausedUntil(now).time_since_epoch().count();
                        logger::warn("DovahHub: web access: {} wrong pairing codes in {} minutes; pairing is paused until they're older",
                            Pairing::Failures::kOverall, Pairing::Failures::kWindow.count());
                        // Settings shows why (Problem()) the next time it's drawn.
                    }
                    a_res.set_content(PairPage("That code isn't right.", a_req.get_param_value("name")), "text/html; charset=utf-8");
                    return;
                }
                // DHUB-101: a device of its own, with its own random token; the cookie carries the token, never the code,
                // and only the token's HMAC is kept. The cookie of 0.98.7 and older (the code itself) goes.
                const auto before = devices.size();
                const auto paired = Devices::Pair(devices, accessKey, a_req.get_param_value("name"), a_req.remote_addr, Now());
                if (paired.token.empty()) {
                    a_res.status = 500;
                    return;
                }
                // DHUB-124: the 17th device pushes the one seen longest ago out; its streams close.
                const bool evicted = devices.size() <= before;
                if (evicted) securityGeneration.fetch_add(1);
                failures.Succeed(a_req.remote_addr);
                a_res.set_header("Set-Cookie", std::string(Pairing::kCookie) + "=" + paired.token + "; Path=/; Max-Age=31536000; SameSite=Strict; HttpOnly");
                a_res.set_header("Set-Cookie", std::string(Pairing::kOldCookie) + "=" + "; Path=/; Max-Age=0; SameSite=Strict");
                a_res.set_redirect("/");
                logger::info("DovahHub: web access: {} paired as a device of its own", a_req.remote_addr);
                std::thread([evicted] {  // outside the access lock
                    if (evicted) CloseRemote("a device was pushed out by a new one");
                    DevicesChanged();
                }).detach();
            });

            a_server.Get("/api/events", [a_stopping](const httplib::Request& a_req, httplib::Response& a_res) {
                if (!Pairing::SameSecret(a_req.get_param_value("t"), Token())) {  // DHUB-188
                    a_res.status = 401;
                    return;
                }
                if (a_stopping->load()) {  // DHUB-156: this server is stopping
                    a_res.status = 503;
                    return;
                }
                // DHUB-124: the security state first, then the pairing checked again under it, so a change after
                // either one leaves this stream stale.
                const auto generation = securityGeneration.load();
                const bool remote = !IsLocal(a_req);
                const auto caller = remote ? Identify(a_req) : Caller{};
                if (remote && !caller.paired) {
                    a_res.status = 401;
                    return;
                }
                auto client = std::make_shared<Client>();
                client->remote = remote;
                client->device = caller.id;
                client->generation = generation;
                client->stopping = a_stopping;
                {
                    const std::lock_guard lock{ clientsMutex };
                    if (clients.size() >= kMaxClients) {
                        a_res.status = 503;
                        return;
                    }
                    clients.push_back(client);
                    clientCount = clients.size();
                }
                logger::info("DovahHub: web access: {} connected ({} browser(s))", a_req.remote_addr, clientCount.load());
                a_res.set_header("Cache-Control", "no-cache");
                a_res.set_header("X-Accel-Buffering", "no");
                a_res.set_chunked_content_provider(
                    "text/event-stream",
                    [client, first = true, sendNow = true](std::size_t, httplib::DataSink& a_sink) mutable {
                        if (Stale(*client)) {
                            Close(*client);
                            return false;
                        }
                        if (first) {
                            first = false;
                            const std::string hello = "retry: 3000\n\n";
                            if (!a_sink.write(hello.data(), hello.size())) {
                                return false;
                            }
                            Refresh();
                        }
                        std::deque<Item> ready;
                        if (sendNow) {
                            // DHUB-100: a new browser gets the whole Now snapshot first; diffs follow.
                            sendNow = false;
                            Frame full;
                            {
                                const std::lock_guard lock{ nowMutex };
                                full = nowFull;
                            }
                            if (full) ready.push_back({ full, true });
                        }
                        {
                            std::unique_lock lock{ client->mutex };
                            if (ready.empty()) {
                                client->wake.wait_for(lock, std::chrono::seconds(15), [&] { return client->closed || !client->queue.empty(); });
                            }
                            // Checked again with the frames in hand: nothing goes out after a security change.
                            if (client->closed || Stale(*client)) {
                                client->closed = true;
                                client->queue.clear();
                                return false;
                            }
                            for (auto& item : client->queue) ready.push_back(std::move(item));
                            client->queue.clear();
                            client->bytes = 0;
                        }
                        if (ready.empty()) {
                            static const Frame heartbeat = std::make_shared<const std::string>(": still here\n\n");
                            ready.push_back({ heartbeat, false });
                        }
                        for (const auto& item : ready) {
                            const auto& message = item.frame;
                            if (!a_sink.write(message->data(), message->size())) {
                                Close(*client);
                                return false;
                            }
                        }
                        return true;
                    },
                    [client](bool) {
                        Close(*client);
                        const std::lock_guard lock{ clientsMutex };
                        std::erase(clients, client);
                        clientCount = clients.size();
                        logger::info("DovahHub: web access: a browser left ({} connected)", clientCount.load());
                    });
            });

            a_server.Post("/api/call", [](const httplib::Request& a_req, httplib::Response& a_res) {
                const auto epoch = SaveLifecycle::Lifecycle().PageEpoch();
                if (!Pairing::SameSecret(a_req.get_header_value("X-DovahHub-Token"), Token()) || a_req.body.size() > kMaxBody) {  // DHUB-188
                    a_res.status = 401;
                    return;
                }
                const auto request = Json::parse(a_req.body, nullptr, false);
                if (!request.is_object() || !request.contains("name") || !request["name"].is_string() ||
                    (request.contains("payload") && !request["payload"].is_string())) {
                    a_res.status = 400;
                    return;
                }
                const auto name = request["name"].get<std::string>();
                auto payload = DovahHub::JsonRead::Value(request, "payload", std::string{});
                const auto caller = Identify(a_req);
                // DHUB-101: a device can only look until its Actions are on.
                if (!caller.actions && !kBrowserReads.contains(name)) {
                    a_res.status = 403;
                    a_res.set_content(R"({"reason":"read-only"})", "application/json");
                    return;
                }
                // DHUB-102: the module relay and the quick actions learn the call came from a browser, and whether that
                // device may act. Set here, so a page can't claim otherwise.
                if (name == "dovahhubModuleCall" || name == "dovahhubRemoteAction") {
                    auto call = Json::parse(payload, nullptr, false);
                    if (!call.is_object()) {
                        a_res.status = 400;
                        return;
                    }
                    // DHUB-158: only another device's calls are remote; this PC's own browser is as the game's page.
                    if (caller.local) {
                        call.erase("origin");
                    } else {
                        call["origin"] = "remote";
                    }
                    call["actions"] = caller.actions;
                    call["device"] = caller.name;
                    if (hooks.saveGeneration) call["saveGeneration"] = hooks.saveGeneration();
                    payload = call.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
                }
                // DHUB-102: a device's call that changes something waits for the game to allow it.
                if (!caller.local && !kBrowserReads.contains(name) && hooks.remoteCall) {
                    Host::View::ListenerCallback callback = nullptr;
                    {
                        const std::lock_guard lock{ listenersMutex };
                        const auto it = listeners.find(name);
                        if (it != listeners.end() && !kInGameOnly.contains(name)) callback = it->second;
                    }
                    if (!callback) {
                        a_res.status = 404;
                        return;
                    }
                    if (!SaveLifecycle::Lifecycle().AcceptPage(epoch)) {
                        a_res.status = 409;
                        return;
                    }
                    const SaveLifecycle::PageCall scope(epoch);
                    hooks.remoteCall(callback, std::move(payload), name, caller.name);
                    a_res.status = 204;
                    return;
                }
                const auto stale = name == "dovahhubModuleCall" ? hooks.rejectModuleCall : nullptr;
                a_res.status = Queue(name, std::move(payload), epoch, stale) ? 204 : 404;
            });

            a_server.Post("/api/refresh", [](const httplib::Request& a_req, httplib::Response& a_res) {
                if (!Pairing::SameSecret(a_req.get_header_value("X-DovahHub-Token"), Token())) {  // DHUB-188
                    a_res.status = 401;
                    return;
                }
                Refresh();
                a_res.status = 204;
            });

            a_server.Get(".*", ServeFile);

            a_server.set_exception_handler([](const httplib::Request&, httplib::Response& a_res, std::exception_ptr) {
                a_res.status = 500;
            });
        }

        std::vector<std::string> FindAddresses(const Settings& a_settings)
        {
            std::vector<std::string> list{ std::format("http://localhost:{}", a_settings.port) };
            if (!a_settings.network) {
                return list;
            }
            ULONG size = 16 * 1024;
            std::vector<std::uint8_t> buffer(size);
            const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME;
            auto result = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
            if (result == ERROR_BUFFER_OVERFLOW) {
                buffer.resize(size);
                result = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
            }
            if (result != NO_ERROR) {
                return list;
            }
            for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter; adapter = adapter->Next) {
                if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
                    continue;
                }
                for (auto* unicast = adapter->FirstUnicastAddress; unicast; unicast = unicast->Next) {
                    if (!unicast->Address.lpSockaddr || unicast->Address.lpSockaddr->sa_family != AF_INET) {
                        continue;
                    }
                    char text[INET_ADDRSTRLEN]{};
                    const auto* address = reinterpret_cast<const sockaddr_in*>(unicast->Address.lpSockaddr);
                    if (inet_ntop(AF_INET, &address->sin_addr, text, sizeof(text))) {
                        const std::string ip(text);
                        if (!ip.starts_with("169.254.")) {
                            list.push_back(std::format("http://{}:{}", ip, a_settings.port));
                        }
                    }
                }
            }
            return list;
        }

        // DHUB-156: the server's streams are told first (its flag, then every stream woken), so one accepted while it
        // stops ends too; then the server stops. a_wait: a new server is about to take the port, so wait for this one
        // (short: idle connections are kept 1 s); otherwise it stops on a thread of its own and the game never waits.
        void StopLocked(bool a_wait)
        {
            if (serverStopping) serverStopping->store(true);
            {
                const std::lock_guard lock{ clientsMutex };
                for (const auto& client : clients) {
                    Close(*client);
                }
            }
            if (server) {
                const auto finish = [old = server, done = serverDone]() {
                    old->stop();
                    for (int i = 0; i < 500 && !done->load(); ++i) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }
                    if (done->load()) {
                        delete old;
                    } else {
                        logger::warn("DovahHub: web access server thread did not stop; leaving it");
                    }
                };
                server = nullptr;
                serverStopping.reset();
                if (a_wait) {
                    finish();
                } else {
                    std::thread(finish).detach();
                }
            }
            if (running) {
                logger::info("DovahHub: web access stopped");
            }
            running = false;
        }
    }

    void Configure(Hooks a_hooks)
    {
        hooks = std::move(a_hooks);
    }

    void Apply(const Settings& a_settings)
    {
        const std::lock_guard lock{ serverMutex };
        bool security = false;
        {
            const std::lock_guard access{ accessMutex };
            // Without a saved key (a test, or before the first save) a random one for this run.
            static const std::string runKey = Pairing::RandomHex(32);
            const auto key = Pairing::ValidKey(a_settings.key) ? a_settings.key : runKey;
            // DHUB-124: a new code or key, or the home network turned off, changes who may read.
            security = devicesLoaded && (a_settings.code != accessCode || key != accessKey || (networkAllowed && !a_settings.network));
            if (security) securityGeneration.fetch_add(1);
            networkAllowed = a_settings.network;
            if (!devicesLoaded) {
                devices = Devices::Decode(a_settings.devices);
                devicesLoaded = true;
            } else if (!accessCode.empty() && a_settings.code != accessCode && !devices.empty()) {
                devices.clear();  // a new access code signs every device out, as it always has
                std::thread([] { DevicesChanged(); }).detach();
            }
            accessCode = a_settings.code;
            accessKey = key;
        }
        if (security) CloseRemote("the access code, key or home-network setting changed");
        const bool same = a_settings.enabled == current.enabled && a_settings.port == current.port && a_settings.network == current.network;
        if (same && (running || !a_settings.enabled)) {
            current = a_settings;
            return;
        }
        StopLocked(a_settings.enabled);
        current = a_settings;
        problem.clear();
        if (!a_settings.enabled) {
            return;
        }
        auto next = std::make_unique<httplib::Server>();
        next->new_task_queue = [] { return new httplib::ThreadPool(kPoolThreads); };
        // The port is ours alone: with the library's default (address reuse) another program
        // could bind it too and take the connections.
        next->set_socket_options([](SOCKET a_socket) {
            int on = 1;
            setsockopt(a_socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on), sizeof(on));
        });
        // DHUB-155: no body over 4 MiB is read; DHUB-156: idle connections close after 1 s, so a stop is quick.
        next->set_payload_max_length(kMaxBody);
        next->set_keep_alive_timeout(1);
        // API review I4: a stalled phone holds a stop (which waits on the game thread) for at most this, not the
        // library's 5 s. Each write has its own limit, so a big file to a slow phone still goes.
        next->set_read_timeout(3, 0);
        next->set_write_timeout(3, 0);
        auto stopping = std::make_shared<std::atomic<bool>>(false);
        Routes(*next, stopping);
        const char* host = a_settings.network ? "0.0.0.0" : "127.0.0.1";
#ifdef DOVAHHUB_WEB_TEST
        host = "127.0.0.1";  // the tests pair over loopback and never open the firewall
#endif
        if (a_settings.port < 1024 || !next->bind_to_port(host, a_settings.port)) {
            problem = UiText::Ui("Port {0} is in use or not allowed. Try another.", a_settings.port);
            logger::warn("DovahHub: web access couldn't start: {}", problem);
            return;
        }
        server = next.release();
        serverStopping = stopping;
        serverDone = std::make_shared<std::atomic<bool>>(false);
        std::thread([s = server, done = serverDone] {
            s->listen_after_bind();
            done->store(true);
        }).detach();
        // Stopping before it listens does nothing, so wait for it here.
        server->wait_until_ready();
        running = true;
        {
            const std::lock_guard addressLock{ addressesMutex };
            addresses = FindAddresses(a_settings);
        }
        logger::info("DovahHub: web access on {}:{}{}", host, a_settings.port, a_settings.network ? " (home network allowed)" : "");
    }

    bool Running()
    {
        const std::lock_guard lock{ serverMutex };
        return running;
    }

    std::string Problem()
    {
        {
            const std::lock_guard lock{ serverMutex };
            if (!problem.empty()) return problem;
        }
        if (Pairing::Failures::Clock::now().time_since_epoch().count() < pairingPausedUntil.load()) {
            // The page's own words for it, translated already; DovahHub.log says how many and for how long.
            return UiText::Ui("Too many tries. Wait a minute.");
        }
        return {};
    }

    std::vector<std::string> Addresses()
    {
        {
            const std::lock_guard lock{ serverMutex };
            if (!running) {
                return {};
            }
        }
        const std::lock_guard lock{ addressesMutex };
        return addresses;
    }

    std::string DevicesJson()
    {
        const std::lock_guard lock{ accessMutex };
        return Devices::View(devices).dump(-1, ' ', false, Json::error_handler_t::replace);
    }

    bool RevokeDevice(const std::string& a_id)
    {
        bool done = false;
        {
            const std::lock_guard lock{ accessMutex };
            done = Devices::Revoke(devices, a_id);
        }
        if (done) {
            SecurityChanged("a device was signed out");
            DevicesChanged();
        }
        return done;
    }

    bool SetDeviceActions(const std::string& a_id, bool a_on)
    {
        bool done = false;
        {
            const std::lock_guard lock{ accessMutex };
            done = Devices::SetActions(devices, a_id, a_on);
        }
        if (done) {
            // API review L8: that device's open pages learn it now (the buttons enable or grey at once), not at a reload.
            // Turning it off is enforced by the server either way.
            const auto frame = MakeFrame(a_on ? "window.__dovahhubWeb&&(window.__dovahhubWeb.canAct=true);window.dovahhubCanActChanged&&window.dovahhubCanActChanged(true);"
                                              : "window.__dovahhubWeb&&(window.__dovahhubWeb.canAct=false);window.dovahhubCanActChanged&&window.dovahhubCanActChanged(false);");
            Push([&](const Client& a_client) { return a_client.remote && a_client.device == a_id ? frame : Frame{}; });
            DevicesChanged();
        }
        return done;
    }

    // Serialize the initial snapshot and updates so a save reset replaces any waiting Now data.
    static void QueueNow(const Frame& a_full, const Frame& a_diff)
    {
        const std::lock_guard lock{ nowMutex };
        nowFull = a_full;
        const std::lock_guard clientsLock{ clientsMutex };
        for (const auto& client : clients) {
            const std::lock_guard clientLock{ client->mutex };
            if (client->closed) {
                continue;
            }
            // A browser still holding an unsent snapshot frame gets the whole snapshot in its place: one frame, never
            // a backlog, so a slow phone never holds anything up.
            const auto waiting = std::find_if(client->queue.begin(), client->queue.end(), [](const Item& a_item) { return a_item.now; });
            if (!a_diff) {
                if (waiting != client->queue.end()) {
                    client->bytes -= waiting->frame->size();
                    client->queue.erase(waiting);
                }
                // Keep the reset in order even if a new character snapshot arrives before the stream writes it.
                client->bytes += a_full->size();
                client->queue.push_back({ a_full, false });
            } else if (waiting != client->queue.end()) {
                client->bytes -= waiting->frame->size();
                client->bytes += a_full->size();
                waiting->frame = a_full;
            } else if (client->bytes + a_diff->size() <= kMaxBacklog) {
                client->bytes += a_diff->size();
                client->queue.push_back({ a_diff, true });
            }
            client->wake.notify_all();
        }
    }

    void PublishNow(const std::string& a_full, const std::string& a_diff)
    {
        const Frame full = MakeFrame(std::format("window.dovahhubNow && window.dovahhubNow({},true);", a_full));
        const Frame diff = MakeFrame(std::format("window.dovahhubNow && window.dovahhubNow({},false);", a_diff));
        QueueNow(full, diff);
    }

    void ClearNow()
    {
        static const Frame reset = MakeFrame(R"(window.dovahhubNow && window.dovahhubNow({"available":false},true);)");
        QueueNow(reset, {});
    }

    std::size_t Clients()
    {
        return clientCount.load();
    }

    std::string NewCode()
    {
        std::random_device random;
        return std::format("{:06}", random() % 1000000);
    }

    std::string NewKey()
    {
        return Pairing::RandomHex(32);
    }

    bool ValidKey(const std::string& a_key)
    {
        return Pairing::ValidKey(a_key);
    }

    void BrowsersOnly(bool a_on)
    {
        browsersOnly = a_on;
    }

    Host::View::IViewAPI* Wrap(Host::View::IViewAPI* a_real)
    {
        if (!a_real) {
            return nullptr;
        }
        tee.real = a_real;
        return &tee;
    }
}
