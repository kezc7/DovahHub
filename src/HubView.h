#pragma once
// DHUB-195: the page's view and the flags every part of the hub reads (src/HubView.cpp).
#include <atomic>

#include "host/HostView.h"
#include "PadChords.h"  // DHUB-253: the two pad openers that could both be LB + X

namespace DovahHub::HubView
{
    // The UI host's view API and DovahHub's view; null and INVALID_VIEW_HANDLE until the view exists.
    extern Host::View::IViewAPI* g_viewApi;
    extern Host::View::ViewHandle g_view;
    // DovahHub is open in game. DHUB-160: read by the gamepad feed and page threads too.
    extern std::atomic<bool> g_isOpen;
    // A save has finished loading (or a new game started), so the world is safe to read.
    extern std::atomic<bool> g_saveReady;
    // The page is on screen somewhere: the in-game menu, or a browser connected to web access.
    bool PageShowing();
}
