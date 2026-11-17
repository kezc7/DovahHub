// DHUB-135: one log line per setting saved, with its old and new value (src/SettingsLog.h).
#include "SettingsLog.h"

#include <cstdio>
#include <cstdlib>
#include <string>

static int g_failed = 0;
static void Check(bool a_ok, const char* a_what)
{
    if (!a_ok) {
        std::printf("FAIL %s\n", a_what);
        ++g_failed;
    }
}

int main()
{
    using DovahHub::SettingsLog::Line;
    Check(Line("Theme", "skyrim", "skyrim-red", true) == "DovahHub: setting Theme: skyrim -> skyrim-red", "a change names the old and new value");
    Check(Line("Theme", "skyrim", "skyrim", true) == "DovahHub: setting Theme: skyrim (unchanged)", "a save that changes nothing says so");
    Check(Line("Language", "en", "de", false) == "DovahHub: setting Language: en -> de (save failed)", "a failed save says so");
    Check(Line("Museum markers", false, true, true) == "DovahHub: setting Museum markers: off -> on", "switches read on and off");
    Check(Line("Crafting stations", "", "forge,smelter", true) == "DovahHub: setting Crafting stations: (none) -> forge,smelter", "an empty value reads (none)");
    if (g_failed) {
        return EXIT_FAILURE;
    }
    std::printf("PASS settings log: one line per save with the old and new value, unchanged and failed saves said so\n");
    return EXIT_SUCCESS;
}
