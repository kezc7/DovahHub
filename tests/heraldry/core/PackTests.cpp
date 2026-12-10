// DHR-51: charge packs: the SVG subset (B), its limits, the names and the registry.
#include <fstream>
#include <regex>
#include <sstream>
#include <string>

#include "Harness.h"
#include "core/heraldry/Pack.h"

using namespace dovah::heraldry;

namespace
{
    std::string Fixture(const char* a_name)
    {
        std::ifstream     file(::dovah::tests::GoldenDir() + "/packs/" + a_name, std::ios::binary);
        std::stringstream text;
        text << file.rdbuf();
        return text.str();
    }

    int Count(const SvgRead& a_read, PackPartKind a_kind)
    {
        return static_cast<int>(std::ranges::count_if(a_read.parts, [&](const PackPart& p) { return p.kind == a_kind; }));
    }

    // only absolute moves, lines, curves and closes; every point the outline passes through (a move's, a line's, a
    // curve's end) inside the 100 x 100 box, the whole filling it. A curve's control points may lie a little outside.
    bool Fitted(const SvgRead& a_read)
    {
        static const std::regex ends(R"re((?:[MLZ]|C[^MLCZ]*?(?:-?\d+(?:\.\d+)? ){4})(-?\d+(?:\.\d+)?) (-?\d+(?:\.\d+)?))re");
        static const std::regex number(R"(-?\d+(\.\d+)?)");
        double                  lo = 1e9, hi = -1e9, near = 1e9, far = -1e9;
        for (const auto& p : a_read.parts) {
            for (const char c : p.d)
                if (std::isalpha(static_cast<unsigned char>(c)) && c != 'M' && c != 'L' && c != 'C' && c != 'Z') return false;
            for (auto it = std::sregex_iterator(p.d.begin(), p.d.end(), ends); it != std::sregex_iterator(); ++it)
                for (const int k : { 1, 2 }) lo = std::min(lo, std::stod((*it)[k].str())), hi = std::max(hi, std::stod((*it)[k].str()));
            for (auto it = std::sregex_iterator(p.d.begin(), p.d.end(), number); it != std::sregex_iterator(); ++it)
                near = std::min(near, std::stod(it->str())), far = std::max(far, std::stod(it->str()));
        }
        return lo >= 2.9 && hi <= 97.1 && (hi - lo) > 60 && near > -20 && far < 120;
    }

    bool Skipped(const SvgRead& a_read, const char* a_name) { return std::ranges::find(a_read.skipped, a_name) != a_read.skipped.end(); }
}

TEST("packs: an Inkscape plain SVG: style attributes, a moved layer, a circle and an ellipse, a stroked line")
{
    const auto r = ReadChargeSvg(Fixture("inkscape-plain.svg"));
    CHECK(r.why.empty() && r.parts.size() == 4);
    CHECK(Count(r, PackPartKind::Body) == 1 && Count(r, PackPartKind::Dark) == 1 && Count(r, PackPartKind::Armed) == 1 && Count(r, PackPartKind::Line) == 1);
    CHECK(Fitted(r) && Skipped(r, "defs"));
}

TEST("packs: an Inkscape SVG: its own namespaces, metadata and a text left out; a rotated rounded rect; a class")
{
    const auto r = ReadChargeSvg(Fixture("inkscape-svg.svg"));
    CHECK(r.why.empty() && r.parts.size() == 3);
    CHECK(Count(r, PackPartKind::Body) == 2 && Count(r, PackPartKind::Dark) == 1);  // the layer's white fill is inherited; class="dark"
    CHECK(Fitted(r) && Skipped(r, "sodipodi:namedview") && Skipped(r, "metadata") && Skipped(r, "text"));
}

TEST("packs: an Affinity export: its DOCTYPE, nested matrix groups, rgb() colours and a quadratic curve")
{
    const auto r = ReadChargeSvg(Fixture("affinity.svg"));
    CHECK(r.why.empty() && r.parts.size() == 4);
    CHECK(Count(r, PackPartKind::Body) == 1 && Count(r, PackPartKind::Dark) == 1 && Count(r, PackPartKind::Langued) == 1 && Count(r, PackPartKind::Line) == 1);
    CHECK(Fitted(r));
}

TEST("packs: the path grammar: packed numbers, exponents, repeats, smooth curves and arcs, all made absolute")
{
    const auto r = ReadChargeSvg(R"svg(<svg xmlns="http://www.w3.org/2000/svg"><path fill="#fff" d="M10-20l5.5.5 1e1,0-3-3zm40 40c0,10 10,10 10,0s10-10 10,0q5,5 10,0t10 0a10 10 0 1 1 20 0A10,10,0,0,0,90,40z"/></svg>)svg");
    CHECK(r.why.empty() && r.parts.size() == 1 && Fitted(r));
    // a whole circle drawn with two arcs comes out round: its box is square
    const auto circle = ReadChargeSvg(R"svg(<svg><path fill="white" d="M0 50A50 50 0 1 1 100 50A50 50 0 1 1 0 50Z"/></svg>)svg");
    CHECK(circle.parts.size() == 1 && circle.parts[0].d.starts_with("M3 50C"));
    if (!circle.parts.empty() && !circle.parts[0].d.starts_with("M3 50C")) std::printf("  circle: %s\n", circle.parts[0].d.substr(0, 60).c_str());
    // a transform's rotation turns the shape: a tall rect turned a quarter is wide
    const auto turned = ReadChargeSvg(R"svg(<svg><rect fill="#fff" x="0" y="0" width="10" height="40" transform="rotate(90)"/><rect fill="#000" x="0" y="0" width="1" height="1"/></svg>)svg");
    CHECK(turned.parts.size() == 2);
    {
        static const std::regex pair(R"((-?\d+(?:\.\d+)?) (-?\d+(?:\.\d+)?))");
        double                  x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
        const auto&             d = turned.parts[0].d;
        for (auto it = std::sregex_iterator(d.begin(), d.end(), pair); it != std::sregex_iterator(); ++it) {
            const double x = std::stod((*it)[1].str()), y = std::stod((*it)[2].str());
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
        CHECK(x1 - x0 > 3 * (y1 - y0));  // 40 wide by 10 high once turned
    }
}

TEST("packs: what it can't take is refused, with why; what it leaves out is named and never followed")
{
    CHECK(ReadChargeSvg("<html></html>").why == "not an SVG file");
    CHECK(ReadChargeSvg(R"svg(<svg><path fill="#000" d="M0 0L1 1Z"/></svg>)svg").why == "no body (nothing filled white)");
    CHECK(ReadChargeSvg(R"svg(<svg><path fill="#fff" d="M0 0 X 1 1"/></svg>)svg").why.starts_with("path data it can't read"));
    CHECK(ReadChargeSvg(R"svg(<svg><g transform="perspective(3)"><path fill="#fff" d="M0 0L1 1Z"/></g></svg>)svg").why.starts_with("a transform it can't read"));
    CHECK(ReadChargeSvg(R"svg(<svg><g><path fill="#fff" d="M0 0L1 1Z"/></svg>)svg").why.find("closes the wrong element") != std::string::npos);
    CHECK(ReadChargeSvg(std::string(PackLimits::kMaxBytes + 1, ' ')).why.starts_with("over"));
    std::string many = "<svg>";
    for (int i = 0; i < 65; ++i) many += R"(<circle fill="#fff" cx="1" cy="1" r="1"/>)";
    CHECK(ReadChargeSvg(many + "</svg>").why == "over 64 shapes");
    // scripts, images, other files, CSS and links: left out, named, and nothing of them in what is drawn
    const auto r = ReadChargeSvg(R"svg(<?xml version="1.0"?><!DOCTYPE svg [<!ENTITY x SYSTEM "file:///c:/windows/win.ini">]><svg xmlns:xlink="http://www.w3.org/1999/xlink">)svg"
                                 R"svg(<script>alert(1)</script><style>path{fill:red}</style><image xlink:href="http://example.com/a.png"/><use href="#a"/>)svg"
                                 R"svg(<a href="http://example.com"><path fill="#000" d="M0 0L9 9"/></a><path id="a" fill="#fff" d="M0 0L10 0L10 10Z" onclick="x()"/></svg>)svg");
    CHECK(r.why.empty() && r.parts.size() == 1 && r.parts[0].kind == PackPartKind::Body);
    for (const auto* name : { "script", "style", "image", "use", "a" }) CHECK(Skipped(r, name));
    // a shape neither filled nor stroked draws nothing; an unstyled one is a dark detail (SVG's default fill is black)
    const auto quiet = ReadChargeSvg(R"svg(<svg><path fill="#fff" d="M0 0L10 0L10 10Z"/><path fill="none" d="M0 0L5 5"/><path d="M1 1L2 2Z"/></svg>)svg");
    CHECK(quiet.parts.size() == 2 && quiet.parts[1].kind == PackPartKind::Dark);
}

TEST("packs: ids from names, names from pack.json, and the registry")
{
    CHECK(PackSlug("Griffin Rampant.svg") == "griffin-rampant-svg" && PackSlug("  My__Pack ") == "my-pack" && PackSlug("ÄÖ") == "");
    CHECK(PackSlug(std::string(40, 'a')).size() == PackLimits::kMaxName);
    std::vector<PackCharge> charges(2);
    charges[0].pack = charges[1].pack = "beasts";
    charges[0].name = "griffin", charges[0].english = "griffin";
    charges[1].name = "lion", charges[1].english = "lion";
    ApplyPackNames(charges, R"({"names":{"griffin":{"en":"Griffin Segreant","de":"Greif","xx":"?"},"lion":"not an object"}})");
    CHECK(charges[0].english == "griffin segreant" && charges[0].Label("de") == "Greif" && charges[0].Label("fr") == "Griffin Segreant");
    CHECK(charges[1].english == "lion" && charges[1].Label("de") == "lion");
    ApplyPackNames(charges, "not json");  // nothing changes
    auto& reg = PackRegistry::Global();
    reg.Clear();
    reg.Add(charges[0]);
    reg.Add(charges[1]);
    CHECK(reg.Find("beasts/griffin") && reg.Find("beasts/griffin")->english == "griffin segreant" && !reg.Find("beasts/dragon"));
    CHECK(reg.All().size() == 2 && reg.All()[0]->name == "griffin");
    reg.Clear();
    CHECK(reg.All().empty());
}

// ---- DHR-51: a pack's charge in the arms ------------------------------------------------------------------------------
#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"

namespace
{
    void LoadGriffin()
    {
        PackCharge c;
        c.pack = "beasts";
        c.name = "griffin";
        c.english = "griffin";
        c.labels["en"] = "Griffin";
        c.parts = ReadChargeSvg(Fixture("affinity.svg")).parts;
        c.langued = true;
        PackRegistry::Global().Clear();
        PackRegistry::Global().Add(c);
    }

    Arms WithGriffin(int a_count = 1)
    {
        Arms a;
        a.tinctures = { Tincture::Azure };
        ChargeGroup g{ Charge::Tower, Tincture::Or, false, a_count, a_count == 1 ? Arrangement::Single : Arrangement::ThreeTwoAndOne, Place::Field };
        g.pack = "beasts/griffin";
        a.groups = { g };
        Normalise(a);
        return a;
    }
}

TEST("packs: a pack's charge keeps through JSON, the share code and the blazon, and draws its parts")
{
    LoadGriffin();
    for (const int n : { 1, 3 }) {
        const auto a = WithGriffin(n);
        CHECK(ToJson(a)["charges"][0]["id"].AsString() == "pack:beasts/griffin");
        CHECK(FromJson(*dovah::json::Parse(ToJson(a).Dump())) == std::optional(a));
        CHECK(Decode(Encode(a)) == std::optional(a));
        const auto back = ParseBlazon(Blazon(a), a.shape);
        CHECK(back.arms && *back.arms == a);
    }
    CHECK(Blazon(WithGriffin()) == "Azure, a griffin Or" && Blazon(WithGriffin(3)) == "Azure, three griffins Or");
    const auto svg = RenderSvg(WithGriffin(), { "t-", 0, Finish::Flat, false });
    CHECK(svg.find("t-kbeasts_griffinf") != std::string::npos && svg.find("nan") == std::string::npos);
    // a pack's charge takes nothing a built-in charge has: no posture, crown or held sword; a tongue only if it has one
    auto a = WithGriffin();
    a.groups[0].posture = Posture::Sejant;
    a.groups[0].crowned = Tincture::Gules;
    a.groups[0].armed = Tincture::Gules;
    a.groups[0].langued = Tincture::Gules;
    Normalise(a);
    CHECK(a.groups[0].posture == Posture::Rampant && !a.groups[0].crowned && !a.groups[0].armed && a.groups[0].langued == Tincture::Gules);
    // ids that aren't a pack's are refused
    CHECK(!FromJson(*dovah::json::Parse(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"pack:../x","tincture":"or","count":1}]})")));
    CHECK(PackIdOf("beasts/griffin") == "beasts/griffin" && PackIdOf("Beasts/griffin").empty() && PackIdOf("beasts").empty() && PackIdOf("a/b/c").empty());
    PackRegistry::Global().Clear();
}

// DHR-89: a pack's charge with a tongue (or claws and teeth) is langued (armed) in its blazon too, read back the same
TEST("packs: a pack's charge's tongue and claws go through the blazon, as its drawing allows (DHR-89)")
{
    LoadGriffin();  // a tongue, no claws
    auto a = WithGriffin();
    a.groups[0].langued = Tincture::Gules;
    Normalise(a);
    CHECK(a.groups[0].langued == Tincture::Gules);
    const auto blazon = Blazon(a);
    CHECK(blazon == "Azure, a griffin Or langued gules");
    const auto back = ParseBlazon(blazon, a.shape);
    CHECK(back.arms && *back.arms == a);
    // no claws on this drawing: "armed" is refused, as for a charge drawn without them
    CHECK(!ParseBlazon("Azure, a griffin Or armed gules", a.shape).arms);
    PackRegistry::Global().Clear();
}

TEST("packs: labels cut on a whole character, and no transform's overflow reaches the numbers written (DHR-89)")
{
    std::vector<PackCharge> charges(1);
    charges[0].pack = "beasts";
    charges[0].name = "griffin";
    const std::string long47(47, 'a');
    ApplyPackNames(charges, R"({"names":{"griffin":{"en":")" + long47 + "\xC3\xA9" + R"(","fr":"Griffon"}}})");
    CHECK(charges[0].Label("en") == long47 && charges[0].Label("fr") == "Griffon");
    for (const char* transform : { "skewX(90)", "scale(1e7) scale(1e7) scale(1e7)", "skewX(90) skewY(90) scale(1e7)", "matrix(1e7 0 0 1e7 1e7 1e7) scale(1e7)" }) {
        const auto svg = std::string(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100"><g transform=")") + transform +
                         R"("><path d="M10 10L90 10L50 90Z"/></g><path d="M0 0L20 0L20 20Z"/></svg>)";
        const auto r = ReadChargeSvg(svg);
        for (const auto& part : r.parts) CHECK(part.d.find("nan") == std::string::npos && part.d.find("inf") == std::string::npos);
    }
}

TEST("packs: without its pack, a charge shows a plain stand-in, keeps its id, and still shares")
{
    LoadGriffin();
    const auto a = WithGriffin();
    const auto code = Encode(a);
    PackRegistry::Global().Clear();
    const auto back = Decode(code);
    CHECK(back && back->groups[0].pack == "beasts/griffin");
    const auto svg = RenderSvg(*back, { "t-", 0, Finish::Flat, false });
    CHECK(svg.find("M50 8C73.2 8 92 26.8") != std::string::npos);  // the roundel standing in
    CHECK(Blazon(*back) == "Azure, a griffin Or");                  // named from its id
}

TEST("packs: the sample pack shipped with the mod reads clean, every file a charge, named in every language")
{
    const std::string folder = ::dovah::tests::GoldenDir() + "/../../../../src/features/heraldry/Charges/Samples/";  // DHUB-215
    std::vector<PackCharge> charges;
    for (const auto* name : { "feather", "key", "lantern" }) {
        std::ifstream     file(folder + name + ".svg", std::ios::binary);
        std::stringstream text;
        text << file.rdbuf();
        const auto r = ReadChargeSvg(text.str());
        CHECK(r.why.empty() && !r.parts.empty() && r.skipped.empty() && Fitted(r));
        PackCharge c;
        c.pack = "samples";
        c.name = name;
        c.english = name;
        charges.push_back(c);
    }
    std::ifstream     json(folder + "pack.json", std::ios::binary);
    std::stringstream names;
    names << json.rdbuf();
    ApplyPackNames(charges, names.str());
    for (const auto& c : charges)
        for (const auto* lang : { "en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko" }) CHECK(c.labels.contains(lang));
    CHECK(charges[1].Label("de") == "Schl\xC3\xBC" "ssel");
}
