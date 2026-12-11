#pragma once

#include "core/Stats.h"

namespace dovah::api
{
    // game thread, the overlay's per-frame update: move queued hits into the counters
    void Tick() noexcept;
    // new game or a save load, any thread
    void Reset() noexcept;
    // any thread: a copy of the player's totals since the last load
    [[nodiscard]] core::StatTotals SessionTotals();
    // DHUB-213, DHUB-220: whether the API answers, decided at kPostLoad from [Features] (any thread)
    void SetServing(bool serving) noexcept;
    // DHUB-220: the feature has started (kDataLoaded): from now the data calls do their work on the game thread
    void SetStarted() noexcept;
    // DovahDamage_RequestApi's answer; DovahHub's Bestiary and Now call it in-process
    [[nodiscard]] const void* Request(std::uint32_t version) noexcept;
}
