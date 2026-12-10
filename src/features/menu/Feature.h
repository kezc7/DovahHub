#pragma once
// DHUB-214 (merge cut 2): DovahMenu's list, built into DovahHub ("Mod menus" in Settings > Features). DovahHub's
// FeatureHost decides at kPostLoad whether it runs this session (the switch is on, DovahHub runs on Magelight, and the old
// DovahMenu.dll isn't loaded) and starts it at kDataLoaded, which then does what DovahMenu's own kDataLoaded did. Off,
// nothing of it is installed: no input hook, no view, no key, and DovahMenu_RequestApi answers nullptr.

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace DovahMenu::Feature
{
    // What the list needs from DovahHub for a row's "Settings" (MERGE-DESIGN P2-M1), filled in by FeatureHost.
    struct Host
    {
        std::function<std::vector<std::string>()> mcmNames;        // the MCM names the Mods tab read last; game thread
        std::function<void()> readMcmNames;                        // read them again; McmNamesChanged follows
        std::function<bool(const std::string&)> openModSettings;   // DovahHub on the Mods tab at this MCM; game thread
    };

    // kPostLoad: whether the list runs this session. Until it is decided, DovahMenu_RequestApi serves (a registration
    // only waits in the registry), as DovahMenu.dll did from its load.
    void Decide(bool a_on);
    bool Decided();
    bool On();

    // kDataLoaded, when On: the settings file (DovahHub-Menu.ini), the routes, the list's view and key, the link to
    // DovahHub's Settings tab, and the input hook.
    void Start(const std::filesystem::path& a_ini, Host a_host);
    bool Started();
    const Host& Hooks();

    // DovahHub's save phases.
    void OnPreLoadGame();
    void OnPostLoadGame();
    void OnNewGame();

    // The Mods tab read its MCM names again: the open list updates its "Settings" buttons.
    void McmNamesChanged();
}
