#include "pch.h"
#include "HubView.h"
#include "WebAccess.h"

// DHUB-195: moved from main.cpp's hub/Common.inc as they were: the page's view (the UI host's API and the view's
// handle), whether DovahHub is open, and whether a save is ready. Read by every part of the hub.
namespace DovahHub::HubView
{
    Host::View::IViewAPI* g_viewApi = nullptr;
    Host::View::ViewHandle g_view = Host::View::INVALID_VIEW_HANDLE;
    std::atomic<bool> g_isOpen{ false };  // DHUB-160: read by the gamepad feed and page threads too
    // A save has finished loading (or a new game started), so the world is safe to read.
    // Cleared before every load and revert. Shared by the OBody preset lookup and Your Story.
    std::atomic<bool> g_saveReady{ false };

    // The page is on screen somewhere: the in-game menu, or a browser connected to web access (moved here from
    // hub/Common.inc).
    bool PageShowing() { return g_isOpen || DovahHub::Web::Clients() > 0; }
}
