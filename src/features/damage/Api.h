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
    // DHUB-213: the API answers only while the feature runs (any thread)
    void SetServing(bool serving) noexcept;
    // DovahDamage_RequestApi's answer; DovahHub's Bestiary and Now call it in-process
    [[nodiscard]] const void* Request(std::uint32_t version) noexcept;
}
