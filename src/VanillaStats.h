#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::VanillaStats
{
    // SKSE 2.2.6 GameData.h MiscStatManager::MiscStat / GameTypes.h tArray.
    // Kept read-only and separate from CommonLib's (absent) manager definition.
    struct Stat
    {
        const char* name;
        const char* label;
        std::uint32_t value;
        std::uint32_t category;
        std::uint8_t unknown18;
        std::uint8_t padding[7];
    };
    static_assert(sizeof(Stat) == 0x20);
    static_assert(offsetof(Stat, value) == 0x10);
    static_assert(offsetof(Stat, category) == 0x14);

    struct Table
    {
        const Stat* entries;
        std::uint32_t capacity;
        std::uint32_t padding0C;
        std::uint32_t count;
        std::uint32_t padding14;
    };
    static_assert(sizeof(Table) == 0x18);
    static_assert(offsetof(Table, count) == 0x10);

    inline constexpr std::array<std::string_view, 6> Categories{
        "General", "Quest", "Combat", "Magic", "Crafting", "Crime"
    };

    struct Entry
    {
        std::string name;
        std::string label;
        std::string category;
        std::uint32_t value;
    };

    struct Snapshot
    {
        bool available = false;
        std::string reason;
        std::vector<Entry> entries;
    };

    inline Snapshot Collect(const Table& table)
    {
        // Reject unavailable/implausible tables rather than presenting invented zeros.
        if (!table.entries || !table.count || table.count > table.capacity || table.capacity > 4096) {
            return { false, "Skyrim's stats are not available yet.", {} };
        }
        const std::span<const Stat> stats{ table.entries, table.count };
        // DLC and optional rows come before the vanilla ones in the engine table. Start at
        // Locations Discovered, then append the extras, keeping engine order within each group.
        const auto first = std::find_if(stats.begin(), stats.end(), [](const Stat& stat) {
            return stat.name && std::string_view(stat.name) == "Locations Discovered";
        });
        Snapshot result{ true, {}, {} };
        const auto append = [&result](const Stat& stat) {
            if (!stat.name || !*stat.name || stat.category >= Categories.size()) return;
            const std::string_view name{ stat.name };
            // These four rows are formatted specially by Journal; their stored
            // numeric value is NOT the favourite weapon/spell/school/shout.
            if (name == "Favorite Weapon" || name == "Favorite Spell" ||
                name == "Favorite School" || name == "Favorite Shout") return;
            result.entries.push_back({ std::string(name),
                stat.label && *stat.label ? stat.label : stat.name,
                std::string(Categories[stat.category]), stat.value });
        };
        std::for_each(first, stats.end(), append);
        std::for_each(stats.begin(), first, append);
        if (result.entries.empty()) return { false, "No vanilla counters are available.", {} };
        return result;
    }

    // Game-thread only. Never writes the table, counters, save or live actor.
    Snapshot Read();
}
