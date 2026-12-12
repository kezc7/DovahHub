#include "pch.h"

#include "host/HostView.h"
#include "host/magelight/MagelightUI_API.h"
#include "api/DovahGameThread.h"

#include <atomic>
#include <cstring>
#include <exception>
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
        ConsoleCallback g_console = nullptr;
        FocusLostCallback g_focusLost = nullptr;
        std::atomic<bool> g_ready{ false };
        std::atomic<bool> g_focused{ false };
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

        void RunOnGameThread(void* a_user)
        {
            std::unique_ptr<Call> call(static_cast<Call*>(a_user));
            try {
                call->callback(call->argument.c_str());
            } catch (const std::exception& e) {
                logger::error("DovahHub: uncaught exception in Magelight page call: {}", e.what());
            } catch (...) {
                logger::error("DovahHub: unknown uncaught exception in Magelight page call");
            }
        }

        void Trampoline(ML::ViewId, const char* a_argument, void* a_user)
        {
            auto* listener = static_cast<Listener*>(a_user);
            auto* call = new Call{ listener->callback, a_argument ? a_argument : "" };
            if (DovahGameThread::Pumping()) {
                DovahGameThread::detail::Send({ &RunOnGameThread, call, "a Magelight page call" });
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
            switch (a_event->type) {
            case ML::Event::ViewDomReady:
            case ML::Event::ViewReloaded: {
                g_ready = true;
                DOMReadyCallback ready = nullptr;
                {
                    const std::lock_guard lock{ g_mutex };
                    ready = g_domReady;
                }
                if (ready) {
                    try {
                        ready(a_event->view);
                    } catch (const std::exception& e) {
                        logger::error("DovahHub: uncaught exception in Magelight DOM-ready callback: {}", e.what());
                    } catch (...) {
                        logger::error("DovahHub: unknown uncaught exception in Magelight DOM-ready callback");
                    }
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
                    try {
                        lost(a_event->view);
                    } catch (const std::exception& e) {
                        logger::error("DovahHub: uncaught exception in Magelight focus-lost callback: {}", e.what());
                    } catch (...) {
                        logger::error("DovahHub: unknown uncaught exception in Magelight focus-lost callback");
                    }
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
                    try {
                        console(a_event->x, a_event->detail ? a_event->detail : "");
                    } catch (const std::exception&) {
                    } catch (...) {
                    }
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
        std::string PagePath(const char* a_page)
        {
            wchar_t exe[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            const auto path = std::filesystem::path(exe).parent_path() / L"Data" / L"PrismaUI" / L"views" / std::filesystem::path(a_page);
            const auto u8 = path.u8string();
            return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
        }

        class MagelightViewAPI final : public IViewAPI
        {
        public:
            ViewHandle CreateView(const ViewCreateInfo* a_info) override
            {
                if (!a_info || !a_info->page) {
                    return INVALID_VIEW_HANDLE;
                }
                {
                    const std::lock_guard lock{ g_mutex };
                    if (g_view) {
                        return INVALID_VIEW_HANDLE;
                    }
                    g_domReady = a_info->onDOMReady;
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
                ML::ViewId view = 0;
                const auto result = g_api->CreateViewEx(g_mod, &desc, &view);
                if (result != ML::Result::Ok || !view) {
                    {
                        const std::lock_guard lock{ g_mutex };
                        g_domReady = nullptr;
                    }
                    logger::error("DovahHub: Magelight view refused ({}): {}", static_cast<int>(result), g_api->GetLastErrorMessage(g_mod));
                    return INVALID_VIEW_HANDLE;
                }
                bool readyAlready = false;
                DOMReadyCallback readyCb = nullptr;
                {
                    const std::lock_guard lock{ g_mutex };
                    g_view = view;
                    readyAlready = g_ready.load();
                    readyCb = g_domReady;
                }
                if (readyAlready && readyCb) {
                    try {
                        readyCb(view);
                    } catch (const std::exception& e) {
                        logger::error("DovahHub: uncaught exception in Magelight DOM-ready callback: {}", e.what());
                    } catch (...) {
                        logger::error("DovahHub: unknown uncaught exception in Magelight DOM-ready callback");
                    }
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

            void DestroyView(ViewHandle a_view) override
            {
                ML::ViewId toDestroy = 0;
                {
                    const std::lock_guard lock{ g_mutex };
                    if (a_view && a_view == g_view) {
                        toDestroy = g_view;
                        g_view = 0;
                        g_domReady = nullptr;
                        g_console = nullptr;
                        g_ready = false;
                        g_focused = false;
                    }
                }
                if (toDestroy) {
                    g_api->DestroyView(toDestroy);
                }
            }

            bool IsValid(ViewHandle a_view) const override
            {
                return a_view != INVALID_VIEW_HANDLE && !g_dead.load() && g_api->IsViewValid(a_view);
            }

            bool IsReady(ViewHandle a_view) const override
            {
                return IsValid(a_view) && g_ready.load();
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
                // Magelight 1.7 dropped scripts of about 64 KB without a word; say so when one is that big.
                if (const auto length = std::strlen(a_script); length >= kBigScript) {
                    logger::warn("DovahHub: a {} KB script went to the page; Magelight may drop one this big ({:.60})", length / 1024, a_script);
                }
                g_api->InvokeJS(a_view, a_script);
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
                g_api->ReleaseUIMode(g_mod);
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
