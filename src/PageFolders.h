#pragma once
// DHUB-195: Where DovahHub's page and its portraits live on disk: the plugin's folder, the folder PrismaUI serves, the warning when two DovahHub mods are installed, and the folders files are written to. (src/PageFolders.cpp).
#include <filesystem>

namespace DovahHub::PageFolders
{
    // The folder DovahHub.dll is in (Data/SKSE/Plugins).
    std::filesystem::path GetDovahHubModuleDirectory();
    // The folder the page is really served from (canonical; see the .cpp for MO2).
    std::filesystem::path GetServedWebDirectory();
    // Logs where the page is served from, and keeps a warning when a second DovahHub mod is installed.
    void CheckServedWebDirectory();
    // Shows that warning in game once per session, after a save loads.
    void ShowServedFolderWarning();
    // The page's folder through the game's Data path (MO2's VFS): markers, text and module pages are read here.
    std::filesystem::path GetWritableWebDirectory();
    // DHUB-239: SKSE/Plugins/DovahHub/pictures, where the pictures DovahHub makes while the game runs go.
    std::filesystem::path GetPictureDirectory();
    // Portraits, saved heads, notes, ranks and the wardrobe: one folder for every save.
    std::filesystem::path GetPortraitDirectory();
    // The map's terrain pictures and their cache notes.
    std::filesystem::path GetMapDirectory();
    // The Scrapbook's photos.
    std::filesystem::path GetStoryPhotoDirectory();
    // Keepsakes' kept posters.
    std::filesystem::path GetKeptPosterDirectory();
    // DovahHub.ini, beside the plugin.
    std::filesystem::path GetSettingsPath();
}
