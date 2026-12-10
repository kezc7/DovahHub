#pragma once
#include <string>
#include <vector>
// DHUB-195: The Mods tab (SkyUI's own MCM functions run on each mod's menu script, and the page's calls), in src/Mcm.cpp.

namespace DovahHub::Mcm
{
    // Drops the replies and question watch still waiting from the menus (before a load, after one, a new game).
    void ResetMcm();
    // Closes the open mod's menu, logging why.
    void CloseMcmMod(const char* reason);
    // Page calls.
    void OnWebGetMods(const char*);
    void OnWebOpenMod(const char* a_payload);
    void OnWebOpenModPage(const char* a_payload);
    void OnWebHighlightModOption(const char* a_payload);
    void OnWebCloseMod(const char*);
    void OnWebModAction(const char* a_payload);

    // DHUB-214: for the built-in list's "Settings" (src/features/menu). Game thread.
    // The names of the mod menus the Mods tab read last, as it shows them.
    std::vector<std::string> McmNames();
    // Reads them again (the Mods tab's own read); a_changed runs on the game thread once they're in.
    void ReadMcmNames();
    void OnMcmNamesChanged(void (*a_changed)());
    // DovahHub on the Mods tab with this mod's menu open (a name from McmNames).
    bool OpenModSettings(const std::string& a_name);
}
