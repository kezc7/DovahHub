// DHUB-125: People's roles, stock and Track on map, the parts that don't need the game (src/PeopleRoles.h): effect
// text with its numbers, Find Item's matching, training tiers, and which quests Track on map hides and shows again.
#include "PeopleRoles.h"

#include <cstdlib>
#include <iostream>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

using namespace DovahHub::PeopleRoles;

int main()
{
    // The game's own description, its numbers filled in as the game shows them.
    CHECK(EffectText("Alteration spells last <mag>% longer for <dur> seconds.", 40.0f, 60) == "Alteration spells last 40% longer for 60 seconds.");
    CHECK(EffectText("Restore <mag> points of Health.", 74.6f, 0) == "Restore 75 points of Health.");
    CHECK(EffectText("Resist <MAG>% of frost damage.", 50.0f, 0) == "Resist 50% of frost damage.");
    CHECK(EffectText("Invisibility for <dur> seconds.", 0.0f, 50) == "Invisibility for 50 seconds.");
    // Other tags go, without leaving double spaces or a space before the full stop.
    CHECK(EffectText("Damage <Global=WeaponSpeed> <mag> points.", 10.0f, 0) == "Damage 10 points.");
    CHECK(EffectText("Fortify carry weight <mag> .", 25.0f, 0) == "Fortify carry weight 25.");
    CHECK(EffectText("", 5.0f, 5).empty());
    CHECK(EffectText("Unclosed <mag", 5.0f, 5) == "Unclosed <mag");

    // Find Item: every word, anywhere in the name or the effects, any case; nothing for an empty query.
    const std::vector<std::string> robe{ "Fortify Alteration" };
    CHECK(Matches("robe", "Robes of Alteration", robe));
    CHECK(Matches("fortify alteration", "Robes of Alteration", robe));
    CHECK(Matches("alteration ROBE", "Robes of Alteration", robe));
    CHECK(!Matches("fortify destruction", "Robes of Alteration", robe));
    CHECK(!Matches("", "Robes of Alteration", robe));
    CHECK(!Matches("   ", "Robes of Alteration", robe));
    CHECK(Matches("  robe  ", "Robes of Alteration", robe));
    // Other languages' text is matched as it is.
    CHECK(Matches("\xE5\xA4\x89\xE6\x80\xA7", "\xE5\xA4\x89\xE6\x80\xA7\xE3\x81\xAE\xE3\x83\xAD\xE3\x83\xBC\xE3\x83\x96", {}));  // "alteration", "robe of alteration" in Japanese, as UTF-8

    // Training tiers, by the game's names.
    CHECK(std::string(TrainingTier(90)) == "Master" && std::string(TrainingTier(75)) == "Expert" && std::string(TrainingTier(50)) == "Adept");
    CHECK(std::string(TrainingTier(25)) == "Apprentice" && std::string(TrainingTier(10)) == "Novice");

    // Track on map hides every quest the player has active, except DovahHub's, and nothing twice.
    const std::uint32_t ours = 0xFE000800;
    const std::vector<QuestFlag> quests{ { 1, true, true }, { 2, true, false }, { 3, false, true }, { ours, true, true }, { 4, true, true } };
    CHECK((ToHide(quests, ours, {}) == std::vector<std::uint32_t>{ 1, 4 }));
    CHECK((ToHide(quests, ours, { 1 }) == std::vector<std::uint32_t>{ 4 }));
    // Stop tracking shows them again, except one that ended meanwhile.
    const std::vector<QuestFlag> later{ { 1, false, false }, { 4, true, false } };
    CHECK((ToShow({ 1, 4 }, later) == std::vector<std::uint32_t>{ 4 }));
    CHECK(ToShow({ 99 }, later).empty());

    // The records it relies on, as Skyrim.esm and DovahHub.esp have them.
    static_assert(kJobTrainerFaction == 0xE3A49 && kJobTrainerSkillLast - kJobTrainerSkillFirst + 1 == 18);
    static_assert(kJobInnkeeperFaction == 0x5091B && kJobFenceFaction == 0x806AA && kPotentialMarriageFaction == 0x19809);
    static_assert(kTrackQuest == 0x800 && kTrackAlias == 0 && kTrackObjective == 10);
    // DHUB-127: Lover only from the game's rank, a marriage or the player's choice. The rule takes no encounter at all.
    CHECK(ShownRank("Acquaintance", false, "") == "Acquaintance");
    CHECK(ShownRank("Acquaintance", true, "") == "Lover");
    CHECK(ShownRank("Lover", false, "") == "Lover");
    CHECK(ShownRank("Lover", true, "Friend") == "Friend");
    CHECK(ShownRank("Ally", false, "Lover") == "Lover");

    // DHUB-128: a rank order never loses one of the game's ranks; a custom one is added beside them.
    std::vector<std::string> order{ "Besties", "Ally", "Confidant", "Friend", "Acquaintance", "Rival", "Foe", "Enemy", "Archnemesis" };
    CHECK((RepairRankOrder(order) == std::vector<std::string>{ "Lover" }));
    CHECK(order.size() == 10 && order.front() == "Besties" && order.back() == "Lover");
    CHECK(RepairRankOrder(order).empty());
    std::vector<std::string> none;
    CHECK(RepairRankOrder(none).empty() && none.empty());

    // DHUB-129: only real items, and no price rather than -1.
    CHECK(ShowsAsItem("Iron Sword", "Missing Name"));
    CHECK(!ShowsAsItem("", "Missing Name"));
    CHECK(!ShowsAsItem("<Missing Name>", "Missing Name"));
    CHECK(!ShowsAsItem("Missing Name", "Missing Name"));
    CHECK(ShownPrice(25) == 25 && ShownPrice(0) == 0 && ShownPrice(-1) == -1 && ShownPrice(-7) == -1);

    // DHUB-130: DFC's own verdict when it serves API 4; an older DFC's party and the followers it lists but doesn't hold;
    // without DFC, the follower faction and the teammate flag together.
    DfcFollow v4{ 4, true, false, false };
    CHECK(Following(v4, false, -1));                                   // Serana, following with her own AI
    CHECK(!Following(DfcFollow{ 4, false, true, true }, true, 0));     // Denise, a steward now: DFC's verdict wins over all
    CHECK(Following(DfcFollow{ 3, false, true, false }, false, -1));   // an older DFC: its party
    CHECK(Following(DfcFollow{ 3, false, false, true }, false, -1));   // or one it lists but doesn't hold
    CHECK(!Following(DfcFollow{ 1, false, false, false }, true, 0));   // an older DFC says no: a teammate with a rank isn't enough
    CHECK(Following(DfcFollow{}, true, 0));                            // no DFC: teammate and follower faction
    CHECK(!Following(DfcFollow{}, true, -1));                          // a teammate flag alone
    CHECK(!Following(DfcFollow{}, false, 2));                          // a leftover faction rank alone

    // DHUB-138: the Companions log line: who, the verdict, its source and what it rested on.
    CHECK(FollowLine("Lydia", 0x000A2C94, true, DfcFollow{ 4, false, false, false }, true, 0) ==
          "DovahHub: companions: Lydia (000A2C94): not following by DFC v4 IsFollowingPlayer (says no)");
    CHECK(FollowLine("Serana", 0x02002B74, true, v4, false, -1) == "DovahHub: companions: Serana (02002B74): following by DFC v4 IsFollowingPlayer (says yes)");
    CHECK(FollowLine("Willow", 0xFEB2D011, true, DfcFollow{ 3, false, false, true }, true, 0) ==
          "DovahHub: companions: Willow (FEB2D011): following by DFC party (in DFC's party: no; listed, not held: yes)");
    CHECK(FollowLine("Denise", 0xFEB2F816, true, DfcFollow{}, true, -1) ==
          "DovahHub: companions: Denise (FEB2F816): not following by fallback, no DFC (teammate: yes; CurrentFollowerFaction rank: none)");
    CHECK(FollowLine("Lydia", 0x000A2C94, false, v4, true, 0) ==
          "DovahHub: companions: Lydia (000A2C94): following by DFC v4 IsFollowingPlayer (says yes); not loaded near you, so not listed");
    CHECK(FollowLine("", 0x1, true, DfcFollow{}, false, 0).starts_with("DovahHub: companions: unnamed (00000001): "));

    std::cout << "PASS people roles: effect text with the game's numbers, Find Item matching, training tiers, Track on map hiding and showing quests; Lover only from rank, marriage or choice; built-in ranks kept; real items only; DFC's party" << std::endl;
    return 0;
}
