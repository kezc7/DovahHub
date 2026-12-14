// DHUB-239: src/PictureMove.cpp on real folders under build/: the one-time move of DovahHub's pictures out of its page
// folder. The old folder only, both folders (the same file, and different ones either way round), the new folder only,
// a file in use, a copy that fails, a file in a mod's own folder, the map pictures with their cache notes, and the
// empty old folders removed up to PrismaUI and no further.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "PictureMove.h"

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

namespace
{
    namespace fs = std::filesystem;
    using DovahHub::PictureMove::Counts;
    using DovahHub::PictureMove::Hooks;
    using DovahHub::PictureMove::IsInside;
    using DovahHub::PictureMove::MoveFolder;
    using DovahHub::PictureMove::RemoveEmptyFolders;

    void Write(const fs::path& a_file, const std::string& a_bytes, int a_minutesAgo = 10)
    {
        fs::create_directories(a_file.parent_path());
        std::ofstream(a_file, std::ios::binary | std::ios::trunc) << a_bytes;
        fs::last_write_time(a_file, fs::file_time_type::clock::now() - std::chrono::minutes(a_minutesAgo));
    }

    std::string Read(const fs::path& a_file)
    {
        std::ifstream in(a_file, std::ios::binary);
        return { std::istreambuf_iterator<char>(in), {} };
    }

    std::size_t FilesUnder(const fs::path& a_folder)
    {
        std::size_t n = 0;
        std::error_code error;
        if (!fs::exists(a_folder, error)) return 0;
        for (const auto& entry : fs::recursive_directory_iterator(a_folder)) n += entry.is_regular_file() ? 1 : 0;
        return n;
    }

    bool NoMovingFiles(const fs::path& a_folder)
    {
        std::error_code error;
        if (!fs::exists(a_folder, error)) return true;
        for (const auto& entry : fs::recursive_directory_iterator(a_folder)) {
            if (entry.path().extension() == ".moving") return false;
        }
        return true;
    }

    // An open handle like a viewer's: others may read (and so copy) it, but it can't be removed while open.
    HANDLE Hold(const fs::path& a_file, DWORD a_share)
    {
        const HANDLE handle = CreateFileW(a_file.c_str(), GENERIC_READ, a_share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        CHECK(handle != INVALID_HANDLE_VALUE);
        return handle;
    }

    struct Place
    {
        fs::path root, old, now, older;
        explicit Place(const fs::path& a_root, const char* a_name)
        {
            root = a_root / a_name;
            std::error_code error;
            fs::remove_all(root, error);
            // The game's Data view: the page folder with its page, and the new pictures folder.
            old = root / "Data" / "PrismaUI" / "views" / "DovahHub" / "portraits";
            now = root / "Data" / "SKSE" / "Plugins" / "DovahHub" / "pictures" / "portraits";
            older = root / "Data" / "SKSE" / "Plugins" / "DovahHub" / "pictures" / "older-copies" / "portraits";
            Write(root / "Data" / "PrismaUI" / "views" / "DovahHub" / "index.html", "<!doctype html>");
        }
    };
}

int main(int argc, char** argv)
{
    const fs::path base = argc > 1 ? fs::path(argv[1]) : fs::path("build/picture-move-test");
    std::error_code error;
    fs::remove_all(base, error);
    fs::create_directories(base);

    // IsInside: without case, whole folder names only.
    CHECK(IsInside("C:\\Mods\\DovahHub\\PrismaUI\\a.png", "c:/mods/dovahhub"));
    CHECK(IsInside("C:\\Mods\\DovahHub", "C:\\Mods\\DovahHub\\"));
    CHECK(!IsInside("C:\\Mods\\DovahHub2\\a.png", "C:\\Mods\\DovahHub"));
    CHECK(!IsInside("C:\\overwrite\\a.png", ""));

    // 1. The old folder only: every file, sub-folders too, is moved with its bytes and modified time.
    {
        Place p(base, "old-only");
        Write(p.old / "Skyrim.esm_00013BBF.png", "lydia-face", 30);
        Write(p.old / "notes.txt", "Lydia: carries my burdens\r\n", 20);
        Write(p.old / "save-1.merged" / "wardrobe.json", "{}", 40);
        const auto noteTime = fs::last_write_time(p.old / "notes.txt");
        const Counts c = MoveFolder(p.old, p.now, p.older);
        CHECK(c.moved == 3 && c.Total() == 3 && c.Clean());
        CHECK(Read(p.now / "Skyrim.esm_00013BBF.png") == "lydia-face");
        CHECK(Read(p.now / "notes.txt") == "Lydia: carries my burdens\r\n");
        CHECK(Read(p.now / "save-1.merged" / "wardrobe.json") == "{}");
        CHECK(fs::last_write_time(p.now / "notes.txt") == noteTime);
        CHECK(FilesUnder(p.old) == 0);
        CHECK(NoMovingFiles(p.now));
        CHECK(!fs::exists(p.older));
        CHECK(c.emptiedFrom.size() == 2);

        // The emptied folders go, up to PrismaUI: here the page is still there, so DovahHub's page folder stays.
        std::size_t removed = 0;
        for (const auto& folder : c.emptiedFrom) removed += RemoveEmptyFolders(folder, L"PrismaUI", {});
        CHECK(removed == 2);
        CHECK(!fs::exists(p.old));
        CHECK(fs::exists(p.root / "Data" / "PrismaUI" / "views" / "DovahHub" / "index.html"));

        // A second start finds nothing to do.
        const Counts again = MoveFolder(p.old, p.now, p.older);
        CHECK(again.Total() == 0);
    }

    // 2. Both folders: the same file is removed from the old one; different ones keep the newer in the new folder
    // and the other in older-copies, whichever side is newer.
    {
        Place p(base, "both");
        Write(p.old / "same.png", "same", 30);
        Write(p.now / "same.png", "same", 5);
        Write(p.old / "portraits.txt", "old list, written last", 1);
        Write(p.now / "portraits.txt", "new list, older", 50);
        Write(p.old / "ranks.txt", "old ranks, older", 50);
        Write(p.now / "ranks.txt", "new ranks, written last", 1);
        Write(p.now / "only-new.png", "new", 5);
        const Counts c = MoveFolder(p.old, p.now, p.older);
        CHECK(c.duplicates == 1 && c.replaced == 2 && c.Total() == 3 && c.Clean());
        CHECK(Read(p.now / "same.png") == "same");
        CHECK(Read(p.now / "portraits.txt") == "old list, written last");
        CHECK(Read(p.older / "portraits.txt") == "new list, older");
        CHECK(Read(p.now / "ranks.txt") == "new ranks, written last");
        CHECK(Read(p.older / "ranks.txt") == "old ranks, older");
        CHECK(Read(p.now / "only-new.png") == "new");
        CHECK(FilesUnder(p.old) == 0);
        CHECK(NoMovingFiles(p.root));

        // Another older copy of the same name gets a name of its own; nothing is replaced.
        Write(p.old / "ranks.txt", "a third version, older still", 90);
        const Counts third = MoveFolder(p.old, p.now, p.older);
        CHECK(third.replaced == 1);
        CHECK(Read(p.older / "ranks.txt") == "old ranks, older");
        CHECK(Read(p.older / "ranks (2).txt") == "a third version, older still");
        CHECK(Read(p.now / "ranks.txt") == "new ranks, written last");
    }

    // 3. The new folder only (already moved, or a new game): nothing happens.
    {
        Place p(base, "new-only");
        Write(p.now / "a.png", "a", 5);
        const Counts c = MoveFolder(p.old, p.now, p.older);
        CHECK(c.Total() == 0 && c.emptiedFrom.empty());
        CHECK(Read(p.now / "a.png") == "a");
        CHECK(!fs::exists(p.old));
    }

    // 4. A file in use: it's copied, the old one stays, and the next start removes it. A different one in use is
    // kept in older-copies once, not once per start.
    {
        Place p(base, "in-use");
        Write(p.old / "map.png", "terrain", 30);
        Write(p.old / "notes.txt", "old notes", 1);
        Write(p.now / "notes.txt", "new notes", 50);
        HANDLE map = Hold(p.old / "map.png", FILE_SHARE_READ | FILE_SHARE_WRITE);
        HANDLE notes = Hold(p.old / "notes.txt", FILE_SHARE_READ | FILE_SHARE_WRITE);
        const Counts c = MoveFolder(p.old, p.now, p.older);
        CHECK(c.inUse == 2 && c.Total() == 2 && !c.Clean());
        CHECK(c.problems.size() == 2);
        CHECK(Read(p.now / "map.png") == "terrain");
        CHECK(Read(p.old / "map.png") == "terrain");
        CHECK(Read(p.now / "notes.txt") == "old notes");
        CHECK(Read(p.older / "notes.txt") == "new notes");
        const Counts still = MoveFolder(p.old, p.now, p.older);
        CHECK(still.inUse == 2);
        CHECK(FilesUnder(p.older) == 1);
        CloseHandle(map);
        CloseHandle(notes);
        const Counts next = MoveFolder(p.old, p.now, p.older);
        CHECK(next.duplicates == 2 && next.Clean());
        CHECK(FilesUnder(p.old) == 0);
        CHECK(FilesUnder(p.older) == 1);
    }

    // 5. A copy that fails: the old file stays as it was, and nothing half-written is left in the new folder.
    {
        Place p(base, "failed");
        Write(p.old / "locked.png", "locked", 30);
        Write(p.old / "fine.png", "fine", 30);
        HANDLE locked = Hold(p.old / "locked.png", 0);  // no sharing at all: it can't even be read
        const Counts c = MoveFolder(p.old, p.now, p.older);
        CloseHandle(locked);
        CHECK(c.failed == 1 && c.moved == 1);
        CHECK(Read(p.old / "locked.png") == "locked");
        CHECK(!fs::exists(p.now / "locked.png"));
        CHECK(NoMovingFiles(p.now));

        // The new folder can't be made (a file sits where it goes): every file stays.
        Place q(base, "failed-folder");
        Write(q.old / "a.png", "a", 30);
        Write(q.old / "b.png", "b", 30);
        Write(q.now, "not a folder", 30);
        const Counts d = MoveFolder(q.old, q.now, q.older);
        CHECK(d.failed == 2 && d.Total() == 2);
        CHECK(Read(q.old / "a.png") == "a" && Read(q.old / "b.png") == "b");
        CHECK(Read(q.now) == "not a folder");
    }

    // 6. A file that may not be removed (in a mod's own folder): copied when the new folder lacks it, then left.
    {
        Place p(base, "mod-folder");
        Write(p.old / "kept.png", "kept", 30);
        Write(p.old / "differs.png", "theirs", 1);
        Write(p.now / "differs.png", "ours", 50);
        Hooks hooks;
        hooks.mayRemove = [](const fs::path&) { return false; };
        const Counts c = MoveFolder(p.old, p.now, p.older, hooks);
        CHECK(c.copiedOnly == 1 && c.left == 1 && c.Total() == 2);
        CHECK(Read(p.old / "kept.png") == "kept" && Read(p.now / "kept.png") == "kept");
        CHECK(Read(p.old / "differs.png") == "theirs" && Read(p.now / "differs.png") == "ours");
        CHECK(!fs::exists(p.older));
        const Counts again = MoveFolder(p.old, p.now, p.older, hooks);
        CHECK(again.left == 2 && again.copiedOnly == 0);
        CHECK(c.emptiedFrom.empty());
    }

    // 7. The map pictures: each picture and its cache note arrive together with their bytes and times, so the map
    // build (WorldMap::ReadCached: the .png there and the .txt's signature) finds them up to date.
    {
        Place p(base, "maps");
        const auto oldMaps = p.old.parent_path() / "maps";
        const auto newMaps = p.now.parent_path() / "maps";
        Write(oldMaps / "Skyrim.esm_0000003C.png", std::string(70000, '\x7f'), 60);
        Write(oldMaps / "Skyrim.esm_0000003C.txt", "9C1B2D3E4F506172\n3840 3840 -57 -43\n", 60);
        const auto pngTime = fs::last_write_time(oldMaps / "Skyrim.esm_0000003C.png");
        const auto txtTime = fs::last_write_time(oldMaps / "Skyrim.esm_0000003C.txt");
        const Counts c = MoveFolder(oldMaps, newMaps, p.older.parent_path() / "maps");
        CHECK(c.moved == 2 && c.Clean());
        CHECK(Read(newMaps / "Skyrim.esm_0000003C.png") == std::string(70000, '\x7f'));
        CHECK(Read(newMaps / "Skyrim.esm_0000003C.txt") == "9C1B2D3E4F506172\n3840 3840 -57 -43\n");
        CHECK(fs::last_write_time(newMaps / "Skyrim.esm_0000003C.png") == pngTime);
        CHECK(fs::last_write_time(newMaps / "Skyrim.esm_0000003C.txt") == txtTime);
    }

    // 8. Removing emptied folders: up to the one named PrismaUI and no further, never past a folder that isn't empty
    // or one the caller refuses.
    {
        const auto overwrite = base / "overwrite";
        const auto deep = overwrite / "PrismaUI" / "views" / "DovahHub" / "portraits";
        fs::create_directories(deep);
        fs::create_directories(overwrite / "SKSE");
        CHECK(RemoveEmptyFolders(deep, L"PrismaUI", {}) == 4);
        CHECK(!fs::exists(overwrite / "PrismaUI"));
        CHECK(fs::exists(overwrite / "SKSE"));

        const auto other = overwrite / "PrismaUI" / "views" / "OtherMod";
        Write(other / "index.html", "x");
        fs::create_directories(deep);
        CHECK(RemoveEmptyFolders(deep, L"PrismaUI", {}) == 2);
        CHECK(!fs::exists(deep.parent_path()));
        CHECK(fs::exists(other / "index.html"));

        fs::create_directories(deep);
        CHECK(RemoveEmptyFolders(deep, L"PrismaUI", [&](const fs::path& f) { return !IsInside(deep.parent_path(), f); }) == 1);
        CHECK(fs::exists(deep.parent_path()));
        CHECK(RemoveEmptyFolders(base / "not-there", L"PrismaUI", {}) == 0);
    }

    // 9. DHUB-240: a module's captures, as TabSwitches' MoveModuleCaptures moves them, with its removal rules: under Mod
    // Organizer, overwrite's modules/<id>/captures goes to pictures/modules/<id>, the losing copy of two that differ to
    // older-copies/modules/<id>, and the emptied folders up to overwrite/PrismaUI; a capture inside a mod's own folder
    // (mods/) is copied and left, and DovahHub's served page folder is never removed, even when it's empty.
    {
        const auto root = fs::absolute(base / "captures-mo2");
        const auto mods = root / "mods";
        const auto served = mods / "DovahHub" / "PrismaUI" / "views" / "DovahHub";
        Write(served / "index.html", "<!doctype html>");
        Write(mods / "DovahStable" / "PrismaUI" / "views" / "DovahHub" / "modules" / "stable" / "index.html", "stable page");
        Write(mods / "DovahStable" / "PrismaUI" / "views" / "DovahHub" / "modules" / "stable" / "captures" / "shipped.png", "a mod's", 30);
        const auto old = root / "overwrite" / "PrismaUI" / "views" / "DovahHub" / "modules" / "stable" / "captures";
        const auto pictures = root / "overwrite" / "SKSE" / "Plugins" / "DovahHub" / "pictures";
        const auto now = pictures / "modules" / "stable";
        const auto older = pictures / "older-copies" / "modules" / "stable";
        Write(old / "7452338700288001.png", "frost", 30);
        Write(old / "7452338700288002.png", "shadowmere, newer", 1);
        Write(now / "7452338700288002.png", "shadowmere, older", 50);
        Hooks hooks;
        hooks.mayRemove = [&](const fs::path& a_file) { return !IsInside(a_file, mods); };
        const auto mayRemoveFolder = [&](const fs::path& a_folder) { return !IsInside(served, a_folder) && !IsInside(a_folder, mods); };
        const Counts c = MoveFolder(old, now, older, hooks);
        CHECK(c.moved == 1 && c.replaced == 1 && c.Clean());
        CHECK(Read(now / "7452338700288001.png") == "frost" && Read(now / "7452338700288002.png") == "shadowmere, newer");
        CHECK(Read(older / "7452338700288002.png") == "shadowmere, older");
        CHECK(NoMovingFiles(pictures));
        std::size_t removed = 0;
        for (const auto& folder : c.emptiedFrom) removed += RemoveEmptyFolders(folder, L"PrismaUI", mayRemoveFolder);
        CHECK(removed == 6 && !fs::exists(root / "overwrite" / "PrismaUI"));
        CHECK(fs::exists(served / "index.html"));

        // The mod's own capture: copied, left where it is, and its folders stay.
        const auto shipped = mods / "DovahStable" / "PrismaUI" / "views" / "DovahHub" / "modules" / "stable" / "captures";
        const Counts own = MoveFolder(shipped, now, older, hooks);
        CHECK(own.copiedOnly == 1 && Read(shipped / "shipped.png") == "a mod's" && Read(now / "shipped.png") == "a mod's");
        CHECK(own.emptiedFrom.empty());

        // An empty served page folder is still never removed (nor the folders above it).
        fs::remove(served / "index.html");
        fs::create_directories(served / "modules" / "stable" / "captures");
        CHECK(RemoveEmptyFolders(served / "modules" / "stable" / "captures", L"PrismaUI", mayRemoveFolder) == 0);
        const auto plainServed = root / "Data" / "PrismaUI" / "views" / "DovahHub";
        fs::create_directories(plainServed / "modules" / "stable" / "captures");
        const auto plainRule = [&](const fs::path& a_folder) { return !IsInside(plainServed, a_folder); };
        CHECK(RemoveEmptyFolders(plainServed / "modules" / "stable" / "captures", L"PrismaUI", plainRule) == 3);
        CHECK(fs::is_directory(plainServed) && !fs::exists(plainServed / "modules"));
    }

    // 10. DHUB-240, without Mod Organizer: the module's page files share its folder in Data, so only captures/ goes.
    {
        const auto data = fs::absolute(base / "captures-plain" / "Data");
        const auto served = data / "PrismaUI" / "views" / "DovahHub";
        Write(served / "index.html", "<!doctype html>");
        Write(served / "modules" / "stable" / "index.html", "stable page");
        Write(served / "modules" / "stable" / "captures" / "1.png", "frost", 30);
        const auto now = data / "SKSE" / "Plugins" / "DovahHub" / "pictures" / "modules" / "stable";
        const Counts c = MoveFolder(served / "modules" / "stable" / "captures", now, now.parent_path().parent_path() / "older-copies" / "modules" / "stable");
        CHECK(c.moved == 1 && Read(now / "1.png") == "frost");
        std::size_t removed = 0;
        for (const auto& folder : c.emptiedFrom) removed += RemoveEmptyFolders(folder, L"PrismaUI", [&](const fs::path& f) { return !IsInside(served, f); });
        CHECK(removed == 1 && !fs::exists(served / "modules" / "stable" / "captures"));
        CHECK(Read(served / "modules" / "stable" / "index.html") == "stable page" && fs::exists(served / "index.html"));
    }

    fs::remove_all(base, error);
    std::puts("PASS picture-move: old only, both, new only, in use, a failed copy, a mod's own file, the maps, the emptied folders and a module's captures");
    return 0;
}
