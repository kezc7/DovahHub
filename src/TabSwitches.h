#pragma once
// DHUB-195: The optional tabs (each on when its add-on's marker file is there) and the portrait store: its folders, backups and the carry-over from older versions. (src/TabSwitches.cpp).
#include <array>
#include <atomic>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace DovahHub::TabSwitches
{
    enum class Module : std::size_t
    {
        Inventory,
        Magic,
        Map,
        Quests,
        Skills,
        Crafting,
        Containers,
        Mods,
        Story,
        Count
    };
    constexpr std::array<std::string_view, static_cast<std::size_t>(Module::Count)> kModuleNames{
        "inventory", "magic", "map", "quests", "skills", "crafting", "containers", "mods", "story"
    };

    bool ModuleOn(Module a_module);
    void DetectModules();
    std::string ModuleListJson();
    std::filesystem::path GetPortraitStore();
    std::filesystem::path GetCharacterCardDirectory();
    void FoldPerSaveFolders(const std::filesystem::path& a_root);
    void BackUpPortraitFile(const std::string& a_name);
    void CarryOverFromWayframe();
    // DHUB-239: once per start, moves pictures older versions left in the page's folder to SKSE/Plugins/DovahHub/pictures.
    void MovePicturesOutOfPageFolder();
    // DHUB-240: once per start, when an API 1.1 module registers: its captures from the page folder's
    // modules/<id>/captures to SKSE/Plugins/DovahHub/pictures/modules/<id>, with the same rules (any thread).
    void MoveModuleCaptures(std::string_view a_id);
    void MigratePortraitFolder();
}
