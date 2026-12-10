#include "Harness.h"

#include "core/Localization.h"
#include "core/Requests.h"

using namespace keepsakes;

namespace
{
    json::Value Payload(const char* a_text) { return json::Parse(a_text).value(); }
}

TEST("requests: the schema lists every setting, labelled in the effective language")
{
    Settings s;
    s.language = "de";
    const auto schema = json::Parse(SettingsSchema(s)).value();
    CHECK(schema["title"].AsString() == "DovahHub Keepsakes");
    const auto& list = schema["settings"];
    CHECK(list.Size() == 9);
    const char* keys[] = { "language", "posters", "trophies", "letters", "wanted", "deadOrAlive", "perDay", "perWeek", "warrantyEveryHorse" };
    for (std::size_t i = 0; i < 9; ++i) CHECK(list[i]["key"].AsString() == keys[i]);
    CHECK(list[8]["type"].AsString() == "toggle" && !list[8]["value"].AsBool(true));
    CHECK(list[8]["label"].AsString() == "Ein Garantiebrief für jedes Pferd");
    CHECK(list[1]["label"].AsString() == "Steckbriefe");
    CHECK(list[0]["options"].Size() == 11);  // follow + ten languages
    // the machine-translation note sits under Language, in that language
    CHECK(list[0]["note"].AsString().find("maschinelle") != std::string::npos);
}

TEST("requests: the settings reply has the stored values")
{
    Settings s;
    s.letters = false;
    s.lettersPerWeek = 7;
    const auto v = json::Parse(SettingsValues(s)).value();
    CHECK(v["letters"].AsBool(true) == false);
    CHECK(v["perWeek"].AsNumber() == 7);
    CHECK(v["language"].AsString() == "follow");
}

TEST("requests: a setting is applied, kept in range and in order")
{
    Settings s;
    auto     a = ApplySetting(s, Payload(R"({"key":"posters","value":false})"));
    CHECK(a && !a->posters);
    a = ApplySetting(s, Payload(R"({"key":"wanted","value":4000})"));
    CHECK(a && a->posterWanted == 4000 && a->posterDeadOrAlive == 4000);  // "dead or alive" moved up with it
    a = ApplySetting(s, Payload(R"({"key":"perWeek","value":0})"));
    CHECK(a && a->lettersPerWeek == 1 && a->lettersPerDay == 1);
    a = ApplySetting(s, Payload(R"({"key":"language","value":"zh-Hans"})"));
    CHECK(a && a->language == "zh-CN");
}

TEST("requests: unknown keys and wrong kinds are refused")
{
    Settings s;
    CHECK(!ApplySetting(s, Payload(R"({"key":"nope","value":true})")));
    CHECK(!ApplySetting(s, Payload(R"({"key":"posters","value":"yes"})")));
    CHECK(!ApplySetting(s, Payload(R"({"key":"perDay","value":1.5})")));
    CHECK(!ApplySetting(s, Payload(R"({"key":"language","value":"xx"})")));
    CHECK(!ApplySetting(s, Payload(R"({"value":true})")));
}

TEST("requests: DovahHub's language is noted once, and follow uses it")
{
    Settings s;
    CHECK(NoteHubLanguage(s, Payload(R"({"language":"ja"})")));
    CHECK(!NoteHubLanguage(s, Payload(R"({"language":"ja"})")));
    CHECK(!NoteHubLanguage(s, Payload(R"({"language":"xx"})")));
    CHECK(!NoteHubLanguage(s, Payload(R"({})")));
    CHECK(s.Effective() == "ja");
}

TEST("localization: lookups and placeholders")
{
    CHECK(Translate("Letters", "fr") == "Lettres");
    CHECK(Translate("Letters", "en") == "Letters");
    CHECK(Translate("Letters", "xx") == "Letters");
    CHECK(Translate("not a key", "fr") == "not a key");
    CHECK(HasKey("Trophies"));
    CHECK(Format("{0} and {1}, {0}", "en", { "a", "b" }) == "a and b, a");
}
