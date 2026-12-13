#pragma once
// DHUB-239: moving the pictures DovahHub makes (portraits, maps, story photos, kept posters) out of its page folder,
// once, into SKSE/Plugins/DovahHub/pictures. Plain C++ with no game headers, so tests/picture-move.cpp runs it on
// real folders (src/PictureMove.cpp).
//
// The rules, for every file under the old folder (sub-folders too):
// - Not in the new folder yet: copied (through a .moving file, the same size, the same modified time), then the old one
//   is removed. A copy that fails leaves the old file as it was and nothing in the new folder.
// - Already in the new folder with the same bytes: the old one is removed.
// - In the new folder but different: the newer one ends up in the new folder, and the other is kept in older-copies.
// - An old file that may not be removed (in a mod's own folder) is copied when the new folder lacks it, and otherwise
//   left alone. One that can't be removed now (in use) stays, and the next start finds it a duplicate and removes it.
// Nothing is ever replaced without a copy of it kept, so no picture or note is lost.
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace DovahHub::PictureMove
{
    struct Hooks
    {
        // May this old file be removed once its copy is safe? Empty: yes.
        std::function<bool(const std::filesystem::path&)> mayRemove;
        // The file's real path (under Mod Organizer, the folder it is really in). Empty: weakly_canonical.
        std::function<std::filesystem::path(const std::filesystem::path&)> resolve;
    };

    struct Counts
    {
        std::size_t moved = 0;       // copied, and the old one removed
        std::size_t duplicates = 0;  // the new folder had the same file: the old one removed
        std::size_t replaced = 0;    // both had it, different: the newer kept, the other in older-copies
        std::size_t copiedOnly = 0;  // copied, but the old one may not be removed (in a mod's own folder)
        std::size_t inUse = 0;       // copied (or already there), but the old one couldn't be removed now
        std::size_t left = 0;        // left as it was: may not be removed, and the new folder has its own
        std::size_t failed = 0;      // not copied: the old one is as it was
        std::vector<std::string> problems;                // the first few, for the log
        std::vector<std::filesystem::path> emptiedFrom;   // the real folders old files were removed from

        std::size_t Total() const { return moved + duplicates + replaced + copiedOnly + inUse + left + failed; }
        bool Clean() const { return copiedOnly + inUse + left + failed == 0; }
    };

    // Moves everything under a_from into a_to. a_olderCopies takes the copies the other side won (see above).
    Counts MoveFolder(const std::filesystem::path& a_from, const std::filesystem::path& a_to,
                      const std::filesystem::path& a_olderCopies, const Hooks& a_hooks = {});

    // Removes a_folder if it's empty, then each empty folder above it, stopping after the one named a_lastName (that
    // one too if it's empty), at the first folder that isn't empty, or at one a_mayRemove refuses. Returns how many.
    std::size_t RemoveEmptyFolders(const std::filesystem::path& a_folder, const std::wstring& a_lastName,
                                   const std::function<bool(const std::filesystem::path&)>& a_mayRemove);

    // True when a_path is a_folder or inside it (compared without case, as Windows does).
    bool IsInside(const std::filesystem::path& a_path, const std::filesystem::path& a_folder);
}
