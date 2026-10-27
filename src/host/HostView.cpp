#include "pch.h"

#include "host/HostView.h"
#include "host/PrismaUI_API.h"

#include <mutex>
#include <unordered_map>

namespace Host::View
{
    namespace
    {
        // PrismaUI's DOM-ready callback carries only the view, so each view's
        // own callback is looked up here (DovahHub has one view).
        std::mutex g_readyMutex;
        std::unordered_map<ViewHandle, DOMReadyCallback> g_readyCallbacks;
        std::unordered_map<ViewHandle, bool> g_ready;

        void OnPrismaDomReady(PrismaView a_view)
        {
            DOMReadyCallback callback = nullptr;
            {
                std::lock_guard lock(g_readyMutex);
                g_ready[a_view] = true;
                if (const auto it = g_readyCallbacks.find(a_view); it != g_readyCallbacks.end()) {
                    callback = it->second;
                }
            }
            if (callback) {
                callback(a_view);
            }
        }

        ConsoleCallback g_consoleCallback = nullptr;

        void OnPrismaConsole(PrismaView, PRISMA_UI_API::ConsoleMessageLevel a_level, const char* a_message)
        {
            if (auto callback = g_consoleCallback) {
                callback(static_cast<int>(a_level), a_message ? a_message : "");
            }
        }

        class PrismaViewAPI final : public IViewAPI
        {
        public:
            PrismaViewAPI(PRISMA_UI_API::IVPrismaUI1* a_prisma, PRISMA_UI_API::IVPrismaUI2* a_prisma2) :
                _prisma(a_prisma), _prisma2(a_prisma2)
            {}

            ViewHandle CreateView(const ViewCreateInfo* a_info) override
            {
                if (!a_info || !a_info->page) {
                    return INVALID_VIEW_HANDLE;
                }
                const ViewHandle view = _prisma->CreateView(a_info->page, &OnPrismaDomReady);
                if (view == INVALID_VIEW_HANDLE) {
                    return view;
                }
                {
                    std::lock_guard lock(g_readyMutex);
                    g_readyCallbacks[view] = a_info->onDOMReady;
                }
                if (!a_info->initiallyVisible) {
                    _prisma->Hide(view);
                }
                return view;
            }

            void DestroyView(ViewHandle a_view) override
            {
                _prisma->Destroy(a_view);
                std::lock_guard lock(g_readyMutex);
                g_readyCallbacks.erase(a_view);
                g_ready.erase(a_view);
            }

            bool IsValid(ViewHandle a_view) const override
            {
                return a_view != INVALID_VIEW_HANDLE && _prisma->IsValid(a_view);
            }

            bool IsReady(ViewHandle a_view) const override
            {
                std::lock_guard lock(g_readyMutex);
                const auto it = g_ready.find(a_view);
                return it != g_ready.end() && it->second;
            }

            bool RegisterListener(ViewHandle a_view, const char* a_name, ListenerCallback a_callback) override
            {
                if (!IsValid(a_view) || !a_name || !a_callback) {
                    return false;
                }
                _prisma->RegisterJSListener(a_view, a_name, a_callback);
                return true;
            }

            bool ExecuteJavaScript(ViewHandle a_view, const char* a_script) override
            {
                if (!IsValid(a_view) || !a_script) {
                    return false;
                }
                _prisma->Invoke(a_view, a_script);
                return true;
            }

            bool Show(ViewHandle a_view) override
            {
                if (!IsValid(a_view)) {
                    return false;
                }
                _prisma->Show(a_view);
                return true;
            }

            bool Hide(ViewHandle a_view) override
            {
                if (!IsValid(a_view)) {
                    return false;
                }
                _prisma->Hide(a_view);
                return true;
            }

            FocusResult TryFocus(ViewHandle a_view, FocusMode a_mode) override
            {
                if (!IsValid(a_view)) {
                    return FocusResult::InvalidView;
                }
                if (_prisma->HasFocus(a_view)) {
                    return FocusResult::AlreadyFocused;
                }
                return _prisma->Focus(a_view, a_mode == FocusMode::PauseGame, false) ? FocusResult::Granted : FocusResult::Busy;
            }

            void Unfocus(ViewHandle a_view) override
            {
                if (IsValid(a_view)) {
                    _prisma->Unfocus(a_view);
                }
            }

            bool HasFocus(ViewHandle a_view) const override
            {
                return IsValid(a_view) && _prisma->HasFocus(a_view);
            }

            bool HasAnyFocus() const override
            {
                return _prisma->HasAnyActiveFocus();
            }

            bool SetConsoleListener(ViewHandle a_view, ConsoleCallback a_callback) override
            {
                if (!_prisma2 || !IsValid(a_view)) {
                    return false;
                }
                g_consoleCallback = a_callback;
                _prisma2->RegisterConsoleCallback(a_view, a_callback ? &OnPrismaConsole : nullptr);
                return true;
            }

        private:
            PRISMA_UI_API::IVPrismaUI1* _prisma;
            PRISMA_UI_API::IVPrismaUI2* _prisma2;  // null before PrismaUI 1.5
        };
    }

    IViewAPI* Query()
    {
        if (auto* magelight = QueryMagelight()) {
            return magelight;
        }
        static PrismaViewAPI* api = nullptr;
        if (!api) {
            auto* prisma2 = static_cast<PRISMA_UI_API::IVPrismaUI2*>(
                PRISMA_UI_API::RequestPluginAPI(PRISMA_UI_API::InterfaceVersion::V2));
            auto* prisma = prisma2 ? static_cast<PRISMA_UI_API::IVPrismaUI1*>(prisma2) :
                                     static_cast<PRISMA_UI_API::IVPrismaUI1*>(
                                         PRISMA_UI_API::RequestPluginAPI(PRISMA_UI_API::InterfaceVersion::V1));
            if (prisma) {
                api = new PrismaViewAPI(prisma, prisma2);
            }
        }
        return api;
    }
}
