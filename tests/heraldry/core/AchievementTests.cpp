// DHR-50: the full achievement round the shield.
#include <string>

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
    Arms Shield()
    {
        return *FromJson(*json::Parse(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"ordinaries":[{"type":"chief","tincture":"or"}],
            "charges":[{"id":"wolf","tincture":"argent","count":1,"place":"field"}]})"));
    }

    Arms Full()
    {
        auto a = Shield();
        a.achievement.helm = Helm::Gold;
        a.achievement.crest = Charge::Dragon;
        a.achievement.crestTincture = Tincture::Gules;
        a.achievement.supporters = Supporters::HorseAndWolf;
        a.achievement.motto = "Fus Ro Dah, \xC3\x86rt";  // "Æ" in UTF-8
        Normalise(a);
        return a;
    }
}

TEST("achievement: none set, the arms keep their JSON and share code")
{
    const auto a = Shield();
    CHECK(a.achievement.Default());
    CHECK(ToJson(a)["achievement"].IsNull());
    CHECK(Encode(a).find("DH2-") == 0 && Decode(Encode(a)) == std::optional(a));
    // a code from before DHR-50 reads with the default achievement
    CHECK(Decode(Encode(a))->achievement.Default());
}

TEST("achievement: helm, crest, supporters and motto keep through JSON and the share code, not the blazon")
{
    const auto a = Full();
    const auto json = FromJson(*json::Parse(ToJson(a).Dump()));
    CHECK(json && *json == a);
    const auto code = Encode(a);
    CHECK(code.size() <= 160 && Decode(code) == std::optional(a));
    // the blazon is the shield's: what is round it isn't blazoned
    const auto back = ParseBlazon(Blazon(a), a.shape);
    CHECK(back.arms && back.arms->achievement.Default());
    auto longest = a;
    longest.achievement.motto = std::string(Achievement::kMaxMotto, 'x');
    CHECK(Decode(Encode(longest)) == std::optional(longest));
    // what JSON can't read is refused
    CHECK(!FromJson(*json::Parse(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"achievement":{"helm":"bronze"}})")));
    CHECK(!FromJson(*json::Parse(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"achievement":{"supporters":"trolls"}})")));
}

TEST("achievement: the motto is cleaned: no control characters, trimmed, never a character cut in two")
{
    CHECK(CleanMotto("  Strength\tand\nhonour  ") == "Strengthandhonour");
    CHECK(CleanMotto(std::string(60, 'a')).size() == Achievement::kMaxMotto);
    // 39 bytes of 'a' then a two-byte character: the character goes whole
    const auto cut = CleanMotto(std::string(39, 'a') + "\xC3\x86");
    CHECK(cut == std::string(39, 'a'));
    CHECK(CleanMotto("") == "" && CleanMotto("   ") == "");
}

TEST("achievement: drawn round the shield: helm and mantling, crest, supporters on a compartment, the motto's scroll")
{
    const RenderOptions options{ "t-", 0, Finish::Flat, false };
    auto bare = Shield();
    bare.achievement.helm = Helm::None;
    const auto plain = RenderAchievement(bare, options);
    CHECK(plain.find("viewBox=\"0 0 600 560\"") != std::string::npos && plain.find("x=\"180\" y=\"168\"") != std::string::npos);
    CHECK(plain.find("data-motto") == std::string::npos);
    const auto full = RenderAchievement(Full(), options);
    CHECK(full.size() > plain.size() && full.find("data-motto=\"300 500\"") != std::string::npos && full.find("nan") == std::string::npos);
    CHECK(full.find("t-cr") != std::string::npos && full.find("t-sdhorseRampant") != std::string::npos && full.find("t-sswolfRampant") != std::string::npos);
    // the helm by default (auto: iron), and its mantling
    const auto helmed = RenderAchievement(Shield(), options);
    CHECK(helmed != plain && helmed.find("#9a9ea4") != std::string::npos);
    // no words in the drawing, whatever the motto
    auto loud = Full();
    loud.achievement.motto = "<script>alert(1)</script>";
    Normalise(loud);
    CHECK(RenderAchievement(loud, options).find("script") == std::string::npos);
    // the batch draws the achievement view
    const std::vector<Arms> list{ Full() };
    const auto batch = RenderBatch(list, 0, "b", Finish::Flat, 1 << 20, View::Achievement);
    CHECK(batch.svgs.size() == 1 && batch.svgs[0].find("viewBox=\"0 0 600 560\"") != std::string::npos);
}

TEST("achievement: a roll changes the shield and keeps what is round it")
{
    ArmsStore   store;
    BannerStore banners;
    Settings    settings;
    const RequestContext c{
        store, [] { return Character{ "Ysolda", "nord", "steed", "test" }; }, [](std::string_view) {}, [](std::string_view) {}, [] { return 7u; },
        [&] { return settings; }, [&](const Settings& a_s) { settings = a_s; }, banners,
    };
    const auto reply = json::Parse(*HandleRequest("roll", std::string(R"({"arms":)") + ToJson(Full()).Dump() + "}", c));
    const auto rolled = FromJson((*reply)["arms"]);
    CHECK(rolled && rolled->achievement == Full().achievement);
}
