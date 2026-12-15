#pragma once
// DHUB-253: DovahHub's own controller open chord (LB + A by default, hub/Settings.inc) and the list of mod menus' combo
// (LB+X by default, features/menu/Settings.cpp) could be the same pair, LB + X. Each side says here whether it opens on
// LB + X; the other refuses LB + X while it's taken, so one press never opens both. Any thread.

//
// DHUB-254: both combos are also read straight from XInput (PadChords.cpp), because another mod can keep a button from
// the game's events (PadPress.h says why). The poll is a thread of its own, every 50 ms, with empty slots looked at
// every 2 s; a press it sees goes to the game thread through DovahHub's pump, where PadPress::Once makes it and the
// game's sighting of the same press one press.

#include "PadPress.h"
#include <atomic>
#include <cstdint>

namespace DovahHub::PadChords
{
    // DovahHub.ini's controller open chord is LB + X and armed (the controller is on).
    inline std::atomic<bool> g_hubLbX{ false };
    // The list of mod menus runs this session and its ControllerCombo is LB+X.
    inline std::atomic<bool> g_menuLbX{ false };
    // DHUB-254: DovahHub's open chord as XInput bits, first << 16 | second; 0 while it is off or not armed.
    inline std::atomic<std::uint32_t> g_hubChord{ 0 };

    namespace XInput
    {
        enum class Chord { Hub, Menu };
        // Called on the game thread with the time (NowMs) XInput saw the press.
        using Pressed = void (*)(std::uint64_t a_seenMs);

        // Who hears a combo's press read from the pad. Any thread; before or after Start.
        void Watch(Chord a_chord, Pressed a_pressed);
        // Starts the poll, once for the session (later calls do nothing). Without XInput it logs and reads nothing.
        void Start();
        // The buttons XInput has held now (wButtons, the game's gamepad id codes); 0 with no pad, before Start, or
        // while the game isn't the window in front. At most a poll old. Any thread.
        std::uint16_t Held();
        // Milliseconds on the steady clock: the time both readers' presses are judged by.
        std::uint64_t NowMs();
    }
}
