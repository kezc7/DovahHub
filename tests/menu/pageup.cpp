// DHUB-214 (DMN-68): a Magelight page with no key, listed only in Magelight 1.11's own mod list. Nothing DovahMenu can
// do opens it, so the list shows it as a row that says to open it from there (PageUp): it is listed, the page is told
// (opensFrom), the self-test leaves it out with the reason, and a [RelayKeys] line still gives it a key to press.
#include "features/menu/core/Catalog.h"
#include "features/menu/core/Json.h"
#include "features/menu/core/Keys.h"
#include "features/menu/core/SelfTest.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

int RunPageUpTests()
{
    using namespace DovahMenu::Core;
    namespace ST = DovahMenu::Core::SelfTest;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) {
            ++failures;
            std::printf("FAIL PageUp row: %s\n", label);
        }
    };
    const auto find = [](const std::vector<Entry>& a_entries, const char* a_id) -> const Entry* {
        for (const auto& e : a_entries) {
            if (e.id == a_id) {
                return &e;
            }
        }
        return nullptr;
    };

    // A Magelight folder of three mods: one listed with no key, one listed with a key, one with neither.
    const auto root = std::filesystem::temp_directory_path() / "dovahhub-menu-pageup-test";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    const auto write = [&](const char* a_mod, const char* a_manifest) {
        std::filesystem::create_directories(root / a_mod);
        std::ofstream(root / a_mod / "manifest.json", std::ios::binary) << a_manifest;
    };
    write("ListOnly", R"({"name": "List Only", "views": {"main": {"path": "index.html", "layer": "panel", "launcher": {"title": "List Only"}}}})");
    write("ListedKey", R"({"name": "Listed Key", "views": {"main": {"path": "index.html", "layer": "panel", "hotkey": "F8", "launcher": true}}})");
    write("Unlisted", R"({"name": "Unlisted", "views": {"main": {"path": "index.html", "layer": "panel"}}})");

    std::vector<std::string> log;
    const auto scanned = ScanMagelight(root, &log);
    const auto* only = find(scanned, "ListOnly");
    check(only && only->method == OpenMethod::MagelightListed && only->viewName == "main", "a listed page with no key is a PageUp row");
    check(std::string(MethodName(OpenMethod::MagelightListed)) == "magelight-list", "and says so in the log's words");
    bool logged = false;
    for (const auto& line : log) {
        logged = logged || line.find("ListOnly") != std::string::npos && line.find("(PageUp)") != std::string::npos;
    }
    check(logged, "the scan's log says where it opens");
    const auto* keyed = find(scanned, "ListedKey");
    check(keyed && keyed->method == OpenMethod::MagelightUIMode && keyed->hotkey == "F8", "a listed page with a key still opens as before");
    const auto* unlisted = find(scanned, "Unlisted");
    check(unlisted && unlisted->method == OpenMethod::MagelightUIMode, "an unlisted page with no key is unchanged");

    MergeOptions options;
    options.hubKey = Keys::kHome;
    auto merged = Merge({}, scanned, {}, options);
    const auto* row = find(merged, "ListOnly");
    check(row && row->method == OpenMethod::MagelightListed, "Merge lists it");
    const auto json = ToJson(merged).dump();
    check(json.find(R"("id":"ListOnly","name":"List Only","opensFrom":"pageUp")") != std::string::npos, "the page is told it opens from PageUp");
    check(json.find(R"("id":"ListedKey","name":"Listed Key","opensFrom")") == std::string::npos &&
              json.find(R"("opensFrom")") == json.rfind(R"("opensFrom")"),
          "and only that row");

    const auto plan = ST::Plan(merged, {});
    bool skipped = false, launchedOthers = false;
    for (const auto& step : plan) {
        if (step.entryId == "ListOnly") {
            skipped = step.skip == "it opens only from Magelight's own list (PageUp)";
        } else if (step.entryId == "ListedKey") {
            launchedOthers = step.skip.empty();
        }
    }
    check(skipped && launchedOthers, "the self-test leaves it out with the reason, and still opens the others");

    // A [RelayKeys] line gives it a key to press: an ordinary row then. A refused one leaves the PageUp row.
    options.relayKeys["listonly"] = *Keys::ParseChord("F6");
    merged = Merge({}, scanned, {}, options);
    row = find(merged, "ListOnly");
    check(row && row->method == OpenMethod::RelayKey && Keys::ChordName(row->relay) == "F6", "a [RelayKeys] line makes it a key press");
    check(ToJson(merged).dump().find("opensFrom") == std::string::npos, "and the page isn't told PageUp any more");
    options.relayKeys["listonly"] = *Keys::ParseChord("Home");  // the hub's own key: refused
    merged = Merge({}, scanned, {}, options);
    row = find(merged, "ListOnly");
    check(row && row->method == OpenMethod::MagelightListed && row->relay.empty(), "a refused [RelayKeys] line leaves the PageUp row");

    std::filesystem::remove_all(root, error);
    if (!failures) {
        std::printf("PASS PageUp row: a page only Magelight's own list opens is listed as a row that says so, skipped by the "
                    "self-test, and a [RelayKeys] line still opens it\n");
    }
    return failures;
}
