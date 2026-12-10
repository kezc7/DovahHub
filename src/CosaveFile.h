#pragma once
// DHUB-213 (merge cut 1, MERGE-DESIGN.md section 4): a save made before the merge keeps a feature's records in its own
// chunk of the save's .skse file ('DDMG' for DovahDamage). With that DLL gone SKSE skips the chunk, and DovahHub can't
// register a second ID to be handed it, so DovahHub reads it out of the file itself at kPreLoadGame, read-only.
//
// The layout is SKSE64's serialization file (engine-dependent: SKSE's own code, not a game format):
//   header:  u32 signature 'SKSE', u32 format version, u32 SKSE version, u32 runtime version, u32 plugin count
//   plugin:  u32 unique ID, u32 chunk count, u32 length of its chunks with their headers
//   chunk:   u32 type, u32 version, u32 length, then the bytes
// All little-endian. Anything that doesn't add up is Malformed, and the feature starts empty as after a fresh install;
// the save itself is never written to. No game types here, so tests/cosave-file.cpp covers it.
//
// To be removed at the public release, once the player's saves are past the merge (the player's Q9).
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::CosaveFile
{
    inline constexpr std::uint32_t kSignature = 'SKSE';
    inline constexpr std::uint32_t kHighestFormat = 2;  // SKSE64's Header::kVersion
    // a .skse file is small; one far bigger isn't read at all (DovahHub's own records cap at 64 MiB)
    inline constexpr std::uintmax_t kMaxFileBytes = 256ull * 1024 * 1024;

    struct Chunk
    {
        std::uint32_t type = 0;
        std::uint32_t version = 0;
        std::string bytes;
    };

    enum class Status
    {
        Found,      // the plugin's chunks are in chunks (perhaps none)
        Absent,     // the file is good and has no chunks of that plugin
        Missing,    // no file
        Malformed,  // why says what didn't add up
    };

    struct Result
    {
        Status status = Status::Missing;
        std::vector<Chunk> chunks;
        std::string why;
        std::uint32_t plugins = 0;  // the plugins the file holds, for the log
    };

    namespace Detail
    {
        inline bool U32(std::string_view a_bytes, std::size_t& a_at, std::uint32_t& a_value)
        {
            if (a_bytes.size() - a_at < 4 || a_at > a_bytes.size()) return false;
            const auto* p = reinterpret_cast<const unsigned char*>(a_bytes.data() + a_at);
            a_value = static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) |
                      (static_cast<std::uint32_t>(p[3]) << 24);
            a_at += 4;
            return true;
        }

        inline Result Bad(std::string a_why)
        {
            Result result;
            result.status = Status::Malformed;
            result.why = std::move(a_why);
            return result;
        }
    }

    // A four-letter ID as SKSE writes it ('DDMG' reads "DDMG").
    inline std::string Name(std::uint32_t a_id)
    {
        std::string name;
        for (int shift = 24; shift >= 0; shift -= 8) {
            const char c = static_cast<char>((a_id >> shift) & 0xFF);
            name.push_back(c >= 0x20 && c < 0x7F ? c : '?');
        }
        return name;
    }

    // Every chunk of one plugin, from the file's bytes. The whole file is walked, so a file whose lengths don't add up
    // is caught however far on it goes wrong.
    inline Result Chunks(std::string_view a_file, std::uint32_t a_plugin)
    {
        using Detail::U32;
        std::size_t at = 0;
        std::uint32_t signature = 0, format = 0, skse = 0, runtime = 0, plugins = 0;
        if (!U32(a_file, at, signature) || !U32(a_file, at, format) || !U32(a_file, at, skse) || !U32(a_file, at, runtime) ||
            !U32(a_file, at, plugins)) {
            return Detail::Bad("shorter than SKSE's header");
        }
        if (signature != kSignature) return Detail::Bad("not an SKSE co-save");
        if (format == 0 || format > kHighestFormat) return Detail::Bad("SKSE co-save format " + std::to_string(format) + " isn't known");
        Result result;
        result.status = Status::Absent;
        result.plugins = plugins;
        bool found = false;
        for (std::uint32_t i = 0; i < plugins; ++i) {
            std::uint32_t id = 0, count = 0, length = 0;
            if (!U32(a_file, at, id) || !U32(a_file, at, count) || !U32(a_file, at, length)) {
                return Detail::Bad("plugin " + std::to_string(i + 1) + " of " + std::to_string(plugins) + " is cut short");
            }
            if (length > a_file.size() - at) return Detail::Bad("plugin " + Name(id) + "'s length runs past the end");
            const auto end = at + length;
            const auto block = a_file.substr(0, end);
            for (std::uint32_t c = 0; c < count; ++c) {
                std::uint32_t type = 0, version = 0, size = 0;
                if (!U32(block, at, type) || !U32(block, at, version) || !U32(block, at, size)) {
                    return Detail::Bad("plugin " + Name(id) + "'s chunk " + std::to_string(c + 1) + " is cut short");
                }
                if (size > end - at) return Detail::Bad("plugin " + Name(id) + "'s chunk " + Name(type) + " runs past its plugin");
                if (id == a_plugin) result.chunks.push_back({ type, version, std::string(a_file.substr(at, size)) });
                at += size;
            }
            if (at != end) return Detail::Bad("plugin " + Name(id) + "'s chunks don't fill its length");
            found = found || id == a_plugin;
        }
        if (at != a_file.size()) return Detail::Bad("bytes after the last plugin");
        if (found) result.status = Status::Found;
        return result;
    }

    // The file read whole, then Chunks.
    inline Result ReadFile(const std::filesystem::path& a_path, std::uint32_t a_plugin)
    {
        std::error_code error;
        if (!std::filesystem::is_regular_file(a_path, error)) return {};
        const auto size = std::filesystem::file_size(a_path, error);
        if (error) return Detail::Bad("its size couldn't be read");
        if (size > kMaxFileBytes) return Detail::Bad("bigger than 256 MiB");
        std::ifstream in(a_path, std::ios::binary);
        if (!in) return Detail::Bad("it couldn't be opened");
        std::string bytes(static_cast<std::size_t>(size), '\0');
        if (size && !in.read(bytes.data(), static_cast<std::streamsize>(size))) return Detail::Bad("it couldn't be read");
        return Chunks(bytes, a_plugin);
    }

    // Where SKSE keeps the save's co-save: <My Games>\<game>\<sLocalSavePath><save>.skse, as SKSE64's MakeSavePath
    // builds it. a_save is the name SKSE passes at kPreLoadGame, with or without its .ess.
    inline std::filesystem::path SavePath(const std::filesystem::path& a_gameFolder, std::string_view a_localSavePath, std::string_view a_save)
    {
        std::string folder(a_localSavePath.empty() ? std::string_view("Saves\\") : a_localSavePath);
        std::string name(a_save);
        if (name.size() > 4) {
            std::string tail = name.substr(name.size() - 4);
            for (auto& c : tail) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            if (tail == ".ess") name.resize(name.size() - 4);
        }
        name += ".skse";
        const auto utf8 = [](const std::string& a_text) { return std::filesystem::path(std::u8string(a_text.begin(), a_text.end())); };
        return a_gameFolder / utf8(folder) / utf8(name);
    }

    // A chunk's bytes, read as SKSE's ReadRecordData reads a record.
    struct Reader
    {
        std::string_view bytes;
        std::size_t at = 0;

        std::uint32_t Read(void* a_out, std::uint32_t a_length)
        {
            const auto left = bytes.size() - at;
            const auto n = static_cast<std::uint32_t>(left < a_length ? left : a_length);
            if (n) std::memcpy(a_out, bytes.data() + at, n);
            at += n;
            return n;
        }
    };
}
