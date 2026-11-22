#pragma once
// DHUB-169: Track's co-save record (the tracked person, then how many quests' markers it hid and their ids). SKSE's
// ReadRecordData returns how many bytes it read, so each value counts only when it was read whole: a record cut short
// gives nothing (or, inside the hidden list, the ids read so far) instead of the bytes that happened to be there.
// No game types here, so tests/track-record.cpp checks it.
#include <cstdint>
#include <optional>
#include <vector>

namespace DovahHub::TrackRecord
{
    inline constexpr std::uint32_t kMaxHidden = 100000;

    struct Raw
    {
        std::uint32_t tracked = 0;
        std::vector<std::uint32_t> hidden;
    };

    // a_read(void* a_into, std::uint32_t a_bytes) -> the bytes it read.
    template <class Read>
    std::optional<Raw> Decode(Read&& a_read)
    {
        Raw raw;
        std::uint32_t count = 0;
        if (a_read(&raw.tracked, static_cast<std::uint32_t>(sizeof(raw.tracked))) != sizeof(raw.tracked) ||
            a_read(&count, static_cast<std::uint32_t>(sizeof(count))) != sizeof(count) || count > kMaxHidden) {
            return std::nullopt;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            std::uint32_t id = 0;
            if (a_read(&id, static_cast<std::uint32_t>(sizeof(id))) != sizeof(id)) break;
            raw.hidden.push_back(id);
        }
        return raw;
    }
}
