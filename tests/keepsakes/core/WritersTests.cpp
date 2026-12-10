#include "Harness.h"

#include <map>
#include <set>

#include "core/Mail.h"
#include "core/Writers.h"

using namespace keepsakes::mail;

namespace
{
    Letter From(const char* a_from, Trigger a_trigger, double a_queued, const char* a_key = "k", double a_sent = -1)
    {
        Letter l;
        l.from = a_from;
        l.trigger = a_trigger;
        l.queued = a_queued;
        l.sent = a_sent;
        l.key = a_key;
        return l;
    }

    std::vector<Candidate> Hold()
    {
        return { { "Ysolda", 1 }, { "Adrianne", 1 }, { "Carlotta", 0 }, { "Hulda", 0 }, { "Brenuin", 0 }, { "Lars", 0 } };
    }
}

TEST("writers: the same news picks the same writer, other news spreads across the hold")
{
    const std::vector<Letter> none;
    const auto a = PickWriters(Hold(), none, 10, 1, "milestone:life:milestone:Delver:3");
    const auto b = PickWriters(Hold(), none, 10, 1, "milestone:life:milestone:Delver:3");
    CHECK(a.size() == 1 && a == b);
    std::set<std::string> seen;
    for (int i = 0; i < 40; ++i) seen.insert(PickWriters(Hold(), none, 10, 1, "news:" + std::to_string(i)).front());
    CHECK(seen.size() >= 5);  // not the one closest friend every time
}

TEST("writers: nobody over the weekly cap is picked, and two writers are two people")
{
    std::vector<Letter> all{ From("Ysolda", Trigger::Milestone, 8), From("Adrianne", Trigger::Posters, 9) };
    for (int i = 0; i < 30; ++i) {
        const auto w = PickWriters(Hold(), all, 10, 2, "seed" + std::to_string(i));
        CHECK(w.size() == 2 && w[0] != w[1]);
        for (const auto& k : w) CHECK(k != "Ysolda" && k != "Adrianne");
    }
    // a week later they may write again
    CHECK(!OverWeeklyCap(all, "Ysolda", 15.5));
    CHECK(OverWeeklyCap(all, "Ysolda", 14.9));
    // a whole hold that has written this week: nobody
    std::vector<Letter> busy;
    for (const auto& c : Hold()) busy.push_back(From(c.key.c_str(), Trigger::Milestone, 9));
    CHECK(PickWriters(Hold(), busy, 10, 1, "x").empty());
}

TEST("writers: answers to the player's own letters are not capped")
{
    std::vector<Letter> all{ From("Ysolda", Trigger::ReplyThank, 9), From("Ysolda", Trigger::ReplyGift, 9.5) };
    CHECK(!OverWeeklyCap(all, "Ysolda", 10));
    CHECK(LettersFrom(all, "Ysolda", 10, kRecentDays) == 0);
    all.push_back(From("Ysolda", Trigger::FriendRankRose, 9.7));
    CHECK(OverWeeklyCap(all, "Ysolda", 10));
    CHECK(!OverWeeklyCap(all, "", 10));  // a role ("the steward") isn't a writer with a week
}

TEST("writers: who wrote lately is drawn less often")
{
    // two equal friends; one wrote three letters this month (none this week)
    const std::vector<Candidate> two{ { "Ysolda", 1 }, { "Adrianne", 1 } };
    const std::vector<Letter>    all{ From("Ysolda", Trigger::Milestone, 1), From("Ysolda", Trigger::Posters, 3), From("Ysolda", Trigger::Milestone, 15) };
    int ysolda = 0;
    for (int i = 0; i < 400; ++i)
        if (PickWriters(two, all, 25, 1, "n" + std::to_string(i)).front() == "Ysolda") ++ysolda;
    CHECK(ysolda > 20 && ysolda < 120);  // weight 2/7 against 2: about one in eight
}

TEST("writers: a closer friend is likelier, an acquaintance still writes")
{
    const std::vector<Candidate> two{ { "Ysolda", 3 }, { "Hulda", 0 } };
    const std::vector<Letter>    none;
    int hulda = 0;
    for (int i = 0; i < 400; ++i)
        if (PickWriters(two, none, 25, 1, "n" + std::to_string(i)).front() == "Hulda") ++hulda;
    CHECK(hulda > 40 && hulda < 160);  // weight 1 against 4: about one in five
}

TEST("writers: milestones are read from DovahHub's key, with or without Keepsakes' own prefix")
{
    const auto m = ParseMilestone("milestone:life:milestone:Dragon Hunter:2");
    CHECK(m && m->title == "Dragon Hunter" && m->tier == 2);
    const auto n = ParseMilestone("life:milestone:Long Road:4");  // DovahHub numbers tiers 1 to 5 (Long Road 4: 730 days)
    CHECK(n && n->title == "Long Road" && n->tier == 4);
    CHECK(!ParseMilestone("married:Skyrim.esm|0x13BBF"));
    CHECK(!ParseMilestone("life:milestone:Delver:"));
    CHECK(!ParseMilestone("life:milestone:Delver:x"));
    CHECK(!ParseMilestone("life:milestone::3"));
}

TEST("writers: only the milestones worth a letter have one, and not their first tiers")
{
    // DovahHub's tier numbers (src/MilestoneTable.h): Hero 2 is 50 quests, Long Road 3 a year, Wanderer 4 250 places
    for (const auto* dropped : { "life:milestone:Nirnroot:1", "life:milestone:Nirnroot:3", "life:milestone:Forager:2", "life:milestone:Treasure Hunter:4",
             "life:milestone:Weaponsmith:3", "life:milestone:Reader:2", "life:milestone:Jailbird:1", "life:milestone:Brawler:3", "life:milestone:Hero:1",
             "life:milestone:Long Road:2", "life:milestone:Wanderer:3", "life:milestone:Delver:2", "life:milestone:Wealthy:2", "life:milestone:Investor:1" })
        CHECK(MilestoneLine(dropped).empty());
    for (const auto* kept : { "life:milestone:Dragon Hunter:1", "life:milestone:Dragon Hunter:4", "life:milestone:Guild Master:1", "life:milestone:Hero:2",
             "life:milestone:Long Road:3", "life:milestone:Long Road:4", "life:milestone:Wanderer:4", "life:milestone:Delver:3",
             "life:milestone:Monster Slayer:3", "life:milestone:Grave Warden:3", "life:milestone:Daedra Bane:4", "life:milestone:Wealthy:3",
             "life:milestone:Investor:2" })
        CHECK(!MilestoneLine(kept).empty());
    // the first dragon and the later ones read differently; so do the first and second years
    CHECK(MilestoneLine("life:milestone:Dragon Hunter:1") != MilestoneLine("life:milestone:Dragon Hunter:2"));
    CHECK(MilestoneLine("life:milestone:Long Road:3") != MilestoneLine("life:milestone:Long Road:4"));
    CHECK(MilestoneLine("life:milestone:Delver:3") == MilestoneLine("life:milestone:Delver:4"));
}

TEST("writers: an older save's letters these rules would never send are dropped")
{
    std::vector<Letter> all;
    auto add = [&](Letter l) { l.id = static_cast<std::uint32_t>(all.size() + 1); all.push_back(l); };
    add(From("Ysolda", Trigger::Milestone, 1, "milestone:life:milestone:Nirnroot:1", 2));    // 1: sent long ago, kept
    add(From("Ysolda", Trigger::Milestone, 3, "milestone:life:milestone:Nirnroot:2"));       // 2: not worth one
    add(From("Ysolda", Trigger::Milestone, 4, "milestone:life:milestone:Delver:3"));         // 3: within a week of 1
    add(From("Adrianne", Trigger::Milestone, 4, "milestone:life:milestone:Delver:3"));       // 4: kept
    add(From("Adrianne", Trigger::Posters, 6, "posters:x"));                                 // 5: within a week of 4
    add(From("Adrianne", Trigger::ReplyThank, 6.5, "reply:1"));                               // 6: an answer, kept
    add(From("Adrianne", Trigger::FriendRankRose, 12, "rank:a"));                             // 7: a week after 4, kept
    add(From("", Trigger::BoughtHome, 5, "home:x"));                                           // 8: a role, kept
    const auto drop = Unsendable(all);
    CHECK((drop == std::vector<std::uint32_t>{ 2, 3, 5 }));
}
