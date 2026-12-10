// DHR-41: arms for followers: their own (generated, then edited) or the player's with a difference.
#include <algorithm>
#include <string>
#include <vector>

#include "Harness.h"
#include "core/ArmsStore.h"
#include "core/BannerStore.h"
#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/Requests.h"
#include "core/heraldry/ShareCode.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    Arms ArmsOf(const char* a_json) { return *FromJson(*json::Parse(a_json)); }

    constexpr const char* kMine = R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"chief","tincture":"or"}],
        "charges":[{"id":"wolf","tincture":"argent","count":1,"place":"field"}]})";
    constexpr const char* kLydia = "Skyrim.esm|0xA2C94";

    struct Fixture
    {
        ArmsStore                store;
        BannerStore              banners;
        std::vector<std::string> changed;
        Settings                 settings;
        RequestContext           context{
            store,
            [] { return Character{ "Ysolda", "nord", "steed", "test" }; },
            [this](std::string_view a) { changed.emplace_back(a); },
            [](std::string_view) {},
            [] { return 7u; },
            [this] { return settings; },
            [this](const Settings& a_s) { settings = a_s; },
            banners,
            [](std::string_view a_key) { return Character{ a_key == kLydia ? "Lydia" : "Someone", "Skyrim.esm|0x13746", "warrior", std::string(a_key) }; },
            [] { return std::vector<PartyMember>{ { kLydia, "Lydia" } }; },
        };

        json::Value Call(std::string_view a_request, std::string_view a_payload)
        {
            const auto reply = HandleRequest(a_request, a_payload, context);
            return reply ? json::Parse(*reply).value_or(json::Value()) : json::Value();
        }
    };
}

TEST("followers: a difference is a bordure (another one if the arms have one) or a mark of cadency")
{
    const auto mine = ArmsOf(kMine);
    const auto b = Differenced(mine, Difference::Bordure);
    const auto* bordure = b.Find(OrdinaryType::Bordure);
    CHECK(bordure && !Clash(bordure->tincture, Tincture::Azure) && bordure->tincture != Tincture::Or);  // not on the chief's Or
    CHECK(Problems(b).empty() && Structure(b).empty());
    const auto again = Differenced(b, Difference::Bordure);
    CHECK(again.Find(OrdinaryType::Bordure)->tincture != bordure->tincture);
    CHECK(again.ordinaries.size() == b.ordinaries.size());
    for (const auto [d, c] : { std::pair{ Difference::Label, Cadency::Label }, std::pair{ Difference::Crescent, Cadency::Crescent }, std::pair{ Difference::Mullet, Cadency::Mullet } }) {
        const auto m = Differenced(mine, d);
        CHECK(m.cadency == c);
        CHECK(Blazon(m).ends_with(" for difference"));
    }
    // on the Or chief the mark is argent? no: argent and Or are both metals, so it's gules
    CHECK(CadencyTincture(Differenced(mine, Difference::Label)) == Tincture::Gules);
    CHECK(Blazon(Differenced(mine, Difference::Label)) == Blazon(mine) + ", a label of three points gules for difference");
    CHECK(Differenced(mine, Difference::None) == mine);
}

TEST("followers: marks of cadency draw, and go through JSON and share codes; old codes stay the same")
{
    const auto mine = ArmsOf(kMine);
    CHECK(codes::FromB64(Encode(mine).substr(4))->at(0) == 2);
    for (const auto d : { Difference::Label, Difference::Crescent, Difference::Mullet }) {
        const auto m = Differenced(mine, d);
        const auto svg = RenderSvg(m, { "f", 0 });
        CHECK(svg.find("for difference") == std::string::npos);  // no text in the drawing
        CHECK(svg.size() > RenderSvg(mine, { "f", 0 }).size());
        CHECK(FromJson(ToJson(m)) == m);
        const auto code = Encode(m);
        CHECK(codes::FromB64(code.substr(4))->at(0) == 5);
        CHECK(Decode(code) == m);
    }
    CHECK(!FromJson(*json::Parse(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"cadency":"bend"})")));
    // a placed charge and a mark together
    auto both = Differenced(mine, Difference::Crescent);
    both.groups[0].placed = { { 10, 0, 120 } };
    Normalise(both);
    CHECK(Decode(Encode(both)) == both);
}

TEST("followers: their arms are generated and stable, follow the player's when differenced, and are kept once edited")
{
    Fixture f;
    f.Call("set", std::string(R"({"arms":)") + kMine + "}");
    const auto first = f.Call("state", std::string(R"({"actor":")") + kLydia + "\"}");
    CHECK(first["arms"].IsObject() && first["difference"].AsString() == "none" && !first["own"].AsBool());
    CHECK(f.Call("state", std::string(R"({"actor":")") + kLydia + "\"}")["code"].AsString() == first["code"].AsString());
    CHECK(!f.store.Get(kLydia));  // generated, not stored
    // the player's arms with a label: they follow the player's arms when those change
    const auto labelled = f.Call("difference", std::string(R"({"actor":")") + kLydia + R"(","kind":"label"})");
    CHECK(labelled["difference"].AsString() == "label");
    CHECK(labelled["blazon"].AsString().ends_with("for difference"));
    CHECK(f.changed.back() == kLydia);
    f.Call("set", R"({"arms":{"v":1,"shape":"heater","field":{"division":"plain","tinctures":["vert"]}}})");
    CHECK(*ArmsFor(f.store, kLydia, [] { return Character{}; }) == Differenced(*f.store.Get("player"), Difference::Label));
    // editing them makes them her own and ends the difference
    f.Call("set", std::string(R"({"actor":")") + kLydia + R"(","arms":{"v":1,"shape":"kite","field":{"division":"perFess","tinctures":["sable","or"]}}})");
    CHECK(f.store.DifferenceOf(kLydia) == Difference::None && f.store.Get(kLydia)->shape == Shape::Kite);
    const auto own = f.Call("state", std::string(R"({"actor":")") + kLydia + "\"}");
    CHECK(own["own"].AsBool() && own["difference"].AsString() == "none");
    // a copy of the player's arms: hers, independent, unchanged when the player's change
    f.Call("difference", std::string(R"({"actor":")") + kLydia + R"(","kind":"label"})");
    const auto copied = f.Call("difference", std::string(R"({"actor":")") + kLydia + R"(","kind":"copy"})");
    CHECK(copied["own"].AsBool() && copied["difference"].AsString() == "none");
    CHECK(*f.store.Get(kLydia) == *f.store.Get("player"));
    f.Call("set", R"({"arms":{"v":1,"shape":"round","field":{"division":"plain","tinctures":["gules"]}}})");
    CHECK(f.store.Get(kLydia)->shape == Shape::Heater && f.store.Get("player")->shape == Shape::Round);
    // refusals
    CHECK(f.Call("difference", std::string(R"({"actor":")") + kLydia + R"(","kind":"canton"})")["error"].AsString() == "kind");
    CHECK(f.Call("difference", R"({"actor":"player","kind":"label"})")["error"].AsString() == "actor");
}

TEST("followers: the party lists the player, those with them, and anyone whose arms are kept")
{
    Fixture f;
    f.Call("set", std::string(R"({"arms":)") + kMine + "}");
    f.Call("difference", R"({"actor":"Skyrim.esm|0x1A69B","kind":"bordure"})");
    const auto party = f.Call("party", "{}")["party"];
    CHECK(party.Size() == 3);
    CHECK(party[0]["key"].AsString() == "player" && party[0]["self"].AsBool() && party[0]["name"].AsString() == "Ysolda");
    CHECK(party[1]["key"].AsString() == kLydia && party[1]["here"].AsBool());
    CHECK(party[2]["key"].AsString() == "Skyrim.esm|0x1A69B" && !party[2]["here"].AsBool() && party[2]["difference"].AsString() == "bordure");
}

TEST("followers: differences have their own co-save record, and Clear drops them")
{
    ArmsStore a;
    a.SetDifference(kLydia, Difference::Crescent);
    a.SetDifference("Skyrim.esm|0x1A69B", Difference::Bordure);
    const auto bytes = a.WriteDifferences();
    ArmsStore b;
    CHECK(b.ReadDifferences(bytes, ArmsStore::kDifferenceVersion));
    CHECK(b.DifferenceOf(kLydia) == Difference::Crescent && b.DifferenceOf("Skyrim.esm|0x1A69B") == Difference::Bordure);
    CHECK(!b.ReadDifferences(bytes, ArmsStore::kDifferenceVersion + 1));
    auto bad = bytes;
    bad.back() = 9;
    ArmsStore c;
    CHECK(!c.ReadDifferences(bad, ArmsStore::kDifferenceVersion));
    a.SetDifference(kLydia, Difference::None);
    CHECK(a.DifferenceOf(kLydia) == Difference::None && a.Differenced().size() == 1);
    b.Clear();
    CHECK(b.Differenced().empty());
}

// DHR-100: the house livery: followers given nothing of their own bear the player's arms with the save's difference
TEST("followers: the house livery dresses those given nothing of their own, is kept in the save, and the party says who wears what")
{
    Fixture f;
    const auto mine = ArmsOf(kMine);
    f.store.Set("player", mine);
    // off: Lydia bears arms of her own, seeded
    CHECK(f.store.Livery() == Difference::None);
    CHECK(!BearsLivery(f.context, kLydia));
    CHECK(*MemberArms(f.context, kLydia) != Differenced(mine, Difference::Bordure));
    auto party = f.Call("party", "{}");
    CHECK(party["livery"].AsString() == "none");
    CHECK(!party["party"][1]["livery"].AsBool());
    // on: she bears yours with a bordure, and is drawn again
    f.changed.clear();
    party = f.Call("livery", R"({"kind":"bordure"})");
    CHECK(party["livery"].AsString() == "bordure");
    CHECK(party["party"][1]["key"].AsString() == kLydia);
    CHECK(party["party"][1]["livery"].AsBool());
    CHECK(*MemberArms(f.context, kLydia) == Differenced(mine, Difference::Bordure));
    CHECK(std::ranges::find(f.changed, std::string(kLydia)) != f.changed.end());
    CHECK(f.Call("livery", R"({"kind":"chevron"})")["error"].AsString() == "kind");
    // a difference of her own, or arms of her own, come first
    f.store.SetDifference(kLydia, Difference::Label);
    CHECK(!BearsLivery(f.context, kLydia));
    CHECK(MemberArms(f.context, kLydia)->cadency == Cadency::Label);
    f.store.SetDifference(kLydia, Difference::None);
    auto own = mine;
    own.tinctures[0] = Tincture::Vert;
    f.store.Set(kLydia, own);
    CHECK(!BearsLivery(f.context, kLydia));
    CHECK(*MemberArms(f.context, kLydia) == own);
    f.store.Erase(kLydia);
    // with no arms of yours there is nothing to wear
    f.store.Erase("player");
    CHECK(!BearsLivery(f.context, kLydia));
    f.store.Set("player", mine);
    // the co-save record: one byte, read back; a damaged or newer one leaves it off
    const auto bytes = f.store.WriteLivery();
    CHECK(bytes.size() == 1);
    ArmsStore other;
    CHECK(other.ReadLivery(bytes, ArmsStore::kLiveryVersion));
    CHECK(other.Livery() == Difference::Bordure);
    ArmsStore damaged;
    CHECK(!damaged.ReadLivery({ 9 }, ArmsStore::kLiveryVersion));
    CHECK(!damaged.ReadLivery({ 1, 1 }, ArmsStore::kLiveryVersion));
    CHECK(!damaged.ReadLivery(bytes, ArmsStore::kLiveryVersion + 1));
    CHECK(damaged.Livery() == Difference::None);
    other.Clear();
    CHECK(other.Livery() == Difference::None);
    // what each wears, when the game can say
    CHECK(!party["party"][0]["wears"].IsArray());
    f.context.wearing = [](std::string_view a_key) { return a_key == "player" ? std::vector<std::string>{ "shield", "cape" } : std::vector<std::string>{ "tabard" }; };
    party = f.Call("party", "{}");
    CHECK(party["party"][0]["wears"].Size() == 2);
    CHECK(party["party"][0]["wears"][1].AsString() == "cape");
    CHECK(party["party"][1]["wears"][0].AsString() == "tabard");
}
