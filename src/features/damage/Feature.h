#pragma once

#include <filesystem>
#include <string_view>

// DHUB-213: the Damage feature's start and its save messages, called by DovahHub (src/FeatureHost.cpp) in place of
// DovahDamage's own SKSEPlugin_Load and message listener. Nothing here runs while the feature is off.
namespace dovah::feature
{
    struct Options
    {
        std::filesystem::path iniPath;  // DovahHub-Damage.ini, beside DovahHub.ini
        bool numbers = true;            // DovahHub.ini [Features] DamageNumbers: the overlay over the people you fight
    };

    // kDataLoaded, once: the settings, the hit sinks and hooks, the overlay (with numbers), the tab and the API.
    void Start(const Options& options);
    [[nodiscard]] bool Started() noexcept;

    // The save messages, as DovahDamage handled them (any thread SKSE sends them on).
    void OnPreLoadGame();
    void OnNewGame();
    void OnPostLoadGame();

    // The settings file's built-in default, written on the first start when there's nothing to copy.
    [[nodiscard]] std::string_view DefaultIni() noexcept;
}
