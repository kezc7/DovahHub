#include <algorithm>
#include <string>
#include <vector>

#include "Harness.h"
#include "core/ArmsStore.h"
#include "core/Json.h"
#include "core/heraldry/Armory.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/Requests.h"
#include "core/heraldry/ShareCode.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    struct Fixture
    {
        ArmsStore                store;
        BannerStore              banners;
        std::vector<std::string> changed;
        std::uint32_t            next = 1;
        Settings                 settings;
        int                      saves = 0;
        std::string              stone = "steed";
        std::vector<std::string> logged;
        std::uint32_t            game = 1;
        std::string              armory;        // DHR-19: the armory file
        bool                     writable = true;
        std::optional<PartyMember> married;     // DHR-21: the player's spouse
        Earned                   earned;        // DHR-20: what this save has earned
        std::vector<Hold>        unread;        // DHR-68: the holds whose Thane the game couldn't say
        RequestContext           context{
            store,
            [this] { return Character{ "Ysolda", "nord", stone, "test" }; },
            [this](std::string_view a) { changed.emplace_back(a); },
            [this](std::string_view a) { logged.emplace_back(a); },
            [this] { return next++; },
            [this] { return settings; },
            [this](const Settings& a_s) { settings = a_s; ++saves; },
            banners,
            {},
            {},
            [this] { return game; },
            [this] { return armory; },
            [this](const std::string& a_text) {
                if (writable) armory = a_text;
                return writable;
            },
            [this] { return married; },
            [this] { return earned; },
            {},
            [this](Grant a_grant) { earned.Answer(a_grant); },  // DHR-20, augmentations
        };

        json::Value Call(std::string_view a_request, std::string_view a_payload)
        {
            const auto reply = HandleRequest(a_request, a_payload, context);
            return reply ? json::Parse(*reply).value_or(json::Value()) : json::Value();
        }
    };
}

TEST("requests: state says which game it is, so the page forgets another save's undo history (SAVE-LEAK)")
{
    Fixture f;
    CHECK(f.Call("state", "{}")["game"].AsNumber() == 1);
    CHECK(f.Call("state", R"({"actor":"Skyrim.esm|0xA2C94"})")["game"].AsNumber() == 1);
    // another save loaded: the plugin's Revert counts it
    f.game = 2;
    CHECK(f.Call("state", "{}")["game"].AsNumber() == 2);
    // without the counter (an old host), 0
    f.context.game = nullptr;
    CHECK(f.Call("state", "{}")["game"].AsNumber() == 0);
}

TEST("requests: state seeds the player's arms once and keeps them")
{
    Fixture f;
    const auto first = f.Call("state", "{}");
    CHECK(first["arms"].IsObject());
    CHECK(first["svg"].AsString().starts_with("<svg"));
    CHECK(first["code"].AsString().starts_with("DH2-"));
    CHECK(f.changed.size() == 1);
    const auto again = f.Call("state", R"({"actor":"player"})");
    CHECK(again["code"].AsString() == first["code"].AsString());
    CHECK(f.changed.size() == 1);
    CHECK(FromJson(first["arms"])->Group(Place::Field)->charge == Charge::Horse);
    // another actor (a follower, DHR-41) is shown arms generated for them, but nothing is stored for them
    CHECK(f.Call("state", R"({"actor":"Skyrim.esm|0x13BAB"})")["arms"].IsObject());
    CHECK(!f.store.Get("Skyrim.esm|0x13BAB"));
}

TEST("requests: arms seeded after a stone are the player's at once")
{
    Fixture f;
    f.Call("state", "{}");
    CHECK(!f.store.Provisional("player"));
    CHECK(!ReseedForStone(f.context));
}

TEST("requests: arms seeded before a stone wait for it, and the first stone seeds them again, once")
{
    Fixture f;
    f.stone = "";
    const auto first = f.Call("state", "{}");
    CHECK(f.store.Provisional("player"));
    CHECK(f.logged.back().find("provisional") != std::string::npos);
    // still no stone: nothing happens
    CHECK(!ReseedForStone(f.context));
    CHECK(f.Call("state", "{}")["code"].AsString() == first["code"].AsString());
    // the Steed Stone: seeded again with horses, and the page's next state shows them
    f.stone = "steed";
    CHECK(ReseedForStone(f.context));
    CHECK(!f.store.Provisional("player"));
    CHECK(f.changed.size() == 2);
    CHECK(f.logged.back().find("took the steed stone") != std::string::npos);
    const auto after = f.Call("state", "{}");
    CHECK(FromJson(after["arms"])->Group(Place::Field)->charge == Charge::Horse);
    CHECK(*FromJson(after["arms"]) == Seeded({ "Ysolda", "nord", "steed", "test" }));
    // a later stone changes nothing
    f.stone = "lord";
    CHECK(!ReseedForStone(f.context));
    CHECK(f.Call("state", "{}")["code"].AsString() == after["code"].AsString());
}

TEST("requests: a stone known by the time the page opens reseeds before it shows the arms")
{
    Fixture f;
    f.stone = "";
    f.Call("state", "{}");
    f.stone = "warrior";
    const auto shown = f.Call("state", "{}");
    CHECK(*FromJson(shown["arms"]) == Seeded({ "Ysolda", "nord", "warrior", "test" }));
    CHECK(!f.store.Provisional("player"));
}

TEST("requests: arms the player changed before a stone are kept when they take one")
{
    Fixture f;
    f.stone = "";
    f.Call("state", "{}");
    const auto mine = R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["azure","or"]}})";
    f.Call("set", std::string(R"({"arms":)") + mine + "}");
    CHECK(!f.store.Provisional("player"));
    f.stone = "steed";
    CHECK(!ReseedForStone(f.context));
    CHECK(f.store.Get("player")->division == Division::PerPale);
}

TEST("requests: render batches specs with their problems, and refuses bad specs")
{
    Fixture f;
    const auto reply = f.Call("render", R"({"specs":[
        {"v":1,"shape":"heater","field":{"division":"plain","tinctures":["or"]},"ordinaries":[{"type":"fess","tincture":"argent"}]},
        {"v":1,"shape":"round","field":{"division":"plain","tinctures":["or"]},"ordinaries":[{"type":"fess","tincture":"gules"}]}]})");
    CHECK(reply["svgs"].Size() == 2);
    CHECK(reply["problems"][0][0].AsString() == "ordinary-on-field:fess");
    CHECK(reply["problems"][1].Size() == 0);
    CHECK(!reply["more"].AsBool());
    CHECK(f.Call("render", R"({"specs":[{"v":1,"shape":"oval"}]})")["error"].AsString() == "spec 0");
    CHECK(f.Call("render", R"({"specs":"no"})")["error"].AsString() == "specs");
}

TEST("requests: wears gives the arms as the shield, cape, tabard, barding and banner wear them (DHR-98)")
{
    Fixture f;
    const auto reply = f.Call("wears", R"({"arms":{"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"fess","tincture":"or"}]}})");
    // the in-world documents, each in its own frame
    CHECK(reply["painted"].AsString().find("viewBox=\"10 8 180 224\"") != std::string::npos);
    CHECK(reply["cape"].AsString().find("viewBox=\"0 0 200 480\"") != std::string::npos);
    CHECK(reply["tabard"].AsString().find("viewBox=\"0 0 200 200\"") != std::string::npos);
    CHECK(reply["barding"].AsString().find("viewBox=\"0 0 680 200\"") != std::string::npos);
    CHECK(reply["cloth"].AsString().find("viewBox=\"10 10 180 220\"") != std::string::npos);
    // ids of their own, so the five can share a page
    for (const char* key : { "painted", "cape", "tabard", "barding", "cloth" })
        for (const char* other : { "dhr-w-sh-", "dhr-w-cp-", "dhr-w-tb-", "dhr-w-bd-", "dhr-w-cl-" }) {
            const bool mine = (std::string_view(key) == "painted" && std::string_view(other) == "dhr-w-sh-") ||
                              (std::string_view(key) == "cape" && std::string_view(other) == "dhr-w-cp-") ||
                              (std::string_view(key) == "tabard" && std::string_view(other) == "dhr-w-tb-") ||
                              (std::string_view(key) == "barding" && std::string_view(other) == "dhr-w-bd-") ||
                              (std::string_view(key) == "cloth" && std::string_view(other) == "dhr-w-cl-");
            if (!mine) CHECK(reply[key].AsString().find(other) == std::string::npos);
        }
    // the five fit a reply with room to spare
    CHECK(reply.Dump().size() < 600 * 1024);
    CHECK(f.Call("wears", R"({"arms":{"v":1,"shape":"oval"}})")["error"].AsString() == "arms");
    CHECK(f.Call("wears", R"({})")["error"].AsString() == "arms");
}

TEST("requests: render's views close in on the chief's middle charge, the whole chief or the field's centre (DHR-43)")
{
    Fixture f;
    const auto specs = R"([
        {"v":1,"shape":"heater","field":{"division":"plain","tinctures":["vert"]},"ordinaries":[{"type":"chief","tincture":"argent"}],"charges":[{"id":"tree","count":3,"tincture":"gules","place":"onChief"}]},
        {"v":1,"shape":"heater","field":{"division":"plain","tinctures":["vert"]}}])";
    const auto whole = f.Call("render", std::string(R"({"specs":)") + specs + "}");
    const auto close = f.Call("render", std::string(R"({"view":"chief","specs":)") + specs + "}");
    CHECK(whole["svgs"][0].AsString().find("viewBox=\"0 0 200 240\"") != std::string::npos);
    // the heater: the middle two fifths of its width (180), from just above its top (8) to a little below the chief
    CHECK(close["svgs"][0].AsString().find("viewBox=\"64 6 72 74.7\"") != std::string::npos);
    // no chief: the whole shield, as before
    CHECK(close["svgs"][1].AsString() == whole["svgs"][1].AsString());
    // any other view is the whole shield
    CHECK(f.Call("render", std::string(R"({"view":"field","specs":)") + specs + "}")["svgs"][0].AsString() == whole["svgs"][0].AsString());
    // the whole chief, edge to edge, for its line and how many: still needs a chief
    const auto strip = f.Call("render", std::string(R"({"view":"chiefStrip","specs":)") + specs + "}");
    CHECK(strip["svgs"][0].AsString().find("viewBox=\"8 6 184 78.7\"") != std::string::npos);
    CHECK(strip["svgs"][1].AsString() == whole["svgs"][1].AsString());
    // the middle of the chief's lower edge (70.7 on the heater), for its line
    const auto edge = f.Call("render", std::string(R"({"view":"chiefEdge","specs":)") + specs + "}");
    CHECK(edge["svgs"][0].AsString().find("viewBox=\"64 43.7 72 54\"") != std::string::npos);
    // the field's centre, for the lines of partition and the ordinary's line: a square round the fess point (100 104
    // on the heater), with or without a chief
    const auto centre = f.Call("render", std::string(R"({"view":"centre","specs":)") + specs + "}");
    CHECK(centre["svgs"][1].AsString().find("viewBox=\"42.4 46.4 115.2 115.2\"") != std::string::npos);
    CHECK(centre["svgs"][0].AsString().find("viewBox=\"0 0 200 240\"") == std::string::npos);
}

TEST("requests: set stores and announces; roll keeps locks; import reads codes")
{
    Fixture    f;
    const auto set = f.Call("set", R"({"arms":{"v":1,"shape":"kite","field":{"division":"plain","tinctures":["vert"]}}})");
    CHECK(set["blazon"].AsString() == "Vert");
    CHECK(f.store.Get("player")->shape == Shape::Kite);
    CHECK(f.changed.size() == 1);
    CHECK(f.Call("set", R"({"arms":{"v":1,"shape":"oval"}})")["error"].AsString() == "arms");

    for (int i = 0; i < 20; ++i) {
        const auto roll = f.Call("roll", R"({"arms":{"v":1,"shape":"kite","field":{"division":"plain","tinctures":["vert"]}},"locks":{"shape":true}})");
        CHECK(FromJson(roll["arms"])->shape == Shape::Kite);
        CHECK(roll["problems"].Size() == 0);
    }
    CHECK(f.store.Get("player")->shape == Shape::Kite);  // a roll isn't stored

    const auto code = Encode(*f.store.Get("player"));
    CHECK(FromJson(f.Call("import", "{\"code\":\"" + code + "\"}")["arms"]) == f.store.Get("player"));
    CHECK(f.Call("import", R"({"code":"DH2-nope"})")["error"].AsString() == "code");
    CHECK(!HandleRequest("fly", "{}", f.context));
    CHECK(f.Call("state", "not json")["error"].AsString() == "json");
}

TEST("requests: the language setting, Follow DovahHub, and DovahHub's own language")
{
    Fixture f;
    CHECK(f.Call("state", "{}")["language"].AsString() == "en");  // follow, and DovahHub hasn't said
    CHECK(f.Call("settings", "{}")["language"].AsString() == "follow");
    // DovahHub sends its language with a section request (DHUB-58): remembered, and follow now uses it
    f.Call("section", R"({"tab":"character","actor":"player","language":"de"})");
    CHECK(f.settings.lastHubLanguage == "de");
    CHECK(f.Call("state", "{}")["language"].AsString() == "de");
    const int saves = f.saves;
    f.Call("settings", R"({"language":"de"})");
    CHECK(f.saves == saves);  // the same language again isn't saved again
    // the player picks Japanese: it wins over DovahHub's
    CHECK(f.Call("setting", R"({"key":"language","value":"ja"})").IsObject());
    CHECK(f.settings.language == "ja");
    CHECK(f.Call("state", "{}")["language"].AsString() == "ja");
    CHECK(f.Call("setting", R"({"key":"language","value":"xx"})")["error"].AsString() == "value");
    CHECK(f.Call("setting", R"({"key":"colour","value":"en"})")["error"].AsString() == "key");
    // the rule of tincture: on by default, a boolean, reported with the state
    CHECK(f.Call("state", "{}")["rule"].AsBool());
    CHECK(f.Call("setting", R"({"key":"rule","value":false})").IsObject());
    CHECK(!f.settings.rule);
    CHECK(!f.Call("state", "{}")["rule"].AsBool());
    CHECK(f.Call("setting", R"({"key":"rule","value":"no"})")["error"].AsString() == "value");
}

TEST("requests: the Character section shows the blazon under a translated label")
{
    Fixture f;
    CHECK(f.Call("section", R"({"tab":"character","actor":"player"})").Size() == 0);  // no arms yet
    f.Call("state", "{}");
    f.settings.language = "fr";
    const auto rows = f.Call("section", R"({"tab":"character","actor":"player"})");
    CHECK(rows.Size() == 1);
    CHECK(rows[0]["label"].AsString() == "Blason");
    CHECK(rows[0]["value"].AsString().find("horses' heads couped") != std::string::npos);
    CHECK(f.Call("section", R"({"tab":"bestiary","actor":"Frost Troll"})").Size() == 0);
}

TEST("settings: the schema is in the effective language; the INI round-trips")
{
    Settings s;
    s.language = "de";
    const auto schema = json::Parse(SettingsSchema(s));
    CHECK(schema.has_value());
    CHECK((*schema)["title"].AsString() == "DovahHeraldry");
    CHECK((*schema)["settings"][0]["label"].AsString() == "Sprache");
    CHECK((*schema)["settings"][0]["options"].Size() == 11);
    CHECK((*schema)["settings"][0]["options"][0]["label"].AsString() == "DovahHub folgen");
    CHECK((*schema)["settings"][0]["value"].AsString() == "de");
    CHECK((*schema)["settings"][1]["key"].AsString() == "rule");
    CHECK((*schema)["settings"][1]["label"].AsString() == "Tingierungsregel befolgen");
    CHECK((*schema)["settings"][1]["value"].AsBool());
    CHECK((*schema)["settings"][2]["key"].AsString() == "finish");
    CHECK((*schema)["settings"][2]["label"].AsString() == "Oberfläche");
    CHECK((*schema)["settings"][2]["type"].AsString() == "choice");
    CHECK((*schema)["settings"][2]["options"].Size() == 5);
    CHECK((*schema)["settings"][2]["options"][4]["value"].AsString() == "weathered");  // DHR-101
    CHECK((*schema)["settings"][2]["options"][4]["label"].AsString() == "Verwittert");
    CHECK((*schema)["settings"][2]["options"][0]["value"].AsString() == "enamelPaint");
    CHECK((*schema)["settings"][2]["options"][0]["label"].AsString() == "Email und Farbe");
    CHECK((*schema)["settings"][2]["options"][3]["value"].AsString() == "flat");
    CHECK((*schema)["settings"][2]["value"].AsString() == "enamelPaint");
    s.lastHubLanguage = "ko";
    s.rule = false;
    s.finish = Finish::Quiet;
    const auto back = Settings::FromIni(s.ToIni());
    CHECK(back.language == "de" && back.lastHubLanguage == "ko" && !back.rule && back.finish == Finish::Quiet);
    CHECK(Settings::FromIni("sFinish=glossy").finish == Finish::EnamelPaint);
    CHECK(Settings::FromIni("sFinish=flat").finish == Finish::Flat);
    CHECK(Settings::FromIni("bRuleOfTincture=maybe").rule);
    CHECK(Settings::FromIni("[General]\nsLanguage=klingon\n").language == "follow");
    CHECK(Settings{}.Effective() == "en");
}

TEST("settings: Banners in my homes, on by default, translated, saved and set by request (DHR-32)")
{
    Settings s;
    s.language = "fr";
    CHECK(s.homeBanners);
    const auto schema = json::Parse(SettingsSchema(s));
    CHECK(schema.has_value());
    CHECK((*schema)["settings"][3]["key"].AsString() == "homeBanners");
    CHECK((*schema)["settings"][3]["type"].AsString() == "toggle");
    CHECK((*schema)["settings"][3]["label"].AsString() == "Bannières dans mes demeures");
    CHECK((*schema)["settings"][3]["value"].AsBool());
    s.homeBanners = false;
    CHECK(!Settings::FromIni(s.ToIni()).homeBanners);
    CHECK(Settings::FromIni("bHomeBanners=maybe").homeBanners);

    Fixture f;
    CHECK(f.Call("settings", "{}")["homeBanners"].AsBool());
    CHECK(f.Call("setting", R"({"key":"homeBanners","value":false})").IsObject());
    CHECK(!f.Call("settings", "{}")["homeBanners"].AsBool());
    CHECK(f.Call("setting", R"({"key":"homeBanners","value":"no"})")["error"].AsString() == "value");
}

TEST("requests: the finish setting, the large shield's grain, and thumbnails without it")
{
    Fixture f;
    const auto first = f.Call("state", "{}");
    CHECK(first["svg"].AsString().find("<filter") != std::string::npos);  // Enamel and paint by default: the main view has the grain
    CHECK(f.Call("settings", "{}")["finish"].AsString() == "enamelPaint");
    const auto spec = ToJson(*FromJson(first["arms"])).Dump();
    const auto thumbs = f.Call("render", "{\"specs\":[" + spec + "," + spec + "]}");
    CHECK(thumbs["svgs"].Size() == 2);
    for (std::size_t i = 0; i < thumbs["svgs"].Size(); ++i) {
        CHECK(thumbs["svgs"][i].AsString().find("<filter") == std::string::npos);
        CHECK(thumbs["svgs"][i].AsString().find("<radialGradient") != std::string::npos);
    }
    CHECK(f.Call("setting", R"({"key":"finish","value":"glossy"})")["error"].AsString() == "value");
    CHECK(f.Call("setting", R"({"key":"finish","value":7})")["error"].AsString() == "value");
    CHECK(f.saves == 0);
    CHECK(f.Call("setting", R"({"key":"finish","value":"flat"})").IsObject());
    CHECK(f.saves == 1 && f.settings.finish == Finish::Flat);
    CHECK(f.Call("settings", "{}")["finish"].AsString() == "flat");
    const auto flat = f.Call("state", "{}")["svg"].AsString();
    CHECK(flat.find("<filter") == std::string::npos && flat.find("<radialGradient") == std::string::npos && flat.find("#15120f") != std::string::npos);
    CHECK(f.Call("setting", R"({"key":"finish","value":"enamel"})").IsObject());
    const auto enamel = f.Call("state", "{}")["svg"].AsString();
    CHECK(enamel.find("<filter") == std::string::npos && enamel.find("#b8892e") != std::string::npos);
}

TEST("requests: banners beside the arms, the switch, the copy, the roll, thumbnails and DH3 import")
{
    Fixture f;
    auto state = f.Call("state", "{}");
    CHECK(state["mode"].AsString() == "heraldic" && state["banner"].IsNull());
    // the first switch to the banner starts it from the arms
    f.changed.clear();
    auto mode = f.Call("banner-mode", R"({"mode":"banner"})");
    CHECK(mode["mode"].AsString() == "banner" && mode["banner"]["banner"]["kind"].AsString() == "banner");
    CHECK(mode["banner"]["svg"].AsString().find("<filter") != std::string::npos);  // the large view has the grain
    CHECK(mode["banner"]["code"].AsString().starts_with("DH3-"));
    CHECK(f.changed.size() == 1 && f.changed[0] == "player");
    state = f.Call("state", "{}");
    CHECK(state["mode"].AsString() == "banner" && !state["banner"].IsNull() && !state["arms"].IsNull());
    // the Character tab says so instead of the blazon
    const auto rows = f.Call("section", R"({"tab":"character"})");
    CHECK(rows.Size() == 1 && rows[0]["value"].AsString() == "A banner of your own design");
    // set, refused, roll (colours only, not stored), thumbnails without grain
    const auto set = f.Call("banner-set", R"({"banner":{"shape":"flag","layers":[{"art":"dragon","x":100,"y":120,"size":80,"colour":"or"}]}})");
    CHECK(set["banner"]["shape"].AsString() == "flag" && f.banners.Get("player")->layers.size() == 1);
    CHECK(f.Call("banner-set", R"({"banner":{"layers":[{"art":"griffin"}]}})")["error"].AsString() == "banner");
    const auto rolled = f.Call("banner-roll", R"({"banner":{"shape":"flag","layers":[{"art":"dragon","x":100,"y":120,"size":80,"colour":"or"}]}})");
    CHECK(rolled["banner"]["layers"][0]["x"].AsNumber() == 100 && f.banners.Get("player")->layers[0].colour == static_cast<int>(Tincture::Or));
    const auto thumbs = f.Call("banner-render", R"({"banners":[{"layers":[{"art":"sun","colour":"or"}]},{"shape":"flag"}]})");
    CHECK(thumbs["svgs"].Size() == 2 && thumbs["svgs"][0].AsString().find("<filter") == std::string::npos && !thumbs["more"].AsBool(true));
    CHECK(f.Call("banner-render", R"({"banners":[{"shape":"nope"}]})")["error"].AsString() == "banner 0");
    // import tells the kinds apart
    const auto code = set["code"].AsString();
    const auto imported = f.Call("import", "{\"code\":\"" + code + "\"}");
    CHECK(imported["kind"].AsString() == "banner" && imported["banner"]["shape"].AsString() == "flag");
    const auto arms = f.Call("import", "{\"code\":\"" + state["code"].AsString() + "\"}");
    CHECK(arms["kind"].AsString() == "arms" && !arms["arms"].IsNull());
    // the copy from the arms replaces the banner; back to the heraldic arms keeps it
    CHECK(!f.Call("banner-from-arms", "{}")["banner"].IsNull());
    CHECK(f.banners.Get("player")->shape != BannerShape::Flag);
    CHECK(f.Call("banner-mode", R"({"mode":"heraldic"})")["mode"].AsString() == "heraldic");
    CHECK(!f.banners.Shown("player") && f.banners.Get("player").has_value());
    CHECK(f.Call("section", R"({"tab":"character"})")[0]["label"].AsString() == "Blazon");
    CHECK(f.Call("banner-mode", R"({"mode":"tapestry"})")["error"].AsString() == "mode");
}

TEST("requests: parse reads a typed blazon on the shield's shape, or says where it stops making sense (DHR-19)")
{
    Fixture    f;
    const auto ok = f.Call("parse", R"({"text":"Gules, a tower Or","shape":"kite"})");
    const auto arms = FromJson(ok["arms"]);
    CHECK(arms && arms->shape == Shape::Kite && arms->tinctures[0] == Tincture::Gules);
    CHECK(ok["blazon"].AsString() == "Gules, a tower Or" && !ok["svg"].AsString().empty());
    // not stored: the page sets it
    CHECK(f.store.Get("player") != arms);
    const auto bad = f.Call("parse", R"({"text":"Gules, a towr Or","shape":"heater"})");
    CHECK(bad["error"].AsString() == "blazon" && bad["at"].AsNumber(-1) == 9 && bad["length"].AsNumber(-1) == 4);
    CHECK(f.Call("parse", R"({"text":42})")["error"].AsString() == "blazon");
}

TEST("requests: the armory saves, lists, loads and deletes named designs, kept in their own file (DHR-19)")
{
    Fixture    f;
    const auto tower = R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["gules"]},"charges":[{"id":"tower","tincture":"or","count":1,"place":"field"}]})";
    const auto wolf = R"({"v":1,"shape":"kite","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"wolfRampant","tincture":"argent","count":1,"place":"field","armed":"gules"}]})";
    CHECK(f.Call("armory", R"({"op":"list"})")["designs"].Size() == 0);
    auto saved = f.Call("armory", std::string(R"({"op":"save","name":"  My   tower ","arms":)") + tower + "}");
    CHECK(saved["designs"].Size() == 1 && saved["designs"][0]["name"].AsString() == "My tower" && saved["designs"][0]["blazon"].AsString() == "Gules, a tower Or");
    saved = f.Call("armory", std::string(R"({"op":"save","name":"Wolf","arms":)") + wolf + "}");
    CHECK(saved["designs"].Size() == 2);
    // kept in the file, which is all a new game needs: another context reading the same text sees them
    CHECK(ReadArmory(f.armory).size() == 2);
    // load: the arms, not set
    const auto before = f.store.Get("player");
    const auto loaded = f.Call("armory", R"({"op":"load","name":"my TOWER"})");
    const auto arms = FromJson(loaded["arms"]);
    CHECK(arms && arms->tinctures[0] == Tincture::Gules && loaded["blazon"].AsString() == "Gules, a tower Or");
    CHECK(f.store.Get("player") == before);
    // the same name again saves over it, in its place
    saved = f.Call("armory", std::string(R"({"op":"save","name":"MY TOWER","arms":)") + wolf + "}");
    CHECK(saved["designs"].Size() == 2 && saved["designs"][0]["name"].AsString() == "MY TOWER" && saved["designs"][0]["blazon"].AsString() == saved["designs"][1]["blazon"].AsString());
    // delete
    CHECK(f.Call("armory", R"({"op":"delete","name":"wolf"})")["designs"].Size() == 1);
    CHECK(f.Call("armory", R"({"op":"delete","name":"wolf"})")["error"].AsString() == "missing");
    CHECK(f.Call("armory", R"({"op":"load","name":"wolf"})")["error"].AsString() == "missing");
    // refusals: no name, bad arms, a full armory, a file that can't be written (and nothing changes)
    CHECK(f.Call("armory", std::string(R"({"op":"save","name":"   ","arms":)") + tower + "}")["error"].AsString() == "name");
    CHECK(f.Call("armory", R"({"op":"save","name":"x","arms":{"v":1}})")["error"].AsString() == "arms");
    for (std::size_t i = ReadArmory(f.armory).size(); i < kMaxDesigns; ++i) f.Call("armory", std::string(R"({"op":"save","name":"d)") + std::to_string(i) + R"(","arms":)" + tower + "}");
    CHECK(ReadArmory(f.armory).size() == kMaxDesigns);
    CHECK(f.Call("armory", std::string(R"({"op":"save","name":"one more","arms":)") + tower + "}")["error"].AsString() == "full");
    f.writable = false;
    const auto kept = f.armory;
    CHECK(f.Call("armory", R"({"op":"delete","name":"d5"})")["error"].AsString() == "armory");
    CHECK(f.armory == kept);
}

TEST("armory: names are tidied and capped; a damaged file keeps what it can read (DHR-19)")
{
    CHECK(CleanDesignName("  a \t b  ") == "a b");
    CHECK(!CleanDesignName("   \n "));
    CHECK(CleanDesignName(std::string(100, 'x'))->size() == kMaxDesignName);
    CHECK(CleanDesignName("Ysolda\xE2\x80\x99s arms") == "Ysolda\xE2\x80\x99s arms");
    const auto e = std::string(50, 'a') + "\xC3\xA9";
    CHECK(CleanDesignName("\xC3\xA9" + std::string(50, 'a'))->size() == kMaxDesignName + 1);  // é counts as one character
    CHECK(ReadArmory("").empty() && ReadArmory("not json").empty());
    const auto designs = ReadArmory(R"({"v":1,"designs":[{"name":"ok","code":"DH2-AgMAAv8AAQ0AAQAAaw"},{"name":"bad","code":"DH2-nope"},{"name":"OK","code":"DH2-AgMAAv8AAQ0AAQAAaw"},{"code":"x"}]})");
    CHECK(designs.size() == 1 && designs[0].name == "ok");
    CHECK(ReadArmory(WriteArmory(designs)) == designs);
}

TEST("requests: married, the player's arms impaled with the spouse's; the spouse is in the party to give arms to (DHR-21)")
{
    Fixture f;
    f.Call("state", "{}");
    CHECK(f.Call("state", "{}")["spouse"].IsNull());
    CHECK(f.Call("impaled", "{}")["error"].AsString() == "spouse");
    f.married = PartyMember{ "Skyrim.esm|0x13BBC", "Ysolda" };
    const auto state = f.Call("state", "{}");
    CHECK(state["spouse"]["key"].AsString() == "Skyrim.esm|0x13BBC" && state["spouse"]["name"].AsString() == "Ysolda");
    // in the party, marked, even when not following
    bool listed = false;
    for (const auto& m : f.Call("party", "{}")["party"].Items())
        if (m["key"].AsString() == "Skyrim.esm|0x13BBC") listed = m["spouse"].AsBool(false);
    CHECK(listed);
    // the impaled arms: mine on the left, theirs (generated until set) on the right; the blazon says so
    const auto impaled = f.Call("impaled", "{}");
    CHECK(impaled["svg"].AsString().starts_with("<svg") && impaled["svg"].AsString().find("nan") == std::string::npos);
    const auto mine = Blazon(*f.store.Get("player"));
    CHECK(impaled["blazon"].AsString().starts_with(mine + "; impaling "));
    // once the spouse has arms of their own, the impalement shows them
    f.Call("set", R"({"actor":"Skyrim.esm|0x13BBC","arms":{"v":1,"shape":"heater","field":{"division":"plain","tinctures":["vert"]},"charges":[{"id":"crown","tincture":"or","count":1,"place":"field"}]}})");
    CHECK(f.Call("impaled", "{}")["blazon"].AsString() == mine + "; impaling Vert, a crown Or");
}

TEST("render: quartered arms, each coat in its two quarters, in proportion, in every form (DHR-99)")
{
    Arms mine;
    mine.tinctures[0] = Tincture::Azure;
    mine.ordinaries.push_back({ OrdinaryType::Fess, Tincture::Or });
    Arms theirs;
    theirs.tinctures[0] = Tincture::Gules;
    theirs.ordinaries.push_back({ OrdinaryType::Chevron, Tincture::Argent });
    const auto whole = RenderQuartered(mine, theirs, { "q-", 0, Finish::EnamelPaint, true });
    CHECK(whole.find("viewBox=\"0 0 200 240\"") != std::string::npos);
    // four quarters, each clipped to its own rectangle, the heater divided at its fess point (100, 104)
    for (const char* q : { "q-q1", "q-q2", "q-q3", "q-q4" }) CHECK(whole.find(std::string("<clipPath id=\"") + q + "\">") != std::string::npos);
    CHECK(whole.find("<rect x=\"10\" y=\"8\" width=\"90\" height=\"96\"/>") != std::string::npos);
    CHECK(whole.find("<rect x=\"100\" y=\"104\" width=\"90\" height=\"128\"/>") != std::string::npos);
    CHECK(whole.find("M100 0V240M0 104H200") != std::string::npos);
    // both coats' fields, twice each
    const auto count = [&](const std::string& a_text) {
        std::size_t n = 0;
        for (auto at = whole.find(a_text); at != std::string::npos; at = whole.find(a_text, at + 1)) ++n;
        return n;
    };
    CHECK(count(std::string("fill=\"") + std::string(Hex(Tincture::Azure, Finish::EnamelPaint)) + "\"") >= 2);
    CHECK(count(std::string("fill=\"") + std::string(Hex(Tincture::Gules, Finish::EnamelPaint)) + "\"") >= 2);
    // every id once
    std::vector<std::string> ids;
    for (auto at = whole.find(" id=\""); at != std::string::npos; at = whole.find(" id=\"", at + 1)) {
        const auto from = at + 5;
        ids.push_back(whole.substr(from, whole.find('"', from) - from));
    }
    std::ranges::sort(ids);
    CHECK(std::ranges::adjacent_find(ids) == ids.end());
    // the in-world forms, in their frames
    RenderOptions o{ "f-", 0, Finish::EnamelPaint, false };
    o.cape = true;
    CHECK(RenderQuartered(mine, theirs, o).find("viewBox=\"0 0 200 480\"") != std::string::npos);
    o.cape = false;
    o.tabard = true;
    CHECK(RenderQuartered(mine, theirs, o).find("viewBox=\"0 0 200 200\"") != std::string::npos);
    o.tabard = false;
    o.barding = true;
    CHECK(RenderQuartered(mine, theirs, o).find("viewBox=\"0 0 680 200\"") != std::string::npos);
    o.barding = false;
    o.cloth = true;
    const auto cloth = RenderQuartered(mine, theirs, o);
    CHECK(cloth.find("viewBox=\"10 10 180 220\"") != std::string::npos);
    CHECK(cloth.find("M100 0V240M0 120H200") != std::string::npos);  // on cloth, the middle of the box
}

TEST("render: impaled arms, each coat in its half with its charges in proportion, on the dexter's shape (DHR-21)")
{
    Arms a, b;
    a.shape = Shape::Kite;
    a.tinctures[0] = Tincture::Gules;
    a.groups.push_back({ Charge::Tower, Tincture::Or });
    a.ordinaries.push_back({ OrdinaryType::Bordure, Tincture::Sable, Line::Straight });
    b.shape = Shape::Round;
    b.tinctures[0] = Tincture::Azure;
    b.groups.push_back({ Charge::WolfRampant, Tincture::Argent });
    const auto svg = RenderImpaled(a, b, { "m", 0, Finish::Flat });
    CHECK(svg.starts_with("<svg") && svg.find("nan") == std::string::npos);
    // both coats, each clipped to its half, the line between them, on the kite
    CHECK(svg.find("url(#mL)") != std::string::npos && svg.find("url(#mR)") != std::string::npos && svg.find("url(#ms)") != std::string::npos);
    CHECK(svg.find(std::string(ShieldPath(Shape::Kite))) != std::string::npos);
    CHECK(svg.find(Hex(Tincture::Gules, Finish::Flat)) != std::string::npos && svg.find(Hex(Tincture::Azure, Finish::Flat)) != std::string::npos);
    // the charges keep their shape: drawn twice as tall as the narrowing leaves them, so square again
    CHECK(svg.find("scale(0.5 1)") != std::string::npos);
    // the bordure runs round the shield's own edge (drawn back out of the narrowing), not round the narrowed coat
    CHECK(svg.find("scale(2 1)") != std::string::npos);
    // a coat drawn alone is as it was
    CHECK(RenderSvg(a, { "m", 0 }).find("scale(2 1)") == std::string::npos);
}

TEST("requests: a follower bearing the player's arms with a difference keeps the earned part they bear when edited (DHR-91)")
{
    Fixture    f;
    const auto dragon = R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"dragon","tincture":"or","count":1,"place":"field"}]})";
    const std::string lydia = "Skyrim.esm|0xA2C94";
    CHECK(!f.Call("set", std::string(R"({"arms":)") + dragon + "}")["arms"].IsNull());  // borne before Unlocks was on
    CHECK(f.Call("setting", R"({"key":"unlocks","value":true})").IsObject() && f.settings.unlocks);
    CHECK(f.Call("difference", R"({"actor":"Skyrim.esm|0xA2C94","kind":"label"})")["difference"].AsString() == "label");
    const auto theirs = f.Call("state", R"({"actor":"Skyrim.esm|0xA2C94"})")["arms"];
    CHECK(theirs["charges"][0]["id"].AsString() == "dragon");
    // edited as they bear them: their own now, with the dragon
    CHECK(!f.Call("set", std::string(R"({"actor":"Skyrim.esm|0xA2C94","arms":)") + theirs.Dump() + "}")["arms"].IsNull());
    CHECK(f.store.Get(lydia) && f.store.DifferenceOf(lydia) == Difference::None && f.store.Get(lydia)->groups.size() == 1);
    // someone who didn't bear it still can't be given it
    CHECK(f.Call("set", std::string(R"({"actor":"Skyrim.esm|0x13BBF","arms":)") + dragon + "}")["error"].AsString() == "locked");
}

TEST("requests: with Unlocks on, the dragon waits for a dragon soul: greyed, refused, never rolled; kept where borne (DHR-20)")
{
    Fixture    f;
    const auto dragon = R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"dragon","tincture":"or","count":1,"place":"field"}]})";
    const auto tower = R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"tower","tincture":"or","count":1,"place":"field"}]})";
    // off (the default): nothing is locked
    CHECK(!f.settings.unlocks);
    // DHR-68: with Unlocks off only the nine Thanes' cantons are still to be earned
    CHECK(f.Call("state", "{}")["toEarn"].Size() == 9 && f.Call("state", "{}")["locked"].Size() == 0);
    CHECK(!f.Call("set", std::string(R"({"arms":)") + dragon + "}")["arms"].IsNull());
    // on: a set request turns it on, and the dragon is locked
    CHECK(f.Call("setting", R"({"key":"unlocks","value":true})").IsObject() && f.settings.unlocks);
    CHECK(f.Call("state", "{}")["toEarn"][0].AsString() == "dragon");
    // arms that bear the dragon already keep it, and say so
    CHECK(f.Call("state", "{}")["locked"].Size() == 1);
    CHECK(!f.Call("set", std::string(R"({"arms":)") + dragon + "}")["arms"].IsNull());
    CHECK(f.Call("state", "{}")["arms"]["charges"][0]["id"].AsString() == "dragon");
    // once without it, it can't be put back
    CHECK(f.Call("set", std::string(R"({"arms":)") + tower + "}")["locked"].Size() == 0);
    CHECK(f.Call("set", std::string(R"({"arms":)") + dragon + "}")["error"].AsString() == "locked");
    // the grid greys it: render's problems say which grant
    const auto r = f.Call("render", std::string(R"({"specs":[)") + dragon + "," + tower + "]}");
    CHECK(r["problems"][0][0].AsString() == "locked:dragon" && r["problems"][1].Size() == 0);
    // a roll never draws it
    for (int i = 0; i < 300; ++i) {
        const auto rolled = f.Call("roll", "{}");
        for (const auto& g : rolled["arms"]["charges"].Items()) CHECK(g["id"].AsString() != "dragon");
    }
    // earned: open again
    f.earned.Add(Grant::Dragon);
    // Sovngarde's sun is left to earn (DHR-20, part 2), and the nine holds' cantons (DHR-20, thanes)
    const auto left = f.Call("state", "{}")["toEarn"];
    CHECK(left.Size() == 16 && left[0].AsString() == "sovngarde" && left[1].AsString() == "thane-haafingar" && left[9].AsString() == "thane-winterhold" &&
          left[10].AsString() == "arch-mage" && left[13].AsString() == "listener" && left[15].AsString() == "reclamator");  // the guilds' offices, the deeds
    CHECK(!f.Call("set", std::string(R"({"arms":)") + dragon + "}")["arms"].IsNull());
    // in the INI
    CHECK(Settings::FromIni(f.settings.ToIni()).unlocks && !Settings::FromIni("bUnlocks=maybe").unlocks);
}

TEST("earned: kept per save as bits, unknown grants dropped; a roll with nothing barred is the same roll (DHR-20)")
{
    Earned e;
    CHECK(!e.Has(Grant::Dragon));
    e.Add(Grant::Dragon);
    Earned back;
    CHECK(back.Read(e.Write(), Earned::kFormatVersion) && back == e && back.Has(Grant::Dragon));
    CHECK(!back.Read(e.Write(), 99) && !back.Has(Grant::Dragon));
    const std::vector<std::uint8_t> future{ 0xFF, 0xFF, 0, 0 };
    CHECK(back.Read(future, 1) && back.bits == 0xFFFFu && back.answered == 0);  // a version 1 record: sixteen grants since DHR-20's sibling deeds
    // DHR-20, augmentations: version 2 adds the offers answered
    e.Answer(Grant::Dragon);
    CHECK(e.Write().size() == 8 && back.Read(e.Write(), Earned::kFormatVersion) && back == e && back.Answered(Grant::Dragon) && !back.Answered(Grant::Sovngarde));
    CHECK(!back.Read(future, Earned::kFormatVersion));  // version 2 is eight bytes
    e.answered = 0;
    Arms a;
    a.groups.push_back({ Charge::Dragon, Tincture::Or });
    CHECK(Missing(a, {}) == std::vector<Grant>{ Grant::Dragon } && Missing(a, e).empty());
    const std::vector<Charge> offices{ Charge::Eye, Charge::BattleAxe, Charge::Lozenge, Charge::Hand, Charge::Cogwheel };
    CHECK((Barred({}) == std::vector<Charge>{ Charge::Dragon, Charge::Sun, Charge::Eye, Charge::BattleAxe, Charge::Lozenge, Charge::Hand, Charge::Cogwheel }) &&
          (Barred(e) == std::vector<Charge>{ Charge::Sun, Charge::Eye, Charge::BattleAxe, Charge::Lozenge, Charge::Hand, Charge::Cogwheel }));
    // DHR-20, part 2: Sovngarde opens the sun, on its own bit
    Earned both = e;
    both.Add(Grant::Sovngarde);
    CHECK(Barred(both) == offices && GrantFor(Charge::Sun) == Grant::Sovngarde && Name(Grant::Sovngarde) == "sovngarde");
    CHECK(back.Read(both.Write(), Earned::kFormatVersion) && back == both);
    Arms sunny;
    sunny.groups.push_back({ Charge::Sun, Tincture::Or });
    CHECK(Missing(sunny, e) == std::vector<Grant>{ Grant::Sovngarde } && Missing(sunny, both).empty());
    for (std::uint32_t seed = 1; seed <= 200; ++seed) {
        Random r1(seed), r2(seed);
        CHECK(Roll(r1, Arms{}, Locks{}) == Roll(r2, Arms{}, Locks{}, Leanings{}));
    }
}

TEST("requests: with Unlocks on, a hold's canton waits for its Thane: greyed, refused; kept where borne (DHR-20, thanes)")
{
    Fixture    f;
    const auto whiterun = R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"thane":"whiterun"})";
    const auto plain = R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]}})";
    CHECK(f.Call("setting", R"({"key":"unlocks","value":true})").IsObject() && f.settings.unlocks);
    CHECK(f.Call("set", std::string(R"({"arms":)") + whiterun + "}")["error"].AsString() == "locked");
    const auto r = f.Call("render", std::string(R"({"specs":[)") + whiterun + "," + plain + "]}");
    CHECK(r["problems"][0][0].AsString() == "locked:thane-whiterun" && r["problems"][1].Size() == 0);
    f.earned.Add(Grant::ThaneWhiterun);
    const auto set = f.Call("set", std::string(R"({"arms":)") + whiterun + "}");
    CHECK(!set["arms"].IsNull() && set["arms"]["thane"].AsString() == "whiterun");
    CHECK(set["blazon"].AsString() == "Azure, a canton per bend Or and vert for Whiterun");
    // the setting's note names it
    CHECK(f.Call("state", "{}")["toEarn"].Size() == 16);
}

TEST("requests: with Unlocks off too, a hold's canton waits for its Thane; the rest stays open; borne ones are kept (DHR-68)")
{
    Fixture    f;
    const auto whiterun = R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"thane":"whiterun"})";
    const auto sunny = R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"sun","tincture":"or","count":1}]})";
    CHECK(!f.settings.unlocks);
    // the player isn't Whiterun's Thane: greyed and refused, though the sun (another earned part) stays open
    const auto r = f.Call("render", std::string(R"({"specs":[)") + whiterun + "," + sunny + "]}");
    CHECK(r["problems"][0].Size() == 1 && r["problems"][0][0].AsString() == "locked:thane-whiterun" && r["problems"][1].Size() == 0);
    CHECK(f.Call("set", std::string(R"({"arms":)") + whiterun + "}")["error"].AsString() == "locked");
    CHECK(!f.Call("set", std::string(R"({"arms":)") + sunny + "}")["arms"].IsNull());
    const auto state = f.Call("state", "{}");
    CHECK(state["toEarn"].Size() == 9 && state["toEarn"][0].AsString() == "thane-haafingar");
    // arms that bear it already (a design saved before) keep it, and stay settable with it
    Arms kept = *FromJson(json::Parse(whiterun).value());
    f.store.Set("player", kept);
    const auto again = f.Call("set", std::string(R"({"arms":)") + whiterun + "}");
    CHECK(!again["arms"].IsNull() && again["arms"]["thane"].AsString() == "whiterun");
    // made Thane (a save with nothing borne yet): open
    Fixture g;
    g.earned.Add(Grant::ThaneWhiterun);
    CHECK(g.Call("render", std::string(R"({"specs":[)") + whiterun + "]}")["problems"][0].Size() == 0);
    CHECK(!g.Call("set", std::string(R"({"arms":)") + whiterun + "}")["arms"].IsNull());
    CHECK(g.Call("state", "{}")["toEarn"].Size() == 8);
    // the holds the game couldn't read are named for the page to leave out; none when the context can't say
    CHECK(g.Call("state", "{}")["thaneUnread"].Size() == 0);
    g.unread = { Hold::Reach, Hold::Pale };
    g.context.thaneUnread = [&g] { return g.unread; };
    const auto unread = g.Call("state", "{}")["thaneUnread"];
    CHECK(unread.Size() == 2 && unread[0].AsString() == "reach" && unread[1].AsString() == "pale");
    // the setting's note says so
    const auto schema = SettingsSchema(g.settings);
    CHECK(schema.find("Whichever way this is set, a hold's canton is mine to bear only once I'm its Thane.") != std::string::npos);
}

TEST("requests: an earned canton is offered once on the Herald tab, yes puts it on, either answer is kept (DHR-20, augmentations)")
{
    Fixture f;
    // nothing earned: no offer
    CHECK(f.Call("state", "{}")["offer"].IsNull());
    f.earned.Add(Grant::ThaneWhiterun);
    f.earned.Add(Grant::Dragon);
    // the dragon first, in the table's order
    auto offer = f.Call("state", "{}")["offer"];
    CHECK(offer["grant"].AsString() == "dragon" && offer["hold"].IsNull());
    // not now: kept, and the next one is offered
    auto reply = f.Call("offer", R"({"grant":"dragon","accept":false})");
    CHECK(f.earned.Answered(Grant::Dragon) && reply["arms"]["augmentation"].IsNull());
    CHECK(reply["offer"]["grant"].AsString() == "thane-whiterun" && reply["offer"]["hold"].AsString() == "Whiterun");
    // yes: the canton goes on, in the canton's place (a plain canton there gives way)
    auto withCanton = FromJson(reply["arms"]).value();
    withCanton.ordinaries.push_back({ OrdinaryType::Canton, Tincture::Or });
    CHECK(Structure(withCanton).empty());
    f.store.Set("player", withCanton);
    reply = f.Call("offer", R"({"grant":"thane-whiterun","accept":true})");
    CHECK(reply["arms"]["thane"].AsString() == "whiterun" && reply["offer"].IsNull());
    for (const auto& o : reply["arms"]["ordinaries"].Items()) CHECK(o["type"].AsString() != "canton");
    CHECK(std::ranges::find(f.changed, std::string("player")) != f.changed.end());
    // a grant not earned, or one with nothing to offer, is refused
    CHECK(f.Call("offer", R"({"grant":"thane-rift","accept":true})")["error"].AsString() == "grant");
    f.earned.Add(Grant::Sovngarde);
    CHECK(f.Call("offer", R"({"grant":"sovngarde","accept":true})")["error"].AsString() == "grant");
    // offered even with Unlocks off (the default): never forced, still offered
    CHECK(!f.settings.unlocks);
}

TEST("requests: the 3D preview's spec for DovahHub, passed through as the plugin gives it (DHR-23)")
{
    Fixture f;
    // no previews (DovahHub too old, or none to give): an error the page words itself
    CHECK(f.Call("preview", "{}")["error"].AsString() == "preview");
    std::string asked;
    bool horse = false;
    f.context.previewSpec = [&](std::string_view a_actor, bool a_horse) -> std::optional<std::string> {
        asked = a_actor;
        horse = a_horse;
        if (a_horse) return a_actor == "player" ? std::optional<std::string>(R"({"wait":"drawing"})") : std::nullopt;
        if (a_actor != "player") return std::nullopt;
        return R"({"base":"Skyrim.esm|0x7","race":"Skyrim.esm|0x13746","sex":0,"armor":["DovahHeraldry.esp|0x804"],"overrides":[{"match":"ShieldFace","diffuse":"textures\\DovahHeraldry\\arms\\a.dds"}]})";
    };
    const auto reply = f.Call("preview", R"({"actor":"player"})");
    CHECK(asked == "player" && reply["spec"]["base"].AsString() == "Skyrim.esm|0x7" && reply["spec"]["overrides"][0]["match"].AsString() == "ShieldFace");
    CHECK(reply["spec"]["overrides"][0]["diffuse"].AsString() == "textures\\DovahHeraldry\\arms\\a.dds");
    CHECK(f.Call("preview", R"({"actor":"Skyrim.esm|0xA2C94"})")["error"].AsString() == "preview" && asked == "Skyrim.esm|0xA2C94" && !horse);
    // the barded horse: asked for as such; its texture still being drawn is a wait, no horse an error of its own
    const auto wait = f.Call("preview", R"({"actor":"player","horse":true})");
    CHECK(horse && wait["wait"].AsString() == "drawing" && wait["spec"].IsNull());
    CHECK(f.Call("preview", R"({"actor":"Skyrim.esm|0xA2C94","horse":true})")["error"].AsString() == "preview-horse");
    // anything that isn't a JSON object is refused
    f.context.previewSpec = [](std::string_view, bool) -> std::optional<std::string> { return std::string("not json"); };
    CHECK(f.Call("preview", "{}")["error"].AsString() == "preview");
}

// DHR-99: quartered arms in the model: JSON, share codes, the blazon, the rules, drawing, and the spouse's kept in step
TEST("requests: the player's arms quartered with the spouse's or a saved design, kept, shared and drawn (DHR-99)")
{
    Fixture f;
    const auto mine = *FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"fess","tincture":"or"}]})");
    const auto theirs = *FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["gules"]},"ordinaries":[{"type":"chevron","tincture":"argent"}]})");
    Arms q = mine;
    q.marshal = Marshal::QuarterlyCopy;
    q.quartered = { theirs };
    // JSON and back
    const auto j = ToJson(q);
    CHECK(j["marshal"]["kind"].AsString() == "quarterlyCopy");
    CHECK(*FromJson(j) == q);
    // share codes: format 14, back whole; arms not quartered keep their old code
    const auto code = Encode(q);
    CHECK(codes::FromB64(std::string_view(code).substr(4))->at(0) == 14);
    CHECK(*Decode(code) == q);
    CHECK(Encode(mine) == Encode(Arms(mine)));
    CHECK(codes::FromB64(std::string_view(Encode(mine)).substr(4))->at(0) != 14);
    auto spouse = q;
    spouse.marshal = Marshal::QuarterlySpouse;
    CHECK(Decode(Encode(spouse))->marshal == Marshal::QuarterlySpouse);
    auto damaged = code;
    damaged[damaged.size() / 2] = damaged[damaged.size() / 2] == 'A' ? 'B' : 'A';
    CHECK(!Decode(damaged));
    // the blazon names both, in their quarters
    CHECK(Blazon(q) == "Quarterly, 1 and 4: " + Blazon(mine) + "; 2 and 3: " + Blazon(theirs));
    // the rules: one other coat, never itself quartered or painted; the other coat's problems named for its quarters
    auto nested = q;
    nested.quartered[0].marshal = Marshal::QuarterlyCopy;
    nested.quartered[0].quartered = { mine };
    CHECK(Structure(nested) == std::vector<std::string>{ "marshal" });
    auto none = mine;
    none.quartered = { theirs };
    CHECK(Structure(none) == std::vector<std::string>{ "marshal" });
    auto clash = q;
    clash.quartered[0].ordinaries[0].tincture = Tincture::Gules;
    const auto problems = Problems(clash);
    CHECK(std::ranges::find(problems, std::string("2:ordinary-on-field:chevron")) != problems.end());
    // drawn quarterly, in every form
    CHECK(RenderSvg(q, { "x-", 0 }).find("x-q4") != std::string::npos);
    RenderOptions cape{ "c-", 0 };
    cape.cape = true;
    CHECK(RenderSvg(q, cape).find("viewBox=\"0 0 200 480\"") != std::string::npos);
    // set for the player; a follower's arms can't be quartered
    CHECK(f.Call("set", std::string(R"({"actor":"player","arms":)") + json::Value(ToJson(q)).Dump() + "}")["blazon"].AsString() == Blazon(q));
    CHECK(f.Call("set", std::string(R"({"actor":"Skyrim.esm|0xA2C94","arms":)") + ToJson(q).Dump() + "}")["error"].AsString() == "arms");
    // with the spouse's: the coat follows theirs when they change
    f.married = PartyMember{ "Skyrim.esm|0x13BBF", "Ysolda" };
    f.store.Set(f.married->key, theirs);
    CHECK(f.Call("quarter-coats", "{}")["spouse"]["name"].AsString() == "Ysolda");
    f.Call("set", std::string(R"({"actor":"player","arms":)") + ToJson(spouse).Dump() + "}");
    auto newer = theirs;
    newer.tinctures[0] = Tincture::Vert;
    f.changed.clear();
    f.Call("set", std::string(R"({"actor":"Skyrim.esm|0x13BBF","arms":)") + ToJson(newer).Dump() + "}");
    CHECK(f.store.Get("player")->quartered[0] == newer);
    CHECK(std::ranges::find(f.changed, std::string("player")) != f.changed.end());
    // the saved designs it can be quartered with
    f.Call("armory", std::string(R"({"op":"save","name":"Old house","arms":)") + ToJson(theirs).Dump() + "}");
    const auto coats = f.Call("quarter-coats", "{}");
    CHECK(coats["designs"].Size() == 1);
    CHECK(coats["designs"][0]["name"].AsString() == "Old house");
    CHECK(*FromJson(coats["designs"][0]["arms"]) == theirs);
}

// DHR-102: the bearer's canton and mark over quartered arms; a roll keeps the quartering
TEST("requests: quartered arms show the bearer's Thane's canton and mark over the whole shield, and a roll keeps them quartered (DHR-102)")
{
    Fixture f;
    const auto mine = *FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"fess","tincture":"or"}]})");
    const auto theirs = *FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["gules"]},"ordinaries":[{"type":"chevron","tincture":"argent"}]})");
    Arms q = mine;
    q.marshal = Marshal::QuarterlyCopy;
    q.quartered = { theirs };
    const auto plain = RenderSvg(q, { "x-", 0 });
    CHECK(plain.find("x-m-") == std::string::npos);  // nothing over the quarters without a canton or mark
    // a Thane's canton: its clip and its partition, once, over the quarters (after the quarter lines)
    auto thane = q;
    thane.thane = Hold::Whiterun;
    const auto withThane = RenderSvg(thane, { "x-", 0 });
    CHECK(withThane.find("<clipPath id=\"x-m-t\">") != std::string::npos);
    CHECK(withThane.find("clip-path=\"url(#x-m-t)\"") > withThane.find("M100 0V240M0 104H200"));
    // a child's mark of the quartered family's arms: drawn, and the same in every form
    const auto child = ChildArms(q, 1);
    CHECK(child.marshal == Marshal::QuarterlyCopy);
    CHECK(RenderSvg(child, { "x-", 0 }) != plain);
    RenderOptions cape{ "c-", 0 };
    cape.cape = true;
    CHECK(RenderSvg(child, cape) != RenderSvg(q, cape));
    // the other coat's own canton stays out of its quarters
    auto theirsThane = q;
    theirsThane.quartered[0].thane = Hold::Rift;
    CHECK(RenderSvg(theirsThane, { "x-", 0 }) == plain);
    // a roll changes the first coat and keeps the quartering
    const auto rolled = f.Call("roll", std::string(R"({"arms":)") + ToJson(q).Dump() + R"(,"locks":{}})");
    const auto back = FromJson(rolled["arms"]);
    CHECK(back.has_value());
    CHECK(back->marshal == Marshal::QuarterlyCopy);
    CHECK(back->quartered.size() == 1 && back->quartered[0] == theirs);
}

// DHR-103: the mark over quartered arms keeps the rule of tincture against both quarters it lies across
TEST("requests: a mark over quartered arms takes a tincture that keeps the rule against both upper quarters (DHR-103)")
{
    const auto coat = [](const char* a_field) {
        return *FromJson(std::string(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":[")") + a_field + R"("]}})");
    };
    const auto quartered = [&](const char* a_first, const char* a_second) {
        Arms q = coat(a_first);
        q.marshal = Marshal::QuarterlyCopy;
        q.quartered = { coat(a_second) };
        q.cadency = Cadency::Label;
        return q;
    };
    // azure and ermine: the first alone would take argent, which a fur forbids; or keeps the rule against both
    CHECK(CadencyTincture(coat("azure")) == Tincture::Argent);
    CHECK(CadencyTincture(quartered("azure", "ermine")) == Tincture::Or);
    // two colours: argent, as before
    CHECK(CadencyTincture(quartered("azure", "gules")) == Tincture::Argent);
    // a colour and a metal: only a fur would keep the rule against both; argent, as the player chose
    CHECK(CadencyTincture(quartered("azure", "argent")) == Tincture::Argent);
    // nothing at all keeps it, not even a fur (ermine, and per pale argent and gules): the first coat's own choice, as before
    auto none = quartered("ermine", "argent");
    none.quartered[0] = *FromJson(R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["argent","gules"]}})");
    CHECK(CadencyTincture(none) == CadencyTincture(coat("ermine")));
    CHECK(CadencyTincture(none) == Tincture::Gules);
    // a chief in a quarter is what the mark lies on there
    auto chiefed = quartered("azure", "gules");
    chiefed.quartered[0].ordinaries.push_back({ OrdinaryType::Chief, Tincture::Or });
    CHECK(CadencyTincture(chiefed) == Tincture::Argent);
    // drawn and blazoned in that tincture, the mark named once for the whole shield
    const auto q = quartered("azure", "ermine");
    CHECK(Blazon(q).ends_with("; 2 and 3: Ermine, over all a label of three points Or for difference"));
    CHECK(Blazon(q).find("Azure, a label") == std::string::npos);
    const auto svg = RenderSvg(q, { "x-", 0, Finish::Flat, false });
    CHECK(svg.find(std::string("fill=\"") + std::string(Hex(Tincture::Or, Finish::Flat)) + "\" stroke") != std::string::npos);
}

TEST("requests: a change from the page of another save is refused, and one from this save applies (DHR-115)")
{
    Fixture f;
    f.Call("state", "{}");
    const auto before = f.store.Get("player");
    const auto arms = std::string(R"("arms":{"v":1,"shape":"kite","field":{"division":"plain","tinctures":["vert"]}})");
    f.game = 2;  // another save loaded since the page last asked
    const auto stale = f.Call("set", "{" + arms + R"(,"game":1})");
    CHECK(stale["error"].AsString() == "game");
    CHECK(f.store.Get("player")->shape == before->shape);
    CHECK(f.changed.size() == 1);  // only the seeding
    CHECK(f.Call("banner-set", R"({"banner":{"shape":"flag","layers":[]},"game":1})")["error"].AsString() == "game");
    CHECK(f.Call("livery", R"({"kind":"yours","game":1})")["error"].AsString() == "game");
    CHECK(f.Call("family-reset", R"({"actor":"Skyrim.esm|0x13BAB","game":1})")["error"].AsString() == "game");
    // this save's page
    const auto fresh = f.Call("set", "{" + arms + R"(,"game":2})");
    CHECK(fresh["error"].IsNull());
    CHECK(f.store.Get("player")->shape == Shape::Kite);
    // without a game (DovahHub's own calls, or an old page), as before
    CHECK(f.Call("set", "{" + arms + "}")["error"].IsNull());
    // reading is never refused
    CHECK(f.Call("state", R"({"game":1})")["arms"].IsObject());
    CHECK(ChangesTheSave("set") && ChangesTheSave("offer") && !ChangesTheSave("render") && !ChangesTheSave("roll"));
}
