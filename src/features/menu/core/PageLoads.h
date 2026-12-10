#pragma once
// DMN-42: the page loaded again. When the game runs short of video memory, Magelight releases every hidden view
// and loads its page again when it is next shown, or once memory has been back a while. The new page has lost
// everything the plugin sent it, so the plugin sends it again; these two tell a reload from the first load and keep
// the one-line message a reloaded page must show again. Game thread only; testable without the game.

#include <cstdint>
#include <string>
#include <utility>

namespace DovahMenu::Core
{
    // Counts the page's loads (one per DOM ready).
    class PageLoads
    {
    public:
        // One load. Returns true when the page had loaded before: this one is a reload.
        bool Loaded() { return ++m_loads > 1; }
        std::uint32_t Loads() const { return m_loads; }
        std::uint32_t Reloads() const { return m_loads > 1 ? m_loads - 1 : 0; }

    private:
        std::uint32_t m_loads = 0;
    };

    // The message line under the list: a catalogue key ("error.launch") and the {name} in it. Set before the menu
    // opens; every push while it is open sends it, so a page loaded again in that time shows it too; it goes when
    // the menu closes or a game loads.
    class PageMessage
    {
    public:
        struct Text
        {
            std::string key;
            std::string name;
        };

        // Shown from the next push on.
        void Set(std::string a_key, std::string a_name = {})
        {
            m_next = Text{ std::move(a_key), std::move(a_name) };
            m_hasNext = true;
        }

        // For a push: the message the page shows now.
        const Text& Take()
        {
            if (m_hasNext) {
                m_shown = std::move(m_next);
                m_next = {};
                m_hasNext = false;
            }
            return m_shown;
        }

        // The menu closed: what it showed is gone. A message Set since, for the next opening, stays.
        void Closed() { m_shown = {}; }

        // DMN-53: the opening a message was set for didn't happen (Magelight busy or refusing): it isn't kept for a
        // later, unrelated opening. What is shown now stays.
        void Withdraw()
        {
            m_next = {};
            m_hasNext = false;
        }

        // A save loaded or a new game began: nothing is left to show.
        void Clear()
        {
            m_shown = {};
            m_next = {};
            m_hasNext = false;
        }

    private:
        Text m_shown;
        Text m_next;
        bool m_hasNext = false;
    };
}
