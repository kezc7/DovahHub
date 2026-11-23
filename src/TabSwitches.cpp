#include "pch.h"
#include "TabSwitches.h"
#include "PageFolders.h"
#include "ModuleHost.h"

// DHUB-195: moved from main.cpp's hub/TabSwitches.inc as it was, into a translation unit of its own. The optional tabs (each on when its add-on's marker file is there) and the portrait store: its folders, backups and the carry-over from older versions.
namespace DovahHub::TabSwitches
{
    // The names this section used in main.cpp.
    using DovahHub::PageFolders::GetDovahHubModuleDirectory;
    using DovahHub::PageFolders::GetWritableWebDirectory;
    using DovahHub::PageFolders::GetPortraitDirectory;
    using DovahHub::PageFolders::GetSettingsPath;

    // --- Modules. The core is the companion and social screens (People, Companions,
    // Relationships, Wardrobe, Journey, Character, Loot, Bestiary, Library, Settings). Other
    // screens are optional, each installed by an add-on that drops a marker file at
    // PrismaUI/views/DovahHub/modules/<name>.module. Without it the tab is hidden, nothing is
    // read for it, and the game's own menus are used. ---
    std::array<std::atomic_bool, static_cast<std::size_t>(Module::Count)> g_moduleOn{};

    bool ModuleOn(Module a_module)
    {
        return g_moduleOn[static_cast<std::size_t>(a_module)].load();
    }

    void DetectModules()
    {
        std::string found;
        for (std::size_t i = 0; i < kModuleNames.size(); ++i) {
            std::error_code error;
            const auto marker = GetWritableWebDirectory() / "modules" / (std::string(kModuleNames[i]) + ".module");
            const bool on = std::filesystem::exists(marker, error) && !error;
            g_moduleOn[i].store(on);
            if (on) {
                found += found.empty() ? "" : ", ";
                found += kModuleNames[i];
            }
        }
        logger::info("DovahHub: modules installed: {}", found.empty() ? std::string("none (the social core only)") : found);
    }

    // ["inventory","map",...]: the installed modules, for the page.
    std::string ModuleListJson()
    {
        std::string json = "[";
        for (std::size_t i = 0; i < kModuleNames.size(); ++i) {
            if (g_moduleOn[i].load()) {
                json += json.size() > 1 ? "," : "";
                json += "\"" + std::string(kModuleNames[i]) + "\"";
            }
        }
        // Modules other plugins registered (DovahHub_API.h) gate their tabs the same way.
        for (const auto& id : DovahHub::ModuleHost::RegisteredIds()) {
            json += json.size() > 1 ? "," : "";
            json += "\"" + id + "\"";
        }
        return json + "]";
    }

    // A second copy of portraits, chosen pictures, portraits.txt and notes.txt outside the mod
    // folder (beside DovahHub.log), so removing a version in MO2 can't lose them. Restored at
    // data load (CarryOverPortraits).
    std::filesystem::path GetPortraitStore()
    {
        const auto logs = SKSE::log::log_directory();
        return logs ? *logs / "DovahHub" / "portraits" : std::filesystem::path{};
    }

    std::filesystem::path GetCharacterCardDirectory()
    {
        const auto logs = SKSE::log::log_directory();
        return logs ? *logs / "DovahHub" / "Cards" : std::filesystem::path{};
    }

    // Some builds kept these files in a folder per save (save-*, new-*, unbound), so they seemed
    // to vanish whenever another save loaded. Fold anything new in those folders back into the
    // shared one: pictures it lacks are moved in, notes / ranks / portrait entries it lacks are
    // added, and the newer wardrobe.json wins (the other is kept as wardrobe.json.bak-<folder>).
    // Each folded folder is renamed <name>.merged, so this runs once.
    void FoldPerSaveFolders(const std::filesystem::path& a_root)
    {
        namespace fs = std::filesystem;
        std::error_code error;
        if (a_root.empty() || !fs::is_directory(a_root, error)) {
            return;
        }
        std::vector<fs::path> folders;
        for (const auto& entry : fs::directory_iterator(a_root, error)) {
            std::error_code entryError;
            const auto name = entry.path().filename().string();
            if (entry.is_directory(entryError) && !name.ends_with(".merged") &&
                (name == "unbound" || name.starts_with("save-") || name.starts_with("new-"))) {
                folders.push_back(entry.path());
            }
        }
        const auto readLines = [](const fs::path& a_path) {
            std::vector<std::string> lines;
            std::ifstream file(a_path, std::ios::binary);
            for (std::string line; std::getline(file, line);) {
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (!line.empty()) {
                    lines.push_back(std::move(line));
                }
            }
            return lines;
        };
        // A line's identity: the id before the first tab, or the whole line for "#rank" lines.
        const auto keyOf = [](const std::string& a_line) {
            const auto tab = a_line.find('\t');
            return a_line.starts_with("#") || tab == std::string::npos ? a_line : a_line.substr(0, tab);
        };
        for (const auto& folder : folders) {
            std::size_t moved = 0, merged = 0;
            for (const auto& entry : fs::directory_iterator(folder, error)) {
                std::error_code fileError;
                if (!entry.is_regular_file(fileError)) {
                    continue;
                }
                const auto name = entry.path().filename().string();
                const auto target = a_root / entry.path().filename();
                if (name == "portraits.txt" || name == "notes.txt" || name == "ranks.txt") {
                    auto lines = readLines(target);
                    std::set<std::string> keys;
                    for (const auto& line : lines) {
                        keys.insert(keyOf(line));
                    }
                    bool changed = false;
                    for (auto& line : readLines(entry.path())) {
                        if (!keys.insert(keyOf(line)).second) {
                            continue;
                        }
                        // "#rank" lines stay together at the top, in order.
                        if (line.starts_with("#")) {
                            const auto last = std::find_if(lines.rbegin(), lines.rend(), [](const std::string& a_l) { return a_l.starts_with("#"); });
                            lines.insert(last.base(), std::move(line));
                        } else {
                            lines.push_back(std::move(line));
                        }
                        changed = true;
                        ++merged;
                    }
                    if (changed) {
                        std::ofstream out(target, std::ios::binary | std::ios::trunc);
                        for (const auto& line : lines) {
                            out << line << '\n';
                        }
                    }
                    continue;
                }
                if (name == "wardrobe.json") {
                    const bool shared = fs::exists(target, fileError);
                    if (!shared || fs::last_write_time(entry.path(), fileError) > fs::last_write_time(target, fileError)) {
                        if (shared) {
                            fs::copy_file(target, a_root / ("wardrobe.json.bak-" + folder.filename().string()), fs::copy_options::overwrite_existing, fileError);
                        }
                        fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing, fileError);
                        ++merged;
                    }
                    continue;
                }
                if (fs::exists(target, fileError)) {
                    continue;
                }
                fs::rename(entry.path(), target, fileError);
                if (fileError) {
                    fileError.clear();
                    fs::copy_file(entry.path(), target, fileError);
                }
                if (!fileError) {
                    ++moved;
                }
            }
            auto done = folder;
            done += ".merged";
            std::error_code renameError;
            fs::rename(folder, done, renameError);
            logger::info("DovahHub: folded {} into the shared portrait folder ({} pictures moved, {} entries merged)",
                         folder.filename().string(), moved, merged);
        }
    }

    void BackUpPortraitFile(const std::string& a_name)
    {
        const auto store = GetPortraitStore();
        if (store.empty() || a_name.empty()) {
            return;
        }
        std::error_code error;
        std::filesystem::create_directories(store, error);
        std::filesystem::copy_file(GetPortraitDirectory() / a_name, store / a_name,
                                   std::filesystem::copy_options::overwrite_existing, error);
        if (error) {
            logger::warn("DovahHub: backing up {} failed ({})", a_name, error.message());
        }
    }

    // Carry over files from the old Wayframe name, once per start. Nothing already present is
    // replaced and the old files are left in place:
    // - Data/SKSE/Plugins/Wayframe.ini -> DovahHub.ini (only if it has a key only we write)
    // - <SKSE log folder>/Wayframe/{portraits,Stories} -> .../DovahHub/...
    // - Data/PrismaUI/views/Wayframe/{portraits,maps} -> .../DovahHub/...
    void CarryOverFromWayframe()
    {
        std::error_code error;
        const auto plugins = GetDovahHubModuleDirectory();
        const auto oldIni = plugins / "Wayframe.ini";
        const auto newIni = GetSettingsPath();
        if (!std::filesystem::exists(newIni, error) && std::filesystem::exists(oldIni, error)) {
            std::ifstream in(oldIni);
            const std::string text{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
            if (text.find("StoneTextures=") != std::string::npos || text.find("[Session]") != std::string::npos) {
                std::filesystem::copy_file(oldIni, newIni, error);
                logger::info("DovahHub: settings carried over from Wayframe.ini ({})", error ? error.message() : "ok");
            }
        }
        // Files already there are skipped before any copy is tried: copy with skip_existing tries
        // each copy first and fails it as "file exists", one failed call per file per start.
        std::string carried;
        const auto copyFolder = [&carried](const std::filesystem::path& a_from, const std::filesystem::path& a_to) {
            std::error_code e;
            if (!std::filesystem::is_directory(a_from, e)) {
                return;
            }
            std::size_t copied = 0;
            std::size_t present = 0;
            std::size_t failed = 0;
            for (auto it = std::filesystem::recursive_directory_iterator(a_from, e); !e && it != std::filesystem::recursive_directory_iterator(); it.increment(e)) {
                std::error_code fileError;
                if (!it->is_regular_file(fileError)) {
                    continue;
                }
                const auto target = a_to / std::filesystem::relative(it->path(), a_from, fileError);
                if (fileError) {
                    ++failed;
                    continue;
                }
                if (std::filesystem::exists(target, fileError)) {
                    ++present;
                    continue;
                }
                std::filesystem::create_directories(target.parent_path(), fileError);
                if (std::filesystem::copy_file(it->path(), target, fileError) && !fileError) {
                    ++copied;
                } else {
                    ++failed;
                }
            }
            carried += std::format("{}{} {} copied, {} already there, {} failed{}", carried.empty() ? "" : "; ", a_from.parent_path().filename().string() + "/" + a_from.filename().string(),
                                   copied, present, failed, e ? " (listing stopped: " + e.message() + ")" : std::string());
        };
        if (const auto logs = SKSE::log::log_directory()) {
            for (const char* folder : { "portraits", "Stories" }) {
                copyFolder(*logs / "Wayframe" / folder, *logs / "DovahHub" / folder);
            }
        }
        const auto oldWeb = plugins.parent_path().parent_path() / "PrismaUI" / "views" / "Wayframe";
        for (const char* folder : { "portraits", "maps" }) {
            copyFolder(oldWeb / folder, GetWritableWebDirectory() / folder);
        }
        if (!carried.empty()) {
            logger::info("DovahHub: carried over from Wayframe: {}", carried);
        }
    }

    // Older builds wrote portraits, portraits.txt and notes.txt to Data/MeridianUI/wayframe/portraits,
    // which under MO2 lands in overwrite/. At data load, copy anything at that old path into the
    // served folder without replacing existing files. Without a VFS both paths are the same.
    void MigratePortraitFolder()
    {
        const auto legacy = GetDovahHubModuleDirectory().parent_path().parent_path() / "MeridianUI" / "wayframe" / "portraits";
        const auto served = GetPortraitDirectory();
        std::error_code error;
        if (!std::filesystem::is_directory(legacy, error)) {
            return;
        }
        const auto legacyCanonical = std::filesystem::weakly_canonical(legacy, error);
        if (!error && legacyCanonical == served) {
            return;
        }
        std::filesystem::create_directories(served, error);
        if (error) {
            logger::warn("DovahHub: portrait folder could not be created for the move from the old location");
            return;
        }
        std::size_t copied = 0;
        try {
            for (const auto& entry : std::filesystem::directory_iterator(legacy, error)) {
                std::error_code fileError;
                if (!entry.is_regular_file(fileError)) {
                    continue;
                }
                const auto target = served / entry.path().filename();
                if (std::filesystem::exists(target, fileError)) {
                    continue;
                }
                if (std::filesystem::copy_file(entry.path(), target, fileError) && !fileError) {
                    ++copied;
                }
            }
        } catch (const std::exception&) {
            logger::warn("DovahHub: listing the old portrait folder failed part-way; {} file(s) moved", copied);
        }
        if (copied > 0) {
            logger::info("DovahHub: copied {} portrait/note file(s) from the Meridian build's folder (left in place)", copied);
        }
    }
}
