#pragma once
// DHUB-101: the phones and tablets paired with web access. Each pairing gives the device its own random token; the
// cookie carries the token, never the access code, and DovahHub keeps only the token's HMAC (under the pairing key), so
// DovahHub.ini can't be used to pair. A device can be revoked on its own, and can only look until its Actions are on.
// A new access code signs every device out. Pure (no game, no server), so tests/web-pairing.cpp checks it.
#include "WebPairing.h"
#include "third_party/nlohmann/json.hpp"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::Web::Devices
{
    inline constexpr std::size_t kMaxDevices = 16;
    inline constexpr std::size_t kMaxName = 40;
    inline constexpr std::int64_t kSeenSaveSeconds = 600;  // "last seen" is saved at most this often per device

    struct Device
    {
        std::string id;         // 8 hex, shown to nobody; how the page names it
        std::string name;       // what the player called it
        std::string tokenHash;  // HMAC-SHA256(key, token), hex
        std::string address;    // last address seen
        std::int64_t paired = 0, seen = 0, savedSeen = 0;  // unix seconds
        bool actions = false;   // may it change anything (DHUB-102)?
    };

    inline std::string CleanName(std::string_view a_name)
    {
        std::string out;
        for (const char c : a_name) {
            if (static_cast<unsigned char>(c) < 0x20 || c == '"' || c == '<' || c == '>' || c == '&') continue;
            out += c;
        }
        const auto first = out.find_first_not_of(' ');
        if (first == std::string::npos) return {};
        out.erase(0, first);
        out.erase(out.find_last_not_of(' ') + 1);
        if (out.size() > kMaxName) out.resize(kMaxName);
        return out;
    }

    inline bool ValidToken(std::string_view a_token)
    {
        return a_token.size() == 64 && a_token.find_first_not_of("0123456789abcdef") == std::string_view::npos;
    }

    // A new device for a code typed right; the token goes in its cookie and is never kept. Empty token: no random bytes.
    struct Paired
    {
        Device device;
        std::string token;
    };
    inline Paired Pair(std::vector<Device>& a_devices, std::string_view a_key, std::string_view a_name, std::string_view a_address, std::int64_t a_now)
    {
        Paired out;
        out.token = Pairing::RandomHex(32);
        const auto id = Pairing::RandomHex(4);
        if (out.token.empty() || id.empty() || a_key.empty()) return {};
        auto name = CleanName(a_name);
        if (name.empty()) name = CleanName(a_address);  // unnamed: its address, until the player renames it by pairing again
        out.device = { id, name, Pairing::Hmac(a_key, out.token), std::string(a_address.substr(0, 64)), a_now, a_now, a_now, false };
        if (a_devices.size() >= kMaxDevices) {
            // The one seen longest ago makes way.
            auto oldest = a_devices.begin();
            for (auto it = a_devices.begin(); it != a_devices.end(); ++it) {
                if (it->seen < oldest->seen) oldest = it;
            }
            a_devices.erase(oldest);
        }
        a_devices.push_back(out.device);
        return out;
    }

    // The device a cookie's token belongs to, or nullptr. Compares the HMACs in constant time.
    inline Device* Find(std::vector<Device>& a_devices, std::string_view a_key, std::string_view a_token)
    {
        if (!ValidToken(a_token) || a_key.empty()) return nullptr;
        const auto hash = Pairing::Hmac(a_key, a_token);
        Device* found = nullptr;
        for (auto& device : a_devices) {
            if (device.tokenHash.size() != hash.size()) continue;
            unsigned char diff = 0;
            for (std::size_t i = 0; i < hash.size(); ++i) diff |= static_cast<unsigned char>(hash[i] ^ device.tokenHash[i]);
            if (diff == 0) found = &device;
        }
        return found;
    }

    // A visit: true when it should be saved (a new address, or the last save of "seen" is old).
    inline bool Seen(Device& a_device, std::string_view a_address, std::int64_t a_now)
    {
        a_device.seen = a_now;
        bool save = false;
        if (a_device.address != a_address) {
            a_device.address = std::string(a_address.substr(0, 64));
            save = true;
        }
        if (a_now - a_device.savedSeen >= kSeenSaveSeconds) save = true;
        if (save) a_device.savedSeen = a_now;
        return save;
    }

    inline bool Revoke(std::vector<Device>& a_devices, std::string_view a_id)
    {
        return std::erase_if(a_devices, [&](const Device& a_device) { return a_device.id == a_id; }) > 0;
    }

    inline bool SetActions(std::vector<Device>& a_devices, std::string_view a_id, bool a_on)
    {
        for (auto& device : a_devices) {
            if (device.id == a_id) {
                device.actions = a_on;
                return true;
            }
        }
        return false;
    }

    inline std::string Encode(const std::vector<Device>& a_devices)
    {
        nlohmann::json out = nlohmann::json::array();
        for (const auto& d : a_devices) {
            out.push_back({ { "id", d.id }, { "name", d.name }, { "hash", d.tokenHash }, { "address", d.address }, { "paired", d.paired }, { "seen", d.seen }, { "actions", d.actions } });
        }
        return out.dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);  // ASCII: it goes on one ini line
    }

    // Unreadable or malformed: no devices (each pairs again), never a device that wasn't paired.
    inline std::vector<Device> Decode(std::string_view a_text)
    {
        std::vector<Device> out;
        const auto json = nlohmann::json::parse(a_text, nullptr, false);
        if (!json.is_array()) return out;
        for (const auto& row : json) {
            if (out.size() >= kMaxDevices || !row.is_object()) break;
            try {
                Device d;
                if (!row.contains("id") || !row["id"].is_string()) continue;
                d.id = row["id"].get<std::string>();
                d.name = CleanName(row.contains("name") && row["name"].is_string() ? row["name"].get<std::string>() : std::string());
                if (!row.contains("hash") || !row["hash"].is_string()) continue;
                d.tokenHash = row["hash"].get<std::string>();
                d.address = (row.contains("address") && row["address"].is_string() ? row["address"].get<std::string>() : std::string()).substr(0, 64);
                d.paired = row.contains("paired") && row["paired"].is_number_integer() ? row["paired"].get<std::int64_t>() : 0;
                d.seen = d.savedSeen = row.contains("seen") && row["seen"].is_number_integer() ? row["seen"].get<std::int64_t>() : 0;
                d.actions = row.contains("actions") && row["actions"].is_boolean() ? row["actions"].get<bool>() : false;
                if (d.id.size() != 8 || d.tokenHash.size() != 64 || d.tokenHash.find_first_not_of("0123456789abcdef") != std::string::npos) continue;
                out.push_back(std::move(d));
            } catch (const std::exception&) {
                continue;
            }
        }
        return out;
    }

    // For the page (in game only): no hashes.
    inline nlohmann::json View(const std::vector<Device>& a_devices)
    {
        nlohmann::json out = nlohmann::json::array();
        for (const auto& d : a_devices) out.push_back({ { "id", d.id }, { "name", d.name }, { "address", d.address }, { "paired", d.paired }, { "seen", d.seen }, { "actions", d.actions } });
        return out;
    }
}
