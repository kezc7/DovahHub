#pragma once
// DHUB-93: a DovahIcons id for an item's mesh, so a loadout's wheel slice shows the right-hand item's render
// ("dovahicons:<id>"). Ported unchanged in behaviour from DovahWheel c36f651 (src/icons/IconKey.cpp and Sha1.h), which
// computes it exactly as the DovahIcons library does (pipeline.py variant_id):
//     sha1(json.dumps([model, sorted((shape.lower(), tuple(textures)) for alts with textures)]))[:12]
// tests/icon-key.cpp checks it against DovahWheel's own vectors. An id the library doesn't hold is harmless: DovahWheel
// then draws its action glyph. No game types, so the tests can use it.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace DovahHub::IconKey
{
    struct AltTexture
    {
        std::string shape;
        bool hasSet = false;  // the record names a texture set
        std::array<std::string, 8> textures;
    };

    inline std::string Sha1Hex(std::string_view a_data)
    {
        std::uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
        std::string message(a_data);
        const std::uint64_t bits = static_cast<std::uint64_t>(a_data.size()) * 8;
        message += static_cast<char>(0x80);
        while (message.size() % 64 != 56) message += '\0';
        for (int i = 7; i >= 0; --i) message += static_cast<char>((bits >> (i * 8)) & 0xFF);
        const auto rotl = [](std::uint32_t x, int n) { return (x << n) | (x >> (32 - n)); };
        for (std::size_t block = 0; block < message.size(); block += 64) {
            std::uint32_t w[80];
            for (int i = 0; i < 16; ++i) {
                w[i] = (static_cast<std::uint32_t>(static_cast<unsigned char>(message[block + i * 4])) << 24) |
                       (static_cast<std::uint32_t>(static_cast<unsigned char>(message[block + i * 4 + 1])) << 16) |
                       (static_cast<std::uint32_t>(static_cast<unsigned char>(message[block + i * 4 + 2])) << 8) |
                       static_cast<std::uint32_t>(static_cast<unsigned char>(message[block + i * 4 + 3]));
            }
            for (int i = 16; i < 80; ++i) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
            std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
            for (int i = 0; i < 80; ++i) {
                std::uint32_t f, k;
                if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
                else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
                else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
                else { f = b ^ c ^ d; k = 0xCA62C1D6; }
                const auto t = rotl(a, 5) + f + e + k + w[i];
                e = d; d = c; c = rotl(b, 30); b = a; a = t;
            }
            h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
        }
        char out[41];
        std::snprintf(out, sizeof(out), "%08x%08x%08x%08x%08x", h[0], h[1], h[2], h[3], h[4]);
        return out;
    }

    namespace Detail
    {
        // cp1252 0x80..0x9F; 0 where the code page leaves the byte undefined (mapped to U+FFFD).
        inline constexpr char32_t kCp1252High[32] = {
            0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
            0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178,
        };
        inline char32_t Lower(char32_t c)
        {
            if (c >= U'A' && c <= U'Z') return c + 32;
            if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 32;
            switch (c) {
            case 0x0160: return 0x0161;
            case 0x0152: return 0x0153;
            case 0x017D: return 0x017E;
            case 0x0178: return 0x00FF;
            default: return c;
            }
        }
    }

    inline std::u32string FromCp1252(std::string_view a_text)
    {
        std::u32string out;
        out.reserve(a_text.size());
        for (const unsigned char c : a_text) {
            if (c >= 0x80 && c < 0xA0) out += Detail::kCp1252High[c - 0x80] ? Detail::kCp1252High[c - 0x80] : char32_t{ 0xFFFD };
            else out += static_cast<char32_t>(c);
        }
        return out;
    }

    inline std::u32string LowerCodePoints(std::u32string a_text)
    {
        for (auto& c : a_text) c = Detail::Lower(c);
        return a_text;
    }

    // Python's json.dumps for a string (ensure_ascii, default separators).
    inline std::string PythonJsonString(std::u32string_view a_text)
    {
        std::string out = "\"";
        for (const auto c : a_text) {
            switch (c) {
            case U'"': out += "\\\""; break;
            case U'\\': out += "\\\\"; break;
            case U'\n': out += "\\n"; break;
            case U'\r': out += "\\r"; break;
            case U'\t': out += "\\t"; break;
            case U'\b': out += "\\b"; break;
            case U'\f': out += "\\f"; break;
            default:
                if (c < 0x20 || c > 0x7E) {
                    char buffer[16];
                    if (c > 0xFFFF) {
                        const auto v = c - 0x10000;
                        std::snprintf(buffer, sizeof(buffer), "\\u%04x\\u%04x", static_cast<unsigned>(0xD800 + (v >> 10)), static_cast<unsigned>(0xDC00 + (v & 0x3FF)));
                    } else {
                        std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(c));
                    }
                    out += buffer;
                } else {
                    out += static_cast<char>(c);
                }
            }
        }
        return out + "\"";
    }

    inline std::string VariantText(std::string_view a_model, const std::vector<AltTexture>& a_alts)
    {
        using Key = std::pair<std::u32string, std::array<std::u32string, 8>>;
        std::vector<Key> keys;
        for (const auto& alt : a_alts) {
            if (!alt.hasSet) continue;
            Key key{ LowerCodePoints(FromCp1252(alt.shape)), {} };
            for (std::size_t i = 0; i < 8; ++i) key.second[i] = LowerCodePoints(FromCp1252(alt.textures[i]));
            keys.push_back(std::move(key));
        }
        std::sort(keys.begin(), keys.end());
        auto path = LowerCodePoints(FromCp1252(a_model));
        std::replace(path.begin(), path.end(), U'/', U'\\');
        std::string text = "[" + PythonJsonString(path) + ", [";
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (i) text += ", ";
            text += "[" + PythonJsonString(keys[i].first) + ", [";
            for (std::size_t t = 0; t < 8; ++t) text += (t ? ", " : "") + PythonJsonString(keys[i].second[t]);
            text += "]]";
        }
        return text + "]]";
    }

    inline std::string VariantId(std::string_view a_model, const std::vector<AltTexture>& a_alts)
    {
        return Sha1Hex(VariantText(a_model, a_alts)).substr(0, 12);
    }
}
