#pragma once
// DMN-30: did the mod's menu actually open? After a launch DovahMenu compares the game's open menus with
// those open just before it, and asks Magelight who holds its UI mode. A new menu, or another mod's
// Magelight page, means it opened; nothing within the time limit means it didn't. The self-test's launch
// steps use the same check.

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace DovahMenu::Core::OpenCheck
{
    // Menus that come and go on their own, or are DovahMenu's (Magelight's focus menu lingers a few frames
    // after DovahMenu closes, DMN-28): never taken as the mod's menu.
    inline bool Ignored(std::string_view a_menu)
    {
        return a_menu == "HUD Menu" || a_menu == "Cursor Menu" || a_menu == "Fader Menu" || a_menu == "MagelightFocus" ||
               a_menu == "LoadWaitSpinner" || a_menu.empty();
    }

    // What the game shows now.
    struct Seen
    {
        std::vector<std::string> menus;  // every open menu
        bool otherUIMode = false;        // another mod's Magelight page holds UI mode
    };

    inline constexpr std::string_view kMagelightPage = "another mod's Magelight page";

    // The menu that opened since a_before, "" for none.
    inline std::string NewMenu(const std::vector<std::string>& a_before, const Seen& a_now)
    {
        if (a_now.otherUIMode) {
            return std::string(kMagelightPage);
        }
        for (const auto& menu : a_now.menus) {
            if (!Ignored(menu) && std::find(a_before.begin(), a_before.end(), menu) == a_before.end()) {
                return menu;
            }
        }
        return {};
    }

    class Watch
    {
    public:
        enum class Step
        {
            Waiting,
            Opened,   // Opened() names it
            Missing,  // nothing within the limit
        };

        explicit Watch(int a_limitMs = 3000) : m_limitMs(a_limitMs) {}

        // a_before: the menus open just before the launch (a callback can open its menu inside the launch).
        void Begin(std::vector<std::string> a_before)
        {
            m_before = std::move(a_before);
            m_opened.clear();
            m_ms = 0;
        }

        // a_elapsedMs: since the launch was accepted.
        Step Tick(const Seen& a_now, int a_elapsedMs)
        {
            m_ms = a_elapsedMs;
            if (auto menu = NewMenu(m_before, a_now); !menu.empty()) {
                m_opened = std::move(menu);
                return Step::Opened;
            }
            return a_elapsedMs >= m_limitMs ? Step::Missing : Step::Waiting;
        }

        const std::string& Opened() const { return m_opened; }
        int Ms() const { return m_ms; }
        int LimitMs() const { return m_limitMs; }

    private:
        int m_limitMs;
        std::vector<std::string> m_before;
        std::string m_opened;
        int m_ms = 0;
    };

    // The notice: the catalogue's text with {name} replaced ("{name} didn't open.").
    inline std::string Notice(std::string_view a_template, std::string_view a_name)
    {
        std::string text(a_template);
        if (const auto at = text.find("{name}"); at != std::string::npos) {
            text.replace(at, 6, a_name);
        }
        return text;
    }
}
