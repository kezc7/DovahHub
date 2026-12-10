#include <optional>
#include <string>

#include "Harness.h"
#include "core/Localization.h"
#include "core/SelfTest.h"

using namespace dovah;

// DHR-63: DovahHeraldry is a DovahHub add-on. With no DovahHub it says once that the editor needs it, and its
// self-test says what still runs.

TEST("without DovahHub: the notice is said once, and never when DovahHub is there")
{
    CHECK(!HubMissingNotice(true, false, "en"));
    CHECK(!HubMissingNotice(true, true, "en"));
    const auto first = HubMissingNotice(false, false, "en");
    CHECK(first && *first == kHubMissing);
    CHECK(!HubMissingNotice(false, true, "en"));
}

TEST("without DovahHub: the notice is in the player's language, and in English for an unknown one")
{
    const auto german = HubMissingNotice(false, false, "de");
    CHECK(german && *german != kHubMissing);
    CHECK(german && german->find("DovahHub") != std::string::npos);
    for (const auto lang : kLanguageCodes) CHECK(HubMissingNotice(false, false, lang).has_value());
    const auto unknown = HubMissingNotice(false, false, "xx");
    CHECK(unknown && *unknown == kHubMissing);
}

TEST("without DovahHub: the tab step skips once the player was told, and fails if never")
{
    const auto told = selftest::WithoutHub(true);
    CHECK(told.result == selftest::Result::Skip);
    CHECK(told.detail.find("DovahHub isn't installed") != std::string::npos);
    const auto untold = selftest::WithoutHub(false);
    CHECK(untold.result == selftest::Result::Fail);
}
