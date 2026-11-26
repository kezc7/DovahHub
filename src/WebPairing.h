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
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace DovahHub::Web::Pairing
{
    // API review L1: what another device (a paired phone, not this PC) may be sent of a page script. The device list goes
    // to nobody but this PC, and the access code is blanked in the settings: anyone paired, even to look only, could
    // otherwise read the code and pair more devices. send false: not sent at all; changed: the copy to send instead.
    struct ForDevices
    {
        bool send = true;
        std::optional<std::string> changed;
    };
    inline ForDevices ForOtherDevices(std::string_view a_script)
    {
        const auto head = a_script.substr(0, 96);
        if (head.find("dovahhubSetWebDevices") != std::string_view::npos) return { false, std::nullopt };
        if (head.find("dovahhubSetSettings") == std::string_view::npos) return {};
        const auto web = a_script.find("\"web\":{");
        if (web == std::string_view::npos) return {};
        constexpr std::string_view kCode = "\"code\":\"";
        const auto code = a_script.find(kCode, web);
        if (code == std::string_view::npos) return {};
        const auto start = code + kCode.size();
        const auto end = a_script.find('"', start);
        if (end == std::string_view::npos) return { false, std::nullopt };  // not as built: send nothing rather than risk it
        if (end == start) return {};                                         // already blank
        std::string copy(a_script);
        copy.erase(start, end - start);
        return { true, std::move(copy) };
    }

    // API review L2: wrong pairing codes, limited per address (8, then a minute's wait) and overall (30 in 10 minutes
    // pauses pairing for everyone until the oldest of them is 10 minutes old), so many addresses can't share the work of
    // guessing. At most 256 addresses are remembered; those whose wait is over go first.
    class Failures
    {
    public:
        using Clock = std::chrono::steady_clock;
        static constexpr int kPerAddress = 8;
        static constexpr std::chrono::seconds kAddressWait{ 60 };
        static constexpr std::size_t kOverall = 30;
        static constexpr std::chrono::minutes kWindow{ 10 };
        static constexpr std::size_t kMaxAddresses = 256;

        bool Paused(Clock::time_point a_now)
        {
            Forget(a_now);
            return recent_.size() >= kOverall;
        }
        bool Blocked(const std::string& a_address, Clock::time_point a_now)
        {
            if (Paused(a_now)) return true;
            const auto it = byAddress_.find(a_address);
            return it != byAddress_.end() && it->second.first >= kPerAddress && a_now - it->second.second < kAddressWait;
        }
        // True when this failure is the one that paused pairing (to be logged once).
        bool Fail(const std::string& a_address, Clock::time_point a_now)
        {
            const bool wasPaused = Paused(a_now);
            if (byAddress_.size() >= kMaxAddresses && !byAddress_.contains(a_address)) Prune(a_now);
            auto& [count, when] = byAddress_[a_address];
            count = count >= kPerAddress ? 1 : count + 1;
            when = a_now;
            recent_.push_back(a_now);
            return !wasPaused && recent_.size() >= kOverall;
        }
        void Succeed(const std::string& a_address) { byAddress_.erase(a_address); }
        // When pairing opens again (a time already past when it isn't paused).
        Clock::time_point PausedUntil(Clock::time_point a_now)
        {
            if (!Paused(a_now)) return {};
            return recent_[recent_.size() - kOverall] + kWindow;
        }
        std::size_t Addresses() const { return byAddress_.size(); }

    private:
        void Forget(Clock::time_point a_now)
        {
            while (!recent_.empty() && a_now - recent_.front() >= kWindow) recent_.pop_front();
        }
        void Prune(Clock::time_point a_now)
        {
            std::erase_if(byAddress_, [&](const auto& entry) { return a_now - entry.second.second >= kAddressWait; });
            while (byAddress_.size() >= kMaxAddresses) {  // all still waiting: the oldest goes
                auto oldest = byAddress_.begin();
                for (auto it = byAddress_.begin(); it != byAddress_.end(); ++it) if (it->second.second < oldest->second.second) oldest = it;
                byAddress_.erase(oldest);
            }
        }
        std::map<std::string, std::pair<int, Clock::time_point>> byAddress_;
        std::deque<Clock::time_point> recent_;
    };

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
