// DHR-19: a blazon typed back into arms. Whatever the writer says, the parser reads back to the same arms; plain colour
// names and small variants are taken; the first word it can't place is found, with where it is.
#include <string>

#include "Harness.h"
#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Generator.h"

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

    // the arms as a blazon brings them back: placements by hand aren't in a blazon
    Arms Unplaced(Arms a)
    {
        for (auto& g : a.groups) g.placed.clear();
        return a;
    }

    bool ReadsBack(const Arms& a)
    {
        const auto back = ParseBlazon(Blazon(a), a.shape);
        return back.arms && *back.arms == Unplaced(a);
    }
}

TEST("blazon parser: \"Gules, a tower Or\" is a red field with a gold tower (DHR-19)")
{
    const auto r = ParseBlazon("Gules, a tower Or", Shape::Kite);
    CHECK(r.arms.has_value());
    if (!r.arms) return;
    CHECK(r.arms->shape == Shape::Kite && r.arms->division == Division::Plain && r.arms->tinctures[0] == Tincture::Gules);
    CHECK(r.arms->groups.size() == 1 && r.arms->groups[0].charge == Charge::Tower && r.arms->groups[0].tincture == Tincture::Or && r.arms->groups[0].count == 1);
    CHECK(Blazon(*r.arms) == "Gules, a tower Or");
}

TEST("blazon parser: every rolled arms reads back from its blazon (DHR-19)")
{
    int checked = 0;
    for (std::uint32_t seed = 1; seed <= 600; ++seed) {
        Random     r(seed);
        const auto a = Roll(r, Arms{}, Locks{});
        if (!Structure(a).empty()) continue;
        CHECK(ReadsBack(a));
        if (!ReadsBack(a)) std::printf("  seed %u: %s\n", seed, Blazon(a).c_str());
        ++checked;
    }
    CHECK(checked > 500);
}

TEST("blazon parser: the newer parts read back too: lines, furs, pairs, the canton, arrangements, beasts, cadency (DHR-19)")
{
    const char* kSpecs[] = {
        R"({"v":1,"shape":"heater","field":{"division":"perSaltire","line":"raguly","tinctures":["potent","gules"]}})",
        R"({"v":1,"shape":"heater","field":{"division":"bendySinister","tinctures":["vert","or"]},"ordinaries":[{"type":"bordure","tincture":"argent"},{"type":"canton","tincture":"sable"}]})",
        R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["argent"]},"ordinaries":[{"type":"chevronels","tincture":"gules","line":"dovetailed"}],"charges":[{"id":"crown","tincture":"azure","count":3,"place":"field"}]})",
        R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"pall","tincture":"or"}],"charges":[{"id":"sun","tincture":"argent","count":3,"place":"field"}]})",
        R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"crown","tincture":"or","count":8,"arrangement":"inOrle","place":"field"}]})",
        R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"wolf","tincture":"argent","count":3,"arrangement":"inBend","place":"field"}]})",
        R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["vert"]},"charges":[{"id":"tower","tincture":"or","count":1,"arrangement":"seme","place":"field"}],"ordinaries":[{"type":"chief","tincture":"argent","line":"embattled"}]})",
        R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"wolfRampant","tincture":"argent","count":1,"place":"field","armed":"or","langued":"gules","crowned":"or","holding":{"id":"axe","tincture":"argent"}}]})",
        R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["gules","or"]},"charges":[{"id":"sword","counterchanged":true,"count":2,"arrangement":"two","place":"field"}]})",
        R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["sable"]},"ordinaries":[{"type":"chief","tincture":"or","line":"wavy"}],"charges":[{"id":"bearRampant","tincture":"argent","count":1,"place":"field","armed":"gules","langued":"gules"},{"id":"moon","tincture":"azure","count":3,"place":"onChief"}],"cadency":"crescent"})",
        R"({"v":1,"shape":"heater","field":{"division":"paly","tinctures":["argent","azure"]},"ordinaries":[{"type":"bend","tincture":"gules","line":"engrailed"}],"charges":[{"id":"moon","tincture":"or","count":2,"place":"field"}],"cadency":"label"})",
    };
    for (const auto* spec : kSpecs) {
        std::string why;
        const auto  parsed = FromJson(*json::Parse(spec), &why);
        CHECK(parsed.has_value());
        if (!parsed) {
            std::printf("  %s: %s\n", why.c_str(), spec);
            continue;
        }
        const auto& a = *parsed;
        CHECK(ReadsBack(a));
        if (!ReadsBack(a)) std::printf("  %s\n", Blazon(a).c_str());
    }
}

TEST("blazon parser: plain colours, any case, no commas, \"an\" and \"one\", \"seme\" without its accent (DHR-19)")
{
    const auto want = ParseBlazon("Gules, a tower Or", Shape::Heater).arms;
    CHECK(want.has_value());
    for (const char* text : { "red, a tower gold", "GULES A TOWER OR", "gules, one tower or.", "  Gules ,  a tower   Or  " }) {
        const auto r = ParseBlazon(text, Shape::Heater);
        CHECK(r.arms && r.arms == want);
    }
    CHECK(ParseBlazon("Azure, an axe argent", Shape::Heater).arms.has_value());
    const auto seme = ParseBlazon("Azure, seme of crowns Or", Shape::Heater);
    CHECK(seme.arms && seme.arms->groups[0].arrangement == Arrangement::Seme);
    // "paly" without "of six", and the curly apostrophe
    CHECK(ParseBlazon("Paly argent and azure", Shape::Heater).arms.has_value());
    CHECK(ParseBlazon("Sable, a wolf\xE2\x80\x99s head erased argent", Shape::Heater).arms.has_value());
}

TEST("blazon parser: the first word it can't place, and where it is (DHR-19)")
{
    const auto at = [](const char* a_text, std::size_t a_at, std::size_t a_length) {
        const auto r = ParseBlazon(a_text, Shape::Heater);
        if (r.arms || r.at != a_at || r.length != a_length) std::printf("  \"%s\": %zu, %zu\n", a_text, r.at, r.length);
        return !r.arms && r.at == a_at && r.length == a_length;
    };
    CHECK(at("Gules, a towr Or", 9, 4));                                     // a word it doesn't know
    CHECK(at("Gules, a tower", 14, 0));                                      // it stops short: the end
    CHECK(at("Gules, four towers Or", 7, 4));                                // four lie in no arrangement
    CHECK(at("Azure, a fess Or between a tower argent", 25, 1));             // a fess has three round it
    CHECK(at("Pink, a tower Or", 0, 4));                                     // not a tincture
    CHECK(at("Azure, a tower Or, a tower argent", 19, 1));                   // the field's charges, twice
    CHECK(at("Azure, a fess Or, a pale argent", 18, 1));                     // two main ordinaries
    CHECK(at("Azure, a tower Or armed gules", 7, 1));                        // a tower has no claws
    CHECK(at("Azure, sem\xC3\xA9 of crowns Or, a fess xyz", 33, 3));         // é is one character
    CHECK(at("", 0, 0));
    CHECK(!ParseBlazon(std::string(kMaxBlazon + 1, 'a'), Shape::Heater).arms);
}
