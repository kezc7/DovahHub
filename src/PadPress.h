#pragma once
// DHUB-254: a pad combo read two ways. The game's button events reach DovahHub after every other mod's input hook, so a
// mod that keeps a button from the game hides the combo there: since DovahPad 0.2.4 (DPAD-29), a DovahPad profile that
// keeps LB keeps every held LB event, and LB + A (DovahHub) and LB + X (the list of mod menus) never arrive. XInput,
// read straight from the pad, still has them. Either reader can also miss a press the other sees: a pad that isn't
// XInput reaches only the game's events, and a tap shorter than a poll only the game's. So a combo acts on whichever
// reader sees it first, and the other reader's sighting of that same press does nothing. No game or Windows types, so
// tests/menu/press.cpp drives it.

#include <cstdint>

namespace DovahHub::PadPress
{
    enum class Reader { Game, XInput };

    // The two readers see one press a poll (50 ms) and a frame or two apart at most; a slow frame stretches that.
    inline constexpr std::uint64_t kSamePressMs = 400;
    // A press XInput saw that reached the game thread later than this (a load, a long stall) is dropped: opening a
    // menu seconds after the press would surprise the player.
    inline constexpr std::uint64_t kStaleMs = 500;

    // Once per press, whichever reader sees it. Fire is asked only when the reader would act (the combo is on and the
    // menu could open or close now) and answers whether to act. Game thread: both readers' sightings are judged there.
    class Once
    {
    public:
        bool Fire(Reader a_reader, std::uint64_t a_nowMs)
        {
            if (m_fired && !m_matched && a_reader != m_reader && a_nowMs >= m_at && a_nowMs - m_at < kSamePressMs) {
                m_matched = true;  // the other reader's sighting of the press that already acted
                return false;
            }
            // A reader sees each press once (an edge), so its own next sighting is always a new press.
            m_fired = true;
            m_matched = false;
            m_reader = a_reader;
            m_at = a_nowMs;
            return true;
        }

        // A load or a new game: no press carries over.
        void Reset()
        {
            m_fired = false;
            m_matched = false;
        }

    private:
        bool m_fired = false;    // a press acted, at m_at, seen by m_reader
        bool m_matched = false;  // the other reader has already seen that press too
        Reader m_reader = Reader::Game;
        std::uint64_t m_at = 0;
    };

    // The XInput reader's press edge: the second button goes down while the first is held, once per hold. A reading
    // that isn't live (no pad, or the game isn't the window in front) forgets the last one, so a press held through a
    // focus change or a reconnect doesn't count when the pad is read again. Buttons are XInput's wButtons bits, which are
    // also the game's gamepad id codes.
    class Edge
    {
    public:
        // a_first or a_second 0: the combo isn't watched (off, or another pair). True on the combo's press.
        bool Step(bool a_live, std::uint16_t a_buttons, std::uint16_t a_first, std::uint16_t a_second)
        {
            if (!a_live) {
                m_have = false;
                return false;
            }
            const bool watched = a_first && a_second && a_first != a_second;
            const bool press = watched && m_have && !(m_last & a_second) && (a_buttons & a_second) && (a_buttons & a_first);
            m_last = a_buttons;
            m_have = true;
            return press;
        }

    private:
        bool m_have = false;  // m_last is a live reading
        std::uint16_t m_last = 0;
    };
}
