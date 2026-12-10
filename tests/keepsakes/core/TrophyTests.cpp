#include "Harness.h"

#include <cmath>

#include "core/Forms.h"
#include "core/Trophy.h"

using namespace keepsakes;

TEST("trophy: races map to their families, others to none")
{
    CHECK(trophy::FamilyOfRace("TrollFrostRace") == "frostTroll");
    CHECK(trophy::FamilyOfRace("BearBlackRace") == "bear");
    CHECK(trophy::FamilyOfRace("BearSnowRace") == "snowBear");
    CHECK(trophy::FamilyOfRace("DLC1UndeadDragonRace") == "dragon");
    CHECK(trophy::FamilyOfRace("DwarvenCenturionRace") == "dwemer");
    CHECK(trophy::FamilyOfRace("DLC2MudcrabSolstheimRace") == "mudcrab");
    CHECK(trophy::FamilyOfRace("NordRace").empty());
    CHECK(trophy::FamilyOfRace("").empty());
}

namespace
{
    bool Near(float a, float b, float tolerance = 0.1f) { return std::abs(a - b) <= tolerance; }

    // the piece's bounds in the wall's frame, where the layout puts it
    trophy::Box Where(const trophy::Layout& a_layout, const trophy::Box& a_box)
    {
        auto b = trophy::Turned(a_box, a_layout.yaw);
        b.x1 += a_layout.piece.across, b.x2 += a_layout.piece.across;
        b.y1 += a_layout.piece.out, b.y2 += a_layout.piece.out;
        b.z1 += a_layout.piece.up, b.z2 += a_layout.piece.up;
        return b;
    }
}

TEST("trophy: every family hangs on the wall or stands on its pedestal, upright, level and where it belongs (DKS-44)")
{
    using trophy::Hang;
    for (const auto& family : forms::kTrophyFamilies) {
        const auto d = trophy::DisplayFor(family.key);
        CHECK(d.box.z2 > d.box.z1 && d.box.y2 > d.box.y1);  // measured
        for (const float aim : { 60.0f, 150.0f, 260.0f }) {
            const auto l = trophy::LayoutFor(family.key, aim);
            const auto at = Where(l, d.box);
            // upright and level: only ever turned about the vertical, by a whole quarter (never tilted or rolled)
            const float quarters = l.yaw / 1.5707963f;
            CHECK(Near(quarters, std::round(quarters), 1e-4f));
            CHECK(Near(at.z2 - at.z1, d.box.z2 - d.box.z1));
            // nothing in the wall
            if (l.hang != Hang::ClubMount) CHECK(at.y1 >= -0.01f);
            // never on the floor: a skull or a mount is well above it, a figure is on its pedestal
            CHECK(at.z1 >= 30.0f);
            switch (l.hang) {
            case Hang::Plaque: {
                // centred on the plaque, its back against the plaque's face, the plaque at least the size it was
                const float halfW = trophy::parts::kPlaqueHalfWidth * l.plaqueScale, halfH = trophy::parts::kPlaqueHalfHeight * l.plaqueScale;
                CHECK(Near((at.x1 + at.x2) / 2, l.plaque.across));
                CHECK(Near((at.z1 + at.z2) / 2, l.plaque.up));
                CHECK(Near(at.y1, trophy::parts::kPlaqueDepth * l.plaqueScale));
                CHECK(l.plaqueScale >= 1.0f);
                // sized to it: the plaque spans at least 80% of the skull's face across or up
                CHECK(2 * halfW >= 0.79f * (at.x2 - at.x1) || 2 * halfH >= 0.79f * (at.z2 - at.z1));
                break;
            }
            case Hang::Plinth: {
                // its feet on the pedestal's top, standing where Hearthfire stands it (its origin on the pedestal's)
                const auto& pedestal = l.large ? trophy::parts::kLargePedestal : trophy::parts::kSmallPedestal;
                CHECK(Near(at.z1, l.stand.up));
                CHECK(Near(l.piece.across, l.stand.across) && Near(l.piece.out, l.stand.out));
                CHECK(Near(l.stand.up, -pedestal.z1));     // the pedestal stands on the floor
                CHECK(l.stand.out + pedestal.y1 >= 0.0f);  // and clear of the wall
                CHECK(Near(l.plaque.across, l.stand.across));  // centred under its plaque
                CHECK(l.plaque.up > l.stand.up + trophy::parts::kPlaqueHalfHeight);
                break;
            }
            case Hang::MaskMount:
                // its back on the pads, its chin on the chin rest, centred
                CHECK(Near(at.y1, trophy::parts::kMaskPadFront));
                CHECK(Near(at.z1, l.stand.up + trophy::parts::kMaskChinTop));
                CHECK(Near((at.x1 + at.x2) / 2, l.stand.across));
                break;
            case Hang::ClubMount: {
                // its length along the wall, its shaft level in both cradles
                CHECK(Near(at.x2 - at.x1, d.box.y2 - d.box.y1));
                CHECK(Near(l.piece.up + trophy::parts::kClubUnderside, l.stand.up + trophy::parts::kCradleSeat));
                CHECK(Near(l.piece.out, trophy::parts::kCradleOut));
                // both cradles hold the shaft, not the butt or the head (the shaft runs from -20 to 85 along it)
                CHECK(d.along - trophy::parts::kCradleAcross >= -20.0f && d.along + trophy::parts::kCradleAcross <= 85.0f);
                break;
            }
            }
        }
    }
    // the dragon's skull faces out: its snout (own +X) points into the room and its jaw stays underneath
    const auto dragon = trophy::Turned({ 0, 0, 0, 1, 0, 0 }, trophy::DisplayFor("dragon").yaw);
    CHECK(Near(dragon.y2, 1.0f, 1e-3f) && Near(dragon.x1, 0, 1e-3f) && Near(dragon.x2, 0, 1e-3f));
    CHECK(trophy::DisplayFor("dragon").hang == trophy::Hang::Plaque && trophy::DisplayFor("mammoth").hang == trophy::Hang::Plaque);
    CHECK(trophy::DisplayFor("bear").hang == trophy::Hang::Plinth);
}

TEST("trophy: first of a family, then only higher, legendary or a record")
{
    trophy::Table t;
    CHECK(t.Judge({ "troll", "Troll", "Troll", 14 }) == "first");
    CHECK(t.Judge({ "troll", "Troll", "Troll", 12 }).empty());
    CHECK(t.Judge({ "troll", "Troll", "Troll", 14 }).empty());  // the same level isn't higher
    CHECK(t.Judge({ "troll", "Frost Troll", "Troll", 20 }) == "higher");
    CHECK(t.Best("troll") == 20);
    CHECK(t.Judge({ "troll", "Legendary Troll", "Troll", 5, true }) == "legendary");
    CHECK(t.Judge({ "troll", "Troll", "Troll", 6, false, true }) == "biggestHit");
    CHECK(t.Judge({ "", "Bandit", "Nord", 30 }).empty());  // not a trophy family
    CHECK(t.Judge({ "mudcrab", "Mudcrab", "Mudcrab", 1 }) == "first");
}

TEST("trophy: a summon, a thrall or a reanimated corpse is never a trophy, nor counts towards the best (DKS-47)")
{
    trophy::Table t;
    trophy::Kill  wolf{ "wolf", "Wolf", "Wolf", 9 };
    wolf.raised = true;
    CHECK(t.Judge(wolf).empty());
    CHECK(t.Best("wolf") == 0);
    wolf.legendary = true;
    CHECK(t.Judge(wolf).empty());
    wolf.raised = false;
    wolf.legendary = false;
    CHECK(t.Judge(wolf) == "first");
}

TEST("trophy: the Bestiary seeds a family, so an old save's first troll isn't news")
{
    trophy::Table t;
    t.Seed("troll", 30);
    t.Seed("troll", 10);  // never lowered
    CHECK(t.Best("troll") == 30);
    CHECK(t.Judge({ "troll", "Troll", "Troll", 25 }).empty());
    CHECK(t.Judge({ "troll", "Troll", "Troll", 31 }) == "higher");
}

TEST("trophy: records keep the story and where they hang, and round-trip")
{
    trophy::Table t;
    t.Judge({ "frostTroll", "Frost Troll", "Troll", 38 });
    auto& r = t.Add({ .family = "frostTroll", .name = "Frost Troll", .race = "Troll", .level = 38, .place = "Ironbind Barrow", .cell = "Skyrim.esm|0x1",
        .days = 62.5, .reason = "first", .blow = "Ebony Sword", .damageTaken = 412.5, .hitsTaken = 9, .fightSeconds = 41.2 });
    CHECK(r.id == 1 && !r.Mounted());
    r.home = "Breezehome";
    r.plaque = 7;
    r.piece = 8;
    t.Add({ .family = "dragonPriest", .name = "Hevnoraak", .mask = "Skyrim.esm|0x61CC1" });
    trophy::Table back;
    CHECK(back.Read(t.Write(), trophy::Table::kVersion));
    CHECK(back.All().size() == 2 && back.Best("frostTroll") == 38);
    const auto* a = back.Find(1);
    CHECK(a && a->Mounted() && a->home == "Breezehome" && a->blow == "Ebony Sword" && a->fightSeconds == 41.2 && a->hitsTaken == 9);
    CHECK(back.ByPlaced(8) && back.ByPlaced(8)->id == 1 && !back.ByPlaced(0));
    CHECK(back.Find(2) && back.Find(2)->mask == "Skyrim.esm|0x61CC1");
    CHECK(back.Add({ .family = "wolf" }).id == 3);  // ids keep growing after a load
    CHECK(!back.Read(t.Write(), trophy::Table::kVersion + 1));
}
