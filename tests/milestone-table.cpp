// The shared milestone table is well formed.
#include "MilestoneTable.h"
#include <iostream>
#include <set>
#include <stdexcept>
using namespace DovahHub::Milestones;
int checks = 0;
void Check(bool value, const char* label) { if (!value) throw std::runtime_error(label); ++checks; }
int main()
{
    const std::set<std::string_view> groups{ "Exploration", "Combat", "Magic", "Crafting", "Quests", "Life", "Underworld" };
    std::set<std::string_view> titles;
    std::set<std::string> counters;
    for (const auto& m : kTable) {
        Check(groups.count(m.group) == 1, "known group");
        Check(titles.insert(m.title).second, "unique title");
        Check(counters.insert(Normal(m.counter)).second, "one milestone per counter");
        Check(!m.text.empty() && !m.noun.empty(), "words");
        Check(m.Count() >= 3 && m.Count() <= 5, "three to five tiers");
        for (std::size_t i = 1; i < m.Count(); ++i) Check(m.tiers[i] > m.tiers[i - 1], "rising tiers");
        for (std::size_t i = m.Count(); i < m.tiers.size(); ++i) Check(m.tiers[i] == 0, "unused tiers are zero");
        Check(m.Reached(0) == 0 && m.Reached(m.tiers[0] - 1) == 0 && m.Reached(m.tiers[0]) == 1, "first tier boundary");
        Check(m.Reached(m.tiers[m.Count() - 1]) == m.Count() && m.Reached(4000000000u) == m.Count(), "last tier");
    }
    Check(Normal("Words of Power Learned") == Normal("Words Of Power Learned") && Normal("Thieves' Guild") == "thievesguild", "loose names");
    std::cout << "PASS milestone table: " << checks << " assertions (groups, unique titles and counters, 3-5 rising tiers, tier boundaries, loose names)\n";
}
