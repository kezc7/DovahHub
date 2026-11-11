// DHUB-60: a Journey entry keeps what it is about, not an English sentence. Entries saved before kept the
// sentence; reading them gives the same subject a new entry stores, and reading it again changes nothing.
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "JourneyText.h"
#include <iostream>

using DovahHub::Journey::QuestKey;
using DovahHub::Journey::SubjectOf;

int main()
{
    // Saved before: the English sentence, with the key that recorded it.
    CHECK(SubjectOf("location", "Discovered Riverwood", "location:Riverwood").name == "Riverwood");
    CHECK(SubjectOf("quest", "Completed Bleak Falls Barrow", "quest:Skyrim.esm|0002610C").name == "Bleak Falls Barrow");
    CHECK(SubjectOf("dragon", "Slew Mirmulnir", "").name == "Mirmulnir");
    CHECK(SubjectOf("level", "Reached level 12", "level:12").name == "12");
    const auto oldSkill = SubjectOf("skill", "One-Handed reached 25", "skill:One-Handed:25");
    CHECK(oldSkill.name == "One-Handed" && oldSkill.value == "25");
    CHECK(SubjectOf("soul", "Absorbed a dragon soul", "").name.empty());
    std::cout << "PASS entries saved as English sentences read as what they are about\n";

    // Stored now: the subject alone; reading it again (every load) keeps it.
    CHECK(SubjectOf("location", "Riverwood", "location:Riverwood").name == "Riverwood");
    CHECK(SubjectOf("quest", "Bleak Falls Barrow", "quest:Skyrim.esm|0002610C").name == "Bleak Falls Barrow");
    CHECK(SubjectOf("dragon", "Mirmulnir", "").name == "Mirmulnir");
    CHECK(SubjectOf("level", "12", "level:12").name == "12");
    const auto skill = SubjectOf("skill", "One-Handed", "skill:One-Handed:25");
    CHECK(skill.name == "One-Handed" && skill.value == "25");
    // Names from a game in another language are left whole.
    CHECK(SubjectOf("location", "Rivebois", "location:Rivebois").name == "Rivebois");
    CHECK(SubjectOf("skill", "Heavy Armor", "skill:Heavy Armor:100").value == "100");
    std::cout << "PASS new entries keep only their subject, and reading it again changes nothing\n";

    CHECK(QuestKey("quest", "quest:Skyrim.esm|0002610C") == "Skyrim.esm|0002610C");
    CHECK(QuestKey("location", "location:Riften").empty() && QuestKey("quest", "").empty());
    std::cout << "PASS a quest entry names its quest, so scripted scenes can be dropped\n";
}
