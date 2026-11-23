#include "pch.h"
#include "PageFolders.h"
#include "GameThread.h"
#include "NativeText.h"
#include "UiText.h"

// DHUB-195: moved from main.cpp's hub/Portraits.inc as it was, into a translation unit of its own.
// Where DovahHub's page and its portraits live on disk: the plugin's folder, the folder PrismaUI serves, the warning when two DovahHub mods are installed, and the folders files are written to.
namespace DovahHub::PageFolders
{
    // --- Portrait storage. Portraits and their metadata live in the page's own folder so the
    // page can load them by relative URL. ---

    std::filesystem::path GetDovahHubModuleDirectory()
    {
        HMODULE module = nullptr;
        GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(&GetDovahHubModuleDirectory),
            &module);

        wchar_t buffer[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(module, buffer, MAX_PATH);
        if (length == 0 || length == MAX_PATH) {
            return {};
        }
        return std::filesystem::path(buffer).parent_path();
    }

    // The folder Meridian really serves mod://wayframe/ from. Meridian canonicalises the folder
    // and 404s anything outside it; under MO2 the game's new files land in overwrite/, so files
    // the page loads are written to the same canonical folder. Resolved from index.html (a
    // file, always in our own mod folder) rather than the folder itself, which MO2 may redirect
    // to overwrite/ and never recover from.
    std::filesystem::path GetServedWebDirectory()
    {
        // .../Data/SKSE/Plugins -> Data. PrismaUI serves pages from Data/PrismaUI/views/.
        const auto virtualDir = GetDovahHubModuleDirectory().parent_path().parent_path() / "PrismaUI" / "views" / "DovahHub";
        std::error_code error;
        const auto page = std::filesystem::canonical(virtualDir / "index.html", error);
        if (!error && !page.empty()) {
            return page.parent_path();
        }
        auto canonical = std::filesystem::weakly_canonical(virtualDir, error);
        if (error || canonical.empty()) {
            return virtualDir;
        }
        return canonical;
    }

    // If the canonical folder isn't where index.html is, another copy (overwrite/ under MO2) has
    // taken priority and the page will 404, so log it plainly and tell the player in game once
    // a save has loaded.
    std::string g_servedFolderWarning;

    void CheckServedWebDirectory()
    {
        // PrismaUI's folder. A copy in MO2's overwrite (portraits and maps go there) is fine since
        // PrismaUI reads each file through MO2; only a second DovahHub mod is a problem.
        const auto virtualDir = GetDovahHubModuleDirectory().parent_path().parent_path() / "PrismaUI" / "views" / "DovahHub";
        std::error_code error;
        const auto folder = std::filesystem::weakly_canonical(virtualDir, error);
        const auto served = GetServedWebDirectory();
        const auto utf8 = [](const std::filesystem::path& path) {
            const auto text = path.u8string();
            return std::string(text.begin(), text.end());
        };
        // ...\mods\<name>\PrismaUI\views\DovahHub, or ...\overwrite\PrismaUI\views\DovahHub.
        const auto owner = !error ? utf8(folder.parent_path().parent_path().parent_path().filename()) : std::string{};
        if (!error && folder != served && owner == "overwrite") {
            logger::info("DovahHub: page folder is {} (Mod Organizer's overwrite also has one: fine under PrismaUI)", utf8(served));
        } else if (!error && folder != served) {
            g_servedFolderWarning = Ui("DovahHub can't open its page: more than one DovahHub mod is enabled ({0} is also installed). In Mod Organizer, untick the older DovahHub, then restart the game.", owner);
            logger::error("DovahHub: two DovahHub page folders: {} and {}. Untick the older DovahHub mod.",
                          utf8(folder), utf8(served));
        } else {
            logger::info("DovahHub: page folder is {}", utf8(served));
        }
    }

    // Shown once per session after a save loads (the HUD isn't up at data load). Uses the game's
    // MessageBoxMenu::Create (ID 442726); "OK" is the fallback when sOk is missing.
    void ShowServedFolderWarning()
    {
        static bool shown = false;
        if (g_servedFolderWarning.empty() || shown) {
            return;
        }
        shown = true;
        DovahHub::GameThread::Defer([]() {
            const char* ok = "OK";
            if (auto* settings = RE::GameSettingCollection::GetSingleton()) {
                if (auto* setting = settings->GetSetting("sOk")) {
                    if (const char* text = setting->GetString(); text && text[0] != '\0') {
                        ok = text;
                    }
                }
            }
            RE::BSString message(DovahHub::NativeText::Text(g_servedFolderWarning).c_str());
            RE::BSTArray<RE::BSString> buttons;
            buttons.push_back(RE::BSString(ok));
            const RE::BSTSmartPointer<RE::IMessageBoxCallback> callback;
            const bool created = RE::MessageBoxMenu::Create(message, callback, 0, 4, 10, buttons);
            logger::info("DovahHub: served-folder warning shown in game ({})", created ? "ok" : "not created");
        });
    }

    // Files made while the game runs (portraits, maps) go through the game's own Data path. Under
    // MO2 that's the VFS, which records new files in overwrite/ so PrismaUI can load them at once.
    // Writing to the mod folder directly hid them until the next start.
    std::filesystem::path GetWritableWebDirectory()
    {
        return GetDovahHubModuleDirectory().parent_path().parent_path() / "PrismaUI" / "views" / "DovahHub";
    }

    // Portraits, saved heads, notes, ranks and the wardrobe are about the game's people, not one
    // save, so every save shares one folder.
    std::filesystem::path GetPortraitDirectory()
    {
        return GetWritableWebDirectory() / "portraits";
    }

    // DovahHub.ini, beside the plugin (moved here from hub/Settings.inc).
    std::filesystem::path GetSettingsPath()
    {
        return GetDovahHubModuleDirectory() / "DovahHub.ini";
    }
}
