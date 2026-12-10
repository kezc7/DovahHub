#include <regex>
#include <set>
#include <string>
#include <vector>

#include "Harness.h"
#include "core/BannerStore.h"
#include "core/Json.h"
#include "core/heraldry/Banner.h"
#include "core/heraldry/Generator.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    // the design note's example, 22 layers of every kind: charges, stretched and plain shapes, a border, mirrors, turns
    // and a custom colour
    const char* kExample = R"({"v":1,"kind":"banner","shape":"banner","field":{"division":"plain","tinctures":["sable"]},"colours":["#7a4a22"],"layers":[
        {"art":"shape:stripe","x":100,"y":120,"size":74,"h":260,"colour":"gules"},
        {"art":"shape:stripe","x":61,"y":120,"size":5,"h":260,"colour":"or"},
        {"art":"shape:stripe","x":139,"y":120,"size":5,"h":260,"colour":"or"},
        {"art":"shape:chevron","x":100,"y":190,"size":150,"h":44,"colour":"or"},
        {"art":"sun","x":100,"y":100,"size":128,"colour":"or","turn":9},
        {"art":"shape:ring","x":100,"y":100,"size":112,"colour":"sable"},
        {"art":"sword","x":100,"y":108,"size":118,"colour":"argent","turn":-38},
        {"art":"sword","x":100,"y":108,"size":118,"colour":"argent","turn":38},
        {"art":"dragon","x":100,"y":98,"size":76,"colour":"gules"},
        {"art":"crown","x":100,"y":40,"size":40,"colour":0},
        {"art":"wolfRampant","x":34,"y":150,"size":54,"colour":"argent","mirror":true},
        {"art":"wolfRampant","x":166,"y":150,"size":54,"colour":"argent"},
        {"art":"moon","x":100,"y":160,"size":34,"colour":"argent"},
        {"art":"shape:star","x":34,"y":40,"size":18,"colour":"or"},
        {"art":"shape:star","x":166,"y":40,"size":18,"colour":"or"},
        {"art":"shape:star","x":34,"y":82,"size":12,"colour":"or","turn":18},
        {"art":"shape:star","x":166,"y":82,"size":12,"colour":"or","turn":18},
        {"art":"tower","x":100,"y":194,"size":20,"colour":"sable"},
        {"art":"shape:roundel","x":46,"y":204,"size":9,"colour":"argent"},
        {"art":"shape:roundel","x":154,"y":204,"size":9,"colour":"argent","outline":false},
        {"art":"hawk","x":34,"y":112,"size":26,"colour":"or"},
        {"art":"shape:border","x":100,"y":120,"size":8,"colour":"or"}]})";

    Banner Example()
    {
        std::string why;
        const auto  b = BannerFromJson(*json::Parse(kExample), &why);
        if (!b) std::printf("  example refused: %s\n", why.c_str());
        return b.value_or(Banner{});
    }

    bool Refused(const std::string& a_json)
    {
        const auto j = json::Parse(a_json);
        return !j || !BannerFromJson(*j).has_value();
    }

    // the same checks the arms' renderer tests make: well-formed, self-contained, no text
    bool CleanSvg(const std::string& a_svg, std::string* a_why)
    {
        if (!a_svg.starts_with("<svg xmlns=\"http://www.w3.org/2000/svg\"")) return *a_why = "not an svg document", false;
        std::vector<std::string> stack;
        static const std::regex  tag(R"(<(/?)([a-zA-Z]+)[^>]*?(/?)>)");
        static const std::set<std::string> allowed{ "svg", "defs", "clipPath", "path", "rect", "g", "use", "radialGradient", "stop", "filter", "feTurbulence", "feColorMatrix", "pattern", "mask" };
        for (auto it = std::sregex_iterator(a_svg.begin(), a_svg.end(), tag); it != std::sregex_iterator(); ++it) {
            const auto& m = *it;
            const auto  name = m[2].str();
            if (!allowed.contains(name)) return *a_why = "element " + name, false;
            if (m[1].length()) {
                if (stack.empty() || stack.back() != name) return *a_why = "</" + name + "> closes the wrong element", false;
                stack.pop_back();
            } else if (!m[3].length()) {
                stack.push_back(name);
            }
        }
        if (!stack.empty()) return *a_why = "unclosed " + stack.back(), false;
        static const std::regex href(R"(href="([^"]*)\")");
        for (auto it = std::sregex_iterator(a_svg.begin(), a_svg.end(), href); it != std::sregex_iterator(); ++it) {
            const auto target = (*it)[1].str();
            if (target.empty() || target[0] != '#' || a_svg.find("id=\"" + target.substr(1) + "\"") == std::string::npos) return *a_why = "href " + target, false;
        }
        if (a_svg.find("nan") != std::string::npos || a_svg.find("inf") != std::string::npos) return *a_why = "a bad number", false;
        return true;
    }
}

TEST("banner: JSON round trip, with every kind of layer")
{
    const auto b = Example();
    CHECK(b.layers.size() == 22);
    CHECK(b.colours.size() == 1 && b.colours[0] == 0x7a4a22);
    CHECK(b.layers[0].isShape && b.layers[0].shape == ShapeArt::Stripe && b.layers[0].height == 260);
    CHECK(b.layers[6].turn == 322);  // -38 becomes 322
    CHECK(b.layers[9].colour == Layer::kCustom);
    CHECK(b.layers[10].mirror && !b.layers[11].mirror);
    CHECK(!b.layers[19].outline);
    const auto back = BannerFromJson(ToJson(b));
    CHECK(back && *back == b);
    CHECK(ToJson(b)["kind"].AsString() == "banner");
}

TEST("banner: limits, clamping and refusals")
{
    // clamped and rounded: x, y to half units in the box, size 2..256, turn into 0..359
    const auto b = BannerFromJson(*json::Parse(R"({"layers":[{"art":"sun","x":-5,"y":999,"size":1000,"turn":725,"colour":"or"},{"art":"sun","x":10.26,"y":20.74,"size":0.2,"colour":"or"}]})"));
    CHECK(b.has_value());
    CHECK(b->layers[0].x2 == 0 && b->layers[0].y2 == Layer::kMaxY && b->layers[0].size == Layer::kMaxSize && b->layers[0].turn == 5);
    CHECK(b->layers[1].x2 == 21 && b->layers[1].y2 == 41 && b->layers[1].size == Layer::kMinSize);
    // a stretch on what can't stretch, or equal to the width, is dropped
    const auto s = BannerFromJson(*json::Parse(R"({"layers":[{"art":"shape:star","size":20,"h":60,"colour":"or"},{"art":"shape:stripe","size":20,"h":20,"colour":"or"},{"art":"dragon","size":20,"h":60,"colour":"or"}]})"));
    CHECK(s && s->layers[0].height == 0 && s->layers[1].height == 0 && s->layers[2].height == 0);
    // refused
    CHECK(Refused(R"({"layers":[{"art":"griffin","colour":"or"}]})"));
    CHECK(Refused(R"({"layers":[{"art":"shape:griffin","colour":"or"}]})"));
    CHECK(Refused(R"({"layers":[{"art":"sun","colour":"pink"}]})"));
    CHECK(Refused(R"({"layers":[{"art":"sun","colour":0}]})"));  // no custom colour 0
    CHECK(Refused(R"({"colours":["#12345"],"layers":[]})"));
    CHECK(Refused(R"({"colours":["#000000","#000001","#000002","#000003","#000004","#000005","#000006","#000007","#000008"]})"));
    CHECK(Refused(R"({"shape":"pennant"})"));
    CHECK(Refused(R"({"field":{"division":"perPale","tinctures":["or"]}})"));
    const auto layers = [](int n) {
        std::string out = R"({"layers":[)";
        for (int i = 0; i < n; ++i) out += std::string(i ? "," : "") + R"({"art":"sun","colour":"or"})";
        return out + "]}";
    };
    CHECK(Refused(layers(33)));
    CHECK(!Refused(layers(32)));
    CHECK(BannerFromJson(*json::Parse(R"({"shape":"flag"})"))->shape == BannerShape::Flag);
}

TEST("banner: custom colours no layer uses are dropped, the rest renumbered")
{
    const auto b = BannerFromJson(*json::Parse(R"({"colours":["#111111","#222222","#333333"],"layers":[{"art":"sun","colour":2},{"art":"moon","colour":2},{"art":"tower","colour":0}]})"));
    CHECK(b.has_value());
    CHECK(b->colours.size() == 2 && b->colours[0] == 0x333333 && b->colours[1] == 0x111111);
    CHECK(b->layers[0].colour == Layer::kCustom && b->layers[1].colour == Layer::kCustom && b->layers[2].colour == Layer::kCustom + 1);
}

TEST("banner: DH3 codes round-trip, stay short and refuse damage")
{
    const auto b = Example();
    const auto code = EncodeBanner(b);
    CHECK(code.starts_with("DH3-"));
    std::printf("  22-layer example: %zu characters\n", code.size());
    CHECK(code.size() < 240);
    CHECK(DecodeBanner(code) == b);
    CHECK(DecodeBanner("  " + code + "\n") == b);
    CHECK(DecodeBanner(code.substr(4)) == b);
    // every 32-layer banner stays near 330 characters
    Banner full = b;
    while (full.layers.size() < Banner::kMaxLayers) full.layers.push_back(b.layers[0]);
    const auto long_ = EncodeBanner(full);
    CHECK(long_.size() < 360 && DecodeBanner(long_) == full);
    // damage: a changed character, a cut, a DH2 code, nonsense
    std::string bad = code;
    bad[10] = bad[10] == 'A' ? 'B' : 'A';
    CHECK(!DecodeBanner(bad));
    CHECK(!DecodeBanner(code.substr(0, code.size() - 3)));
    CHECK(!DecodeBanner("DH2-AgMAA_8BBAEBAwADAADi"));
    CHECK(!DecodeBanner(""));
    CHECK(!DecodeBanner("DH3-!!!!"));
    // an empty banner and every background
    for (int s = 0; s < static_cast<int>(BannerShape::kCount); ++s) {
        Banner e;
        e.shape = static_cast<BannerShape>(s);
        e.division = Division::Quarterly;
        e.tinctures = { Tincture::Vert, Tincture::Argent };
        CHECK(DecodeBanner(EncodeBanner(e)) == e);
    }
}

TEST("banner: every art, background and finish draws a clean SVG, each layer its own group")
{
    std::string why;
    int         drawn = 0;
    for (int s = 0; s < static_cast<int>(BannerShape::kCount); ++s)
        for (int f = 0; f < static_cast<int>(Finish::kCount); ++f) {
            Banner b;
            b.shape = static_cast<BannerShape>(s);
            b.division = static_cast<BannerShape>(s) == BannerShape::Flag ? Division::PerBend : Division::Plain;
            for (int c = 0; c < static_cast<int>(Charge::kCount); ++c) {
                Layer l;
                l.charge = static_cast<Charge>(c);
                l.x2 = 40 + c * 15;
                l.y2 = 100 + c * 12;
                l.size = 30 + c;
                l.turn = c * 17 % 360;
                l.mirror = c % 2;
                l.colour = c % 7;
                b.layers.push_back(l);
            }
            for (int a = 0; a < static_cast<int>(ShapeArt::kCount); ++a) {
                Layer l;
                l.isShape = true;
                l.shape = static_cast<ShapeArt>(a);
                l.size = 40;
                l.height = Stretches(l.shape) ? 90 : 0;
                l.colour = Layer::kCustom;
                b.layers.push_back(l);
            }
            b.layers.resize(Banner::kMaxLayers);
            b.colours = { 0x101010 };
            const auto svg = RenderBanner(b, { "b", 0, static_cast<Finish>(f), f == 0 });
            if (!CleanSvg(svg, &why)) { std::printf("  %s\n", why.c_str()); CHECK(false); }
            for (std::size_t i = 0; i < b.layers.size(); ++i) CHECK(svg.find("<g id=\"bl" + std::to_string(i) + "\"") != std::string::npos);
            CHECK((svg.find("<filter") != std::string::npos) == (f == 0));
            ++drawn;
        }
    CHECK(drawn == 30);  // DHR-101: five finishes
    // a mirrored charge is a negative x scale; a turn is a rotate on the layer's group
    const auto svg = RenderBanner(Example(), { "e", 0 });
    CHECK(svg.find("<g id=\"el10\" transform=\"translate(34 150)\"><use href=\"#ecwolfRampantf\" transform=\"scale(-0.54 0.54) translate(-50 -50)\"") != std::string::npos);
    CHECK(svg.find("<g id=\"el4\" transform=\"translate(100 100) rotate(9)\">") != std::string::npos);
    CHECK(svg.find("#7a4a22") != std::string::npos);  // the custom colour as given
    std::printf("  22-layer example: %zu bytes of SVG\n", svg.size());
}

TEST("banner: every shape in the library draws, stretches where it should, and round-trips (DHR-45)")
{
    std::string why;
    for (int a = 0; a < static_cast<int>(ShapeArt::kCount); ++a) {
        const auto shape = static_cast<ShapeArt>(a);
        Banner     b;
        Layer      l;
        l.isShape = true;
        l.shape = shape;
        l.size = 80;
        l.height = Stretches(shape) ? 140 : 0;
        l.turn = 30;
        b.layers.push_back(l);
        const auto svg = RenderBanner(b, { "s", 0 });
        if (!CleanSvg(svg, &why)) { std::printf("  %s: %s\n", std::string(Name(shape)).c_str(), why.c_str()); CHECK(false); }
        // the layer has a drawn outline of its own, not an empty path
        CHECK(svg.find("<g id=\"sl0\"") != std::string::npos && svg.find("<path d=\"M", svg.find("<g id=\"sl0\"")) != std::string::npos);
        // the share code and JSON keep it exactly
        const auto code = EncodeBanner(b);
        const auto back = DecodeBanner(code);
        CHECK(back.has_value() && back->layers.size() == 1 && back->layers[0].shape == shape && back->layers[0].height == l.height);
        const auto json = BannerFromJson(ToJson(b));
        CHECK(json.has_value() && json->layers[0].shape == shape);
        CHECK(FromName<ShapeArt>(Name(shape)) == shape);
    }
    // the new ones that stretch, and the ones that keep their proportions
    for (const auto s : { ShapeArt::Lozenge, ShapeArt::Mascle, ShapeArt::Triangle, ShapeArt::Cross, ShapeArt::Saltire, ShapeArt::Hexagon }) CHECK(Stretches(s));
    for (const auto s : { ShapeArt::Crescent, ShapeArt::Heart, ShapeArt::CrossFormee, ShapeArt::StarSix, ShapeArt::Star, ShapeArt::Border }) CHECK(!Stretches(s));
    // the first six keep their places, so a code from before still reads as it did
    CHECK(static_cast<int>(ShapeArt::Border) == 5 && static_cast<int>(ShapeArt::Lozenge) == 6);
}

TEST("banner: the worst case fits the reply budget many times over")
{
    // 32 layers, every one a different charge or shape, the heaviest kind of banner. The charges a banner offers: the
    // limbs-only beasts (DHR-50) are for the arms, not banners (banner.js's ARTS)
    Banner b;
    const int charges = static_cast<int>(Charge::Elk);
    for (int i = 0; i < static_cast<int>(Banner::kMaxLayers); ++i) {
        Layer l;
        if (i < charges) l.charge = static_cast<Charge>(i);
        else { l.isShape = true; l.shape = static_cast<ShapeArt>((i - charges) % static_cast<int>(ShapeArt::kCount)); }
        l.size = 40;
        l.turn = 30;
        b.layers.push_back(l);
    }
    const auto svg = RenderBanner(b, { "dhr-ban-", 0, Finish::EnamelPaint, true });
    std::printf("  worst case: %zu bytes\n", svg.size());
    CHECK(svg.size() < 48 * 1024);
    const std::vector<Banner> list(60, b);
    const auto                batch = RenderBannerBatch(list, 0, "dhr-b");
    CHECK(batch.escapedBytes <= kReplyBudget && batch.svgs.size() >= 18 && batch.more);
}

TEST("banner: a roll changes colours only, keeps pairings, and never hides a layer in the field")
{
    const auto b = Example();
    Random     r("banner roll");
    for (int i = 0; i < 200; ++i) {
        const auto rolled = RollColours(r, b);
        CHECK(rolled.layers.size() == b.layers.size() && rolled.colours.empty());
        for (std::size_t k = 0; k < b.layers.size(); ++k) {
            auto a = rolled.layers[k], o = b.layers[k];
            CHECK(a.x2 == o.x2 && a.y2 == o.y2 && a.size == o.size && a.turn == o.turn && a.mirror == o.mirror && a.isShape == o.isShape);
            CHECK(a.colour < Layer::kCustom);
            if (o.colour != static_cast<int>(b.tinctures[0])) CHECK(a.colour != static_cast<int>(rolled.tinctures[0]));
        }
        // the two swords, the two wolves, the four stars shared a colour and still do
        CHECK(rolled.layers[6].colour == rolled.layers[7].colour && rolled.layers[10].colour == rolled.layers[11].colour);
        CHECK(rolled.layers[13].colour == rolled.layers[16].colour);
    }
}

TEST("banner: a colour roll on a fur field never hides a custom-coloured layer in it (DHR-88)")
{
    for (const auto fur : { Tincture::Ermine, Tincture::Vair, Tincture::Potent }) {
        Banner b;
        b.tinctures[0] = fur;
        b.colours = { 0x7A4A22, 0x2E5E7A, 0xC2B280 };
        for (int c = 0; c < 3; ++c) {
            Layer l;
            l.colour = Layer::kCustom + c;  // the same numbers as the furs: 7, 8, 9
            b.layers.push_back(l);
        }
        Random r("fur field roll");
        for (int i = 0; i < 200; ++i) {
            const auto rolled = RollColours(r, b);
            for (const auto& l : rolled.layers) CHECK(l.colour != static_cast<int>(rolled.tinctures[0]));
        }
    }
}

TEST("banner: made from arms, the field, ordinaries and charges carry over")
{
    Arms a;
    a.shape = Shape::Kite;
    a.division = Division::PerPale;
    a.tinctures = { Tincture::Gules, Tincture::Or };
    a.ordinaries = { { OrdinaryType::Chevron, Tincture::Argent }, { OrdinaryType::Chief, Tincture::Sable }, { OrdinaryType::Bordure, Tincture::Azure } };
    a.groups = { { Charge::Wolf, Tincture::Argent, true, 3, Arrangement::Single, Place::Field }, { Charge::Crown, Tincture::Or, false, 3, Arrangement::InFess, Place::OnChief } };
    Normalise(a);
    const auto b = BannerFromArms(a);
    CHECK(b.shape == BannerShape::Kite && b.division == Division::PerPale && b.tinctures[0] == Tincture::Gules);
    int chevrons = 0, stripes = 0, borders = 0, wolves = 0, crowns = 0;
    for (const auto& l : b.layers) {
        if (l.isShape && l.shape == ShapeArt::Chevron) ++chevrons;
        if (l.isShape && l.shape == ShapeArt::Stripe && l.colour == static_cast<int>(Tincture::Sable)) ++stripes;
        if (l.isShape && l.shape == ShapeArt::Border && l.colour == static_cast<int>(Tincture::Azure)) ++borders;
        if (!l.isShape && l.charge == Charge::Wolf) ++wolves;
        if (!l.isShape && l.charge == Charge::Crown) ++crowns;
    }
    CHECK(chevrons == 1 && stripes == 1 && borders == 1 && wolves == 3 && crowns == 3);
    std::string why;
    CHECK(CleanSvg(RenderBanner(b, { "m", 0 }), &why));
    // and from every rolled shield: a valid banner that draws
    Random r("from arms");
    for (int i = 0; i < 300; ++i) {
        const auto made = BannerFromArms(Roll(r, Arms{}, Locks{}));
        CHECK(made.layers.size() <= Banner::kMaxLayers);
        CHECK(BannerFromJson(ToJson(made)) == made);
        if (!CleanSvg(RenderBanner(made, { "r", 0 }), &why)) { std::printf("  %s\n", why.c_str()); CHECK(false); break; }
    }
}

TEST("banner: made from arms, lines and furs carry over (DHR-39: chief invected Or, bordure vair)")
{
    Arms a;
    a.shape = Shape::Heater;
    a.tinctures = { Tincture::Gules, Tincture::Argent };
    a.ordinaries = { { OrdinaryType::Chief, Tincture::Or, Line::Invected }, { OrdinaryType::Bordure, Tincture::Vair },
                     { OrdinaryType::Fess, Tincture::Ermine, Line::Wavy } };
    Normalise(a);
    const auto b = BannerFromArms(a);
    const Layer* chief = nullptr;
    const Layer* border = nullptr;
    const Layer* fess = nullptr;
    for (const auto& l : b.layers) {
        if (l.isShape && l.shape == ShapeArt::Border) border = &l;
        if (l.isShape && l.shape == ShapeArt::Stripe && l.colour == static_cast<int>(Tincture::Or)) chief = &l;
        if (l.isShape && l.shape == ShapeArt::Stripe && l.fur == Tincture::Ermine) fess = &l;
    }
    CHECK(chief && chief->line == Line::Invected && !chief->HasFur());
    CHECK(border && border->fur == Tincture::Vair && border->line == Line::Straight);
    CHECK(border && chief && border < chief);  // DHR-44: the chief in front of the bordure, as the arms draw it
    CHECK(fess && fess->line == Line::Wavy);
    // drawn: the vair pattern, the ermine pattern and the lined edges (curves) are in the document
    const auto svg = RenderBanner(b, { "k", 0 });
    std::string why;
    CHECK(CleanSvg(svg, &why));
    CHECK(svg.find("kfV") != std::string::npos && svg.find("kfE") != std::string::npos);
    CHECK(svg.find("stroke=\"url(#kfV)\"") != std::string::npos);  // the border is a stroke in vair
    // a JSON and a code round trip keep them
    CHECK(BannerFromJson(ToJson(b)) == b);
    const auto code = EncodeBanner(b);
    CHECK(DecodeBanner(code) == b);
    CHECK(ToJson(b)["layers"][0].IsObject());
}

TEST("banner: layer lines and furs: only stripes and chevrons take a line, and old codes stay the same")
{
    // the 22-layer example has no layer lines or furs: its code is still format 3 and reads the same
    const auto ex = Example();
    const auto code = EncodeBanner(ex);
    CHECK(codes::FromB64(code.substr(4))->at(0) == 3);
    // a line on a roundel or a charge is dropped; a fur on any layer is kept, and its custom colour dropped
    const auto b = BannerFromJson(*json::Parse(R"({"colours":["#123456"],"layers":[
        {"art":"shape:roundel","line":"wavy","colour":"or"},{"art":"wolf","line":"wavy","colour":"ermine"},
        {"art":"shape:chevron","line":"dancetty","colour":0},{"art":"shape:stripe","colour":"vair","line":"nebuly"}]})"));
    CHECK(b.has_value());
    CHECK(b->layers[0].line == Line::Straight && b->layers[1].line == Line::Straight && b->layers[1].fur == Tincture::Ermine);
    CHECK(b->layers[2].line == Line::Dancetty && b->layers[3].fur == Tincture::Vair && b->layers[3].line == Line::Nebuly);
    CHECK(ToJson(*b)["layers"][1]["colour"].AsString() == "ermine");
    CHECK(ToJson(*b)["layers"][3]["line"].AsString() == "nebuly");
    const auto c = EncodeBanner(*b);
    CHECK(codes::FromB64(c.substr(4))->at(0) == 5);
    CHECK(DecodeBanner(c) == b);
    CHECK(Refused(R"({"layers":[{"art":"shape:stripe","line":"zigzag","colour":"or"}]})"));
    // a fur layer's colours: a roll leaves the fur alone
    Random r("fur roll");
    const auto rolled = RollColours(r, *b);
    CHECK(rolled.layers[1].fur == Tincture::Ermine && rolled.layers[3].fur == Tincture::Vair);
    std::string why;
    for (const auto line : { Line::Wavy, Line::Embattled, Line::Indented, Line::Engrailed, Line::Invected, Line::Dancetty, Line::Nebuly }) {
        Banner one;
        Layer  l;
        l.isShape = true;
        l.shape = ShapeArt::Chevron;
        l.size = 120;
        l.height = 80;
        l.line = line;
        one.layers = { l };
        l.shape = ShapeArt::Stripe;
        l.turn = 30;
        one.layers.push_back(l);
        CHECK(CleanSvg(RenderBanner(one, { "q", 0 }), &why));
        CHECK(DecodeBanner(EncodeBanner(one)) == one);
    }
}

TEST("banner store: set, show, co-save round trip, and damaged records")
{
    BannerStore s;
    CHECK(!s.Get("player") && !s.Shown("player"));
    s.Show("player", true);
    CHECK(!s.Shown("player"));  // nothing to show yet
    s.Set("player", Example());
    s.Show("player", true);
    s.Set("0x14", Banner{});
    CHECK(s.Shown("player") && !s.Shown("0x14") && s.Size() == 2);
    const auto  bytes = s.Write();
    BannerStore t;
    std::size_t skipped = 9;
    CHECK(t.Read(bytes, BannerStore::kFormatVersion, &skipped) && skipped == 0);
    CHECK(t.Get("player") == Example() && t.Shown("player") && !t.Shown("0x14"));
    CHECK(!t.Read(bytes, BannerStore::kFormatVersion + 1) && t.Size() == 0);
    std::vector<std::uint8_t> cut(bytes.begin(), bytes.end() - 5);
    CHECK(!t.Read(cut, BannerStore::kFormatVersion) && t.Size() == 0);
    const auto j = json::Parse(BannerJson(Example()));
    CHECK(j && (*j)["kind"].AsString() == "banner" && (*j)["code"].AsString().starts_with("DH3-"));
}
