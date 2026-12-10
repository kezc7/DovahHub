#include <algorithm>
#include <string>
#include <vector>

#include "Harness.h"
#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Drawn.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    std::vector<std::uint8_t> Grid(std::initializer_list<std::pair<int, int>> a_cells)
    {
        std::vector<std::uint8_t> bits(kDrawnBytes);
        for (const auto& [x, y] : a_cells) SetDrawnCell(bits, x, y, true);
        return bits;
    }

    std::size_t Count(const std::string& a_text, char a_c) { return static_cast<std::size_t>(std::ranges::count(a_text, a_c)); }

    // a ring: a 10 x 10 square with a 4 x 4 hole
    std::vector<std::uint8_t> Ring()
    {
        std::vector<std::uint8_t> bits(kDrawnBytes);
        for (int y = 10; y < 20; ++y)
            for (int x = 10; x < 20; ++x)
                if (!(x >= 13 && x < 17 && y >= 13 && y < 17)) SetDrawnCell(bits, x, y, true);
        return bits;
    }
}

TEST("drawn: cells set and read back, row by row from the top, the leftmost in a byte's highest bit (DHR-23)")
{
    auto bits = Grid({ { 0, 0 }, { 31, 31 }, { 9, 2 } });
    CHECK(bits[0] == 0x80 && bits[127] == 0x01 && DrawnCell(bits, 9, 2) && !DrawnCell(bits, 8, 2));
    CHECK(!DrawnCell(bits, -1, 0) && !DrawnCell(bits, 32, 0) && DrawnValid(bits));
    SetDrawnCell(bits, 0, 0, false);
    CHECK(!DrawnCell(bits, 0, 0) && bits[0] == 0);
    CHECK(!DrawnValid(std::vector<std::uint8_t>(kDrawnBytes)) && !DrawnValid(std::vector<std::uint8_t>(10, 0xFF)));
    // hex, as the JSON keeps it
    CHECK(DrawnHex(bits).size() == 256 && DrawnFromHex(DrawnHex(bits)) == std::optional(bits));
    CHECK(!DrawnFromHex("00") && !DrawnFromHex(std::string(256, 'x')));
}

TEST("drawn: traced into smooth closed outlines, one per shape and one per hole, fitted in the box (DHR-23)")
{
    // one cell: one loop of four rounded corners, filling the box
    const auto one = TraceDrawn(Grid({ { 5, 5 } }));
    CHECK(Count(one, 'M') == 1 && Count(one, 'Z') == 1 && Count(one, 'Q') == 4);
    CHECK(one.find("M4 50Q4 4 50 4") != std::string::npos);  // fitted: the square spans 4 to 96
    // a ring: the outside and the hole
    const auto ring = TraceDrawn(Ring());
    CHECK(Count(ring, 'M') == 2 && Count(ring, 'Z') == 2);
    // two cells touching only at a corner stay two shapes
    CHECK(Count(TraceDrawn(Grid({ { 3, 3 }, { 4, 4 } })), 'M') == 2);
    // a straight bar has only its four corners, however long
    CHECK(Count(TraceDrawn(Grid({ { 2, 9 }, { 3, 9 }, { 4, 9 }, { 5, 9 }, { 6, 9 } })), 'Q') == 4);
    // nothing drawn, nothing traced
    CHECK(TraceDrawn(std::vector<std::uint8_t>(kDrawnBytes)).empty());
}

TEST("drawn: a drawn charge goes through JSON and share codes, is named in the blazon, and drawn (DHR-23)")
{
    Arms a;
    a.tinctures = { Tincture::Azure, Tincture::Argent };
    ChargeGroup g{ Charge::Wolf, Tincture::Or };
    g.drawn = Ring();
    g.armed = Tincture::Gules;  // nothing a built-in charge has
    a.groups.push_back(g);
    Normalise(a);
    CHECK(a.groups[0].charge == Charge::Tower && !a.groups[0].armed && Structure(a).empty());
    const auto json = ToJson(a).Dump();
    CHECK(json.find(R"("id":"drawn")") != std::string::npos && FromJson(json) == a);
    CHECK(Decode(Encode(a)) == a);
    CHECK(Blazon(a) == "Azure, a device of my own Or");
    // the blazon can't carry a drawing: typed back, it isn't read
    CHECK(!ParseBlazon(Blazon(a), a.shape).arms);
    // two drawings, on the field and on a chief, still fit a share code
    Arms two = a;
    two.ordinaries.push_back({ OrdinaryType::Chief, Tincture::Argent });
    ChargeGroup top{ Charge::Wolf, Tincture::Sable };
    top.drawn = Grid({ { 1, 1 }, { 2, 2 } });
    top.place = Place::OnChief;
    two.groups.push_back(top);
    Normalise(two);
    CHECK(Structure(two).empty() && Decode(Encode(two)) == two && Encode(two).size() <= 800);
    // drawn: its traced path in the defs, filled like any charge
    const auto svg = RenderSvg(a, { "w", 0, Finish::Flat });
    CHECK(svg.find("id=\"wwff\"") != std::string::npos && svg.find(TraceDrawn(Ring()).substr(0, 20)) != std::string::npos);
    // a drawing without a cell, or with a pack's charge too, isn't well-formed
    Arms bad = a;
    bad.groups[0].drawn.assign(kDrawnBytes, 0);
    CHECK(Structure(bad) == std::vector<std::string>{ "drawn" });
    CHECK(!FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"drawn","drawn":"00","tincture":"or","count":1}]})"));
    // older arms keep their codes
    Arms plain;
    plain.groups.push_back({ Charge::Wolf, Tincture::Or });
    CHECK(Decode(Encode(plain)) == plain && ToJson(plain).Dump().find("drawn") == std::string::npos);
}
