#include "Harness.h"

#include "core/GameDate.h"
#include "core/Localization.h"
#include "core/Spots.h"

using namespace keepsakes;
using spots::Show;
using bounty::Tier;

TEST("spots: the shipped file parses, broken entries are skipped")
{
    const char* json = R"({"version":1,"spots":[
        {"hold":"Rift","kind":"inn","world":"Skyrim.esm|0x16BB4","x":173322,"y":-95222,"z":11136,"heading":45,"approx":true},
        {"hold":"Rift","kind":"gate","world":"Skyrim.esm|0x16BB4","x":"nope","y":0,"z":0},
        {"kind":"inn","world":"Skyrim.esm|0x3C","x":1,"y":2,"z":3},
        {"hold":"Pale","kind":"marked","cell":"Skyrim.esm|0x13A7F","x":10,"y":20,"z":30,"heading":90,"approx":false}]})";
    std::string why;
    const auto  list = spots::Parse(json, &why);
    CHECK(why.empty() && list.size() == 2);
    CHECK(list[0].hold == "Rift" && list[0].approx && list[0].heading == 45);
    CHECK(list[1].hold == "Pale" && !list[1].approx && list[1].cell == "Skyrim.esm|0x13A7F");
    CHECK(spots::Parse("{\"version\":2,\"spots\":[]}", &why).empty() && why == "an unknown version");
    CHECK(spots::Parse("nope", &why).empty() && why == "not JSON");
}

TEST("spots: an id is stable and survives a tiny nudge, the number is never 0")
{
    spots::Spot a{ "Rift", "inn", "Skyrim.esm|0x16BB4", "", "", 173320, -95224, 11136, 45, true };  // on the 8-unit grid
    auto        b = a;
    b.x += 2;  // within the rounding
    CHECK(a.Id() == b.Id() && a.Number() == b.Number() && a.Number() != 0);
    b.x += 100;
    CHECK(a.Number() != b.Number());
}

TEST("spots: a marked spot is added to the marked file, which parses back")
{
    spots::Spot s{ "Whiterun", "marked", "Skyrim.esm|0x1A26F", "", "", 100.04f, 200, 300, 270, false };
    auto        text = spots::AppendMarked("", s);
    text = spots::AppendMarked(text, s);
    const auto back = spots::Parse(text);
    CHECK(back.size() == 2 && back[1].hold == "Whiterun" && !back[1].approx && back[1].kind == "marked" && back[1].heading == 270);
}

TEST("spots: what a place shows")
{
    spots::State s;
    CHECK(spots::Want(true, Tier::Wanted, true, s, 10) == Show::Poster);
    CHECK(spots::Want(false, Tier::Wanted, true, s, 10) == Show::Nothing);  // posters off
    CHECK(spots::Want(true, Tier::Wanted, false, s, 10) == Show::Nothing);  // not drawn yet
    s.emptyUntil = 13;
    CHECK(spots::Want(true, Tier::Wanted, true, s, 12) == Show::Nothing);   // torn down: three days of nothing
    CHECK(spots::Want(true, Tier::Wanted, true, s, 13) == Show::Poster);
    // the bounty clears: torn for a day, then gone
    s.tornSince = 20;
    CHECK(spots::Want(true, Tier::None, true, s, 20.5) == Show::Torn);
    CHECK(spots::Want(true, Tier::None, true, s, 21.0) == Show::Nothing);
    s.tornSince = -1;
    CHECK(spots::Want(true, Tier::None, true, s, 20.5) == Show::Nothing);  // never posted here
    s.unusable = true;
    CHECK(spots::Want(true, Tier::Wanted, true, s, 30) == Show::Nothing);
}

TEST("spots: states round-trip; unusable is tried again after a load")
{
    spots::Table t;
    auto&        a = t.Get(7);
    a.shown = Show::Torn;
    a.placed = 3;
    a.tornSince = 4.5;
    a.refined = true;
    a.unusable = true;
    a.x = 1, a.y = 2, a.z = 3, a.heading = 1.5f;
    t.Get(9).emptyUntil = 12;
    spots::Table back;
    CHECK(back.Read(t.Write(), spots::Table::kVersion));
    const auto* s = back.Find(7);
    CHECK(s && s->shown == Show::Torn && s->placed == 3 && s->tornSince == 4.5 && s->refined && !s->unusable && s->heading == 1.5f);
    CHECK(back.Find(9) && back.Find(9)->emptyUntil == 12);
    CHECK(!back.Read(t.Write(), spots::Table::kVersion + 1));
}

TEST("spots: keepsake books are handed out, then the oldest the player gave up is reused")
{
    spots::Keepsakes k;
    CHECK(k.FreeBook(3, {}) == 0u);
    k.Put({ 0, "Rift", Tier::Wanted, 1200, 1, 5, "a.png" });
    k.Put({ 1, "Reach", Tier::Murder, 2000, 2, 3, "b.png" });
    k.Put({ 2, "Pale", Tier::DeadOrAlive, 3000, 3, 9, "c.png" });
    CHECK(!k.FreeBook(3, { 0, 1, 2 }));     // all three in the player's pack
    CHECK(k.FreeBook(3, { 0, 2 }) == 1u);   // book 1 left the pack: the oldest free
    CHECK(k.FreeBook(3, {}) == 1u);         // taken on day 3, the oldest
    spots::Keepsakes back;
    CHECK(back.Read(k.Write(), spots::Keepsakes::kVersion));
    CHECK(back.ForBook(1) && back.ForBook(1)->hold == "Reach" && back.ForBook(1)->tier == Tier::Murder && back.ForBook(1)->picture == "b.png");
}

TEST("date: counted on the calendar from today, in words")
{
    const gamedate::Date now{ 201, 7, 17 };  // 17th of Last Seed, 4E 201 (the game's start)
    auto                 d = gamedate::At(5.4, now, 0.3);
    CHECK(d.year == 201 && d.month == 7 && d.day == 22);
    d = gamedate::At(0.3 + 15, now, 0.3);   // into Hearthfire
    CHECK(d.month == 8 && d.day == 1);
    d = gamedate::At(0.3 + 365, now, 0.3);  // a year on
    CHECK(d.year == 202 && d.month == 7 && d.day == 17);
    d = gamedate::At(-0.7, now, 0.3);       // the day before
    CHECK(d.month == 7 && d.day == 16);
    CHECK(gamedate::Words({ 201, 9, 17 }, "en") == "17th of Frostfall");
    CHECK(gamedate::Words({ 201, 9, 1 }, "en") == "1st of Frostfall");
    CHECK(gamedate::Words({ 201, 9, 12 }, "en") == "12th of Frostfall");
    CHECK(gamedate::Words({ 201, 9, 22 }, "en") == "22nd of Frostfall");
    CHECK(gamedate::Words({ 201, 9, 17 }, "de") == "17. Eisherbst");
    CHECK(gamedate::Words({ 201, 9, 17 }, "es") == "17 de Otoño de escarcha");  // the game's own name
    CHECK(gamedate::Words({ 201, 7, 17 }, "fr") == "17 Vifazur");
    for (int m = 0; m < 12; ++m) CHECK(HasKey(gamedate::MonthKey(m)));
}
