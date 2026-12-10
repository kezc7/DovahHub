#pragma once
// When the game-thread tick (relays, key capture, launch and release deadlines) should run: only while
// something is pending. Work that starts calls Wake; each tick ends with Settle, which stops the ticks
// once nothing is busy and no Wake came in since that tick began. Thread-safe; testable without the game.

#include <cstdint>
#include <mutex>

namespace DovahMenu::Core
{
    class Pacer
    {
    public:
        void Wake()
        {
            const std::lock_guard lock{ m_mutex };
            ++m_sequence;
            m_wanted = true;
        }

        // Taken when a tick starts; passed to Settle when it ends.
        std::uint64_t Begin() const
        {
            const std::lock_guard lock{ m_mutex };
            return m_sequence;
        }

        // Returns true when the ticks stop (nothing busy, no Wake since a_begun).
        bool Settle(bool a_busy, std::uint64_t a_begun)
        {
            const std::lock_guard lock{ m_mutex };
            if (!a_busy && m_sequence == a_begun) {
                m_wanted = false;
                return true;
            }
            return false;
        }

        bool Wanted() const
        {
            const std::lock_guard lock{ m_mutex };
            return m_wanted;
        }

    private:
        mutable std::mutex m_mutex;
        std::uint64_t m_sequence = 0;
        bool m_wanted = false;
    };
}
