// In-world textures (DHR-29): the cloth drawing, lunasvg's raster of it, and the BC3 DDS the game loads.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "Harness.h"
#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Banner.h"
#include "core/heraldry/Drawn.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"
#include "core/texture/Dds.h"
#include "core/texture/Raster.h"

using namespace dovah;
using namespace dovah::heraldry;
using namespace dovah::texture;

namespace
{
    Arms ArmsOf(const char* a_json) { return *FromJson(*json::Parse(a_json)); }

    RenderOptions Cloth()
    {
        RenderOptions o;
        o.id = "dhr-t";
        o.cloth = true;
        return o;
    }

    // a texel against a colour as the renderer writes it ("#rrggbb"), within a tolerance per channel
    bool Near(const Image& a_img, int a_x, int a_y, std::string_view a_hex, int a_tolerance = 6)
    {
        const auto* p = a_img.At(a_x, a_y);
        const int   want[3] = { std::stoi(std::string(a_hex.substr(1, 2)), nullptr, 16), std::stoi(std::string(a_hex.substr(3, 2)), nullptr, 16),
                                std::stoi(std::string(a_hex.substr(5, 2)), nullptr, 16) };
        for (int c = 0; c < 3; ++c)
            if (std::abs(p[c] - want[c]) > a_tolerance) return false;
        return p[3] == 255;
    }
}

TEST("paint: full-shield colours survive sharing, banner conversion and the game texture renderer")
{
    Arms a;
    a.shape = Shape::Round;
    a.paint.resize(kPaintBytes);
    for (int y = 0; y < kDrawnSide; ++y) {
        for (int x = 0; x < 8; ++x) SetPaintCell(a.paint, y * kDrawnSide + x, 1);          // gold
        for (int x = 24; x < 32; ++x) SetPaintCell(a.paint, y * kDrawnSide + x, 3);       // red
    }
    CHECK(FromJson(ToJson(a)) == a && Decode(Encode(a)) == a);
    auto b = BannerFromArms(a);
    CHECK(b.paint == a.paint && BannerFromJson(ToJson(b)) == b && DecodeBanner(EncodeBanner(b)) == b);
    Arms mixed = a;
    mixed.groups.push_back({ Charge::Wolf, Tincture::Or });
    CHECK(!FromJson(ToJson(mixed)) && !Decode(Encode(mixed)));

    RenderOptions options;
    options.finish = Finish::Flat;
    const auto round = Rasterise(RenderSvg(a, options), 480);
    const auto banner = Rasterise(RenderBanner(b, options), 480);
    CHECK(round && banner);
    if (round && banner) {
        CHECK(Near(*round, 90, 240, Hex(Tincture::Or)) && Near(*round, 390, 240, Hex(Tincture::Gules)));
        CHECK(Near(*round, 240, 240, Hex(Tincture::Azure)) && round->At(90, 85)[3] == 0);
        CHECK(Near(*banner, 90, 240, Hex(Tincture::Or)) && Near(*banner, 390, 240, Hex(Tincture::Gules)));
    }
    options.cloth = true;
    const auto cloth = Rasterise(RenderSvg(a, options), 480);
    CHECK(cloth && Near(*cloth, 45, 30, Hex(Tincture::Or)) && Near(*cloth, 435, 30, Hex(Tincture::Gules)));
}

TEST("render: a chief surmounts the bordure, edge to edge, in every shape and line and over any bordure (DHR-44)")
{
    // each shape's top and bottom as Render.cpp's kShapes has them; the chief runs down to 28% of that
    struct Box
    {
        const char* name;
        double      y0, y1;
    };
    constexpr Box         kBoxes[] = { { "heater", 8, 232 }, { "kite", 6, 236 }, { "round", 26, 214 }, { "imperial", 10, 230 }, { "banner", 6, 232 } };
    constexpr const char* kLines[] = { "straight", "wavy", "embattled", "indented", "engrailed", "invected", "dancetty", "nebuly" };
    constexpr const char* kBordures[] = { "or", "argent", "azure", "purpure", "vair", "ermine" };
    // 200 x 240 drawn into 480 x 480: twice the size, 40 pixels in from the left
    const auto px = [](double x) { return static_cast<int>(std::lround(40 + 2 * x)); };
    const auto py = [](double y) { return static_cast<int>(std::lround(2 * y)); };
    const auto chief = Hex(Tincture::Gules, Finish::Flat);
    int        failed = 0;
    for (const auto& box : kBoxes)
        for (const char* line : kLines)
            for (const char* bordure : kBordures) {
                const auto json = std::string(R"({"v":1,"shape":")") + box.name + R"(","field":{"division":"plain","tinctures":["vert"]},"ordinaries":[{"type":"chief","tincture":"gules","line":")" +
                                  line + R"("},{"type":"bordure","tincture":")" + bordure + R"("}]})";
                const auto a = ArmsOf(json.c_str());
                RenderOptions o;
                o.id = "dhr-g";
                o.finish = Finish::Flat;
                const auto img = Rasterise(RenderSvg(a, o), 480);
                if (!img) { ++failed; continue; }
                // the bordure's colours: a fur shows two
                std::vector<std::string> colours;
                const auto               t = *FromName<Tincture>(bordure);
                if (t == Tincture::Vair) colours = { std::string(Hex(Tincture::Argent, Finish::Flat)), std::string(Hex(Tincture::Azure, Finish::Flat)) };
                else if (t == Tincture::Ermine) colours = { std::string(Hex(Tincture::Argent, Finish::Flat)) };
                else colours = { std::string(Hex(t, Finish::Flat)) };
                const auto isBordure = [&](int x, int y) {
                    for (const auto& c : colours)
                        if (Near(*img, x, y, c, 10)) return true;
                    return false;
                };
                const double bottom = box.y0 + (box.y1 - box.y0) * 0.28;
                bool         ok = Near(*img, px(100), py(box.y0 + 4), chief, 10);  // the top centre is the chief's
                // across the chief, from the centre out to each side: the chief's colour to the shield's edge, and past it
                // only the edge's ink and the outside, never the bordure (which a chief inside the bordure meets)
                const int row = py((box.y0 + bottom) / 2);
                for (const int dir : { -1, 1 }) {
                    int x = px(100);
                    while (x > 0 && x < 479 && Near(*img, x, row, chief, 10)) x += dir;
                    for (int k = 0; k < 10 && x > 0 && x < 479; ++k, x += dir)
                        if (isBordure(x, row)) ok = false;
                }
                // below the chief, the bordure still runs down each side
                const int below = py(bottom + 24);
                for (const int dir : { -1, 1 }) {
                    bool seen = false;
                    for (int x = px(100); x > 0 && x < 479 && !seen; x += dir) seen = isBordure(x, below);
                    if (!seen) ok = false;
                }
                if (!ok && ++failed <= 5) std::printf("  %s, chief %s, bordure %s: the chief doesn't surmount the bordure\n", box.name, line, bordure);
            }
    CHECK(failed == 0);
}

TEST("texture: arms on cloth fill the whole cloth, without light, rim or grain")
{
    const auto a = ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["gules","or"]}})");
    const auto svg = RenderSvg(a, Cloth());
    CHECK(svg.find("viewBox=\"10 10 180 220\" preserveAspectRatio=\"none\"") != std::string::npos);
    CHECK(svg.find("radialGradient") == std::string::npos);
    CHECK(svg.find("<filter") == std::string::npos);
    CHECK(svg.find("#b8892e") == std::string::npos);  // the rim's gold
    const auto img = Rasterise(svg, 64);
    CHECK(img.has_value());
    if (!img) return;
    // per pale: gules on the left, or on the right, right into the corners (no shield outline, nothing transparent)
    for (const int y : { 0, 32, 63 }) {
        CHECK(Near(*img, 0, y, Hex(Tincture::Gules, Finish::EnamelPaint)));
        CHECK(Near(*img, 20, y, Hex(Tincture::Gules, Finish::EnamelPaint)));
        CHECK(Near(*img, 44, y, Hex(Tincture::Or, Finish::EnamelPaint)));
        CHECK(Near(*img, 63, y, Hex(Tincture::Or, Finish::EnamelPaint)));
    }
}

TEST("texture: the shield shape doesn't matter on cloth; every shape gives the same banner of arms")
{
    const auto heater = RenderSvg(ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"sun","tincture":"or","count":1,"arrangement":"single","place":"field"}]})"), Cloth());
    const auto round = RenderSvg(ArmsOf(R"({"v":1,"shape":"round","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"sun","tincture":"or","count":1,"arrangement":"single","place":"field"}]})"), Cloth());
    CHECK(heater == round);
}

TEST("texture: charges placed with <use> are drawn (lunasvg follows href)")
{
    const auto a = ArmsOf(R"({"v":1,"shape":"imperial","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"sun","tincture":"or","count":1,"arrangement":"single","place":"field"}]})");
    const auto img = Rasterise(RenderSvg(a, Cloth()), 180);
    CHECK(img.has_value());
    if (!img) return;
    const auto spot = ChargeSpots(a, Place::Field).at(0);
    // the viewBox starts at 10,10 and is 180 wide: one texel per unit across, 220/180 down
    const int x = static_cast<int>(spot.x - 10), y = static_cast<int>((spot.y - 10) * 180.0 / 220.0);
    CHECK(Near(*img, x, y, Hex(Tincture::Or, Finish::EnamelPaint), 10));
    CHECK(Near(*img, 2, 2, Hex(Tincture::Azure, Finish::EnamelPaint)));
}

TEST("texture: a banner design on cloth sits on undyed linen inside a plain outline")
{
    const auto b = *BannerFromJson(*json::Parse(R"({"v":1,"kind":"banner","shape":"heater","field":{"division":"plain","tinctures":["vert"]},"layers":[]})"));
    const auto svg = RenderBanner(b, Cloth());
    CHECK(svg.find("viewBox=\"0 0 200 240\" preserveAspectRatio=\"none\"") != std::string::npos);
    CHECK(svg.find("radialGradient") == std::string::npos);
    CHECK(svg.find("stroke-dasharray=\"2.1 2.3\"") != std::string::npos);
    const auto img = Rasterise(svg, 100);
    CHECK(img.has_value());
    if (!img) return;
    CHECK(Near(*img, 1, 1, "#d9cfb8"));                                 // outside the heater: linen
    CHECK(Near(*img, 50, 50, Hex(Tincture::Vert, Finish::EnamelPaint))); // inside: the field
}

TEST("texture: arms on a shield's face are painted on the heater, cropped to its box, with the finish's edge")
{
    RenderOptions o;
    o.id = "dhr-s";
    o.shield = true;
    const auto round = ArmsOf(R"({"v":1,"shape":"round","field":{"division":"perPale","tinctures":["azure","argent"]}})");
    const auto svg = RenderSvg(round, o);
    CHECK(svg.find("viewBox=\"10 8 180 224\" preserveAspectRatio=\"none\"") != std::string::npos);
    CHECK(svg.find("radialGradient") == std::string::npos);  // no painted light: the game lights it
    CHECK(svg.find("<filter") == std::string::npos);
    CHECK(svg.find("#b8892e") != std::string::npos);  // the enamel finish keeps its gold rim
    auto heaterArms = round;
    heaterArms.shape = Shape::Heater;
    CHECK(RenderSvg(heaterArms, o) == svg);  // drawn on the heater whatever shape the arms are
    const auto img = Rasterise(svg, 180);
    CHECK(img.has_value());
    if (!img) return;
    // the box is 180 x 224, drawn into 180 x 180: inside the rim, azure on the left and argent on the right; the
    // corners below the heater's curve are the rim's colour, not white or clear
    CHECK(Near(*img, 40, 40, Hex(Tincture::Azure, Finish::EnamelPaint)));
    CHECK(Near(*img, 140, 40, Hex(Tincture::Argent, Finish::EnamelPaint)));
    CHECK(Near(*img, 1, 178, "#b8892e"));
    CHECK(Near(*img, 178, 178, "#b8892e"));
    // the flat finish has a plain ink outline and ink round the shape
    o.finish = Finish::Flat;
    const auto flat = RenderSvg(round, o);
    CHECK(flat.find("#b8892e") == std::string::npos);
}

TEST("texture: the cape is the field's colour with the arms as a shield on the upper back")
{
    RenderOptions o;
    o.id = "dhr-c";
    o.cape = true;
    const auto a = ArmsOf(R"({"v":1,"shape":"round","field":{"division":"perFess","tinctures":["vert","or"]}})");
    const auto svg = RenderSvg(a, o);
    CHECK(svg.find("viewBox=\"0 0 200 480\" preserveAspectRatio=\"none\"") != std::string::npos);
    CHECK(svg.find("radialGradient") == std::string::npos);
    CHECK(svg.find("stroke-dasharray=\"3.5 3\"") != std::string::npos);
    const auto img = Rasterise(svg, 200);
    CHECK(img.has_value());
    if (!img) return;
    // 200 x 480 drawn into 200 x 200: y scales by 200/480. Round the shield, the cape is vert; the shield's chief
    // half is vert too and its lower half or; below the shield, vert to the hem
    const auto at = [&](int x, int y) { return std::pair{ x, y * 200 / 480 }; };
    for (const auto& [x, y] : { at(10, 10), at(190, 300), at(100, 455), at(20, 120) }) CHECK(Near(*img, x, y, Hex(Tincture::Vert, Finish::EnamelPaint)));
    const auto [ox, oy] = at(100, 153);  // the shield's lower half: 35 + .65 * 100, 36 + .65 * 180
    CHECK(Near(*img, ox, oy, Hex(Tincture::Or, Finish::EnamelPaint), 10));
    CHECK(svg.find("#b8892e") != std::string::npos);  // the shield keeps its rim
}

TEST("texture: barding is two flanks, the right one a mirror of the left, with a hem band and the arms low on each")
{
    RenderOptions o;
    o.id = "dhr-b";
    o.barding = true;
    const auto a = ArmsOf(R"({"v":1,"shape":"round","field":{"division":"perPale","tinctures":["gules","argent"]}})");
    const auto svg = RenderSvg(a, o);
    CHECK(svg.find("viewBox=\"0 0 680 200\" preserveAspectRatio=\"none\"") != std::string::npos);
    CHECK(svg.find("radialGradient") == std::string::npos);
    CHECK(svg.find("scale(-1 1)") != std::string::npos);
    const auto img = Rasterise(svg, 340);
    CHECK(img.has_value());
    if (!img) return;
    // 680 x 200 into 340 x 340: x halves, y scales by 1.7. The field gules at the top corners, the hem Or (gules is a
    // colour) at the foot, both flanks
    CHECK(Near(*img, 5, 5, Hex(Tincture::Gules, Finish::EnamelPaint)));
    CHECK(Near(*img, 334, 5, Hex(Tincture::Gules, Finish::EnamelPaint)));
    CHECK(Near(*img, 5, 335, Hex(Tincture::Or, Finish::EnamelPaint)));
    CHECK(Near(*img, 334, 335, Hex(Tincture::Or, Finish::EnamelPaint)));
    // per pale gules and argent: on the left flank the shield's dexter (gules) is towards the front (left); on the
    // mirrored right flank its argent half is towards the rear (the middle of the image)
    const int y = 135 * 340 / 200;
    CHECK(Near(*img, 95, y, Hex(Tincture::Argent, Finish::EnamelPaint), 12));   // left flank, shield's sinister half
    CHECK(Near(*img, 245, y, Hex(Tincture::Argent, Finish::EnamelPaint), 12));  // right flank, mirrored
    CHECK(Near(*img, 99, 88 * 340 / 200, Hex(Tincture::Argent, Finish::EnamelPaint)));  // the raised flank shield
}

TEST("texture: the tabard fits both designs between neckline and belt, with the field below")
{
    RenderOptions o;
    o.id = "dhr-tb";
    o.tabard = true;
    const auto a = ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"perFess","tinctures":["azure","or"]}})");
    const auto svg = RenderSvg(a, o);
    CHECK(svg.find("viewBox=\"0 0 200 200\" preserveAspectRatio=\"none\"") != std::string::npos);
    CHECK(svg.find("radialGradient") == std::string::npos);
    const auto img = Rasterise(svg, 200);
    CHECK(img.has_value());
    if (!img) return;
    const auto azure = Hex(Tincture::Azure, Finish::EnamelPaint), gold = Hex(Tincture::Or, Finish::EnamelPaint);
    for (const int x0 : { 0, 100 }) {
        CHECK(Near(*img, x0 + 1, 100, gold));       // the side trim: Or, as the arms bear Or
        CHECK(Near(*img, x0 + 98, 100, gold));
        CHECK(Near(*img, x0 + 50, 199, gold));      // the hem
        CHECK(Near(*img, x0 + 50, 8, gold));        // the neck opening
        CHECK(Near(*img, x0 + 12, 12, azure));      // over the shoulder: the field
        CHECK(Near(*img, x0 + 50, 45, azure));      // the arms' chief half, under the neckline
        CHECK(Near(*img, x0 + 50, 91, gold));       // their base reaches almost to the belt
        CHECK(Near(*img, x0 + 50, 98, azure));     // the belt sits below the whole design
        CHECK(Near(*img, x0 + 50, 180, azure));     // below the arms, the field: where the inside's UVs all are
    }
}

TEST("texture: the tabard keeps the entire charge above the belt on both panels")
{
    RenderOptions o;
    o.tabard = true;
    const auto a = ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["vert"]},"ordinaries":[{"type":"chief","tincture":"or","line":"embattled"}],"charges":[{"id":"wolfRampant","tincture":"argent","count":1}]})");
    const auto img = Rasterise(RenderSvg(a, o), 400);
    CHECK(img.has_value());
    if (!img) return;
    const auto argent = Hex(Tincture::Argent, Finish::EnamelPaint);
    for (const int x0 : { 0, 200 }) {
        int found = 0;
        int lowest = 0;
        for (int y = 0; y < 400; ++y)
            for (int x = x0 + 10; x < x0 + 190; ++x)
                if (Near(*img, x, y, argent)) { ++found; lowest = y; }
        CHECK(found > 100 && lowest < 196);
    }
}

TEST("texture: the tabard's trim is gold unless the arms bear silver and no gold")
{
    RenderOptions o;
    o.id = "dhr-tt";
    o.tabard = true;
    const auto trim = [&](const char* a_json) {
        const auto img = Rasterise(RenderSvg(ArmsOf(a_json), o), 200);
        CHECK(img.has_value());
        return img;
    };
    const auto gold = Hex(Tincture::Or, Finish::EnamelPaint), silver = Hex(Tincture::Argent, Finish::EnamelPaint);
    // both metals, argent borne first (a chevron argent between three horses' heads Or): gold, not the first metal
    if (const auto img = trim(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"chevron","tincture":"argent"}],"charges":[{"id":"horse","tincture":"or","count":3,"place":"field"}]})"))
        for (const int x0 : { 0, 100 }) CHECK(Near(*img, x0 + 1, 100, gold) && Near(*img, x0 + 50, 199, gold));
    // silver and no gold: silver
    if (const auto img = trim(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["gules"]},"ordinaries":[{"type":"fess","tincture":"argent"}]})"))
        for (const int x0 : { 0, 100 }) CHECK(Near(*img, x0 + 1, 100, silver) && Near(*img, x0 + 50, 199, silver));
    // no metal at all: gold
    if (const auto img = trim(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["gules"]}})"))
        for (const int x0 : { 0, 100 }) CHECK(Near(*img, x0 + 1, 100, gold) && Near(*img, x0 + 50, 199, gold));
}

TEST("texture: the DDS is BC3 with every mip, and decodes back to the drawing")
{
    const auto a = ArmsOf(R"({"v":1,"shape":"heater","field":{"division":"perFess","tinctures":["argent","sable"]}})");
    const auto svg = RenderSvg(a, Cloth());
    const auto dds = SvgToDds(svg, 256);
    // 128-byte header; 256..1 is 9 levels; BC3 is 16 bytes per 4x4 block, at least one block per level
    std::size_t want = 128;
    for (int s = 256; s >= 1; s /= 2) want += static_cast<std::size_t>(std::max(1, s / 4)) * std::max(1, s / 4) * 16;
    CHECK(dds.size() == want);
    CHECK(dds.size() > 4 && dds[0] == 'D' && dds[1] == 'D' && dds[2] == 'S' && dds[3] == ' ');
    CHECK(dds[84] == 'D' && dds[85] == 'X' && dds[86] == 'T' && dds[87] == '5');
    CHECK(dds[28] == 9);  // mip count
    const auto back = DecodeDds(dds);
    CHECK(back.has_value());
    if (!back) return;
    CHECK(back->width == 256 && back->height == 256);
    CHECK(Near(*back, 128, 40, Hex(Tincture::Argent, Finish::EnamelPaint), 8));
    CHECK(Near(*back, 128, 220, Hex(Tincture::Sable, Finish::EnamelPaint), 8));
}

TEST("texture: file names follow the drawing and the size")
{
    const auto one = TextureFileName("<svg/>", 1024);
    CHECK(one.size() == 16 + 1 + 4 + 4);
    CHECK(one.ends_with("-1024.dds"));
    CHECK(TextureFileName("<svg/>", 1024) == one);
    CHECK(TextureFileName("<svg />", 1024) != one);
    CHECK(TextureFileName("<svg/>", 512) != one);
}

TEST("texture: refuses what it can't draw")
{
    CHECK(!Rasterise("not an svg", 64).has_value());
    CHECK(!Rasterise("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 10 10\"/>", 8).has_value());
    CHECK(SvgToDds("not an svg", 64).empty());
}

// DHR-82: woven cloth: the colours shaded by the threads, only ever darker, the same every time, tiling, alpha kept
TEST("texture: woven cloth darkens by its threads, tiles, keeps alpha, and gets its own file name")
{
    Image flat(256, 256);
    for (std::size_t i = 0; i < flat.Pixels(); ++i) {
        flat.rgba[i * 4 + 0] = 200;
        flat.rgba[i * 4 + 1] = 40;
        flat.rgba[i * 4 + 2] = 40;
        flat.rgba[i * 4 + 3] = 255;
    }
    const Weave canvas{ 32, 0.10 };
    auto woven = flat;
    WeaveInto(woven, canvas);
    int lo = 255, hi = 0, darker = 0;
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x) {
            const auto* p = woven.At(x, y);
            lo = std::min<int>(lo, p[0]);
            hi = std::max<int>(hi, p[0]);
            if (p[0] < 200) ++darker;
            CHECK(p[3] == 255);
            CHECK(p[0] <= 200 && p[1] <= 40 && p[2] <= 40);
        }
    CHECK(hi - lo >= 10);                  // the threads show
    CHECK(lo >= 200 * (1.0 - 0.10) - 1);   // but no deeper than the weave's depth
    CHECK(darker > 256 * 256 / 2);
    // it tiles: a thread pair is 256 / 32 = 8 pixels, so the first and last pair of a row line up with their neighbours
    for (int y = 0; y < 256; y += 37) CHECK(std::abs(woven.At(0, y)[0] - woven.At(16, y)[0]) <= 26);
    auto again = flat;
    WeaveInto(again, canvas);
    CHECK(again.rgba == woven.rgba);
    // a woven drawing never reuses an unwoven file, nor one of another weave
    const Weave linen{ 170, 0.06 };
    CHECK(TextureFileName("<svg/>", 1024, &canvas) != TextureFileName("<svg/>", 1024));
    CHECK(TextureFileName("<svg/>", 1024, &canvas) != TextureFileName("<svg/>", 1024, &linen));
    CHECK(TextureFileName("<svg/>", 1024, nullptr) == TextureFileName("<svg/>", 1024));
    CHECK(TextureFileName("<svg/>", 1024, &linen).ends_with("-1024.dds"));
}

// DHR-101: the Weathered finish's wear, made here: chips at the shield's rim, scratches inside it, cloth faded at its edges
TEST("texture: weathered wear chips the shield's rim, scratches its face, fades cloth at its edges, the same every time")
{
    const auto solid = [](int a_size, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
        Image img(a_size, a_size);
        for (std::size_t i = 0; i < img.Pixels(); ++i) {
            img.rgba[i * 4 + 0] = r;
            img.rgba[i * 4 + 1] = g;
            img.rgba[i * 4 + 2] = b;
            img.rgba[i * 4 + 3] = 255;
        }
        return img;
    };
    const Wear shield{ Wear::Kind::Shield, 1, ShieldFaceMask() };
    const auto blue = solid(512, 40, 70, 160);
    auto       worn = blue;
    WearInto(worn, shield, 12345u);
    // the face's mask: inside the heater
    const auto mask = Rasterise(ShieldFaceMask(), 512);
    CHECK(mask.has_value());
    int changedNearRim = 0, changedCentre = 0, changedOutside = 0;
    for (int y = 0; y < 512; ++y)
        for (int x = 0; x < 512; ++x) {
            const bool changed = !std::equal(worn.At(x, y), worn.At(x, y) + 4, blue.At(x, y));
            if (!changed) continue;
            CHECK(worn.At(x, y)[3] == 255);  // alpha is left alone
            if (mask->At(x, y)[3] <= 127) ++changedOutside;
            else if (x > 128 && x < 384 && y > 150 && y < 300) ++changedCentre;
            else ++changedNearRim;
        }
    CHECK(changedOutside == 0);       // nothing outside the face
    CHECK(changedNearRim > 200);      // chips along the rim
    CHECK(changedCentre > 20);        // a scratch or two across the middle
    CHECK(changedCentre < 256 * 150 / 10);  // but faint and thin, not a wash
    auto again = blue;
    WearInto(again, shield, 12345u);
    CHECK(again.rgba == worn.rgba);   // the same arms wear the same way
    auto other = blue;
    WearInto(other, shield, 999u);
    CHECK(other.rgba != worn.rgba);   // other arms another way
    // cloth: the edges faded and darker, the middle untouched; two panels each at their own edges
    const Wear two{ Wear::Kind::Cloth, 2, {} };
    const auto red = solid(256, 200, 40, 40);
    auto       cloth = red;
    WearInto(cloth, two, 7u);
    CHECK(cloth.At(64, 128)[0] == 200 && cloth.At(192, 128)[0] == 200);  // each panel's middle
    CHECK(cloth.At(0, 128)[0] < 200);                                     // the outer edge
    CHECK(cloth.At(127, 128)[0] < 200 && cloth.At(128, 128)[0] < 200);   // where the panels meet
    CHECK(cloth.At(64, 255)[0] < cloth.At(64, 0)[0] + 1);                // the hem at least as worn as the top
    for (int x = 0; x < 256; x += 17) CHECK(cloth.At(x, 255)[0] < 200);  // the whole hem
    // a worn drawing never reuses an unworn file, a shield's never a cloth's
    const Wear one{ Wear::Kind::Cloth, 1, {} };
    CHECK(TextureFileName("<svg/>", 1024, nullptr, &one) != TextureFileName("<svg/>", 1024));
    CHECK(TextureFileName("<svg/>", 1024, nullptr, &one) != TextureFileName("<svg/>", 1024, nullptr, &shield));
    CHECK(TextureFileName("<svg/>", 1024, nullptr, &one) != TextureFileName("<svg/>", 1024, nullptr, &two));
    // the finish draws as Enamel; its name reads back
    CHECK(FinishNamed("weathered") == Finish::Weathered);
    CHECK(Name(Finish::Weathered) == "weathered");
    Arms arms;
    RenderOptions enamel{ "x-", 0, Finish::Enamel, false }, weathered{ "x-", 0, Finish::Weathered, false };
    enamel.shield = weathered.shield = true;
    CHECK(RenderSvg(arms, enamel) == RenderSvg(arms, weathered));
}
