// DHUB-214 (merge cut 2): a row's "Settings" (core/ModSettings.h): which of the list's rows have an MCM that DovahHub's
// Mods tab reads, matched by name.
#include "features/menu/core/ModSettings.h"

#include <cstdio>

int RunModSettingsTests()
{
    using namespace DovahMenu::Core;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) {
            ++failures;
            std::printf("FAIL mod settings: %s\n", label);
        }
    };

    check(ModSettings::Key("Dovah Follower Control") == ModSettings::Key("DovahFollowerControl"), "spaces don't count");
    check(ModSettings::Key("SkyUI: Settings!") == "skyuisettings", "punctuation and case don't count");
    check(ModSettings::Key("---").empty(), "a name with no letters is no key");
    check(ModSettings::Key("\xE6\xA8\xA1\xE7\xBB\x84 A") == "\xE6\xA8\xA1\xE7\xBB\x84" "a", "text outside ASCII is kept");

    const auto entry = [](const char* id, const char* name, bool enabled = true) {
        Entry e;
        e.id = id;
        e.name = name;
        e.enabled = enabled;
        return e;
    };
    const std::vector<Entry> rows = { entry("DovahStable", "Dovah Stable"), entry("Devotion", "Devotion"), entry("PhotoMode", "---"),
                                      entry("Off", "Switched Off", false), entry("NoMcm", "No MCM here") };
    const std::vector<std::string> mcm = { "Devotion", "DovahStable", "Photo Mode", "Switched Off" };
    const auto targets = ModSettings::Match(rows, mcm);
    check(targets.size() == 3, "three rows have settings");
    check(targets.size() > 0 && targets[0].id == "DovahStable" && targets[0].mod == "DovahStable", "a spaced name matches its MCM");
    check(targets.size() > 1 && targets[1].id == "Devotion" && targets[1].mod == "Devotion", "the same name matches");
    check(targets.size() > 2 && targets[2].id == "PhotoMode" && targets[2].mod == "Photo Mode", "a row with no usable name falls back to its id");
    check(ModSettings::Match(rows, {}).empty(), "no MCM names, no Settings");
    for (const auto& t : targets) {
        check(t.id != "Off", "a switched-off row gets none");
        check(t.id != "NoMcm", "a row without an MCM gets none");
    }
    if (!failures) {
        std::printf("PASS mod settings: rows matched to the Mods tab's MCM names\n");
    }
    return failures;
}
