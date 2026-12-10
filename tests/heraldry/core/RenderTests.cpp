#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "Harness.h"
#include "core/Json.h"
#include "core/heraldry/Generator.h"
#include "core/heraldry/Render.h"

using namespace dovah::heraldry;

namespace
{
    // well-formed, self-contained, no text: a tag stack, and nothing that could show words or reach outside
    bool CleanSvg(const std::string& a_svg, std::string* a_why)
    {
        if (!a_svg.starts_with("<svg xmlns=\"http://www.w3.org/2000/svg\"")) return *a_why = "not an svg document", false;
        std::vector<std::string> stack;
        static const std::regex  tag(R"(<(/?)([a-zA-Z]+)[^>]*?(/?)>)");
        for (auto it = std::sregex_iterator(a_svg.begin(), a_svg.end(), tag); it != std::sregex_iterator(); ++it) {
            const auto& m = *it;
            const auto  name = m[2].str();
            static const std::set<std::string> allowed{ "svg", "defs", "clipPath", "path", "rect", "g", "use", "radialGradient", "stop", "filter", "feTurbulence", "feColorMatrix", "pattern", "mask" };
            if (!allowed.contains(name)) return *a_why = "element " + name, false;
            if (m[1].length()) {
                if (stack.empty() || stack.back() != name) return *a_why = "</" + name + "> closes the wrong element", false;
                stack.pop_back();
            } else if (!m[3].length()) {
                stack.push_back(name);
            }
        }
        if (!stack.empty()) return *a_why = "unclosed " + stack.back(), false;
        static const std::regex url(R"(url\(([^)]*)\))"), href(R"(href="([^"]*)\")"), handler(R"(\son[a-z]+=)");
        for (auto it = std::sregex_iterator(a_svg.begin(), a_svg.end(), url); it != std::sregex_iterator(); ++it)
            if (!std::regex_match((*it)[1].str(), std::regex("#[A-Za-z0-9_-]+"))) return *a_why = "url " + (*it)[1].str(), false;
        for (auto it = std::sregex_iterator(a_svg.begin(), a_svg.end(), href); it != std::sregex_iterator(); ++it) {
            const auto target = (*it)[1].str();
            if (target.empty() || target[0] != '#' || a_svg.find("id=\"" + target.substr(1) + "\"") == std::string::npos) return *a_why = "href " + target, false;
        }
        if (std::regex_search(a_svg, handler)) return *a_why = "an event handler", false;
        if (a_svg.find("nan") != std::string::npos || a_svg.find("inf") != std::string::npos) return *a_why = "a bad number", false;
        return true;
    }

    // arms that use every part a finish touches: a division, an ordinary, a chief, a bordure, a counterchanged charge and
    // a sable one (its detail lines keep their own grey)
    Arms Golden()
    {
        const auto spec = dovah::json::Parse(
            R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["gules","or"]},"ordinaries":[{"type":"chevron","tincture":"argent"},)"
            R"({"type":"chief","tincture":"or"},{"type":"bordure","tincture":"azure"}],"charges":[{"id":"wolf","counterchanged":true,"count":3,)"
            R"("arrangement":"single","place":"field"},{"id":"crown","tincture":"sable","count":3,"arrangement":"inFess","place":"onChief"}]})");
        return *FromJson(*spec);
    }

    // tests/core/golden/<name>.svg; DOVAH_UPDATE_GOLDEN=1 writes it instead (then look at it before committing)
    bool MatchesGolden(const std::string& a_svg, const std::string& a_name)
    {
        const std::string path = ::dovah::tests::GoldenDir() + "/" + a_name + ".svg";
#pragma warning(suppress : 4996)  // only read, on the test machine
        const char* update = std::getenv("DOVAH_UPDATE_GOLDEN");
        if (update && std::string(update) == "1") {
            std::ofstream(path, std::ios::binary) << a_svg;
            std::printf("  wrote %s\n", path.c_str());
            return true;
        }
        std::ifstream     file(path, std::ios::binary);
        std::stringstream text;
        text << file.rdbuf();
        if (text.str() == a_svg) return true;
        std::printf("  %s differs from the renderer (%zu bytes there, %zu now)\n", path.c_str(), text.str().size(), a_svg.size());
        return false;
    }

    std::size_t Count(const std::string& a_text, std::string_view a_what)
    {
        std::size_t n = 0;
        for (std::size_t at = 0; (at = a_text.find(a_what, at)) != std::string::npos; at += a_what.size()) ++n;
        return n;
    }

    Arms Base(Shape a_shape, Division a_division)
    {
        Arms a;
        a.shape = a_shape;
        a.division = a_division;
        a.tinctures = { Tincture::Azure, Tincture::Or };
        return a;
    }
}

TEST("render: every shape, division, ordinary set and charge draws a clean SVG")
{
    int          drawn = 0;
    std::string  why;
    const std::vector<std::vector<Ordinary>> sets{
        {},
        { { OrdinaryType::Chief, Tincture::Argent } },
        { { OrdinaryType::Bordure, Tincture::Argent } },
        { { OrdinaryType::Chief, Tincture::Argent }, { OrdinaryType::Bordure, Tincture::Gules } },
    };
    for (int s = 0; s < static_cast<int>(Shape::kCount); ++s)
        for (int d = 0; d < static_cast<int>(Division::kCount); ++d) {
            std::vector<std::vector<Ordinary>> all = sets;
            for (int o = 0; o < static_cast<int>(OrdinaryType::kCount); ++o) {
                const auto type = static_cast<OrdinaryType>(o);
                if (!IsMain(type)) continue;
                all.push_back({ { type, Tincture::Argent } });
                all.push_back({ { type, Tincture::Argent }, { OrdinaryType::Chief, Tincture::Gules }, { OrdinaryType::Bordure, Tincture::Vert } });
            }
            for (const auto& ords : all)
                for (const bool counter : { false, true }) {
                    Arms a = Base(static_cast<Shape>(s), static_cast<Division>(d));
                    a.ordinaries = ords;
                    ChargeGroup g{ Charge::Wolf, Tincture::Argent, counter && a.division != Division::Plain, 1, Arrangement::ThreeTwoAndOne, Place::Field };
                    g.count = a.Main() ? CountAround(a.Main()->type) : 3;
                    a.groups = { g };
                    if (a.Find(OrdinaryType::Chief)) a.groups.push_back({ Charge::Crown, Tincture::Or, false, 3, Arrangement::InFess, Place::OnChief });
                    Normalise(a);
                    CHECK(Structure(a).empty());
                    const auto svg = RenderSvg(a, { "t", 0 });
                    if (!CleanSvg(svg, &why)) { std::printf("  %s: %s\n", why.c_str(), svg.substr(0, 120).c_str()); CHECK(false); }
                    ++drawn;
                }
        }
    for (int c = 0; c < static_cast<int>(Charge::kCount); ++c)
        for (int t = 0; t < static_cast<int>(Tincture::kCount); ++t) {
            Arms a = Base(Shape::Heater, Division::Plain);
            a.groups = { { static_cast<Charge>(c), static_cast<Tincture>(t), false, 1, Arrangement::Single, Place::Field } };
            CHECK(CleanSvg(RenderSvg(a), &why));
            ++drawn;
        }
    CHECK(drawn > 1000);
}

TEST("render: each charge is drawn once per document and placed with <use>")
{
    Arms a = Base(Shape::Heater, Division::Plain);
    a.ordinaries = { { OrdinaryType::Cross, Tincture::Or } };
    a.groups = { { Charge::Dragon, Tincture::Argent, false, 4, Arrangement::Single, Place::Field } };
    const auto svg = RenderSvg(a, { "x", 0 });
    std::size_t defs = 0, uses = 0;
    for (std::size_t at = 0; (at = svg.find("id=\"xcdragonf\"", at)) != std::string::npos; ++at) ++defs;
    for (std::size_t at = 0; (at = svg.find("<use href=\"#xcdragon", at)) != std::string::npos; ++at) ++uses;
    CHECK(defs == 1);
    CHECK(uses == 8);  // four fills, four outlines
}

TEST("render: every charge spot lies inside its shield and clear of a chief")
{
    for (int s = 0; s < static_cast<int>(Shape::kCount); ++s)
        for (int o = -1; o < static_cast<int>(OrdinaryType::kCount); ++o)
            for (const bool chief : { false, true }) {
                Arms a = Base(static_cast<Shape>(s), Division::Plain);
                if (o >= 0 && IsMain(static_cast<OrdinaryType>(o))) a.ordinaries.push_back({ static_cast<OrdinaryType>(o), Tincture::Or });
                else if (o >= 0) continue;
                if (chief) a.ordinaries.push_back({ OrdinaryType::Chief, Tincture::Or });
                const int count = a.Main() ? CountAround(a.Main()->type) : 3;
                a.groups = { { Charge::Tower, Tincture::Or, false, count, Arrangement::ThreeTwoAndOne, Place::Field } };
                if (chief) a.groups.push_back({ Charge::Sun, Tincture::Gules, false, 3, Arrangement::InFess, Place::OnChief });
                Normalise(a);
                for (const auto place : { Place::Field, Place::OnChief })
                    for (const auto& sp : ChargeSpots(a, place)) {
                        bool inside = sp.size > 18;
                        for (const auto [dx, dy] : { std::pair{ -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } })
                            inside = inside && InsideShield(a.shape, sp.x + dx * sp.size * 0.43, sp.y + dy * sp.size * 0.43);
                        if (!inside)
                            std::printf("  %s, %s%s, %s: spot %.1f,%.1f size %.1f\n", std::string(Name(a.shape)).c_str(), a.Main() ? std::string(Name(a.Main()->type)).c_str() : "no main",
                                chief ? " + chief" : "", std::string(Name(place)).c_str(), sp.x, sp.y, sp.size);
                        CHECK(sp.size > 18);
                        for (const auto [dx, dy] : { std::pair{ -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } })
                            CHECK(InsideShield(a.shape, sp.x + dx * sp.size * 0.43, sp.y + dy * sp.size * 0.43));
                        if (chief && place == Place::Field) CHECK(sp.y - sp.size * 0.43 > 8 + 224 * 0.28 - 0.5 || a.shape != Shape::Heater);
                    }
            }
}

TEST("render: two documents on one page never share an id")
{
    Arms a = Base(Shape::Heater, Division::PerPale);
    a.groups = { { Charge::Sun, Tincture::Argent, true, 1, Arrangement::Single, Place::Field } };
    const auto        one = RenderSvg(a, { "a", 0 }), two = RenderSvg(a, { "b", 0 });
    static const std::regex ids("id=\"([^\"]+)\"");
    std::set<std::string>   seen;
    std::size_t             total = 0;
    for (const auto* svg : { &one, &two })
        for (auto it = std::sregex_iterator(svg->begin(), svg->end(), ids); it != std::sregex_iterator(); ++it, ++total) seen.insert((*it)[1].str());
    CHECK(total > 0 && seen.size() == total);
}

TEST("render: a batch stays inside the reply budget and says when there is more")
{
    // the heaviest arms Phase 1 makes, 200 of them
    Arms heavy = Base(Shape::Heater, Division::Chequy);
    heavy.tinctures = { Tincture::Or, Tincture::Sable };
    heavy.ordinaries = { { OrdinaryType::Chief, Tincture::Gules }, { OrdinaryType::Bordure, Tincture::Argent } };
    heavy.groups = { { Charge::Mammoth, Tincture::Argent, false, 3, Arrangement::ThreeTwoAndOne, Place::Field }, { Charge::Dragon, Tincture::Or, false, 3, Arrangement::InFess, Place::OnChief } };
    Normalise(heavy);
    const std::vector<Arms> list(200, heavy);
    const auto              first = RenderBatch(list, 0, "g");
    CHECK(first.escapedBytes <= kReplyBudget);
    CHECK(first.svgs.size() >= 40);  // a whole thumbnail grid in one reply
    std::size_t at = 0, replies = 0;
    while (at < list.size()) {
        const auto b = RenderBatch(list, at, "g");
        CHECK(!b.svgs.empty());
        CHECK(b.escapedBytes <= kReplyBudget);
        CHECK(b.more == (b.next < list.size()));
        at = b.next;
        ++replies;
    }
    CHECK(replies >= 2);
    std::printf("  heaviest arms: %zu bytes each, %zu per reply\n", RenderSvg(heavy).size(), first.svgs.size());
}

TEST("render: rolled arms all draw cleanly")
{
    Random      r("render");
    std::string why;
    for (int i = 0; i < 2000; ++i) {
        const auto a = Roll(r, Arms{}, Locks{});
        if (!CleanSvg(RenderSvg(a, { "r", 0 }), &why)) { std::printf("  roll %d: %s\n", i, why.c_str()); CHECK(false); break; }
    }
}

TEST("render: each finish is pinned by its golden SVG, and Flat is the first look unchanged")
{
    const auto a = Golden();
    // the large shield in every finish, and the default finish's thumbnail (no grain)
    CHECK(MatchesGolden(RenderSvg(a, { "dhr-t0-", 0, Finish::EnamelPaint, true }), "enamel-paint"));
    CHECK(MatchesGolden(RenderSvg(a, { "dhr-t0-", 0, Finish::EnamelPaint, false }), "enamel-paint-thumbnail"));
    CHECK(MatchesGolden(RenderSvg(a, { "dhr-t0-", 0, Finish::Enamel, true }), "enamel"));
    CHECK(MatchesGolden(RenderSvg(a, { "dhr-t0-", 0, Finish::Quiet, true }), "quiet"));
    // flat.svg is what 0.1.2 drew for these arms, with the chief over the bordure since DHR-44 (the same elements, the
    // chief moved after the bordure); it is not rewritten by DOVAH_UPDATE_GOLDEN
    std::ifstream     file(::dovah::tests::GoldenDir() + "/flat.svg", std::ios::binary);
    std::stringstream flat;
    flat << file.rdbuf();
    CHECK(!flat.str().empty());
    CHECK(RenderSvg(a, { "dhr-t0-", 0, Finish::Flat, true }) == flat.str());
    CHECK(RenderSvg(a, { "dhr-t0-", 0, Finish::Flat, false }) == flat.str());
}

TEST("render: what each finish adds, and the grain only ever on the large shield")
{
    const auto a = Golden();
    for (int f = 0; f < static_cast<int>(Finish::kCount); ++f) {
        const auto finish = static_cast<Finish>(f);
        const bool flat = finish == Finish::Flat;
        for (const bool large : { true, false }) {
            const auto  svg = RenderSvg(a, { "p", 0, finish, large });
            std::string why;
            CHECK(CleanSvg(svg, &why));
            // the grain: Enamel and paint, large shield only
            CHECK((Count(svg, "<filter ") == 1) == (finish == Finish::EnamelPaint && large));
            CHECK(Count(svg, "filter=\"url(#pG)\"") == Count(svg, "<filter "));
            // the light: every finish but Flat
            CHECK(Count(svg, "<radialGradient id=\"pL\"") == (flat ? 0u : 1u));
            // the rim: the two enamel finishes, and Weathered, which draws as Enamel (DHR-101)
            CHECK((Count(svg, "stroke=\"#b8892e\"") == 1) == (finish == Finish::EnamelPaint || finish == Finish::Enamel || finish == Finish::Weathered));
            // ink and colours: near-black and flat colours for Flat, warm ink and enamel colours otherwise
            CHECK((Count(svg, "#15120f") > 0) == flat);
            CHECK((Count(svg, "#2b1e14") > 0) == !flat);
            for (int t = 0; t < static_cast<int>(Tincture::kCount); ++t) {
                const auto tincture = static_cast<Tincture>(t);
                CHECK(Count(svg, Hex(tincture, flat ? Finish::Enamel : Finish::Flat)) == 0);  // never the other palette
            }
            CHECK(Count(svg, Hex(Tincture::Gules, finish)) > 0 && Count(svg, Hex(Tincture::Azure, finish)) > 0);
            CHECK(Count(svg, "#8d8a84") > 0);  // the sable crowns' detail lines
        }
    }
    CHECK(Hex(Tincture::Gules) == "#a8282d" && Hex(Tincture::Gules, Finish::Enamel) == "#962227");
    for (int f = 0; f < static_cast<int>(Finish::kCount); ++f) CHECK(FinishNamed(Name(static_cast<Finish>(f))) == static_cast<Finish>(f));
    CHECK(!FinishNamed("glossy").has_value() && !FinishNamed("").has_value());
}

TEST("render: thumbnail batches never carry the grain, in any finish")
{
    const std::vector<Arms> list(30, Golden());
    for (int f = 0; f < static_cast<int>(Finish::kCount); ++f) {
        const auto b = RenderBatch(list, 0, "g", static_cast<Finish>(f));
        CHECK(b.svgs.size() == list.size());
        for (const auto& svg : b.svgs) CHECK(svg.find("<filter") == std::string::npos && svg.find("feTurbulence") == std::string::npos);
    }
}
