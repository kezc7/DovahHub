// DHR-40: charges on the heraldic arms placed by hand, as nudges from where their arrangement puts them.
#include <cmath>
#include <cstdio>
#include <string>

#include "Harness.h"
#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Banner.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    Arms ArmsOf(const char* a_json) { return *FromJson(*json::Parse(a_json)); }

    constexpr const char* kThree = R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"chief","tincture":"or"}],
        "charges":[{"id":"wolf","tincture":"argent","count":3,"arrangement":"threeTwoAndOne","place":"field"},
                   {"id":"crown","tincture":"gules","count":3,"place":"onChief"}]})";
}

TEST("placed: charges move and size from their arrangement's places, and the blazon is the same")
{
    const auto plain = ArmsOf(kThree);
    auto       moved = plain;
    moved.groups[0].placed = { { 0, 0, 100 }, { 10, -6, 100 }, { -4, 12, 140 } };
    Normalise(moved);
    CHECK(moved.groups[0].placed.size() == 3);
    const auto before = ChargeSpots(plain, Place::Field), after = ChargeSpots(moved, Place::Field);
    CHECK(before.size() == 3 && after.size() == 3);
    CHECK(after[0].x == before[0].x && after[0].y == before[0].y);
    CHECK(after[1].x == before[1].x + 10 && after[1].y == before[1].y - 6);
    CHECK(after[2].size > before[2].size * 1.39 && after[2].size < before[2].size * 1.41);
    CHECK(ChargeSpots(moved, Place::OnChief)[0].x == ChargeSpots(plain, Place::OnChief)[0].x);  // the chief's group is its own
    CHECK(Blazon(moved) == Blazon(plain));
}

TEST("placed: placements that don't fit the count or move nothing are dropped, the rest clamped")
{
    auto a = ArmsOf(kThree);
    a.groups[0].placed = { { 5, 5, 100 } };  // one for three charges
    Normalise(a);
    CHECK(a.groups[0].placed.empty());
    a.groups[0].placed = { {}, {}, {} };
    Normalise(a);
    CHECK(a.groups[0].placed.empty());
    a.groups[0].placed = { { 999, -999, 5 }, {}, { 0, 0, 999 } };
    Normalise(a);
    CHECK(a.groups[0].placed[0] == (Placed{ Placed::kMaxShift, -Placed::kMaxShift, Placed::kMinSize }));
    CHECK(a.groups[0].placed[2].size == Placed::kMaxSize);
    // a new count drops them (a roll or a pick changes the arrangement's places)
    a.groups[0].count = 2;
    a.groups[0].arrangement = Arrangement::Two;
    Normalise(a);
    CHECK(a.groups[0].placed.empty());
}

TEST("placed: JSON and share codes carry them; arms without them keep the codes they had")
{
    const auto plain = ArmsOf(kThree);
    const auto plainCode = Encode(plain);
    CHECK(codes::FromB64(plainCode.substr(4))->at(0) == 2);  // format 2, as before
    // the pinned codes from earlier versions still read
    CHECK(Decode("DH2-AgABAgADBAEAAAcDAgH-AwAACgUDBAHs").has_value());
    CHECK(Decode("DH2-AgAAA_8BAQAAZA").has_value());
    auto moved = plain;
    moved.groups[0].placed = { { -20, 3, 90 }, { 20, 3, 90 }, { 0, -15, 160 } };
    moved.groups[1].placed = { { 0, 2, 100 }, { 0, -2, 100 }, { 0, 2, 100 } };
    Normalise(moved);
    const auto j = ToJson(moved);
    CHECK(j["charges"][0]["placed"][2]["size"].AsNumber() == 160);
    CHECK(j["charges"][0]["placed"][0]["x"].AsNumber() == -20);
    CHECK(FromJson(j) == moved);
    const auto code = Encode(moved);
    CHECK(codes::FromB64(code.substr(4))->at(0) == 4);
    CHECK(Decode(code) == moved);
    std::printf("  placed code: %zu characters\n", code.size());
    CHECK(code.size() <= 128);
    // damage is refused
    std::string bad = code;
    bad[12] = bad[12] == 'A' ? 'B' : 'A';
    CHECK(!Decode(bad));
    // a group with no placements in a placed code
    auto half = plain;
    half.groups[1].placed = { { 0, 4, 100 }, { 0, 0, 100 }, { 0, 4, 100 } };
    Normalise(half);
    CHECK(Decode(Encode(half)) == half);
    // a placed group with lines too
    auto lined = moved;
    lined.ordinaries[0].line = Line::Embattled;
    CHECK(Decode(Encode(lined)) == lined);
    // bad JSON is refused
    CHECK(!FromJson(*json::Parse(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"wolf","tincture":"argent","placed":"here"}]})")));
}

TEST("placed: the main view groups each charge for dragging; thumbnails are drawn as before")
{
    auto a = ArmsOf(kThree);
    a.groups[0].placed = { { 0, 0, 100 }, { 0, 0, 100 }, { 0, 30, 100 } };
    Normalise(a);
    RenderOptions page{ "dhr-main-", 0, Finish::EnamelPaint, true };
    page.spots = true;
    const auto large = RenderSvg(a, page);
    for (const char* spot : { "F0", "F1", "F2", "C0", "C1", "C2" }) CHECK(large.find(std::string("data-spot=\"") + spot + "\"") != std::string::npos);
    // F2 moved 30 down from where the unplaced arms have it; F0 didn't move
    const auto group = [](const std::string& a_svg, const char* a_spot) {
        const auto at = a_svg.find(std::string("<g data-spot=\"") + a_spot + "\"");
        return at == std::string::npos ? std::string() : a_svg.substr(at, a_svg.find('>', at) - at);
    };
    const auto unplaced = RenderSvg(ArmsOf(kThree), page);
    CHECK(group(large, "F0") == group(unplaced, "F0") && !group(large, "F0").empty());
    CHECK(group(large, "F2") != group(unplaced, "F2"));
    const auto spots = ChargeSpots(a, Place::Field);
    // without the option (thumbnails, the large view anywhere else), no groups
    CHECK(RenderSvg(a, { "t", 0 }).find("data-spot") == std::string::npos);
    CHECK(RenderSvg(a, { "dhr-main-", 0, Finish::EnamelPaint, true }).find("data-spot") == std::string::npos);
    // a banner made from placed arms puts the layers where the charges are
    const auto b = BannerFromArms(a);
    bool found = false;
    for (const auto& l : b.layers)
        if (!l.isShape && l.charge == Charge::Wolf && l.y2 == static_cast<int>(std::lround(spots[2].y * 2))) found = true;
    CHECK(found);
}
