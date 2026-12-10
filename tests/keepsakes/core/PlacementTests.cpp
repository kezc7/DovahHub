#include "Harness.h"

#include <cmath>
#include <optional>

#include "core/CoSave.h"
#include "core/Wall.h"

using namespace keepsakes;

namespace
{
    bool Near(float a, float b, float e = 1e-3f) { return std::abs(a - b) < e; }
}

TEST("wall: the object faces out of the wall, a little off it")
{
    const wall::Rules rules;
    std::string       why;
    // a wall facing +Y (the viewer is to the north)
    auto p = wall::OnWall({ { 100, 200, 150 }, { 0, 1, 0 } }, 50, rules, &why);
    CHECK(p && why.empty());
    CHECK(Near(p->heading, 0));
    CHECK(Near(p->position.x, 100) && Near(p->position.y, 200 + rules.standOff) && Near(p->position.z, 150));
    // facing +X: heading a quarter turn (the game's +Y turned to (sin z, cos z) = (1, 0))
    p = wall::OnWall({ { 0, 0, 120 }, { 1, 0, 0 } }, 0, rules);
    CHECK(p && Near(p->heading, 1.5707963f));
    CHECK(Near(std::sin(p->heading), 1) && Near(std::cos(p->heading), 0));
    // facing -Y: half a turn
    p = wall::OnWall({ { 0, 0, 120 }, { 0, -1, 0 } }, 0, rules);
    CHECK(p && Near(p->heading, 3.1415927f));
}

TEST("wall: a leaning wall still gives an upright object")
{
    auto p = wall::OnWall({ { 0, 0, 120 }, { 0, 0.95f, 0.2f } }, 0, {});
    CHECK(p && Near(p->heading, 0));
    CHECK(Near(p->position.y, 0.5f));
}

TEST("wall: floors, ceilings and nothing are refused, with the reason")
{
    std::string why;
    CHECK(!wall::OnWall({ { 0, 0, 0 }, { 0, 0, 1 } }, 0, {}, &why) && why == "a floor, not a wall");
    CHECK(!wall::OnWall({ { 0, 0, 300 }, { 0, 0.3f, -0.9f } }, 0, {}, &why) && why == "a ceiling, not a wall");
    CHECK(!wall::OnWall({ { 0, 0, 0 }, { 0, 0, 0 } }, 0, {}, &why) && why == "no surface");
}

TEST("wall: the height stays within reach of the player's feet")
{
    const wall::Rules rules;
    auto              low = wall::OnWall({ { 0, 0, 10 }, { 0, 1, 0 } }, 0, rules);
    auto              high = wall::OnWall({ { 0, 0, 900 }, { 0, 1, 0 } }, 0, rules);
    auto              mid = wall::OnWall({ { 0, 0, 1130 }, { 0, 1, 0 } }, 1000, rules);
    CHECK(low && Near(low->position.z, rules.minAbove));
    CHECK(high && Near(high->position.z, rules.maxAbove));
    CHECK(mid && Near(mid->position.z, 1130));
}

TEST("wall: the mailbox sits where the ray met the wall, or is refused (DKS-34)")
{
    wall::Rules rules;
    rules.clampHeight = false;
    rules.minAbove = 90.0f;
    rules.maxAbove = 200.0f;
    std::string why;
    auto        p = wall::OnWall({ { 0, 0, 150 }, { 0, 1, 0 } }, 0, rules, &why);
    CHECK(p && Near(p->position.z, 150) && Near(p->position.y, rules.standOff));  // flush where it was aimed
    CHECK(!wall::OnWall({ { 0, 0, 40 }, { 0, 1, 0 } }, 0, rules, &why) && why == "too low");     // never slid up the wall
    CHECK(!wall::OnWall({ { 0, 0, 260 }, { 0, 1, 0 } }, 0, rules, &why) && why == "too high");
    rules.clampHeight = true;  // a trophy's plaque still goes to the nearest height it can take
    p = wall::OnWall({ { 0, 0, 40 }, { 0, 1, 0 } }, 0, rules);
    CHECK(p && Near(p->position.z, 90));
}

TEST("wall: the corners lie across the wall and up and down from the origin (DKS-34)")
{
    wall::Rules rules;
    rules.halfWidth = 13.0f;
    rules.halfHeight = 19.0f;
    const auto c = wall::Corners({ { 100, 200, 150 }, 0.0f }, rules);  // facing +Y: across is X
    CHECK(Near(c[0].x, 87) && Near(c[1].x, 113) && Near(c[0].y, 200) && Near(c[3].y, 200));
    CHECK(Near(c[0].z, 131) && Near(c[2].z, 169));
    const auto q = wall::Corners({ { 0, 0, 0 }, 1.5707963f }, rules);  // facing +X: across is Y
    CHECK(Near(q[0].x, 0, 1e-3f) && Near(std::abs(q[0].y), 13, 1e-3f) && Near(q[0].y, -q[1].y, 1e-3f));
}

TEST("wall: a mailbox needs flat wall under all its corners (DKS-34)")
{
    wall::Rules rules;
    const wall::Hit centre{ { 0, 0, 150 }, { 0, 1, 0 } };
    const auto      at = [](float x, float y, float z, float ny = 1, float nz = 0) { return std::optional<wall::Hit>(wall::Hit{ { x, y, z }, { 0, ny, nz } }); };
    std::string     why;
    CHECK(wall::Flush(centre, { at(-13, 0, 131), at(13, 0, 131), at(-13, 0, 169), at(13, 1.5f, 169) }, rules, &why) && why.empty());
    CHECK(!wall::Flush(centre, { at(-13, 0, 131), at(13, 0, 131), at(-13, 0, 169), std::nullopt }, rules, &why) &&
          why == "the wall doesn't reach its edge");
    CHECK(!wall::Flush(centre, { at(-13, 0, 131), at(13, 12, 131), at(-13, 0, 169), at(13, 0, 169) }, rules, &why) &&
          why == "something stands out of the wall there");  // a beam or a door frame
    CHECK(!wall::Flush(centre, { at(-13, -20, 131), at(13, 0, 131), at(-13, 0, 169), at(13, 0, 169) }, rules, &why) &&
          why == "the wall falls away there");               // the corner of the house
    CHECK(!wall::Flush(centre, { at(-13, 0, 131), at(13, 0, 131), at(-13, 0, 169), at(13, 0, 169, 0.5f, 0.86f) }, rules, &why) &&
          why == "the wall bends there");
}

TEST("co-save: placed objects round-trip, ids keep growing")
{
    cosave::PlacedTable t;
    const auto          a = t.Add({ .kind = cosave::Kind::Plaque, .ref = 0xFF000801, .owner = 3, .cell = "Skyrim.esm|0x165A7", .x = 1, .y = 2, .z = 3, .heading = 0.5f });
    const auto          b = t.Add({ .kind = cosave::Kind::Trophy, .ref = 0xFF000802, .owner = 3, .cell = "Skyrim.esm|0x165A7" });
    CHECK(a == 1 && b == 2);
    CHECK(t.Remove(a) && !t.Remove(a));
    const auto c = t.Add({ .kind = cosave::Kind::Poster, .ref = 0xFF000900, .owner = 7, .cell = "Skyrim.esm|0x16BDF" });
    CHECK(c == 3);  // never reused
    const auto back = cosave::PlacedTable::Read(t.Write(), cosave::PlacedTable::kVersion);
    CHECK(back.has_value());
    if (!back) return;
    CHECK(back->nextId == 4 && back->items.size() == 2);
    CHECK(back->FindRef(0xFF000900) && back->FindRef(0xFF000900)->owner == 7);
    CHECK(back->Find(2) && back->Find(2)->kind == cosave::Kind::Trophy && back->Find(2)->cell == "Skyrim.esm|0x165A7");
    CHECK(back->OwnedBy(3).size() == 1);
    CHECK(!back->FindRef(0));
}

TEST("co-save: a newer version, broken bytes or nonsense are refused, not misread")
{
    cosave::PlacedTable t;
    t.Add({ .kind = cosave::Kind::Plaque, .cell = "x" });
    auto bytes = t.Write();
    CHECK(!cosave::PlacedTable::Read(bytes, cosave::PlacedTable::kVersion + 1));
    CHECK(!cosave::PlacedTable::Read(bytes, 0));
    bytes.pop_back();
    CHECK(!cosave::PlacedTable::Read(bytes, cosave::PlacedTable::kVersion));
    CHECK(!cosave::PlacedTable::Read({}, cosave::PlacedTable::kVersion));
    CHECK(cosave::PlacedTable::Read(cosave::PlacedTable{}.Write(), 1).has_value());
}

TEST("co-save: strings keep whole characters and doubles keep every bit")
{
    cosave::Writer w;
    w.Str("Ysolda \xe2\x80\x94 Whiterun");
    w.F64(42.123456789012);
    std::string s;
    double      d = 0;
    cosave::Reader r(w.Bytes());
    CHECK(r.Str(s) && s == "Ysolda \xe2\x80\x94 Whiterun");
    CHECK(r.F64(d) && d == 42.123456789012);
    CHECK(r.AtEnd() && !r.Failed());
    std::uint32_t extra;
    CHECK(!r.U32(extra) && r.Failed());
}

TEST("co-save: only references the game made count as ours to dress, hold or sweep (DKS-39)")
{
    CHECK(cosave::IsMadeRef(0xFF000801) && cosave::IsMadeRef(0xFFFFFFFF));
    CHECK(!cosave::IsMadeRef(0x00012E49) && !cosave::IsMadeRef(0xFE000806) && !cosave::IsMadeRef(0x0A000806) && !cosave::IsMadeRef(0));
}

TEST("co-save: the placing preview a save kept round-trips, and only a stray one is removed (DKS-39)")
{
    const auto back = cosave::PreviewRecord::Read(cosave::PreviewRecord::Write(0xFF00A123), cosave::PreviewRecord::kVersion);
    CHECK(back && *back == 0xFF00A123);
    CHECK(cosave::PreviewRecord::Read(cosave::PreviewRecord::Write(0), 1) == std::optional<std::uint32_t>(0u));
    CHECK(!cosave::PreviewRecord::Read(cosave::PreviewRecord::Write(1), cosave::PreviewRecord::kVersion + 1));
    CHECK(!cosave::PreviewRecord::Read(cosave::PreviewRecord::Write(1), 0));
    CHECK(!cosave::PreviewRecord::Read({ 1, 2, 3 }, 1));

    cosave::PlacedTable placed;
    placed.Add({ .kind = cosave::Kind::Mailbox, .ref = 0xFF000900, .cell = "x" });
    // a quicksave while placing, loaded: the preview is the save's own leftover
    CHECK(cosave::IsStrayPreview(placed, 0xFF00A123, true, false));
    // never: no preview kept, a plugin's reference, another form, while placing, or a hung mailbox
    CHECK(!cosave::IsStrayPreview(placed, 0, true, false));
    CHECK(!cosave::IsStrayPreview(placed, 0x0003D2B1, true, false));
    CHECK(!cosave::IsStrayPreview(placed, 0xFF00A123, false, false));
    CHECK(!cosave::IsStrayPreview(placed, 0xFF00A123, true, true));
    CHECK(!cosave::IsStrayPreview(placed, 0xFF000900, true, false));
}
