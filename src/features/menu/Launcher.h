#pragma once
// Opening an entry once the hub has closed.

#include "features/menu/core/Catalog.h"
#include <functional>

namespace DovahMenu::Launcher
{
    // Game thread, with DovahMenu's UI mode already released.
    using Done = std::function<void(bool, std::string)>;
    void Launch(const DovahMenu::Core::Entry& a_entry, bool a_pauseGame, Done a_done);
    // DMN-34: close a route entry's overlay with the mod's own close calls, then check it's gone (the self-test).
    // a_done(false, "error.unavailable") when the entry has no close calls.
    void Close(const DovahMenu::Core::Entry& a_entry, Done a_done);
    void Tick();
    // DMN-36: why the last launch that failed didn't open ("" after one that worked), for the self-test's report.
    std::string LastFailure();
    bool Busy();  // a launch is waiting for its result or its deadline
}
