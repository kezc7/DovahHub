#include "PictureMove.h"

#include <algorithm>
#include <array>
#include <cwctype>
#include <format>
#include <fstream>
#include <system_error>

// DHUB-239: see PictureMove.h for the rules.
namespace DovahHub::PictureMove
{
    namespace
    {
        namespace fs = std::filesystem;

        constexpr std::size_t kMostProblems = 12;

        std::string Utf8(const fs::path& a_path)
        {
            const auto text = a_path.u8string();
            return std::string(text.begin(), text.end());
        }

        void Log(Counts& a_counts, const fs::path& a_file, std::string_view a_what, const std::error_code& a_error)
        {
            if (a_counts.problems.size() < kMostProblems) {
                a_counts.problems.push_back(std::format("{}: {}{}", Utf8(a_file.filename()), a_what,
                                                        a_error ? " (" + a_error.message() + ")" : std::string()));
            }
        }

        bool SameBytes(const fs::path& a_one, const fs::path& a_two)
        {
            std::error_code error;
            const auto size = fs::file_size(a_one, error);
            if (error || size != fs::file_size(a_two, error) || error) {
                return false;
            }
            std::ifstream one(a_one, std::ios::binary);
            std::ifstream two(a_two, std::ios::binary);
            if (!one || !two) {
                return false;
            }
            std::array<char, 1 << 16> left{};
            std::array<char, 1 << 16> right{};
            while (one && two) {
                one.read(left.data(), left.size());
                two.read(right.data(), right.size());
                if (one.gcount() != two.gcount() || !std::equal(left.begin(), left.begin() + one.gcount(), right.begin())) {
                    return false;
                }
            }
            return one.eof() && two.eof();
        }

        // Copies through <target>.moving and renames it into place once it has every byte, so a copy cut short never
        // looks like a picture. The modified time comes along (the newer-wins rule and the map cache read it).
        bool CopySafely(const fs::path& a_from, const fs::path& a_to, std::error_code& a_error)
        {
            fs::create_directories(a_to.parent_path(), a_error);
            if (a_error) {
                return false;
            }
            auto temporary = a_to;
            temporary += ".moving";
            std::error_code ignored;
            fs::remove(temporary, ignored);
            fs::copy_file(a_from, temporary, fs::copy_options::overwrite_existing, a_error);
            const auto wanted = a_error ? 0 : fs::file_size(a_from, a_error);
            const auto got = a_error ? 0 : fs::file_size(temporary, a_error);
            if (!a_error && wanted != got) {
                a_error = std::make_error_code(std::errc::io_error);
            }
            if (!a_error) {
                const auto time = fs::last_write_time(a_from, ignored);
                if (!ignored) {
                    fs::last_write_time(temporary, time, ignored);
                }
                fs::rename(temporary, a_to, a_error);
            }
            if (a_error) {
                fs::remove(temporary, ignored);
                return false;
            }
            return true;
        }

        // <folder>/<relative>, or <folder>/<stem> (2)<ext> and so on when that's taken.
        fs::path FreeName(const fs::path& a_folder, const fs::path& a_relative)
        {
            const auto first = a_folder / a_relative;
            std::error_code error;
            if (!fs::exists(first, error)) {
                return first;
            }
            for (int n = 2; n < 1000; ++n) {
                auto candidate = first.parent_path() / (first.stem().wstring() + L" (" + std::to_wstring(n) + L")" + first.extension().wstring());
                if (!fs::exists(candidate, error)) {
                    return candidate;
                }
            }
            return {};
        }

        // True when older-copies already holds these bytes under this name (so a file that stays in use is kept once,
        // not once per start).
        bool AlreadyKept(const fs::path& a_folder, const fs::path& a_relative, const fs::path& a_file)
        {
            const auto first = a_folder / a_relative;
            std::error_code error;
            for (int n = 1; n < 1000; ++n) {
                const auto candidate = n == 1 ? first : first.parent_path() / (first.stem().wstring() + L" (" + std::to_wstring(n) + L")" + first.extension().wstring());
                if (!fs::exists(candidate, error)) {
                    return false;
                }
                if (SameBytes(candidate, a_file)) {
                    return true;
                }
            }
            return false;
        }

        std::wstring Lower(std::wstring a_text)
        {
            std::transform(a_text.begin(), a_text.end(), a_text.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            return a_text;
        }
    }

    bool IsInside(const fs::path& a_path, const fs::path& a_folder)
    {
        if (a_folder.empty() || a_path.empty()) {
            return false;
        }
        auto path = Lower(a_path.lexically_normal().make_preferred().wstring());
        auto folder = Lower(a_folder.lexically_normal().make_preferred().wstring());
        while (folder.size() > 1 && folder.back() == L'\\') {
            folder.pop_back();
        }
        while (path.size() > 1 && path.back() == L'\\') {
            path.pop_back();
        }
        return path == folder || (path.size() > folder.size() && path.starts_with(folder) && path[folder.size()] == L'\\');
    }

    Counts MoveFolder(const fs::path& a_from, const fs::path& a_to, const fs::path& a_olderCopies, const Hooks& a_hooks)
    {
        Counts counts;
        std::error_code error;
        if (!fs::is_directory(a_from, error)) {
            return counts;
        }
        // Listed first, so nothing is moved while the folder is being read.
        std::vector<fs::path> files;
        for (auto it = fs::recursive_directory_iterator(a_from, error); !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
            std::error_code fileError;
            if (it->is_regular_file(fileError)) {
                files.push_back(it->path());
            }
        }
        if (error) {
            Log(counts, a_from, "listing stopped", error);
        }
        const auto resolve = [&a_hooks](const fs::path& a_file) {
            if (a_hooks.resolve) {
                return a_hooks.resolve(a_file);
            }
            std::error_code e;
            auto real = fs::weakly_canonical(a_file, e);
            return e ? a_file : real;
        };
        const auto removeOld = [&](const fs::path& a_file) {
            const auto realFolder = resolve(a_file).parent_path();
            std::error_code e;
            if (!fs::remove(a_file, e) || e) {
                Log(counts, a_file, "kept in the old folder for now: it couldn't be removed", e);
                return false;
            }
            if (std::find(counts.emptiedFrom.begin(), counts.emptiedFrom.end(), realFolder) == counts.emptiedFrom.end()) {
                counts.emptiedFrom.push_back(realFolder);
            }
            return true;
        };

        for (const auto& file : files) {
            std::error_code fileError;
            const auto relative = fs::relative(file, a_from, fileError);
            if (fileError || relative.empty()) {
                ++counts.failed;
                Log(counts, file, "not moved: its place in the folder couldn't be read", fileError);
                continue;
            }
            const auto target = a_to / relative;
            const bool mayRemove = !a_hooks.mayRemove || a_hooks.mayRemove(file);
            const bool there = fs::exists(target, fileError);

            if (!there) {
                if (!CopySafely(file, target, fileError)) {
                    ++counts.failed;
                    Log(counts, file, "not moved: the copy failed, so the old file stays", fileError);
                    continue;
                }
                if (!mayRemove) {
                    ++counts.copiedOnly;
                } else if (removeOld(file)) {
                    ++counts.moved;
                } else {
                    ++counts.inUse;
                }
                continue;
            }

            if (SameBytes(file, target)) {
                if (!mayRemove) {
                    ++counts.left;
                } else if (removeOld(file)) {
                    ++counts.duplicates;
                } else {
                    ++counts.inUse;
                }
                continue;
            }

            // Both folders have it, with different bytes.
            if (!mayRemove) {
                ++counts.left;
                continue;
            }
            const auto oldTime = fs::last_write_time(file, fileError);
            const auto newTime = fileError ? oldTime : fs::last_write_time(target, fileError);
            const bool oldIsNewer = !fileError && oldTime > newTime;
            const auto& loser = oldIsNewer ? target : file;
            if (!AlreadyKept(a_olderCopies, relative, loser)) {
                const auto keep = FreeName(a_olderCopies, relative);
                if (keep.empty() || !CopySafely(loser, keep, fileError)) {
                    ++counts.failed;
                    Log(counts, file, "not moved: the new folder has another copy, and keeping one of them failed", fileError);
                    continue;
                }
            }
            if (oldIsNewer && !CopySafely(file, target, fileError)) {
                ++counts.failed;
                Log(counts, file, "not moved: replacing the older copy in the new folder failed", fileError);
                continue;
            }
            if (removeOld(file)) {
                ++counts.replaced;
            } else {
                ++counts.inUse;
            }
        }
        return counts;
    }

    std::size_t RemoveEmptyFolders(const fs::path& a_folder, const std::wstring& a_lastName,
                                   const std::function<bool(const fs::path&)>& a_mayRemove)
    {
        std::size_t removed = 0;
        auto folder = a_folder.lexically_normal();
        while (!folder.empty() && folder.has_relative_path()) {
            if (folder.filename().empty()) {
                folder = folder.parent_path();
                continue;
            }
            std::error_code error;
            if (!fs::is_directory(folder, error) || !fs::is_empty(folder, error) || error) {
                break;
            }
            if (a_mayRemove && !a_mayRemove(folder)) {
                break;
            }
            if (!fs::remove(folder, error) || error) {
                break;
            }
            ++removed;
            if (Lower(folder.filename().wstring()) == Lower(a_lastName)) {
                break;
            }
            folder = folder.parent_path();
        }
        return removed;
    }
}
