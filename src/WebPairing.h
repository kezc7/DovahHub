#pragma once
// DHUB-109: who may reach web access, and what a paired browser carries.
//  - Only private addresses: loopback (127/8, ::1), 10/8, 172.16/12, 192.168/16, link-local (169.254/16, fe80::/10)
//    and IPv6's private range (fc00::/7), with IPv4 inside IPv6 (::ffff:a.b.c.d) judged as IPv4. Anything else is
//    refused before pairing is even asked about.
//  - Pairing hands the browser "<nonce>.<HMAC-SHA256(key, code|nonce)>", never the code. key is a random secret kept in
//    DovahHub.ini; a new access code changes every HMAC, so it un-pairs every browser, as it always has. The cookie
//    of DovahHub 0.98.7 and older (the code itself) no longer pairs anything.
// Pure functions over strings, Windows only (BCrypt for the random bytes and the HMAC).
#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#    define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "ws2_32.lib")
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace DovahHub::Web::Pairing
{
    inline constexpr std::string_view kCookie = "dovahhub_pair";
    inline constexpr std::string_view kOldCookie = "dovahhub_code";  // 0.98.7 and older: the code itself
    inline constexpr std::size_t kKeyHexLength = 64;                 // 32 random bytes

    inline bool PrivateV4(const std::uint8_t* a)
    {
        return a[0] == 127 || a[0] == 10 || (a[0] == 172 && (a[1] & 0xF0) == 16) || (a[0] == 192 && a[1] == 168) ||
               (a[0] == 169 && a[1] == 254);
    }

    inline bool PrivateAddress(std::string_view a_address)
    {
        std::string text(a_address.substr(0, 64));
        if (const auto zone = text.find('%'); zone != std::string::npos) {
            text.resize(zone);  // fe80::1%12: the interface doesn't matter
        }
        std::array<std::uint8_t, 4> v4{};
        if (text.find(':') == std::string::npos) {
            return inet_pton(AF_INET, text.c_str(), v4.data()) == 1 && PrivateV4(v4.data());
        }
        std::array<std::uint8_t, 16> v6{};
        if (inet_pton(AF_INET6, text.c_str(), v6.data()) != 1) {
            return false;
        }
        bool zeros = true;
        for (int i = 0; i < 10; ++i) zeros = zeros && v6[i] == 0;
        if (zeros && v6[10] == 0xFF && v6[11] == 0xFF) {
            return PrivateV4(v6.data() + 12);  // ::ffff:a.b.c.d
        }
        bool loopback = v6[15] == 1;
        for (int i = 0; i < 15; ++i) loopback = loopback && v6[i] == 0;
        return loopback || (v6[0] == 0xFE && (v6[1] & 0xC0) == 0x80) || (v6[0] & 0xFE) == 0xFC;
    }

    inline std::string Hex(const std::uint8_t* a_bytes, std::size_t a_size)
    {
        static constexpr char kDigits[] = "0123456789abcdef";
        std::string out;
        out.reserve(a_size * 2);
        for (std::size_t i = 0; i < a_size; ++i) {
            out += kDigits[a_bytes[i] >> 4];
            out += kDigits[a_bytes[i] & 0xF];
        }
        return out;
    }

    // Empty only if Windows can't give random bytes.
    inline std::string RandomHex(std::size_t a_bytes)
    {
        std::string raw(a_bytes, '\0');
        if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(raw.data()), static_cast<ULONG>(raw.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG))) {
            return {};
        }
        return Hex(reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size());
    }

    inline std::string Hmac(std::string_view a_key, std::string_view a_message)
    {
        std::array<std::uint8_t, 32> out{};
        if (!BCRYPT_SUCCESS(BCryptHash(BCRYPT_HMAC_SHA256_ALG_HANDLE, reinterpret_cast<PUCHAR>(const_cast<char*>(a_key.data())), static_cast<ULONG>(a_key.size()),
                                       reinterpret_cast<PUCHAR>(const_cast<char*>(a_message.data())), static_cast<ULONG>(a_message.size()), out.data(),
                                       static_cast<ULONG>(out.size())))) {
            return {};
        }
        return Hex(out.data(), out.size());
    }

    inline bool ValidKey(std::string_view a_key)
    {
        return a_key.size() == kKeyHexLength && a_key.find_first_not_of("0123456789abcdef") == std::string_view::npos;
    }

    // The cookie's value for a browser that just typed the right code; empty if it can't be made.
    inline std::string MakeCookie(std::string_view a_key, std::string_view a_code)
    {
        const auto nonce = RandomHex(16);
        if (nonce.empty() || a_key.empty() || a_code.empty()) {
            return {};
        }
        const auto mac = Hmac(a_key, std::string(a_code) + "|" + nonce);
        return mac.empty() ? std::string{} : nonce + "." + mac;
    }

    // DHUB-188: a secret compared in the same time whatever it holds (the length alone may show).
    inline bool SameSecret(std::string_view a_given, std::string_view a_expected)
    {
        if (a_given.size() != a_expected.size()) return false;
        unsigned char diff = 0;
        for (std::size_t i = 0; i < a_given.size(); ++i) diff |= static_cast<unsigned char>(a_given[i] ^ a_expected[i]);
        return diff == 0;
    }

    inline bool CookieValid(std::string_view a_cookie, std::string_view a_key, std::string_view a_code)
    {
        if (a_key.empty() || a_code.empty() || a_cookie.size() != 32 + 1 + 64 || a_cookie[32] != '.') {
            return false;
        }
        const auto nonce = a_cookie.substr(0, 32), mac = a_cookie.substr(33);
        if (nonce.find_first_not_of("0123456789abcdef") != std::string_view::npos) {
            return false;
        }
        const auto expected = Hmac(a_key, std::string(a_code) + "|" + std::string(nonce));
        if (expected.size() != mac.size()) {
            return false;
        }
        unsigned char diff = 0;  // the same time for every wrong cookie
        for (std::size_t i = 0; i < mac.size(); ++i) diff |= static_cast<unsigned char>(expected[i] ^ mac[i]);
        return diff == 0;
    }

    // One cookie's value from a Cookie header ("a=1; dovahhub_pair=..."), matched by its whole name.
    inline std::string CookieValue(std::string_view a_header, std::string_view a_name)
    {
        std::size_t at = 0;
        while (at < a_header.size()) {
            while (at < a_header.size() && (a_header[at] == ' ' || a_header[at] == ';')) ++at;
            const auto end = a_header.find(';', at);
            const auto part = a_header.substr(at, end == std::string_view::npos ? std::string_view::npos : end - at);
            if (part.size() > a_name.size() && part.substr(0, a_name.size()) == a_name && part[a_name.size()] == '=') {
                return std::string(part.substr(a_name.size() + 1));
            }
            if (end == std::string_view::npos) break;
            at = end + 1;
        }
        return {};
    }
}
