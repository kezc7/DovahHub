#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "VanillaStats.h"
#include <iostream>
#include <limits>

using namespace DovahHub::VanillaStats;

int main()
{
    const Stat stats[]{
        { "Whiterun Bounty", "Whiterun Bounty", 50, 5 },
        { "Dawnguard Quests Completed", "Dawnguard Quests Completed", 13, 1 },
        { "Mauls", "Mauls", 0, 0 },
        { "Locations Discovered", "Discovered <locations>", 764, 0 },
        { "Gold Found", "Gold Found", 2327677, 0 },
        { "Quests Completed", "Quests Completed", 143, 1 },
        { "People Killed", "People Killed", 1113, 2 },
        { "Favorite Weapon", "Favorite Weapon", 0, 2 },
        { "Spells Learned", "Spells Learned", 460, 3 },
        { "Favorite Spell", "Favorite Spell", 0, 3 },
        { "Favorite School", "Favorite School", 0, 3 },
        { "Favorite Shout", "Favorite Shout", 0, 3 },
        { "Soul Gems Used", nullptr, 0, 4 },
        { "Total Lifetime Bounty", "Total Lifetime Bounty", std::numeric_limits<std::uint32_t>::max(), 5 },
        { "NumWerewolfPerks", "NumWerewolfPerks", 15, 6 },
        { nullptr, "bad name", 1, 0 },
        { "", "empty name", 1, 0 },
    };
    const Table table{ stats, 128, 0, static_cast<std::uint32_t>(std::size(stats)), 0 };
    const auto result = Collect(table);
    CHECK(result.available && result.reason.empty() && result.entries.size() == 10);
    CHECK(result.entries.front().name == "Locations Discovered");
    CHECK(result.entries.front().label == "Discovered <locations>");
    CHECK(result.entries[1].value == 2327677);
    CHECK(result.entries[2].category == "Quest");
    CHECK(result.entries[3].category == "Combat");
    CHECK(result.entries[4].category == "Magic");
    CHECK(result.entries[5].category == "Crafting" && result.entries[5].value == 0);
    CHECK(result.entries[5].label == "Soul Gems Used");
    CHECK(result.entries[6].category == "Crime" && result.entries[6].value == 4294967295u);
    CHECK(result.entries[7].name == "Whiterun Bounty");
    CHECK(result.entries[8].name == "Dawnguard Quests Completed");
    CHECK(result.entries[9].name == "Mauls");
    // Own snapshot strings/values: no pointers into Skyrim's table escape.
    CHECK(result.entries[0].name.data() != stats[3].name);
    CHECK(!Collect({ nullptr, 128, 0, 10, 0 }).available);
    CHECK(!Collect({ stats, 1, 0, 2, 0 }).available);
    CHECK(!Collect({ stats, 5000, 0, 1, 0 }).available);
    CHECK(!Collect({ stats, 128, 0, 0, 0 }).available);
    const Stat noStart[]{ { "Potions Mixed", "Potions Mixed", 5, 4 } };
    CHECK(Collect({ noStart, 1, 0, 1, 0 }).entries[0].value == 5);
    const Stat hidden[]{ { "Internal", "Internal", 4, 6 } };
    CHECK(!Collect({ hidden, 1, 0, 1, 0 }).available);
    // No counters are written by collection.
    CHECK(stats[3].value == 764 && stats[7].value == 0);
    std::cout << "PASS vanilla stats: ordering, categories, localization, zeros, uint32, unavailable tables, favourites exclusion, source immutability\n";
}
