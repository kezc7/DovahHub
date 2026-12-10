#include "Harness.h"

#include <string>

#include "core/HubLink.h"
#include "core/Localization.h"

using namespace keepsakes;
using namespace keepsakes::hublink;

TEST("hub link: without DovahHub the tab is off, and the log says why and what still works")
{
    const Link absent{};
    CHECK(!Available(absent));
    const auto log = AbsentLog(absent);
    CHECK(log.starts_with("DovahHub not found: Keepsakes is a DovahHub add-on."));
    CHECK(log.find("Still working: wanted posters") != std::string::npos);
    CHECK(log.find("letters that come by courier") != std::string::npos);
    CHECK(log.find("Needs DovahHub: the Keepsakes tab") != std::string::npos);
    CHECK(log.find("DovahHubKeepsakes.ini still applies") != std::string::npos);
    CHECK(log.find("mounting and taking down trophies") != std::string::npos);
}

TEST("hub link: a DovahHub that refused the module counts as absent, and the log names its version")
{
    const Link refused{ true, false, 9900 };
    CHECK(!Available(refused));
    CHECK(AbsentLog(refused).starts_with("DovahHub 0.99.0 refused the Keepsakes module: Keepsakes is a DovahHub add-on."));
    CHECK(AbsentLog({ true, false, 9704 }).starts_with("DovahHub 0.97.4 refused"));
}

TEST("hub link: with DovahHub and the module taken, nothing is said")
{
    const Link present{ true, true, 9900 };
    CHECK(Available(present));
    CHECK(AbsentLog(present).empty());
    CHECK(!Available({ false, true, 0 }));  // a module id without DovahHub can't happen; still not available
}

TEST("hub link: the in-game message is said once")
{
    Once told;
    CHECK(told.Take());
    CHECK(!told.Take());
    CHECK(!told.Take());
}

TEST("hub link: both messages are in the catalogue in every language")
{
    for (const auto key : { kAbsentNotice, kOpensInHub }) {
        CHECK(Translate(key, "en") == key);
        for (const char* lang : { "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko" }) {
            CHECK(!Translate(key, lang).empty());
            CHECK(Translate(key, lang) != key);
        }
    }
    CHECK(Translate(kAbsentNotice, "de").find("DovahHub") != std::string_view::npos);
}
