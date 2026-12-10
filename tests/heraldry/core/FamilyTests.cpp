// DHR-21: children's arms, the family's with a mark of cadency by birth order (DESIGN.md §10).
#include <string>

#include "Harness.h"
#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    Arms FamilyArms()
    {
        return *FromJson(*json::Parse(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"chief","tincture":"or"}],
            "charges":[{"id":"wolf","tincture":"argent","count":1,"place":"field"}]})"));
    }

    constexpr Cadency kNine[] = { Cadency::Label, Cadency::Crescent, Cadency::Mullet, Cadency::Martlet, Cadency::Annulet, Cadency::FleurDeLis, Cadency::Rose,
                                  Cadency::CrossMoline, Cadency::Octofoil };
}

TEST("family: the nine marks by birth order, then the octofoil again")
{
    for (int i = 0; i < 9; ++i) CHECK(BirthMark(i + 1) == kNine[i]);
    CHECK(BirthMark(10) == Cadency::Octofoil && BirthMark(14) == Cadency::Octofoil);
    CHECK(BirthMark(0) == Cadency::None && BirthMark(-2) == Cadency::None);
}

TEST("family: a child's arms are the family's with their mark, in place of any mark the family's bear")
{
    const auto family = FamilyArms();
    const auto third = ChildArms(family, 3);
    CHECK(third.cadency == Cadency::Mullet);
    auto same = third;
    same.cadency = Cadency::None;
    CHECK(same == family);
    // a family's own mark (the player bearing a crescent) gives way to the child's
    auto marked = family;
    marked.cadency = Cadency::Crescent;
    CHECK(ChildArms(marked, 1).cadency == Cadency::Label);
    CHECK(ChildArms(family, 0).cadency == Cadency::None);
}

TEST("family: every mark keeps through the share code, JSON and the blazon, and draws")
{
    const auto family = FamilyArms();
    for (int i = 0; i < 9; ++i) {
        const auto child = ChildArms(family, i + 1);
        const auto code = Decode(Encode(child));
        CHECK(code && *code == child);
        const auto json = FromJson(*json::Parse(ToJson(child).Dump()));
        CHECK(json && *json == child);
        const auto blazon = Blazon(child);
        CHECK(blazon.find(" for difference") != std::string::npos);
        const auto back = ParseBlazon(blazon, child.shape);
        CHECK(back.arms && *back.arms == child);
        const auto svg = RenderSvg(child, { "t-", 0, Finish::Flat, false });
        const auto plain = RenderSvg(family, { "t-", 0, Finish::Flat, false });
        CHECK(svg != plain && svg.find("nan") == std::string::npos);
    }
    CHECK(Blazon(ChildArms(family, 5)).find("an annulet") != std::string::npos);
    CHECK(Blazon(ChildArms(family, 6)).find("a fleur-de-lis") != std::string::npos);
    CHECK(Blazon(ChildArms(family, 8)).find("a cross moline") != std::string::npos);
}

// ---- DHR-49: the family from DovahHub ---------------------------------------------------------------------------------
#include "core/ArmsStore.h"
#include "core/BannerStore.h"
#include "core/heraldry/Family.h"
#include "core/heraldry/Requests.h"

namespace
{
    constexpr const char* kFamilyJson = R"({"spouses":[{"key":"Skyrim.esm|0x13BAB","name":"Lydia","dead":false,"source":"Marriage quest"}],
        "children":[{"key":"Skyrim.esm|0x1A2B3","name":"Lucia","stage":"child","parentage":"adopted","adopted":true,"otherParent":"","birthOrder":null,"dead":false,"source":"Hearthfire"},
                    {"key":"","name":"Baby","stage":"baby","parentage":"biological","adopted":false,"otherParent":"Skyrim.esm|0x13BAB","birthOrder":null,"dead":false,"source":"Fertility Mode Reloaded"},
                    {"key":"Skyrim.esm|0x1A2B4","name":"Sofie","stage":"child","birthOrder":2,"dead":false,"source":"Manual"}]})";

    struct Home
    {
        ArmsStore                store;
        BannerStore              banners;
        std::vector<std::string> changed;
        Settings                 settings;
        Family                   family = *ParseFamily(kFamilyJson);
        RequestContext           context{
            store,
            [] { return Character{ "Ysolda", "nord", "steed", "test" }; },
            [this](std::string_view a) { changed.emplace_back(a); },
            [](std::string_view) {},
            [] { return 7u; },
            [this] { return settings; },
            [this](const Settings& a_s) { settings = a_s; },
            banners,
            [](std::string_view a_key) { return Character{ "Someone", "Skyrim.esm|0x13746", "warrior", std::string(a_key) }; },
            [] { return std::vector<PartyMember>{}; },
            {}, {}, {},
            [] { return std::optional<PartyMember>(PartyMember{ "Skyrim.esm|0xFFFF", "Not the spouse" }); },  // the old lookup: ignored
            {},
            [this] { return family; },
        };

        json::Value Call(std::string_view a_request, std::string_view a_payload)
        {
            const auto reply = HandleRequest(a_request, a_payload, context);
            return reply ? json::Parse(*reply).value_or(json::Value()) : json::Value();
        }
    };
}

TEST("family: DovahHub's list read: spouses, children in birth order, a baby with no actor yet")
{
    const auto f = ParseFamily(kFamilyJson);
    CHECK(f && f->spouses.size() == 1 && f->spouses[0].name == "Lydia" && f->children.size() == 3);
    // Sofie says she is second; Lucia is first by place, the baby third
    CHECK(f->children[0].name == "Lucia" && f->children[0].order == 1);
    CHECK(f->children[1].name == "Sofie" && f->children[1].order == 2);
    CHECK(f->children[2].name == "Baby" && f->children[2].order == 3 && f->children[2].key.empty());
    CHECK(f->Spouse() && f->Spouse()->key == "Skyrim.esm|0x13BAB" && f->Child("Skyrim.esm|0x1A2B4") && !f->Child(""));
    CHECK(!ParseFamily(R"({"error":"no save loaded"})") && !ParseFamily("not json") && !ParseFamily(R"({"spouses":3})"));
    const auto empty = ParseFamily("{}");
    CHECK(empty && empty->spouses.empty() && empty->children.empty() && !empty->Spouse());
    // a dead spouse isn't impaled
    CHECK(!ParseFamily(R"({"spouses":[{"key":"Skyrim.esm|0x1","name":"Gone","dead":true}]})")->Spouse());
}

TEST("family: the page's family: the couple impaled, each child with the family arms and their mark, until edited")
{
    Home h;
    h.Call("state", "{}");  // the player's first arms
    const auto mine = *h.store.Get("player");
    auto       f = h.Call("family", "{}");
    CHECK(f["members"].Size() == 4 && !f["impaled"].IsNull());
    CHECK(f["members"][0]["role"].AsString() == "spouse" && f["members"][0]["name"].AsString() == "Lydia");
    CHECK(f["members"][1]["mark"].AsString() == "label" && f["members"][2]["mark"].AsString() == "crescent" && f["members"][3]["mark"].AsString() == "mullet");
    CHECK(!f["members"][3]["editable"].AsBool() && f["members"][1]["editable"].AsBool() && !f["members"][1]["own"].AsBool());
    // the spouse is the family's, not the old lookup's
    CHECK(h.Call("impaled", "{}")["spouse"].AsString() == "Lydia");
    // a child's state: the family arms with their mark, and their place
    auto lucia = h.Call("state", R"({"actor":"Skyrim.esm|0x1A2B3"})");
    CHECK(lucia["child"].AsNumber() == 1 && FromJson(lucia["arms"]) == std::optional(ChildArms(mine, 1)));
    // edited, they keep their own; reset, the family's again
    auto own = ChildArms(mine, 1);
    own.tinctures[0] = own.tinctures[0] == Tincture::Vert ? Tincture::Azure : Tincture::Vert;
    Normalise(own);
    const auto set = h.Call("set", std::string(R"({"actor":"Skyrim.esm|0x1A2B3","arms":)") + ToJson(own).Dump() + "}");
    CHECK(set["own"].AsBool() && set["child"].AsNumber() == 1);  // the page offers the family arms back at once
    CHECK(h.Call("family", "{}")["members"][1]["own"].AsBool());
    const auto back = h.Call("family-reset", R"({"actor":"Skyrim.esm|0x1A2B3"})");
    CHECK(FromJson(back["arms"]) == std::optional(ChildArms(mine, 1)) && !h.store.Get("Skyrim.esm|0x1A2B3"));
    CHECK(h.Call("family-reset", R"({"actor":"player"})")["error"].AsString() == "actor");
    // the children are in Whose arms, with their place
    bool found = false;
    for (const auto& m : h.Call("party", "{}")["party"].Items())
        if (m["key"].AsString() == "Skyrim.esm|0x1A2B4") found = m["child"].AsNumber() == 2;
    CHECK(found);
    // no family: nothing to show, no spouse
    h.family = {};
    CHECK(h.Call("family", "{}")["members"].Size() == 0 && h.Call("family", "{}")["impaled"].IsNull() && h.Call("impaled", "{}")["error"].AsString() == "spouse");
}

TEST("family: the gallery, everyone's arms in this save the family's cards don't show (DHR-23)")
{
    Home h;
    h.Call("state", "{}");  // the player's first arms
    const auto mine = *h.store.Get("player");
    // someone given arms of their own, and someone bearing mine with a difference, neither in the family
    auto theirs = mine;
    theirs.tinctures[0] = theirs.tinctures[0] == Tincture::Gules ? Tincture::Azure : Tincture::Gules;
    Normalise(theirs);
    h.store.Set("Skyrim.esm|0xA2C94", theirs);
    h.store.SetDifference("Skyrim.esm|0x1A69B", Difference::Bordure);
    // a child given arms of their own is a family card, not a gallery one
    h.store.Set("Skyrim.esm|0x1A2B3", theirs);
    const auto gallery = h.Call("family", "{}")["gallery"];
    CHECK(gallery.Size() == 3);
    CHECK(gallery[0]["key"].AsString() == "player" && gallery[0]["role"].AsString() == "me" && gallery[0]["blazon"].AsString() == Blazon(mine));
    std::vector<std::string> keys;
    for (const auto& one : gallery.Items()) {
        keys.push_back(one["key"].AsString());
        CHECK(one["svg"].AsString().starts_with("<svg") && !one["name"].AsString().empty());
    }
    CHECK(std::ranges::find(keys, std::string("Skyrim.esm|0xA2C94")) != keys.end() && std::ranges::find(keys, std::string("Skyrim.esm|0x1A69B")) != keys.end());
    CHECK(std::ranges::find(keys, std::string("Skyrim.esm|0x1A2B3")) == keys.end());
    for (const auto& one : gallery.Items())
        if (one["key"].AsString() == "Skyrim.esm|0x1A69B") CHECK(one["difference"].AsString() == "bordure" && one["role"].AsString() == "other");
    // with no family, the gallery stands alone
    h.family = {};
    CHECK(h.Call("family", "{}")["gallery"].Size() == 4);
}

TEST("family: DovahHub's Family page: each member's rows and buttons; the Herald tab keeps the gallery (DHR-23)")
{
    Home h;
    h.Call("state", "{}");  // the player's first arms
    const auto  mine = *h.store.Get("player");
    std::string opened, focus;
    bool        onHub = false;
    h.context.familyOnHub = [&] { return onHub; };
    h.context.openFor = [&](std::string_view a_actor) { opened = focus = a_actor; };
    h.context.takeFocus = [&] { return std::exchange(focus, std::string()); };
    // a child bearing the family arms: who they are, the blazon, and Edit their arms as a button
    constexpr const char* kSofie = R"({"tab":"family","actor":"Skyrim.esm|0x1A2B4","role":"child","language":"en"})";
    const auto rows = h.Call("section", kSofie);
    CHECK(rows.Size() == 3);
    CHECK(rows[0]["label"].AsString() == "Arms" && rows[0]["value"].AsString() == "Child 2 · crescent" && rows[0]["action"].IsNull());
    CHECK(rows[1]["label"].AsString() == "Blazon" && rows[1]["value"].AsString() == Blazon(ChildArms(mine, 2)).substr(0, 120));
    CHECK(rows[2]["value"].AsString() == "Edit their arms" && rows[2]["action"].AsString() == "edit");
    // the spouse: who they are, the blazon, edit; never "reset"
    const auto spouse = h.Call("section", R"({"tab":"family","actor":"Skyrim.esm|0x13BAB","role":"spouse"})");
    CHECK(spouse.Size() == 3 && spouse[0]["value"].AsString() == "Spouse" && spouse[2]["action"].AsString() == "edit");
    // given arms of their own, a child also gets Use the family arms; pressed, the family's again
    auto own = ChildArms(mine, 2);
    own.tinctures[0] = own.tinctures[0] == Tincture::Vert ? Tincture::Azure : Tincture::Vert;
    Normalise(own);
    h.store.Set("Skyrim.esm|0x1A2B4", own);
    const auto owned = h.Call("section", kSofie);
    CHECK(owned.Size() == 4 && owned[1]["value"].AsString() == Blazon(own).substr(0, 120) && owned[3]["action"].AsString() == "reset");
    CHECK(h.Call("sectionAction", R"({"tab":"family","actor":"Skyrim.esm|0x1A2B4","action":"reset"})").IsObject());
    CHECK(!h.store.Get("Skyrim.esm|0x1A2B4") && h.Call("section", kSofie).Size() == 3);
    CHECK(std::ranges::find(h.changed, std::string("Skyrim.esm|0x1A2B4")) != h.changed.end());
    // Edit their arms opens the Herald tab on them, and the page's next "party" shows them, once
    h.Call("sectionAction", R"({"tab":"family","actor":"Skyrim.esm|0x1A2B4","action":"edit"})");
    CHECK(opened == "Skyrim.esm|0x1A2B4");
    CHECK(h.Call("party", "{}")["focus"].AsString() == "Skyrim.esm|0x1A2B4" && h.Call("party", "{}")["focus"].IsNull());
    // the player and other tabs' actions: nothing
    CHECK(h.Call("section", R"({"tab":"family","actor":"player"})").Size() == 0);
    CHECK(h.Call("sectionAction", R"({"tab":"companions","actor":"Skyrim.esm|0x1A2B4","action":"reset"})").IsObject());
    // without a way to open the tab there's no edit button
    h.context.openFor = {};
    CHECK(h.Call("section", kSofie).Size() == 2);
    // the Herald tab's Family view: the family's cards and the couple there until DovahHub's page shows them; the gallery
    // stays either way
    const auto before = h.Call("family", "{}");
    CHECK(before["members"].Size() == 4 && !before["onHub"].AsBool() && !before["impaled"].IsNull());
    onHub = true;
    const auto after = h.Call("family", "{}");
    CHECK(after["onHub"].AsBool() && after["members"].Size() == 0 && after["impaled"].IsNull() && after["gallery"].Size() == before["gallery"].Size());
}

TEST("family: DovahHub's Family page: the gallery of everyone else's arms, each shield with Edit their arms (DHR-53)")
{
    Home h;
    h.Call("state", "{}");  // the player's first arms
    const auto mine = *h.store.Get("player");
    auto       theirs = mine;
    theirs.tinctures[0] = theirs.tinctures[0] == Tincture::Gules ? Tincture::Azure : Tincture::Gules;
    Normalise(theirs);
    h.store.Set("Skyrim.esm|0xA2C94", theirs);                           // given arms of their own
    h.store.SetDifference("Skyrim.esm|0x1A69B", Difference::Bordure);    // bearing mine with a bordure
    h.store.Set("Skyrim.esm|0x1A2B3", theirs);                           // a child: the family section's, not the gallery's
    std::string opened, focus;
    bool        onHub = false;
    h.context.openFor = [&](std::string_view a_actor) { opened = focus = a_actor; };
    h.context.takeFocus = [&] { return std::exchange(focus, std::string()); };
    h.context.galleryOnHub = [&] { return onHub; };
    // the same people, in the same order, as the Herald tab's gallery
    const auto herald = h.Call("family", "{}")["gallery"];
    const auto shields = h.Call("section", R"({"tab":"familyGallery","language":"en"})");
    CHECK(shields.IsArray() && shields.Size() == herald.Size() && shields.Size() == 3);
    for (std::size_t i = 0; i < shields.Size(); ++i) {
        const auto& one = shields[i];
        CHECK(one["key"].AsString() == herald[i]["key"].AsString());
        CHECK(!one["name"].AsString().empty() && one["name"].AsString().size() <= 80);
        CHECK(one["blazon"].AsString() == herald[i]["blazon"].AsString().substr(0, 200));
        CHECK(one["action"].AsString() == "edit" && one["actionLabel"].AsString() == "Edit their arms");
        CHECK(one["svg"].IsNull());  // DovahHub draws each with GetArmsSvg
        CHECK(one["key"].AsString() != "Skyrim.esm|0x1A2B3");
    }
    CHECK(shields[0]["key"].AsString() == "player" && shields[0]["caption"].AsString() == "My own arms");
    for (const auto& one : shields.Items()) {
        if (one["key"].AsString() == "Skyrim.esm|0x1A69B") CHECK(one["caption"].AsString() == "Given arms in this save · bordure");
        if (one["key"].AsString() == "Skyrim.esm|0xA2C94") CHECK(one["caption"].AsString() == "Given arms in this save");
    }
    // Edit their arms opens the Herald tab on them, the player's own shield too
    CHECK(h.Call("sectionAction", R"({"tab":"familyGallery","actor":"Skyrim.esm|0xA2C94","action":"edit","language":"en"})").IsObject());
    CHECK(opened == "Skyrim.esm|0xA2C94" && h.Call("party", "{}")["focus"].AsString() == "Skyrim.esm|0xA2C94");
    h.Call("sectionAction", R"({"tab":"familyGallery","actor":"player","action":"edit"})");
    CHECK(opened == "player" && h.Call("party", "{}")["focus"].AsString() == "player");
    // the gallery has no reset: a press of anything else does nothing
    opened.clear();
    h.Call("sectionAction", R"({"tab":"familyGallery","actor":"Skyrim.esm|0xA2C94","action":"reset"})");
    CHECK(opened.empty() && h.store.Get("Skyrim.esm|0xA2C94").has_value());
    // without a way to open the tab, no buttons
    h.context.openFor = {};
    for (const auto& one : h.Call("section", R"({"tab":"familyGallery"})").Items()) CHECK(one["action"].IsNull() && one["actionLabel"].IsNull());
    // the Herald tab keeps the gallery until DovahHub's page shows it
    CHECK(!h.Call("family", "{}")["galleryOnHub"].AsBool());
    onHub = true;
    const auto after = h.Call("family", "{}");
    CHECK(after["galleryOnHub"].AsBool() && after["gallery"].Size() == 0);
    // and DovahHub's still answers
    CHECK(h.Call("section", R"({"tab":"familyGallery"})").Size() == 3);
}
