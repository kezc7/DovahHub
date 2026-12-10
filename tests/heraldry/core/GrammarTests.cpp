// DHR-17: the rest of the Phase 2 grammar. The divisions per saltire, bendy and bendy sinister; the canton, the pile and
// the pall. Each draws, is blazoned, goes through JSON and share codes, and leaves older codes and rolls as they were.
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
    Arms ArmsOf(const std::string& a_json)
    {
        const auto parsed = json::Parse(a_json);
        const auto arms = parsed ? FromJson(*parsed) : std::nullopt;
        return arms ? *arms : Arms{};
    }

    bool Draws(const Arms& a)
    {
        const auto svg = RenderSvg(a, { "g", 0 });
        return svg.starts_with("<svg") && svg.find("nan") == std::string::npos && svg.find("inf") == std::string::npos;
    }

    bool RoundTrips(const Arms& a)
    {
        const auto back = Decode(Encode(a));
        return back && *back == a;
    }
}

TEST("grammar: per saltire, bendy and bendy sinister draw, blazon, take a line and round-trip (DHR-17)")
{
    const struct
    {
        const char* name;
        const char* blazon;
    } kCases[] = {
        { "perSaltire", "Per saltire gules and Or" },
        { "bendy", "Bendy of six gules and Or" },
        { "bendySinister", "Bendy sinister of six gules and Or" },
    };
    for (const auto& c : kCases) {
        const auto a = ArmsOf(std::string(R"({"v":1,"shape":"heater","field":{"division":")") + c.name + R"(","tinctures":["gules","or"]}})");
        CHECK(Name(a.division) == c.name);
        CHECK(Draws(a));
        CHECK(Blazon(a) == c.blazon);
        CHECK(RoundTrips(a));
        CHECK(TakesLine(a.division));
        CHECK(Problems(a).empty());
        // with a line: drawn and named
        auto lined = a;
        lined.line = Line::Wavy;
        CHECK(Draws(lined) && RoundTrips(lined));
        CHECK(Blazon(lined).find("wavy") != std::string::npos);
    }
    CHECK(IsMultiPart(Division::Bendy) && IsMultiPart(Division::BendySinister) && !IsMultiPart(Division::PerSaltire));
}

TEST("grammar: the pile and the pall are main ordinaries with their charges round them (DHR-17)")
{
    const auto pile = ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"pile","tincture":"or"}],)"
                             R"("charges":[{"id":"tower","tincture":"argent","count":2,"place":"field"}]})");
    CHECK(!pile.ordinaries.empty() && pile.Main() && pile.Main()->type == OrdinaryType::Pile);
    CHECK(CountAround(OrdinaryType::Pile) == 2 && CountAround(OrdinaryType::Pall) == 3);
    CHECK(Blazon(pile) == "Azure, a pile Or between two towers argent");
    CHECK(Draws(pile) && RoundTrips(pile));
    const auto pall = ArmsOf(R"({"v":1,"shape":"kite","field":{"division":"plain","tinctures":["vert"]},"ordinaries":[{"type":"pall","tincture":"argent","line":"embattled"}],)"
                             R"("charges":[{"id":"sun","tincture":"or","count":3,"place":"field"}]})");
    CHECK(pall.Main() && pall.Main()->type == OrdinaryType::Pall);
    CHECK(Blazon(pall) == "Vert, a pall embattled argent between three suns in splendour Or");
    CHECK(Draws(pall) && RoundTrips(pall));
    // the charges are placed (three groups for the pall, in the main view)
    RenderOptions o;
    o.id = "p";
    o.spots = true;
    const auto svg = RenderSvg(pall, o);
    CHECK(svg.find("data-spot=\"F2\"") != std::string::npos && svg.find("data-spot=\"F3\"") == std::string::npos);
}

TEST("grammar: a canton beside a main ordinary, a chief and a bordure: four at once, named in the order they lie (DHR-17)")
{
    const auto a = ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["argent"]},"ordinaries":[{"type":"fess","tincture":"gules"},)"
                          R"({"type":"bordure","tincture":"azure"},{"type":"canton","tincture":"sable"},{"type":"chief","tincture":"vert"}]})");
    CHECK(a.ordinaries.size() == 4 && Arms::kMaxOrdinaries == 4);
    CHECK(!IsMain(OrdinaryType::Canton) && !TakesLine(OrdinaryType::Canton));
    CHECK(Blazon(a) == "Argent, a fess gules, a bordure azure, a canton sable, a chief vert");
    CHECK(Draws(a) && RoundTrips(a));
    // drawn over the bordure and under the chief
    const auto svg = RenderSvg(a, { "c", 0, Finish::Flat });
    const auto canton = svg.find(std::string(Hex(Tincture::Sable, Finish::Flat)) + "\" stroke");
    const auto chief = svg.find(std::string(Hex(Tincture::Vert, Finish::Flat)) + "\" stroke");
    const auto bordure = svg.find("stroke=\"" + std::string(Hex(Tincture::Azure, Finish::Flat)) + "\"");
    CHECK(canton != std::string::npos && chief != std::string::npos && bordure != std::string::npos && bordure < canton && canton < chief);
    // two cantons are refused
    CHECK(!FromJson(*json::Parse(R"({"v":1,"field":{"division":"plain","tinctures":["argent"]},"ordinaries":[{"type":"canton","tincture":"sable"},{"type":"canton","tincture":"gules"}]})")));
}

TEST("grammar: potent is a fur, drawn as crutches, blazoned and carried by arms and banner layers (DHR-17)")
{
    CHECK(IsFur(Tincture::Potent) && !Clash(Tincture::Potent, Tincture::Or) && !Clash(Tincture::Potent, Tincture::Azure) && Clash(Tincture::Potent, Tincture::Potent));
    const auto a = ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["potent","gules"]},"ordinaries":[{"type":"chief","tincture":"potent"}]})");
    CHECK(Blazon(a) == "Per pale potent and gules, a chief potent");
    const auto svg = RenderSvg(a, { "t", 0 });
    CHECK(svg.find("id=\"tfP\"") != std::string::npos && svg.find("fill=\"url(#tfP)\"") != std::string::npos);
    CHECK(Draws(a) && RoundTrips(a));
    // a banner layer in potent: the fur bits are 3, and the code comes back the same
    Banner b;
    Layer  l;
    l.isShape = true;
    l.shape = ShapeArt::Lozenge;
    l.fur = Tincture::Potent;
    b.layers.push_back(l);
    const auto back = DecodeBanner(EncodeBanner(b));
    CHECK(back && back->layers.size() == 1 && back->layers[0].fur == Tincture::Potent);
    const auto json = BannerFromJson(ToJson(b));
    CHECK(json && json->layers[0].fur == Tincture::Potent);
}

TEST("grammar: two bars, two chevronels and two bendlets: main ordinaries in pairs (DHR-17)")
{
    const struct
    {
        const char* type;
        int         count;
        const char* blazon;
    } kCases[] = {
        { "bars", 3, "Argent, two bars gules between three crowns azure" },
        { "chevronels", 3, "Argent, two chevronels gules between three crowns azure" },
        { "bendlets", 2, "Argent, two bendlets gules between two crowns azure" },
    };
    for (const auto& c : kCases) {
        const auto a = ArmsOf(std::string(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["argent"]},"ordinaries":[{"type":")") + c.type +
                              R"(","tincture":"gules"}],"charges":[{"id":"crown","tincture":"azure","count":)" + std::to_string(c.count) + R"(,"place":"field"}]})");
        CHECK(a.Main() && Name(a.Main()->type) == c.type);
        CHECK(CountAround(a.Main()->type) == c.count);
        CHECK(Blazon(a) == c.blazon);
        CHECK(Draws(a) && RoundTrips(a));
        auto lined = a;
        lined.ordinaries[0].line = Line::Engrailed;
        CHECK(Draws(lined) && Blazon(lined).find("engrailed") != std::string::npos);
        // the pair is two shapes: twice the subpaths of one
        const auto svg = RenderSvg(a, { "d", 0, Finish::Flat });
        const auto fill = "fill=\"" + std::string(Hex(Tincture::Gules, Finish::Flat)) + "\" stroke";
        const auto at = svg.find(fill);
        CHECK(at != std::string::npos);
        const auto start = svg.rfind("<path d=\"", at);
        const auto path = svg.substr(start, at - start);
        CHECK(std::count(path.begin(), path.end(), 'M') == 2);
    }
}
