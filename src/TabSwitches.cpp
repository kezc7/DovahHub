#include "pch.h"
#include "TabSwitches.h"
#include "PageFolders.h"
#include "ModuleHost.h"
#include "PictureMove.h"

// DHUB-195: moved from main.cpp's hub/TabSwitches.inc as it was, into a translation unit of its own. The optional tabs (each on when its add-on's marker file is there) and the portrait store: its folders, backups and the carry-over from older versions.
namespace DovahHub::TabSwitches
{
    // The names this section used in main.cpp.
    using DovahHub::PageFolders::GetDovahHubModuleDirectory;
    using DovahHub::PageFolders::GetWritableWebDirectory;
    using DovahHub::PageFolders::GetPortraitDirectory;
    using DovahHub::PageFolders::GetSettingsPath;
    using DovahHub::PageFolders::GetMapDirectory;
    using DovahHub::PageFolders::GetPictureDirectory;
    using DovahHub::PageFolders::GetServedWebDirectory;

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
        copyFolder(oldWeb / "portraits", GetPortraitDirectory());
        copyFolder(oldWeb / "maps", GetMapDirectory());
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

    // DHUB-239: versions up to 0.99.44 wrote their pictures into the page's own folder (PrismaUI/views/DovahHub), so
    // under MO2 they filled overwrite/PrismaUI even on Magelight. At every start, before anything reads them, move
    // whatever is still there to SKSE/Plugins/DovahHub/pictures (src/PictureMove.h has the rules: nothing is replaced
    // without a copy kept, and a copy that fails leaves the old file). Only files that really sit in overwrite (or,
    // without MO2, in the game's Data folder) are removed; one in a mod's own folder, DovahHub's included, is copied
    // and left. The emptied old folders go too, up to overwrite/PrismaUI, never DovahHub's page folder. Once the old
    // folders are gone this only looks for them.
    // DHUB-240: module captures follow the same rules: DovahHub's own self-test's at the start, an API 1.1 module's when
    // it registers (MoveModuleCaptures). An API 1.0 module's stay, since it still writes and reads them there.
    namespace
    {
        namespace fs = std::filesystem;
        using DovahHub::PictureMove::IsInside;

        struct OldPictures
        {
            fs::path from;
            std::string name;  // the folder under pictures (and under pictures/older-copies)
        };

        // What may be removed: worked out once per start (the page's folder and Mod Organizer's don't move).
        struct RemoveRules
        {
            DovahHub::PictureMove::Hooks hooks;
            std::function<bool(const fs::path&)> mayRemoveFolder;
        };

        const RemoveRules& Rules()
        {
            static const RemoveRules rules = []() {
                RemoveRules out;
                // Under MO2 the page really sits in mods/<DovahHub>/PrismaUI/views/DovahHub, outside the game's Data
                // folder; anything else in mods/ is some mod's own file.
                const auto served = GetServedWebDirectory();
                wchar_t exe[MAX_PATH]{};
                const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
                const auto gameData = length > 0 && length < MAX_PATH ? fs::path(exe).parent_path() / "Data" : fs::path{};
                const bool redirected = !served.empty() && !gameData.empty() && !IsInside(served, gameData);
                const auto ownMod = redirected ? served.parent_path().parent_path().parent_path() : fs::path{};
                const auto modsFolder = ownMod.parent_path();
                out.hooks.resolve = [](const fs::path& a_file) {
                    std::error_code e;
                    auto real = fs::canonical(a_file, e);
                    return e ? a_file : real;
                };
                // Without MO2 an old file is removed only if it really is in the game's Data folder: anywhere else (a
                // setup this can't tell) it's copied and left.
                std::error_code dataError;
                const auto gameDataReal = gameData.empty() ? fs::path{} : fs::weakly_canonical(gameData, dataError);
                out.hooks.mayRemove = [redirected, ownMod, modsFolder, gameData, gameDataReal](const fs::path& a_file) {
                    std::error_code e;
                    const auto real = fs::canonical(a_file, e);
                    if (e) {
                        return false;
                    }
                    if (redirected) {
                        return !IsInside(real, ownMod) && !IsInside(real, modsFolder);
                    }
                    return IsInside(real, gameData) || IsInside(real, gameDataReal);
                };
                out.mayRemoveFolder = [redirected, served, ownMod, modsFolder](const fs::path& a_folder) {
                    if (IsInside(served, a_folder)) {
                        return false;  // DovahHub's page folder or one above it
                    }
                    return !redirected || (!IsInside(a_folder, ownMod) && !IsInside(a_folder, modsFolder));
                };
                return out;
            }();
            return rules;
        }

        // Moves each folder that's there, logs what happened, and removes the emptied old folders up to PrismaUI.
        void MoveOldPictures(const std::vector<OldPictures>& a_kinds)
        {
            const auto start = std::chrono::steady_clock::now();
            std::error_code error;
            if (std::none_of(a_kinds.begin(), a_kinds.end(), [&error](const OldPictures& a_kind) { return !a_kind.from.empty() && fs::is_directory(a_kind.from, error); })) {
                return;
            }
            const auto pictures = GetPictureDirectory();
            const auto& rules = Rules();
            std::vector<fs::path> emptied;
            for (const auto& kind : a_kinds) {
                if (kind.from.empty() || !fs::is_directory(kind.from, error)) {
                    continue;
                }
                const auto counts = DovahHub::PictureMove::MoveFolder(kind.from, pictures / fs::path(kind.name), pictures / "older-copies" / fs::path(kind.name), rules.hooks);
                emptied.insert(emptied.end(), counts.emptiedFrom.begin(), counts.emptiedFrom.end());
                if (counts.Total() == 0) {
                    continue;
                }
                logger::info("DovahHub: {} moved out of the page folder: {} moved, {} already there, {} kept with the newer one, "
                             "{} copied but left (in a mod's folder), {} left (a mod's own copy), {} left for now (in use), {} failed",
                             kind.name, counts.moved, counts.duplicates, counts.replaced, counts.copiedOnly, counts.left, counts.inUse, counts.failed);
                if (counts.failed + counts.inUse > 0) {
                    logger::warn("DovahHub: {}: {} file(s) stay in the page folder for now and are tried again at the next start",
                                 kind.name, counts.failed + counts.inUse);
                }
                for (const auto& problem : counts.problems) {
                    logger::warn("DovahHub: {}: {}", kind.name, problem);
                }
            }
            std::size_t removed = 0;
            for (const auto& folder : emptied) {
                removed += DovahHub::PictureMove::RemoveEmptyFolders(folder, L"PrismaUI", rules.mayRemoveFolder);
            }
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
            const auto where = pictures.u8string();
            logger::info("DovahHub: pictures are in {}; {} emptied old folder(s) removed ({} ms)", std::string(where.begin(), where.end()), removed, ms);
        }
    }

    void MovePicturesOutOfPageFolder()
    {
        const auto oldWeb = GetWritableWebDirectory();
        // While the old DovahHubKeepsakes.dll is installed it runs Keepsakes (DovahHub leaves its own off) and reads its
        // kept posters from the page folder, so they stay there until it's gone.
        std::error_code error;
        const bool oldKeepsakes = fs::exists(GetDovahHubModuleDirectory() / "DovahHubKeepsakes.dll", error);
        if (oldKeepsakes) {
            logger::info("DovahHub: kept posters stay in the page folder while the old DovahHubKeepsakes.dll is installed");
        }
        MoveOldPictures({
            { oldWeb / "portraits", "portraits" },
            { oldWeb / "maps", "maps" },
            { oldWeb / "story-photos", "story-photos" },
            { oldKeepsakes ? fs::path{} : oldWeb / "modules" / "keepsakes" / "made", "keepsakes" },
            // DHUB-240: DovahHub's own self-test captures (module id "dovahhub")
            { oldWeb / "modules" / std::string(DovahHub::Modules::kOwnCaptures) / "captures", "modules/" + std::string(DovahHub::Modules::kOwnCaptures) },
        });
    }

    void MoveModuleCaptures(std::string_view a_id)
    {
        if (!DovahHub::Modules::IsSlug(a_id) || a_id == DovahHub::Modules::kOwnCaptures) {
            return;
        }
        const std::string id(a_id);
        MoveOldPictures({ { GetWritableWebDirectory() / "modules" / id / "captures", "modules/" + id } });
    }
}
