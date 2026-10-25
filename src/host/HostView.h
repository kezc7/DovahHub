// The one place that talks to the UI host (PrismaUI 1.5+). Keeps the view API the rest of
// the plugin was written against: a view handle, string listeners, script calls, show/hide
// and focus.

#pragma once

#include <cstdint>

namespace Host::View
{
    using ViewHandle = std::uint64_t;
    inline constexpr ViewHandle INVALID_VIEW_HANDLE = 0;

    using ListenerCallback = void(__cdecl*)(const char* a_payload);
    using DOMReadyCallback = void(__cdecl*)(ViewHandle a_view);
    // The page's console: level 0 log, 1 warning, 2 error, 3 debug, 4 info.
    using ConsoleCallback = void(__cdecl*)(int a_level, const char* a_message);

    enum class FocusMode : std::uint32_t
    {
        Unpaused = 0,
        PauseGame = 1,
    };

    enum class FocusResult : std::uint32_t
    {
        Granted = 0,
        AlreadyFocused = 1,
        Busy = 2,
        NotReady = 3,
        InvalidView = 4,
        ShuttingDown = 5,
    };

    struct ViewCreateInfo
    {
        // A page under Data/PrismaUI/views/, e.g. "DovahHub/index.html".
        const char* page = nullptr;
        bool initiallyVisible = false;
        DOMReadyCallback onDOMReady = nullptr;
    };

    class IViewAPI
    {
    public:
        virtual ~IViewAPI() = default;

        virtual ViewHandle CreateView(const ViewCreateInfo* a_info) = 0;
        virtual void DestroyView(ViewHandle a_view) = 0;
        virtual bool IsValid(ViewHandle a_view) const = 0;
        virtual bool IsReady(ViewHandle a_view) const = 0;
        virtual bool RegisterListener(ViewHandle a_view, const char* a_name, ListenerCallback a_callback) = 0;
        virtual bool ExecuteJavaScript(ViewHandle a_view, const char* a_script) = 0;
        virtual bool Show(ViewHandle a_view) = 0;
        virtual bool Hide(ViewHandle a_view) = 0;
        virtual FocusResult TryFocus(ViewHandle a_view, FocusMode a_mode) = 0;
        virtual void Unfocus(ViewHandle a_view) = 0;
        virtual bool HasFocus(ViewHandle a_view) const = 0;
        virtual bool HasAnyFocus() const = 0;
        // False when the host can't pass the console on (PrismaUI before 1.5).
        virtual bool SetConsoleListener(ViewHandle a_view, ConsoleCallback a_callback) = 0;
    };

    // PrismaUI's interface, or nullptr when PrismaUI isn't installed.
    // Call once SKSE has loaded every plugin (kPostLoad or later).
    IViewAPI* Query();

    // The game menu PrismaUI opens while one of its views has focus.
    inline constexpr const char* FOCUS_MENU_NAME = "PrismaUI_FocusMenu";
}

namespace Host::Input
{
    // Controller controls by name (the values DovahHub.ini has always used).
    enum class Control : std::uint32_t
    {
        None = 0,
        DpadUp = 1,
        DpadDown = 2,
        DpadLeft = 3,
        DpadRight = 4,
        Start = 5,
        Back = 6,
        LeftThumb = 7,
        RightThumb = 8,
        LeftShoulder = 9,
        RightShoulder = 10,
        South = 11,
        East = 12,
        West = 13,
        North = 14,
        LeftTrigger = 15,
        RightTrigger = 16,
        LeftStick = 17,
        RightStick = 18
    };
}
