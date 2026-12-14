#pragma once
// DHUB-239: the picture request's rules, kept apart from the game so tests/picture-paths.cpp runs them on real files.
// The page asks for <folder>/<name>; only the four folders below, a plain file name and a .png/.jpg/.jpeg extension
// are served, and only from DovahHub's pictures folder (SKSE/Plugins/DovahHub/pictures), never the page's own folder.
// src/Pictures.cpp reads and sends them; src/PageFolders.cpp names the folders through FolderUnder.
// DHUB-240: also a module's captures, modules/<id>/<name> (DovahHub_API.h's CapturePreview from API 1.1), from
// pictures/modules/<id>. "modules/<id>/captures/<name>", the page-folder path a module may have kept from before, names
// the same file, so its moved captures still show.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace DovahHub::PicturePaths
{
    // The page's <folder> names, each a folder of the same name under the pictures folder.
    inline constexpr std::string_view kFolders[] = { "portraits", "maps", "story-photos", "keepsakes" };
    inline constexpr std::uintmax_t kMaxBytes = 16u << 20;

    // The folder under a_pictures for a page folder name; empty for any other name.
    inline std::filesystem::path FolderUnder(const std::filesystem::path& a_pictures, std::string_view a_folder)
    {
        if (a_pictures.empty() || std::find(std::begin(kFolders), std::end(kFolders), a_folder) == std::end(kFolders)) {
            return {};
        }
        return a_pictures / std::string(a_folder);
    }

    // DHUB-240: a module id as the registry keeps it: [a-z0-9_-], 1 to 32.
    inline bool IsModuleId(std::string_view a_id)
    {
        return !a_id.empty() && a_id.size() <= 32 && a_id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == std::string_view::npos;
    }

    // DHUB-240: pictures/modules/<id>, where a module's captures go; empty for an id that isn't one.
    inline std::filesystem::path ModuleFolderUnder(const std::filesystem::path& a_pictures, std::string_view a_id)
    {
        if (a_pictures.empty() || !IsModuleId(a_id)) {
            return {};
        }
        return a_pictures / "modules" / std::string(a_id);
    }

    struct Wanted
    {
        std::string folder;
        std::string name;
        const char* mime = nullptr;
        std::filesystem::path file;
        explicit operator bool() const { return mime != nullptr && !file.empty(); }
    };

    // "portraits/Skyrim.esm_00013BBF.png" -> that file in a_pictures/portraits, with its type; empty when refused.
    inline Wanted Parse(const std::string& a_path, const std::filesystem::path& a_pictures)
    {
        Wanted wanted;
        auto slash = a_path.find('/');
        if (slash == std::string::npos) {
            return wanted;
        }
        // DHUB-240: modules/<id>/<name>, or modules/<id>/captures/<name> for the same file
        std::filesystem::path moduleFolder;
        if (a_path.compare(0, slash, "modules") == 0) {
            const auto idEnd = a_path.find('/', slash + 1);
            if (idEnd == std::string::npos) {
                return wanted;
            }
            moduleFolder = ModuleFolderUnder(a_pictures, std::string_view(a_path).substr(slash + 1, idEnd - slash - 1));
            if (moduleFolder.empty()) {
                return wanted;
            }
            slash = a_path.compare(idEnd + 1, 9, "captures/") == 0 ? idEnd + 9 : idEnd;
        }
        wanted.folder = a_path.substr(0, slash);
        wanted.name = a_path.substr(slash + 1);
        const auto& name = wanted.name;
        const bool plainName = !name.empty() && name.size() <= 200 && name.front() != '.' &&
                               name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == std::string::npos;
        std::string extension = plainName && name.rfind('.') != std::string::npos ? name.substr(name.rfind('.')) : std::string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const char* mime = extension == ".png" ? "image/png" : (extension == ".jpg" || extension == ".jpeg") ? "image/jpeg" : nullptr;
        const auto folder = moduleFolder.empty() ? FolderUnder(a_pictures, wanted.folder) : moduleFolder;
        if (folder.empty() || !plainName || !mime) {
            return wanted;
        }
        wanted.mime = mime;
        wanted.file = folder / name;
        return wanted;
    }

    inline std::string Base64(const std::vector<unsigned char>& data)
    {
        static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        out.reserve((data.size() + 2) / 3 * 4);
        std::size_t i = 0;
        for (; i + 2 < data.size(); i += 3) {
            const std::uint32_t n = (static_cast<std::uint32_t>(data[i]) << 16) | (static_cast<std::uint32_t>(data[i + 1]) << 8) | data[i + 2];
            out.push_back(kAlphabet[(n >> 18) & 63]);
            out.push_back(kAlphabet[(n >> 12) & 63]);
            out.push_back(kAlphabet[(n >> 6) & 63]);
            out.push_back(kAlphabet[n & 63]);
        }
        if (i < data.size()) {
            const bool two = i + 1 < data.size();
            const std::uint32_t n = (static_cast<std::uint32_t>(data[i]) << 16) | (two ? static_cast<std::uint32_t>(data[i + 1]) << 8 : 0u);
            out.push_back(kAlphabet[(n >> 18) & 63]);
            out.push_back(kAlphabet[(n >> 12) & 63]);
            out.push_back(two ? kAlphabet[(n >> 6) & 63] : '=');
            out.push_back('=');
        }
        return out;
    }

    // The file as a data: URL, or empty when it's missing, empty or over kMaxBytes. a_size gets its size.
    inline std::string ReadDataUrl(const Wanted& a_wanted, std::uintmax_t* a_size = nullptr)
    {
        if (!a_wanted) {
            return {};
        }
        std::error_code error;
        const auto size = std::filesystem::file_size(a_wanted.file, error);
        if (a_size) {
            *a_size = error ? 0 : size;
        }
        if (error || size == 0 || size > kMaxBytes) {
            return {};
        }
        std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
        std::ifstream in(a_wanted.file, std::ios::binary);
        if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
            return {};
        }
        std::string url("data:");
        url.append(a_wanted.mime).append(";base64,").append(Base64(bytes));
        return url;
    }
}
