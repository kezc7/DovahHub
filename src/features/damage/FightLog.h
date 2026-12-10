#pragma once

#include "core/Stats.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace dovah::fights
{
    // SKSEPlugin_Load: the co-save record
    void InstallSerialization();
    // game thread, from the stats drain: each frame starts with BeginFrame, ends with Update
    void BeginFrame() noexcept;
    void Record(const core::StatHit& hit);
    // the fight that just closed, as JSON, on the frame it closes
    [[nodiscard]] std::optional<std::string> Update();

    // DDA-45: the fight going on now, for the overlay's readout: what the player has dealt, its unpaused seconds and its
    // length so far; nothing when there's no fight
    struct LiveFight
    {
        double dealt{};
        float active{};
        float seconds{};
    };
    [[nodiscard]] std::optional<LiveFight> Live();
    // the DovahHub tab's snapshot
    [[nodiscard]] std::string SnapshotJson(const core::StatTotals& session);

    // The save's own record, for the stats API: the character's totals, everything as the co-save keeps
    // it, and the per-race records.
    struct SaveTotals
    {
        double dealt{};
        double taken{};
        std::uint64_t hits{};
        std::uint64_t kills{};
        std::uint32_t fights{};
        std::uint32_t races{};
    };
    [[nodiscard]] SaveTotals Totals();
    [[nodiscard]] std::string SaveJson();
    [[nodiscard]] std::string RacesJson(std::size_t limit);
}
