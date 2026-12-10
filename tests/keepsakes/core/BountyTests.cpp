#include "Harness.h"

#include "core/Bounty.h"
#include "core/Localization.h"

using namespace keepsakes;
using bounty::Tier;

TEST("bounty: tiers from the settings' amounts")
{
    Settings s;  // 1000 and 3000
    CHECK(bounty::TierFor(0, false, s) == Tier::None);
    CHECK(bounty::TierFor(999, false, s) == Tier::None);
    CHECK(bounty::TierFor(1000, false, s) == Tier::Wanted);
    CHECK(bounty::TierFor(2999, false, s) == Tier::Wanted);
    CHECK(bounty::TierFor(3000, false, s) == Tier::DeadOrAlive);
    CHECK(bounty::TierFor(40, true, s) == Tier::Murder);  // any murder, whatever the amount
    CHECK(bounty::TierFor(0, true, s) == Tier::None);     // nothing owed, nothing posted
    s.posterWanted = 500;
    CHECK(bounty::TierFor(600, false, s) == Tier::Wanted);
}

TEST("bounty: a hold rises through the tiers, and each change is told once")
{
    Settings       s;
    bounty::Table  t;
    CHECK(!t.Observe("Rift", 0, 500, false, 1000, s, 1.0));  // below the first tier: nothing
    auto c = t.Observe("Rift", 0, 1200, false, 1000, s, 2.0);
    CHECK(c && c->from == Tier::None && c->to == Tier::Wanted && c->total == 1200);
    CHECK(!t.Observe("Rift", 0, 1300, false, 1000, s, 2.5));  // same tier: no change
    c = t.Observe("Rift", 2000, 1300, false, 1000, s, 3.0);
    CHECK(c && c->to == Tier::DeadOrAlive);
    CHECK(t.Find("Rift")->since == 3.0);
}

TEST("bounty: a murder is the violent sum jumping by the murder fine right after a kill")
{
    Settings      s;
    bounty::Table t;
    // a big violent jump without a kill (many assaults at once, say) is not a murder
    auto c = t.Observe("Whiterun", 1000, 0, false, 1000, s, 1.0);
    CHECK(c && c->to == Tier::Wanted && !c->murderSeen);
    // a kill with only an assault's worth of gold is not a murder either
    CHECK(!t.Observe("Whiterun", 1040, 0, true, 1000, s, 1.1));
    // the murder: a kill and +1000
    c = t.Observe("Whiterun", 2040, 0, true, 1000, s, 1.2);
    CHECK(c && c->to == Tier::Murder && c->murderSeen);
    // the murder stays, whatever the sum does, until it is cleared
    CHECK(!t.Observe("Whiterun", 2100, 900, false, 1000, s, 1.5));
    c = t.Observe("Whiterun", 0, 0, false, 1000, s, 2.0);
    CHECK(c && c->from == Tier::Murder && c->to == Tier::None);
    CHECK(!t.Find("Whiterun")->murder);
    c = t.Observe("Whiterun", 0, 1500, false, 1000, s, 3.0);
    CHECK(c && c->to == Tier::Wanted);  // a fresh, ordinary bounty after the slate was cleaned
}

TEST("bounty: holds are independent")
{
    Settings      s;
    bounty::Table t;
    t.Observe("Reach", 0, 1500, false, 1000, s, 1.0);
    t.Observe("Pale", 0, 100, false, 1000, s, 1.0);
    CHECK(t.Find("Reach")->tier == Tier::Wanted);
    CHECK(t.Find("Pale")->tier == Tier::None);
    CHECK(t.Holds().size() == 2);
}

TEST("bounty: new settings move the tiers")
{
    Settings      s;
    bounty::Table t;
    t.Observe("Rift", 0, 2000, false, 1000, s, 1.0);
    s.posterDeadOrAlive = 1500;
    const auto changes = t.Reapply(s, 4.0);
    CHECK(changes.size() == 1 && changes[0].from == Tier::Wanted && changes[0].to == Tier::DeadOrAlive);
    CHECK(t.Reapply(s, 5.0).empty());
}

TEST("bounty: the table round-trips and refuses a newer version")
{
    Settings      s;
    bounty::Table t;
    t.Observe("Rift", 3000, 200, true, 1000, s, 7.5);
    t.Observe("Haafingar", 0, 1200, false, 1000, s, 8.0);
    bounty::Table back;
    CHECK(back.Read(t.Write(), bounty::Table::kVersion));
    CHECK(back.Find("Rift") && back.Find("Rift")->murder && back.Find("Rift")->tier == Tier::Murder && back.Find("Rift")->since == 7.5);
    CHECK(back.Find("Haafingar") && back.Find("Haafingar")->nonviolent == 1200);
    CHECK(!back.Read(t.Write(), bounty::Table::kVersion + 1));
    CHECK(back.Holds().size() == 2);  // a refused read leaves what was there
}

TEST("bounty: every heading is a catalogue key")
{
    for (const auto tier : { Tier::Wanted, Tier::DeadOrAlive, Tier::Murder }) {
        CHECK(HasKey(bounty::Heading(tier)));
        CHECK(HasKey(bounty::Heading(tier, true)));
        CHECK(Translate(bounty::Heading(tier, true), "en") == Translate(bounty::Heading(tier), "en"));  // English is the same
    }
    CHECK(Translate(bounty::Heading(Tier::Wanted, true), "fr") == "Recherch\xc3\xa9" "e");
    CHECK(Translate(bounty::Heading(Tier::Wanted, false), "fr") == "Recherch\xc3\xa9");
    CHECK(bounty::Heading(Tier::None).empty());
}
