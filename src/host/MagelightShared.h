#pragma once
// DHUB-214 (merge cut 2): DovahHub's one Magelight mod ("DovahHub"), shared with the built-in list (src/features/menu),
// which is its second view. Magelight keeps UI mode per mod, so MagelightView.cpp routes each event by view
// (host/MagelightRoute.h): the list gets its own, and the page keeps the rest.

#include "host/magelight/MagelightUI_API.h"

#include <cstdint>

namespace DovahHub::MagelightShared
{
    // Magelight's table and DovahHub's mod; nullptr and 0 when DovahHub isn't on Magelight (absent, or older than 1.5).
    const MAGELIGHT_API::MagelightApi4* Api();
    MAGELIGHT_API::ModId Mod();

    // The list's view, and where its events go (its view events, and the UI-mode events while it asked for or holds
    // the mode). Game thread; a_view 0 takes it away.
    using EventFn = void (*)(const MAGELIGHT_API::EventData* a_event);
    void SetListView(MAGELIGHT_API::ViewId a_view, EventFn a_events);

    // A UI-mode request for one of DovahHub's views, so a refusal reaches the view that asked.
    MAGELIGHT_API::Result RequestUIMode(MAGELIGHT_API::ViewId a_view, std::uint32_t a_flags);

    // Which of DovahHub's views holds UI mode: the list, or DovahHub's page.
    bool ListHoldsMode();
    bool PageHoldsMode();
}
