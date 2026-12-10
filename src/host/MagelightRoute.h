#pragma once
// DHUB-214 (merge cut 2): DovahHub's one Magelight mod has two views that take UI mode: its own page and the built-in
// list (src/features/menu, MERGE-DESIGN P2-M1: one mod with two views, not two mods from one DLL). Magelight keeps UI mode
// per mod: UIModeEntered names the view that has it, but UIModeExited and UIModeRefused name none, and a request for one
// view while the other holds the mode switches it in place (UIModeEntered "switched", no UIModeExited). Decide says,
// from what came before, which side an event is for and which side has just lost the mode. Pure, so it is tested
// (tests/magelight-route.cpp); MagelightView.cpp calls it on the game thread, where Magelight sends DovahHub's events.

#include <cstdint>

namespace Host::View::Route
{
    enum class Kind : std::uint8_t
    {
        Entered,    // UIModeEntered (its view)
        Exited,     // UIModeExited (no view)
        Refused,    // UIModeRefused (no view): a request lost the race
        ViewEvent,  // an event about one view: DOM ready, load failed, reloaded, destroyed, a console line
        Everyone,   // RenderDead: both sides stop
        Other,      // the mod's own events (FocusDenied, DisplayResized): DovahHub's page, as before
    };

    struct State
    {
        std::uint64_t list = 0;   // the list's view, 0 while there is none (the feature is off or not up yet)
        std::uint64_t mode = 0;   // the view of DovahHub's that holds UI mode, 0 for none
        std::uint64_t asked = 0;  // the view that asked for UI mode last
    };

    struct Step
    {
        bool toPage = false;    // DovahHub's page handles the event
        bool toList = false;    // the list handles it
        bool pageLost = false;  // the page had the mode and it was switched to the list: the page closes
        bool listLost = false;  // the list had the mode and it was switched to the page: the list closes
    };

    // a_view: the event's view (0 when it has none).
    inline Step Decide(State& a_state, Kind a_kind, std::uint64_t a_view)
    {
        Step step;
        const auto list = a_state.list;
        switch (a_kind) {
        case Kind::Entered: {
            const auto before = a_state.mode;
            a_state.mode = a_view;
            if (list && a_view == list) {
                step.toList = true;
                step.pageLost = before != 0 && before != list;
            } else {
                step.toPage = true;
                step.listLost = list && before == list;
            }
            return step;
        }
        case Kind::Exited: {
            const auto holder = a_state.mode;
            a_state.mode = 0;
            (list && holder == list ? step.toList : step.toPage) = true;
            return step;
        }
        case Kind::Refused:
            (list && a_state.asked == list ? step.toList : step.toPage) = true;
            return step;
        case Kind::ViewEvent:
            (list && a_view == list ? step.toList : step.toPage) = true;
            return step;
        case Kind::Everyone:
            step.toPage = true;
            step.toList = list != 0;
            return step;
        case Kind::Other:
        default:
            step.toPage = true;
            return step;
        }
    }
}
