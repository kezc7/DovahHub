// DHR-18: charges in bend, in orle and semé. Each draws, is blazoned, goes through JSON and share codes, and older
// codes and rolls stay as they were.
#include <algorithm>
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
    std::optional<Arms> Parse(const std::string& a_json)
    {
        const auto parsed = json::Parse(a_json);
        return parsed ? FromJson(*parsed) : std::nullopt;
    }

    std::string Group(const char* a_arrangement, int a_count, const char* a_extra = "")
    {
        return std::string(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]})") + a_extra + R"(,"charges":[{"id":"crown","tincture":"or","count":)" +
               std::to_string(a_count) + R"(,"arrangement":")" + a_arrangement + R"(","place":"field"}]})";
    }

    int Count(const std::string& a_text, const std::string& a_what)
    {
        int n = 0;
        for (auto at = a_text.find(a_what); at != std::string::npos; at = a_text.find(a_what, at + 1)) ++n;
        return n;
    }

    bool Clean(const std::string& a_svg) { return a_svg.starts_with("<svg") && a_svg.find("nan") == std::string::npos && a_svg.find("inf") == std::string::npos; }
}

TEST("arrangements: three in bend and eight in orle draw, blazon and round-trip (DHR-18)")
{
    const struct
    {
        const char* id;
        int         count;
        const char* blazon;
    } kCases[] = {
        { "inBend", 3, "Azure, three crowns in bend Or" },
        { "inOrle", 8, "Azure, eight crowns in orle Or" },
    };
    for (const auto& c : kCases) {
        const auto a = Parse(Group(c.id, c.count));
        CHECK(a.has_value());
        if (!a) continue;
        CHECK(CountOf(a->groups[0].arrangement) == c.count);
        CHECK(Structure(*a).empty() && Problems(*a).empty());
        CHECK(Blazon(*a) == c.blazon);
        const auto back = Decode(Encode(*a));
        CHECK(back && *back == *a);
        RenderOptions o;
        o.id = "a";
        o.spots = true;
        const auto svg = RenderSvg(*a, o);
        CHECK(Clean(svg));
        CHECK(svg.find("data-spot=\"F" + std::to_string(c.count - 1) + "\"") != std::string::npos);
        CHECK(svg.find("data-spot=\"F" + std::to_string(c.count) + "\"") == std::string::npos);
        // every charge keeps a fair size: none squeezed to nothing by the edge
        for (const auto& sp : ChargeSpots(*a, Place::Field)) CHECK(sp.size > 12);
    }
    // eight only in orle: refused elsewhere, in JSON and in a code
    CHECK(!Parse(Group("inFess", 8)));
    CHECK(!Parse(Group("inOrle", 9)));
    CHECK(MaxCount(Arrangement::InOrle) == 8 && MaxCount(Arrangement::InFess) == 4);
    // eight in orle placed by hand: kept through JSON and a code
    auto orle = *Parse(Group("inOrle", 8));
    orle.groups[0].placed.assign(8, Placed{ 3, -2, 110 });
    const auto viaJson = FromJson(ToJson(orle));
    CHECK(viaJson && viaJson->groups[0].placed.size() == 8);
    const auto viaCode = Decode(Encode(orle));
    CHECK(viaCode && *viaCode == orle);
}

TEST("arrangements: semé powders whole charges over the field, clear of a chief and a canton, never placed by hand (DHR-18)")
{
    const auto a = Parse(Group("seme", 1));
    CHECK(a.has_value());
    if (!a) return;
    CHECK(Structure(*a).empty() && Problems(*a).empty());
    CHECK(Blazon(*a) == "Azure, semé of crowns Or");
    const auto back = Decode(Encode(*a));
    CHECK(back && *back == *a);
    const auto spots = ChargeSpots(*a, Place::Field);
    CHECK(spots.size() >= 12);
    // all the same size: none shrunk to squeeze in
    for (const auto& sp : spots) CHECK(sp.size == spots[0].size);
    RenderOptions o;
    o.id = "s";
    o.spots = true;
    const auto svg = RenderSvg(*a, o);
    CHECK(Clean(svg) && svg.find("data-spot") == std::string::npos);
    // a placement on a semé is dropped
    auto placed = *Parse(Group("seme", 1));
    placed.groups[0].placed = { { 10, 0, 100 } };
    Normalise(placed);
    CHECK(placed.groups[0].placed.empty());

    // under a chief and beside a canton: fewer, all below the chief and out of the canton
    const auto b = Parse(Group("seme", 1, R"(,"ordinaries":[{"type":"chief","tincture":"argent"},{"type":"canton","tincture":"argent"}])"));
    CHECK(b.has_value());
    if (!b) return;
    CHECK(Blazon(*b) == "Azure, semé of crowns Or, a canton argent, a chief argent");
    const auto under = ChargeSpots(*b, Place::Field);
    CHECK(!under.empty() && under.size() < spots.size());
    // the top row starts lower, below the chief
    const auto top = [](const std::vector<Spot>& a_spots) {
        double y = 1e9;
        for (const auto& sp : a_spots) y = std::min(y, sp.y);
        return y;
    };
    CHECK(top(under) > top(spots) + 20);
    CHECK(Clean(RenderSvg(*b, { "b", 0 })));

    // on a banner: as many as the layers allow, and the banner still has a code
    const auto banner = BannerFromArms(*a);
    CHECK(banner.layers.size() <= Banner::kMaxLayers);
    CHECK(DecodeBanner(EncodeBanner(banner)).has_value());
}

TEST("arrangements: the new ones are appended, so older codes read the same and rolls never choose them (DHR-18)")
{
    CHECK(static_cast<int>(Arrangement::InFess) == 4 && static_cast<int>(Arrangement::InBend) == 5 && static_cast<int>(Arrangement::Seme) == 7);
    CHECK(Name(Arrangement::InBend) == "inBend" && Name(Arrangement::InOrle) == "inOrle" && Name(Arrangement::Seme) == "seme");
    // a main ordinary lays the charges out round it, whatever arrangement was asked for
    auto a = *Parse(Group("inBend", 3));
    a.ordinaries.push_back({ OrdinaryType::Fess, Tincture::Argent, Line::Straight });
    Normalise(a);
    CHECK(a.groups[0].arrangement == Arrangement::Single);
}

TEST("armed and langued: a beast's claws and teeth, and its tongue, take their own tincture (DHR-18)")
{
    const auto beast = [](const char* a_extra) {
        return Parse(std::string(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"wolfRampant","tincture":"argent","count":1,"place":"field")") +
                     a_extra + "}]}");
    };
    const auto both = beast(R"(,"armed":"gules","langued":"gules")");
    CHECK(both.has_value());
    if (!both) return;
    CHECK(Blazon(*both) == "Azure, a wolf rampant argent armed and langued gules");
    const auto apart = beast(R"(,"armed":"or","langued":"gules")");
    CHECK(apart && Blazon(*apart) == "Azure, a wolf rampant argent armed Or and langued gules");
    const auto tongue = beast(R"(,"langued":"vert")");
    CHECK(tongue && Blazon(*tongue) == "Azure, a wolf rampant argent langued vert");
    // through JSON and a code
    for (const auto* a : { &*both, &*apart, &*tongue }) {
        const auto viaJson = FromJson(ToJson(*a));
        CHECK(viaJson && *viaJson == *a);
        const auto viaCode = Decode(Encode(*a));
        CHECK(viaCode && *viaCode == *a);
    }
    // drawn: the claws in Or and the tongue in gules, over the argent beast
    const auto svg = RenderSvg(*apart, { "w", 0, Finish::Flat });
    CHECK(svg.find("id=\"wcwolfRampanta\"") != std::string::npos && svg.find("id=\"wcwolfRampantl\"") != std::string::npos);
    CHECK(svg.find("href=\"#wcwolfRampanta\"") < svg.find("href=\"#wcwolfRampantl\""));
    CHECK(svg.find("href=\"#wcwolfRampantl\"") < svg.find("href=\"#wcwolfRampanto\""));
    // unarmed, nothing extra is drawn or carried
    const auto plain = beast("");
    CHECK(plain && RenderSvg(*plain, { "w", 0 }).find("wcwolfRampanta") == std::string::npos);
    CHECK(plain && Decode(Encode(*plain)) == *plain);
    CHECK(Encode(*plain) != Encode(*both));

    // only beasts with claws and a tongue; never the charge's own tincture; never a fur
    CHECK(CanBeArmed(Charge::WolfRampant) && CanBeArmed(Charge::BearRampant) && CanBeArmed(Charge::SabreCatRampant) && !CanBeArmed(Charge::Tower));
    const auto tower = Parse(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"tower","tincture":"or","count":1,"place":"field","armed":"gules"}]})");
    CHECK(tower && !tower->groups[0].armed);
    const auto same = beast(R"(,"armed":"argent")");
    CHECK(same && !same->groups[0].armed);
    CHECK(!beast(R"(,"armed":"ermine")"));
    // each beast that can be armed is drawn with claws (and a tongue) to colour
    for (const auto c : { Charge::WolfRampant, Charge::BearRampant, Charge::SabreCatRampant }) {
        Arms a = *both;
        a.groups[0].charge = c;
        const auto drawn = RenderSvg(a, { "k", 0 });
        const auto key = "kc" + std::string(Name(c));
        CHECK(drawn.find("id=\"" + key + "a\"") != std::string::npos && drawn.find("id=\"" + key + "l\"") != std::string::npos);
    }
}

TEST("crowned and holding: a crown on a beast's head and a sword or axe in its paw (DHR-18)")
{
    const auto beast = [](const char* a_id, const char* a_extra) {
        return Parse(std::string(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":")") + a_id +
                     R"(","tincture":"argent","count":1,"place":"field")" + a_extra + "}]}");
    };
    const auto all = beast("wolfRampant", R"(,"armed":"gules","langued":"gules","crowned":"or","holding":{"id":"sword","tincture":"or"})");
    CHECK(all.has_value());
    if (!all) return;
    CHECK(Blazon(*all) == "Azure, a wolf rampant argent armed and langued gules crowned Or holding a sword Or");
    const auto axe = beast("bearRampant", R"(,"holding":{"id":"axe","tincture":"argent"})");
    CHECK(axe && Blazon(*axe) == "Azure, a bear rampant argent holding an axe argent");
    // three of them hold three
    auto three = *all;
    three.groups[0].count = 3;
    three.groups[0].arrangement = Arrangement::ThreeTwoAndOne;
    CHECK(Blazon(three) == "Azure, three wolves rampant argent armed and langued gules crowned Or holding swords Or");
    for (const Arms* a : { &*all, &*axe, static_cast<const Arms*>(&three) }) {
        const auto viaJson = FromJson(ToJson(*a));
        CHECK(viaJson && *viaJson == *a);
        const auto viaCode = Decode(Encode(*a));
        CHECK(viaCode && *viaCode == *a);
    }
    // drawn over the beast: the crown and the sword, each a drawing of its own with its outline
    const auto svg = RenderSvg(*all, { "h", 0, Finish::Flat });
    CHECK(svg.find("href=\"#hccrownf\"") != std::string::npos && svg.find("href=\"#hcswordf\"") != std::string::npos);
    CHECK(svg.find("href=\"#hcwolfRampanto\"") < svg.find("href=\"#hccrownf\""));
    CHECK(svg.find("href=\"#hccrowno\"") < svg.find("href=\"#hcswordf\""));
    // in the main view the crown and sword move with the beast when it is dragged
    RenderOptions o;
    o.id = "m";
    o.spots = true;
    const auto main = RenderSvg(*all, o);
    const auto crown = main.find("href=\"#mccrownf\"");
    CHECK(crown != std::string::npos && main.rfind("data-spot=\"F0\"", crown) != std::string::npos);
    // a tower can't wear a crown or hold anything; a beast holds only a sword or an axe; never in a fur
    const auto tower = beast("tower", R"(,"crowned":"or","holding":{"id":"sword","tincture":"or"})");
    CHECK(tower && !tower->groups[0].crowned && !tower->groups[0].holding);
    const auto ship = beast("wolfRampant", R"(,"holding":{"id":"ship","tincture":"or"})");
    CHECK(ship && !ship->groups[0].holding);
    CHECK(!beast("wolfRampant", R"(,"holding":{"id":"sword","tincture":"vair"})"));
    CHECK(!beast("wolfRampant", R"(,"holding":"sword")"));
    CHECK(CanHold(Charge::SabreCatRampant, Charge::Axe) && !CanHold(Charge::Wolf, Charge::Sword) && CanBeCrowned(Charge::BearRampant) && !CanBeCrowned(Charge::Tree));
}
