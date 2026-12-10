#pragma once

#include "core/Stats.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace dovah::fights
{
    // DHUB-213: the co-save record. DovahDamage wrote it under its own ID ('DDMG'); inside DovahHub it is written under
    // DovahHub's ('WYFR') with the same tag, version and bytes, and read back from either (src/FeatureHost.cpp).
    inline constexpr std::uint32_t kRecord = 'HIST';
    inline constexpr std::uint32_t kRecordVersion = 1;

    // Where a record's bytes come from: SKSE's interface during a load, or the bytes a pre-merge save's DovahDamage
    // chunk held. Resolve maps a FormID saved under that save's load order to today's, as SKSE's ResolveFormID does.
    struct RecordSource
    {
        virtual ~RecordSource() = default;
        virtual std::uint32_t Read(void* buffer, std::uint32_t length) = 0;
        virtual bool Resolve(std::uint32_t oldFormId, std::uint32_t& newFormId) = 0;
    };

    // The save callback. Runs with the feature on or off, so a save made with it off still has the history.
    void SaveRecord(SKSE::SerializationInterface* intfc);
    // One HIST record; false when it was skipped (logged). Replaces whatever history was there.
    bool LoadRecord(std::uint32_t version, std::uint32_t length, RecordSource& source);
    // The revert, before every load and on a new game.
    void Revert();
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
