// Lines of partition and furs (DHR-33): in the model, the codes (old ones unchanged), the blazon, the drawing, the
// in-world texture and banners.
#include <set>
#include <string>

#include "Harness.h"
#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Banner.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"
#include "core/texture/Raster.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    Arms ArmsOf(const char* a_json) { return *FromJson(*json::Parse(a_json)); }

    // the render tests' golden arms: no lines, no furs
    const char* kGolden = R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["gules","or"]},"ordinaries":[{"type":"chevron","tincture":"argent"},)"
                          R"({"type":"chief","tincture":"or"},{"type":"bordure","tincture":"azure"}],"charges":[{"id":"wolf","counterchanged":true,"count":3,)"
                          R"("arrangement":"single","place":"field"},{"id":"crown","tincture":"sable","count":3,"arrangement":"inFess","place":"onChief"}]})";
}

TEST("lines and furs: arms without them keep the very DH2 code they had")
{
    // these codes were worked out by hand from the DH2 byte layout, not by this code
    CHECK(Encode(ArmsOf(kGolden)) == "DH2-AgABAgADBAEAAAcDAgH-AwAACgUDBAHs");
    CHECK(Decode("DH2-AgABAgADBAEAAAcDAgH-AwAACgUDBAHs") == ArmsOf(kGolden));
    const auto fess = ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"fess","tincture":"or"}]})");
    CHECK(Encode(fess) == "DH2-AgAAA_8BAQAAZA");
    CHECK(Decode("DH2-AgAAA_8BAQAAZA") == fess);
}

TEST("lines and furs: a line is format 3, round-trips, and damage is refused")
{
    auto a = ArmsOf(kGolden);
    a.line = Line::Embattled;
    a.ordinaries[0].line = Line::Engrailed;
    a.ordinaries[1].line = Line::Wavy;
    const auto code = Encode(a);
    CHECK(code.starts_with("DH2-Aw"));  // format byte 3
    CHECK(code.size() < 64);
    CHECK(Decode(code) == a);
    std::string broken = code;
    broken[10] = broken[10] == 'A' ? 'B' : 'A';
    CHECK(!Decode(broken).has_value());
    // furs alone fit format 2
    auto fur = ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["ermine"]},"ordinaries":[{"type":"bend","tincture":"gules"}]})");
    CHECK(Encode(fur).starts_with("DH2-Ag"));
    CHECK(Decode(Encode(fur)) == fur);
    // every line on every ordinary that takes one
    for (int l = 0; l < static_cast<int>(Line::kCount); ++l)
        for (int o = 0; o < static_cast<int>(OrdinaryType::kCount); ++o) {
            Arms b;
            b.ordinaries = { { static_cast<OrdinaryType>(o), Tincture::Or, static_cast<Line>(l) } };
            Normalise(b);
            CHECK(Decode(Encode(b)) == b);
            CHECK((b.ordinaries[0].line == static_cast<Line>(l)) == (TakesLine(static_cast<OrdinaryType>(o)) || l == 0));
        }
}

TEST("lines and furs: JSON, and lines dropped where none can go")
{
    const auto a = ArmsOf(R"({"v":1,"shape":"kite","field":{"division":"perFess","line":"nebuly","tinctures":["vair","gules"]},)"
                          R"("ordinaries":[{"type":"pale","line":"dancetty","tincture":"ermine"},{"type":"bordure","line":"wavy","tincture":"or"}]})");
    CHECK(a.line == Line::Nebuly && a.tinctures[0] == Tincture::Vair);
    CHECK(a.ordinaries[0].line == Line::Dancetty && a.ordinaries[0].tincture == Tincture::Ermine);
    CHECK(a.ordinaries[1].line == Line::Straight);  // a bordure takes no line
    CHECK(FromJson(ToJson(a)) == a);
    CHECK(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"gyronny","line":"wavy","tinctures":["or","gules"]}})").line == Line::Straight);
    for (int l = 0; l < static_cast<int>(Line::kCount); ++l) CHECK(FromName<Line>(Name(static_cast<Line>(l))) == static_cast<Line>(l));
    CHECK(Name(Tincture::Ermine) == "ermine" && Name(Tincture::Vair) == "vair");
}

TEST("lines and furs: a fur goes with metals and colours, but not with itself")
{
    CHECK(Problems(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["ermine"]},"ordinaries":[{"type":"fess","tincture":"argent"}]})")).empty());
    CHECK(Problems(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["ermine"]},"ordinaries":[{"type":"fess","tincture":"gules"}]})")).empty());
    CHECK(Problems(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["or"]},"ordinaries":[{"type":"fess","tincture":"vair"}]})")).empty());
    CHECK(Problems(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["vair"]},"ordinaries":[{"type":"fess","tincture":"vair"}]})")) ==
          std::vector<std::string>{ "ordinary-on-field:fess" });
    CHECK(Problems(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["ermine","azure"]}})")).empty());
    CHECK(Problems(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["ermine","ermine"]}})")) == std::vector<std::string>{ "field-same-class" });
}

TEST("lines and furs: the blazon names them after what they shape")
{
    CHECK(Blazon(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"perPale","line":"wavy","tinctures":["argent","gules"]},"ordinaries":[{"type":"fess","line":"embattled","tincture":"or"}]})")) ==
          "Per pale wavy argent and gules, a fess embattled Or");
    CHECK(Blazon(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["ermine"]},"ordinaries":[{"type":"chief","line":"indented","tincture":"vair"}]})")) ==
          "Ermine, a chief indented vair");
    CHECK(Blazon(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"chief","line":"engrailed","tincture":"or"}],)"
                        R"("charges":[{"id":"sun","tincture":"gules","count":3,"place":"onChief"}]})")) ==
          "Azure, on a chief engrailed Or three suns in splendour gules");
}

TEST("lines and furs: every line on every division and ordinary that takes one draws, and differs from straight")
{
    std::set<std::string> seen;
    for (int l = 1; l < static_cast<int>(Line::kCount); ++l) {
        for (int d = 0; d < static_cast<int>(Division::kCount); ++d) {
            if (!TakesLine(static_cast<Division>(d))) continue;
            Arms a;
            a.division = static_cast<Division>(d);
            a.tinctures = { Tincture::Argent, Tincture::Gules };
            const auto straight = RenderSvg(a);
            a.line = static_cast<Line>(l);
            const auto svg = RenderSvg(a);
            CHECK(svg != straight);
            CHECK(svg.size() < 40000);  // edges outside the shield stay straight, so the path stays short
            CHECK(svg.find("nan") == std::string::npos && svg.find("inf") == std::string::npos);
            seen.insert(svg);
        }
        for (int o = 0; o < static_cast<int>(OrdinaryType::kCount); ++o) {
            if (!TakesLine(static_cast<OrdinaryType>(o))) continue;
            Arms a;
            a.ordinaries = { { static_cast<OrdinaryType>(o), Tincture::Or, Line::Straight } };
            const auto straight = RenderSvg(a);
            a.ordinaries[0].line = static_cast<Line>(l);
            CHECK(RenderSvg(a) != straight);
        }
    }
    CHECK(seen.size() == 9u * 11u);  // nine lines, eleven divisions (DHR-17 added two lines and three divisions)
}

TEST("lines and furs: furs are patterns in the drawing, the in-world texture and on banners")
{
    const auto a = ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["ermine","vair"]}})");
    const auto svg = RenderSvg(a, { "t-", 0, Finish::Enamel, false });
    CHECK(svg.find("<pattern id=\"t-fE\"") != std::string::npos && svg.find("<pattern id=\"t-fV\"") != std::string::npos);
    CHECK(svg.find("fill=\"url(#t-fE)\"") != std::string::npos);
    // drawn natively: the ermine half has argent and sable in it, the vair half argent and azure
    RenderOptions cloth;
    cloth.id = "c-";
    cloth.cloth = true;
    const auto img = texture::Rasterise(RenderSvg(a, cloth), 180);
    CHECK(img.has_value());
    if (img) {
        int dark = 0, blue = 0, light = 0;
        for (int y = 0; y < 180; ++y)
            for (int x = 0; x < 180; ++x) {
                const auto* p = img->At(x, y);
                if (p[0] < 60 && p[1] < 60 && p[2] < 60) ++dark;
                else if (p[2] > 110 && p[0] < 70) ++blue;
                else if (p[0] > 200 && p[1] > 200 && p[2] > 190) ++light;
            }
        CHECK(dark > 200 && blue > 1000 && light > 2000);
    }
    // a banner's field can be a fur with a line; since DHR-39 its layers can be furs too
    auto b = *BannerFromJson(*json::Parse(R"({"v":1,"kind":"banner","shape":"flag","field":{"division":"perBend","line":"indented","tinctures":["ermine","gules"]},"layers":[]})"));
    CHECK(b.line == Line::Indented && b.tinctures[0] == Tincture::Ermine);
    CHECK(RenderBanner(b).find("<pattern") != std::string::npos);
    const auto code = EncodeBanner(b);
    CHECK(DecodeBanner(code) == b);
    b.line = Line::Straight;
    CHECK(EncodeBanner(b).starts_with("DH3-Aw"));  // straight: format 3, as before
    CHECK(BannerFromJson(*json::Parse(R"({"v":1,"kind":"banner","field":{"division":"plain","tinctures":["azure"]},"layers":[{"art":"sun","colour":"ermine"}]})"))->layers[0].fur == Tincture::Ermine);
    // arms with a fur ordinary become a banner whose layer keeps the fur (DHR-39)
    const auto fromArms = BannerFromArms(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"perPale","line":"wavy","tinctures":["vair","gules"]},"ordinaries":[{"type":"fess","tincture":"ermine"}]})"));
    CHECK(fromArms.line == Line::Wavy && fromArms.tinctures[0] == Tincture::Vair);
    CHECK(!fromArms.layers.empty() && fromArms.layers[0].fur == Tincture::Ermine);
}
