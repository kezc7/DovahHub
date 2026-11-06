// DHUB-60: a Journey entry keeps what it is about, not an English sentence. Entries saved before kept the
// sentence; reading them gives the same subject a new entry stores, and reading it again changes nothing.
#include "JourneyText.h"
#undef NDEBUG
#include <cassert>
#include <iostream>

using DovahHub::Journey::QuestKey;
using DovahHub::Journey::SubjectOf;

int main()
{
    // Saved before: the English sentence, with the key that recorded it.
    assert(SubjectOf("location", "Discovered Riverwood", "location:Riverwood").name == "Riverwood");
    assert(SubjectOf("quest", "Completed Bleak Falls Barrow", "quest:Skyrim.esm|0002610C").name == "Bleak Falls Barrow");
    assert(SubjectOf("dragon", "Slew Mirmulnir", "").name == "Mirmulnir");
    assert(SubjectOf("level", "Reached level 12", "level:12").name == "12");
    const auto oldSkill = SubjectOf("skill", "One-Handed reached 25", "skill:One-Handed:25");
    assert(oldSkill.name == "One-Handed" && oldSkill.value == "25");
    assert(SubjectOf("soul", "Absorbed a dragon soul", "").name.empty());
    std::cout << "PASS entries saved as English sentences read as what they are about\n";

    // Stored now: the subject alone; reading it again (every load) keeps it.
    assert(SubjectOf("location", "Riverwood", "location:Riverwood").name == "Riverwood");
    assert(SubjectOf("quest", "Bleak Falls Barrow", "quest:Skyrim.esm|0002610C").name == "Bleak Falls Barrow");
    assert(SubjectOf("dragon", "Mirmulnir", "").name == "Mirmulnir");
    assert(SubjectOf("level", "12", "level:12").name == "12");
    const auto skill = SubjectOf("skill", "One-Handed", "skill:One-Handed:25");
    assert(skill.name == "One-Handed" && skill.value == "25");
    // Names from a game in another language are left whole.
    assert(SubjectOf("location", "Rivebois", "location:Rivebois").name == "Rivebois");
    assert(SubjectOf("skill", "Heavy Armor", "skill:Heavy Armor:100").value == "100");
    std::cout << "PASS new entries keep only their subject, and reading it again changes nothing\n";

    assert(QuestKey("quest", "quest:Skyrim.esm|0002610C") == "Skyrim.esm|0002610C");
    assert(QuestKey("location", "location:Riften").empty() && QuestKey("quest", "").empty());
    std::cout << "PASS a quest entry names its quest, so scripted scenes can be dropped\n";
}
