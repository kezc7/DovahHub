#include "pch.h"

#include "host/HostView.h"
#include "host/magelight/MagelightUI_API.h"
#include "api/DovahGameThread.h"
#include "ScriptChunks.h"

#include <atomic>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

// DovahHub on Magelight UI. The page and every listener are the same as on PrismaUI; this maps
// the view interface onto Magelight's v4 API. Magelight calls page listeners on its render
// thread, so each one is forwarded to the game thread before our code runs: by DovahHub's pump
// (a queue, safe inside a frame), or, without it, by the host's own PostGameTask (SKSE's AddTask
// from inside a frame can hang Skyrim VR).
namespace Host::View
{
    namespace
    {
        namespace ML = MAGELIGHT_API;
        constexpr std::size_t kBigScript = 60 * 1024;

        constexpr std::uint32_t kMinHost = ML::PackVersion(1, 5, 0);

        const ML::MagelightApi4* g_api = nullptr;
        ML::ModId g_mod = 0;
        std::string g_hostName;

        std::mutex g_mutex;
        ML::ViewId g_view = 0;
        DOMReadyCallback g_domReady = nullptr;
        std::atomic<ML::ViewId> g_hudView{ 0 };
        std::atomic<bool> g_hudReady{ false };
        DOMReadyCallback g_hudDomReady = nullptr;  // created and delivered on the game thread
        ConsoleCallback g_console = nullptr;
        FocusLostCallback g_focusLost = nullptr;
        std::atomic<bool> g_ready{ false };
        std::atomic<bool> g_focused{ false };
        // DHUB-170: UI mode releases whose UIModeExited hasn't come yet. One that comes after DovahHub asked for UI mode
        // again belongs to the earlier close, not to the open that followed it.
        std::atomic<int> g_releasesPending{ 0 };
        std::atomic<bool> g_dead{ false };

        struct Listener
        {
            ListenerCallback callback;
        };
        struct Call
        {
            ListenerCallback callback;
            std::string argument;
        };

        // DHUB-140: a page call that throws is logged and dropped; nothing escapes into the pump or the host.
        void RunOnGameThread(void* a_user)
        {
            std::unique_ptr<Call> call(static_cast<Call*>(a_user));
            try {
                call->callback(call->argument.c_str());
            } catch (const std::exception& e) {
                logger::error("DovahHub: a page call failed and was dropped: {}", e.what());
            } catch (...) {
                logger::error("DovahHub: a page call failed and was dropped");
            }
        }

        void Trampoline(ML::ViewId, const char* a_argument, void* a_user)
        {
            auto* listener = static_cast<Listener*>(a_user);
            auto* call = new Call{ listener->callback, a_argument ? a_argument : "" };
            if (DovahGameThread::Pumping()) {
                if (!DovahGameThread::detail::Send({ &RunOnGameThread, call, "a Magelight page call" })) delete call;
                return;
            }
            if (g_api->PostGameTask(&RunOnGameThread, call) != ML::Result::Ok) {
                delete call;
            }
        }

        void OnEvent(const ML::EventData* a_event, void*)
        {
            if (!a_event) {
                return;
            }
            if (a_event->view && a_event->view == g_hudView.load() && a_event->type != ML::Event::RenderDead) {
                switch (a_event->type) {
                case ML::Event::ViewDomReady:
                    g_hudReady = true;
                    if (g_hudDomReady) g_hudDomReady(a_event->view);
                    break;
                case ML::Event::ViewLoadFailed:
                    g_hudReady = false;
                    logger::error("DovahHub: Magelight could not load the Companion HUD: {}", a_event->detail ? a_event->detail : "");
                    break;
                case ML::Event::ViewDestroyed:
                    g_hudReady = false;
                    g_hudView = 0;
                    break;
                default:
                    break;
                }
                return;
            }
            switch (a_event->type) {
            // DHUB-139: once per page load. Magelight sends ViewReloaded right after ViewDomReady for the same load (a
            // reload, or a page it released for video memory and loaded again), so it only logs; answering both ran the
            // DOM-ready setup twice.
            case ML::Event::ViewReloaded:
                logger::info("DovahHub: Magelight loaded view {} again", a_event->view);
                break;
            case ML::Event::ViewDomReady: {
                g_ready = true;
                DOMReadyCallback ready = nullptr;
                {
                    const std::lock_guard lock{ g_mutex };
                    ready = g_domReady;
                }
                if (ready) {
                    ready(a_event->view);
                }
                break;
            }
            case ML::Event::ViewLoadFailed:
                logger::error("DovahHub: Magelight could not load the page: {}", a_event->detail ? a_event->detail : "");
                break;
            case ML::Event::UIModeEntered:
                g_focused = true;
                break;
            case ML::Event::UIModeRefused:
            case ML::Event::UIModeExited: {
                if (a_event->type == ML::Event::UIModeExited) {
                    int pending = g_releasesPending.load();
                    while (pending > 0 && !g_releasesPending.compare_exchange_weak(pending, pending - 1)) {
                    }
                    if (pending > 0 && g_focused.load()) {
                        logger::info("DovahHub: Magelight's exit from an earlier close arrived after DovahHub opened again; kept open");
                        break;
                    }
                }
                const bool was = g_focused.exchange(false);
                if (a_event->type == ML::Event::UIModeRefused) {
                    logger::warn("DovahHub: Magelight refused UI mode: {}", a_event->detail ? a_event->detail : "");
                }
                FocusLostCallback lost = nullptr;
                {
                    const std::lock_guard lock{ g_mutex };
                    lost = g_focusLost;
                }
                if (was && lost) {
                    lost(a_event->view);
                }
                break;
            }
            case ML::Event::FocusDenied:
                logger::info("DovahHub: another mod asked for UI mode while DovahHub was open ({})", a_event->detail ? a_event->detail : "");
                break;
            case ML::Event::ConsoleMessage: {
                ConsoleCallback console = nullptr;
                {
                    const std::lock_guard lock{ g_mutex };
                    console = g_console;
                }
                if (console) {
                    console(a_event->x, a_event->detail ? a_event->detail : "");
                }
                break;
            }
            case ML::Event::RenderDead:
                g_dead = true;
                logger::error("DovahHub: Magelight's overlay has stopped for this session");
                break;
            default:
                break;
            }
        }

        void OnLog(int a_level, const char* a_message, void*)
        {
            const char* text = a_message ? a_message : "";
            if (a_level >= 2) {
                logger::error("DovahHub: Magelight: {}", text);
            } else if (a_level == 1) {
                logger::warn("DovahHub: Magelight: {}", text);
            } else {
                logger::info("DovahHub: Magelight: {}", text);
            }
        }

        // The page path: PrismaUI gets "DovahHub/index.html" under PrismaUI/views; Magelight wants
        // the absolute path, which it resolves from the game's folder.
        // DHUB-170: UTF-8, as Magelight reads every path (from 1.6.1), and the game's folder whatever its length.
        std::string PagePath(const char* a_page)
        {
            std::wstring exe(MAX_PATH, L'\0');
            for (;;) {
                const auto length = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
                if (length == 0) { exe.clear(); break; }
                if (length < exe.size()) { exe.resize(length); break; }
                if (exe.size() >= 32768) { exe.resize(length); break; }
                exe.resize(exe.size() * 2);
            }
            const auto path = std::filesystem::path(exe).parent_path() / L"Data" / L"PrismaUI" / L"views" / std::filesystem::path(a_page);
            const auto utf8 = path.u8string();
            return std::string(utf8.begin(), utf8.end());
        }

        class MagelightViewAPI final : public IViewAPI
        {
        public:
            ViewHandle CreateView(const ViewCreateInfo* a_info) override
            {
                if (!a_info || !a_info->page || g_view) {
                    return INVALID_VIEW_HANDLE;
                }
                const auto page = PagePath(a_info->page);
                ML::ViewDesc desc{};
                desc.size = sizeof(desc);
                desc.name = "main";
                desc.htmlPath = page.c_str();
                desc.anchor = ML::Anchor::TopLeft;
                desc.fullscreen = true;
                desc.clickThrough = false;
                desc.startVisible = a_info->initiallyVisible;
                desc.layer = ML::Layer::Panel;
                desc.uiScale = 0.0f;
                desc.onDomReady = nullptr;  // the ViewDomReady event instead: it arrives on the game thread
                // DHUB-149: the callback is stored before the view exists, so a ready event can never find it missing.
                {
                    const std::lock_guard lock{ g_mutex };
                    g_domReady = a_info->onDOMReady;
                }
                g_ready = false;
                ML::ViewId view = 0;
                const auto result = g_api->CreateViewEx(g_mod, &desc, &view);
                if (result != ML::Result::Ok || !view) {
                    logger::error("DovahHub: Magelight view refused ({}): {}", static_cast<int>(result), g_api->GetLastErrorMessage(g_mod));
                    const std::lock_guard lock{ g_mutex };
                    g_domReady = nullptr;
                    return INVALID_VIEW_HANDLE;
                }
                {
                    const std::lock_guard lock{ g_mutex };
                    g_view = view;
                }
                // The page handles Escape itself (dropdowns, dialogs, then close), as on PrismaUI.
                g_api->SetEscapeCapture(view, true);
                // Updates go to the hidden page and it must open at once, so it never sleeps.
                g_api->SetViewHibernate(view, 0);
                // Painted while hidden, so the first open doesn't spend a frame painting it.
                if (g_api->QueryCapability("prepaint") == 1) {
                    g_api->SetViewPrepaint(view, true);
                }
                if (g_api->QueryCapability("sound") == 1) {
                    g_api->SetViewSounds(view, "open", "close");
                }
                logger::info("DovahHub: Magelight view {} created for {}", view, page);
                return view;
            }

            bool SupportsHudView() const override { return !g_dead.load(); }

            ViewHandle CreateHudView(const ViewCreateInfo* a_info) override
            {
                if (!a_info || !a_info->page || g_hudView.load() || !SupportsHudView()) {
                    return INVALID_VIEW_HANDLE;
                }
                const auto page = PagePath(a_info->page);
                ML::ViewDesc desc{};
                desc.size = sizeof(desc);
                desc.name = "companion-hud";
                desc.htmlPath = page.c_str();
                desc.anchor = ML::Anchor::TopLeft;
                desc.fullscreen = true;
                desc.clickThrough = true;
                desc.startVisible = a_info->initiallyVisible;
                desc.layer = ML::Layer::Hud;
                g_hudDomReady = a_info->onDOMReady;
                g_hudReady = false;
                ML::ViewId view = 0;
                const auto result = g_api->CreateViewEx(g_mod, &desc, &view);
                if (result != ML::Result::Ok || !view) {
                    logger::error("DovahHub: Magelight refused the Companion HUD ({}): {}", static_cast<int>(result), g_api->GetLastErrorMessage(g_mod));
                    return INVALID_VIEW_HANDLE;
                }
                g_hudView = view;
                g_api->SetViewHibernate(view, 0);
                return view;
            }

            void DestroyView(ViewHandle a_view) override
            {
                if (a_view && a_view == g_hudView.load()) {
                    g_api->DestroyView(a_view);
                } else if (a_view && a_view == g_view) {
                    g_api->DestroyView(a_view);
                    const std::lock_guard lock{ g_mutex };
                    g_view = 0;
                    g_ready = false;
                }
            }

            bool IsValid(ViewHandle a_view) const override
            {
                return a_view != INVALID_VIEW_HANDLE && !g_dead.load() && g_api->IsViewValid(a_view);
            }

            bool IsReady(ViewHandle a_view) const override
            {
                return IsValid(a_view) && (a_view == g_hudView.load() ? g_hudReady.load() : g_ready.load());
            }

            bool RegisterListener(ViewHandle a_view, const char* a_name, ListenerCallback a_callback) override
            {
                if (!IsValid(a_view) || !a_name || !a_callback) {
                    return false;
                }
                auto* listener = new Listener{ a_callback };  // one per name, kept for the session
                const auto result = g_api->RegisterJSListenerEx(a_view, a_name, &Trampoline, listener);
                if (result != ML::Result::Ok) {
                    logger::warn("DovahHub: Magelight refused listener {} ({})", a_name, static_cast<int>(result));
                    delete listener;
                    return false;
                }
                return true;
            }

            bool ExecuteJavaScript(ViewHandle a_view, const char* a_script) override
            {
                if (!IsValid(a_view) || !a_script) {
                    return false;
                }
                // Magelight 1.7 dropped a script of about 64 KB without a word, and no version documents a size it
                // delivers. A big script (a late-game People list, a module's page) goes as small parts the page puts
                // back together and runs once all of them are in (DovahHub::ScriptChunks, window.dovahhubChunk).
                const std::string_view script(a_script);
                if (script.size() <= DovahHub::ScriptChunks::kWhole) {
                    g_api->InvokeJS(a_view, a_script);
                    return true;
                }
                static std::atomic<std::uint64_t> sets{ 0 };
                const auto parts = DovahHub::ScriptChunks::Split(script, ++sets);
                if (script.size() >= kBigScript) {
                    logger::info("DovahHub: a {} KB script went to the page in {} parts ({:.60})", script.size() / 1024, parts.size(), a_script);
                }
                for (const auto& part : parts) {
                    g_api->InvokeJS(a_view, part.c_str());
                }
                return true;
            }

            bool Show(ViewHandle a_view) override
            {
                if (!IsValid(a_view)) {
                    return false;
                }
                g_api->ShowView(a_view, true);
                return true;
            }

            bool Hide(ViewHandle a_view) override
            {
                if (!IsValid(a_view)) {
                    return false;
                }
                g_api->ShowView(a_view, false);
                return true;
            }

            // UI mode is queued, not granted on the spot: Ok counts as granted here and
            // UIModeRefused undoes it through the focus-lost callback.
            FocusResult TryFocus(ViewHandle a_view, FocusMode a_mode) override
            {
                if (!IsValid(a_view)) {
                    return FocusResult::InvalidView;
                }
                if (g_focused.load() && g_api->GetUIModeOwner() == g_mod) {
                    return FocusResult::AlreadyFocused;
                }
                const auto flags = a_mode == FocusMode::PauseGame ? ML::kUIModeFlagPause : ML::kUIModeFlagNone;
                switch (g_api->RequestUIMode(a_view, flags)) {
                case ML::Result::Ok:
                    g_focused = true;
                    return FocusResult::Granted;
                case ML::Result::Busy:
                    logger::info("DovahHub: Magelight UI mode is held by another mod");
                    return FocusResult::Busy;
                case ML::Result::NotReady:
                    return FocusResult::NotReady;
                case ML::Result::RenderDead:
                    return FocusResult::ShuttingDown;
                default:
                    logger::warn("DovahHub: Magelight UI mode request failed: {}", g_api->GetLastErrorMessage(g_mod));
                    return FocusResult::InvalidView;
                }
            }

            void Unfocus(ViewHandle a_view) override
            {
                if (!IsValid(a_view)) {
                    return;
                }
                g_focused = false;
                // An entry that hasn't run yet is withdrawn; otherwise the mode is given back.
                if (g_api->hostVersionNumber >= ML::PackVersion(1, 1, 0) && g_api->CancelUIModeRequest(g_mod) == ML::Result::Ok) {
                    return;
                }
                if (g_api->ReleaseUIMode(g_mod) == ML::Result::Ok) ++g_releasesPending;  // DHUB-170: its UIModeExited is on the way
            }

            bool HasFocus(ViewHandle a_view) const override
            {
                return IsValid(a_view) && g_api->GetUIModeOwner() == g_mod;
            }

            bool HasAnyFocus() const override
            {
                return g_api->IsUIModeActive();
            }

            bool SetConsoleListener(ViewHandle a_view, ConsoleCallback a_callback) override
            {
                if (!IsValid(a_view)) {
                    return false;
                }
                const std::lock_guard lock{ g_mutex };
                g_console = a_callback;
                return true;
            }

            void SetFocusLostListener(FocusLostCallback a_callback) override
            {
                const std::lock_guard lock{ g_mutex };
                g_focusLost = a_callback;
            }

            const char* FocusMenuName() const override { return "MagelightFocus"; }
            bool FeedsGamepad() const override { return true; }

            void PushGamepad(ViewHandle a_view, const char* a_json) override
            {
                if (IsValid(a_view) && a_json) {
                    g_api->InvokeJS(a_view, a_json);
                }
            }

            // The compositor drops the rect on the CPU and GPU paths alike; the CPU path doesn't
            // honour the page's CSS mask.
            bool SetCutout(ViewHandle a_view, int a_x, int a_y, int a_w, int a_h) override
            {
                if (!IsValid(a_view) || g_api->QueryCapability("cutout") != 1) {
                    return false;
                }
                return g_api->SetViewCutout(a_view, a_x, a_y, a_w, a_h) == ML::Result::Ok;
            }

            const char* Name() const override { return g_hostName.c_str(); }
        };
    }

    IViewAPI* QueryMagelight()
    {
        static MagelightViewAPI* api = nullptr;
        static bool tried = false;
        if (tried) {
            return api;
        }
        tried = true;
        const auto* v4 = ML::RequestApi4();
        if (!v4) {
            return nullptr;
        }
        if (v4->hostVersionNumber < kMinHost) {
            logger::warn("DovahHub: Magelight {} found but 1.5.0 or newer is needed; not using it", v4->hostVersion ? v4->hostVersion : "?");
            return nullptr;
        }
        ML::ModDesc desc{};
        desc.size = sizeof(desc);
        desc.modId = "DovahHub";
        desc.displayName = "DovahHub";
        desc.modVersion = 0;
        desc.minHostVersion = kMinHost;
        desc.callbackThread = ML::CallbackThread::GameThread;
        desc.onEvent = &OnEvent;
        desc.onLog = &OnLog;
        desc.user = nullptr;
        desc.sessionName = nullptr;
        ML::ModId mod = 0;
        const auto result = v4->RegisterMod(&desc, &mod);
        if (result != ML::Result::Ok || !mod) {
            logger::error("DovahHub: Magelight RegisterMod failed ({}); falling back", static_cast<int>(result));
            return nullptr;
        }
        g_api = v4;
        g_mod = mod;
        g_hostName = std::string("Magelight ") + (v4->hostVersion ? v4->hostVersion : "");
        api = new MagelightViewAPI();
        logger::info("DovahHub: UI host is {} (GPU {})", g_hostName, v4->IsGpuAccelerated() ? "on" : "off");
        return api;
    }
}
