#pragma once

#include <compare>
#include <cstdint>
#include <vector>

namespace DovahHub
{
    // Scene identities are read only while the actor is loaded. Old keys and copies
    // stay retained; an appearance change selects another entry without eviction.
    struct PreviewAppearance
    {
        std::uint64_t save = 0;
        std::uint32_t actor = 0;
        std::uint64_t outfit = 0;
        std::uintptr_t root = 0;
        std::uintptr_t face = 0;
        std::uint32_t hairColour = 0;
        std::vector<std::uint32_t> headParts;
        std::vector<std::uintptr_t> meshes;

        auto operator<=>(const PreviewAppearance&) const = default;
    };
}
