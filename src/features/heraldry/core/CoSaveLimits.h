#pragma once

#include <cstdint>

namespace dovah::cosave
{
    // DHR-73: the largest co-save record this mod reads. Its biggest, the arms record, is a few kilobytes an actor (with
    // a painted shield's grid), so even thousands of actors stay far under this. A record that says it's longer is
    // damaged: it's skipped, never read into memory, and the save loads without it.
    inline constexpr std::uint32_t kMaxRecordBytes = 64u * 1024u * 1024u;

    inline constexpr bool Fits(std::uint32_t a_length) { return a_length <= kMaxRecordBytes; }
}
