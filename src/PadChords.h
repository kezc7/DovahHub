#pragma once
// DHUB-253: DovahHub's own controller open chord (LB + A by default, hub/Settings.inc) and the list of mod menus' combo
// (LB+X by default, features/menu/Settings.cpp) could be the same pair, LB + X. Each side says here whether it opens on
// LB + X; the other refuses LB + X while it's taken, so one press never opens both. Any thread.

#include <atomic>

namespace DovahHub::PadChords
{
    // DovahHub.ini's controller open chord is LB + X and armed (the controller is on).
    inline std::atomic<bool> g_hubLbX{ false };
    // The list of mod menus runs this session and its ControllerCombo is LB+X.
    inline std::atomic<bool> g_menuLbX{ false };
}
