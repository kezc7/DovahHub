#include <cmath>
#include <set>
#include <string>

#include "Harness.h"
#include "core/heraldry/Generator.h"
#include "core/heraldry/ShareCode.h"

using namespace dovah::heraldry;

TEST("generator: hash and random numbers match the page's reference generator")
{
    // values from arms.js (H.hash, H.rng) in Node
    CHECK(Hash("abc") == 440920331u);
    CHECK(Hash("Ysolda|nord") == 3216833734u);
    CHECK(Hash("caf\xc3\xa9") == 856211068u);
    CHECK(Hash("\xf0\x9f\x98\x80") == 3409036472u);
    Random r("rule");
    CHECK(std::fabs(r.Next() - 0.023455985356122) < 1e-12);
    CHECK(std::fabs(r.Next() - 0.474070250522345) < 1e-12);
    CHECK(std::fabs(r.Next() - 0.940547621110454) < 1e-12);
}

TEST("generator: 10,000 rolls follow the rule of tincture and use every part")
{
    Random                      r("rule");
    std::set<int>               shapes, divisions, ordinaries, charges;
    int                         withChief = 0, onChief = 0, counterchanged = 0;
    for (int i = 0; i < 10000; ++i) {
        const auto a = Roll(r, Arms{}, Locks{});
        CHECK(Structure(a).empty());
        CHECK(Problems(a).empty());
        shapes.insert(static_cast<int>(a.shape));
        divisions.insert(static_cast<int>(a.division));
        for (const auto& o : a.ordinaries) ordinaries.insert(static_cast<int>(o.type));
        for (const auto& g : a.groups) {
            charges.insert(static_cast<int>(g.charge));
            if (g.place == Place::OnChief) ++onChief;
            if (g.counterchanged) ++counterchanged;
        }
        if (a.Find(OrdinaryType::Chief)) ++withChief;
    }
    CHECK(shapes.size() == static_cast<std::size_t>(Shape::kCount));
    // every part rolls but those DHR-17 added, which are never rolled, so seeded and rolled arms stay as they were
    CHECK(divisions.size() == static_cast<std::size_t>(Division::Chequy) + 1);
    CHECK(ordinaries.size() == static_cast<std::size_t>(OrdinaryType::Bordure) + 1);
    CHECK(charges.size() == static_cast<std::size_t>(Charge::Elk));  // DHR-50: the limbs-only beasts are chosen, never rolled
    CHECK(withChief > 500 && onChief > 100 && counterchanged > 300);
}

TEST("generator: locked parts survive a roll")
{
    Random r("locks");
    Arms   start;
    start.shape = Shape::Round;
    start.division = Division::PerBend;
    start.tinctures = { Tincture::Sable, Tincture::Or };
    start.ordinaries = { { OrdinaryType::Bordure, Tincture::Gules } };
    start.groups = { { Charge::Wolf, Tincture::Argent, false, 1, Arrangement::Single, Place::Field } };
    for (int i = 0; i < 300; ++i) {
        Locks l1;
        l1.shape = l1.fieldCharges = true;
        const auto a = Roll(r, start, l1);
        CHECK(a.shape == Shape::Round);
        CHECK(a.Group(Place::Field) && a.Group(Place::Field)->charge == Charge::Wolf && a.Group(Place::Field)->tincture == Tincture::Argent);
        CHECK(Follows(a));
        Locks l2;
        l2.field = l2.tinctures = l2.ordinaries = true;
        const auto b = Roll(r, start, l2);
        CHECK(b.division == Division::PerBend);
        CHECK(b.tinctures == start.tinctures);
        CHECK(b.ordinaries == start.ordinaries);
        CHECK(Follows(b));
    }
}

TEST("generator: locks that break the rule are kept, and Problems() says so")
{
    Arms start;
    start.tinctures = { Tincture::Or, Tincture::Azure };
    start.groups = { { Charge::Sun, Tincture::Argent, false, 1, Arrangement::Single, Place::Field } };
    Locks l;
    l.field = l.tinctures = l.fieldCharges = l.ordinaries = true;
    Random     r("bad");
    const auto a = Roll(r, start, l);
    CHECK(a.Group(Place::Field)->tincture == Tincture::Argent);
    CHECK(!Problems(a).empty());
}

TEST("generator: seeded arms follow the character and never change on reload")
{
    const Character who{ "Ysolda", "Skyrim.esm|0x13746", "warrior", "save1" };
    CHECK(Seeded(who) == Seeded(who));
    CHECK(!(Seeded(who) == Seeded({ "Ysolda", "Skyrim.esm|0x13746", "warrior", "save2" })));
    int nordColours = 0;
    for (int i = 0; i < 200; ++i) {
        const auto a = Seeded({ "N" + std::to_string(i), "nord", "steed", "s" });
        CHECK(a.Group(Place::Field) && a.Group(Place::Field)->charge == Charge::Horse);
        CHECK(Follows(a));
        if (a.tinctures[0] == Tincture::Azure || a.tinctures[0] == Tincture::Argent || (a.division != Division::Plain && (a.tinctures[1] == Tincture::Azure || a.tinctures[1] == Tincture::Argent))) ++nordColours;
    }
    CHECK(nordColours > 140);
    // no stone yet: a family from the race; an unknown race still gets good arms with a charge
    const auto khajiit = Seeded({ "K", "khajiit", "", "x" });
    CHECK(khajiit.Group(Place::Field) && (khajiit.Group(Place::Field)->charge == Charge::SabreCat || khajiit.Group(Place::Field)->charge == Charge::Moon));
    const auto odd = Seeded({ "Odd", "MyRaces.esp|0x800", "MyStones.esp|0x801", "x" });
    CHECK(odd.Group(Place::Field) != nullptr);
    CHECK(Follows(odd));
    // the dragon is earned: no stone gives it
    for (const auto* stone : { "warrior", "mage", "thief", "lord", "lady", "steed", "lover", "atronach", "apprentice", "ritual", "serpent", "shadow", "tower" })
        for (int i = 0; i < 20; ++i) CHECK(Seeded({ "D" + std::to_string(i), "nord", stone, "x" }).Group(Place::Field)->charge != Charge::Dragon);
}

TEST("generator: the standing stones' spells from Skyrim.esm pick their families")
{
    CHECK(StoneOfSpell("Skyrim.esm|0xE5F4C") == "warrior");
    CHECK(StoneOfSpell("Skyrim.esm|0xE7328") == "tower");
    CHECK(StoneOfSpell("Skyrim.esm|0xE5F5E") == "steed");
    CHECK(StoneOfSpell("Skyrim.esm|0x12FCD").empty());  // any other spell
    CHECK(StoneOfSpell("Dawnguard.esm|0xE5F4C").empty());
    // a seeded Nord who took the Steed Stone (as the DLL would pass it) gets horses
    const auto a = Seeded({ "Ysolda", "Skyrim.esm|0x13746", std::string(StoneOfSpell("Skyrim.esm|0xE5F5E")), "x" });
    CHECK(a.Group(Place::Field)->charge == Charge::Horse);
}

TEST("share codes: round trip and refuse damage")
{
    Random r("codes");
    for (int i = 0; i < 5000; ++i) {
        const auto a = Roll(r, Arms{}, Locks{});
        const auto code = Encode(a);
        CHECK(code.starts_with("DH2-"));
        const auto back = Decode(code);
        CHECK(back.has_value() && *back == a);
        CHECK(Decode("  dh2-" + code.substr(4) + "\n") == back);
    }
    Arms a;
    a.groups = { { Charge::Dragon, Tincture::Or, false, 1, Arrangement::Single, Place::Field } };
    const auto code = Encode(a);
    std::string flipped = code;
    flipped[6] = flipped[6] == 'A' ? 'B' : 'A';
    CHECK(!Decode(flipped));
    CHECK(!Decode(code.substr(0, code.size() - 1)));
    CHECK(!Decode("DH2-!!!!!!!!!!!!"));
    CHECK(!Decode(""));
    CHECK(!Decode("DH1-AQAAAQSL_wD_EA"));
}
