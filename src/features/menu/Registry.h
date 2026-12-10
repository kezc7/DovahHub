#pragma once
// Entries other plugins register through DovahMenu_API.h, and the exported API table.

#include "api/DovahMenu_API.h"
#include "features/menu/core/Catalog.h"

#include <vector>

namespace DovahMenu::Registry
{
    // The registered entries as catalog rows (method Callback, callbackEntry = the registry id).
    std::vector<DovahMenu::Core::Entry> Snapshot();

    // Run the entry's onOpen. Game thread only. False when the id is gone.
    bool Invoke(DOVAHMENU_API::EntryId a_entry);

    // The table DovahMenu_RequestApi hands out.
    const DOVAHMENU_API::DovahMenuApi1* Api1();
}
