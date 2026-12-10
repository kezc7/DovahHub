#pragma once
// DHUB-214 (merge cut 2, MERGE-DESIGN P2-M1): a row's "Settings". When the row's mod has an MCM that DovahHub's Mods
// tab reads, the row gets a second action that opens DovahHub on the Mods tab at that mod. The two lists know a mod by
// different things (the list by its id and display name, SkyUI by the MCM's name), so they are matched by name: letters
// and digits only, case ignored, anything outside ASCII kept as it is. No CommonLib: tests/menu/settings.cpp.

#include "features/menu/core/Catalog.h"

#include <string>
#include <string_view>
#include <vector>

namespace DovahMenu::Core::ModSettings
{
    // "Dovah Follower Control" and "DovahFollowerControl" are the same key; "" for a name with no letters or digits.
    inline std::string Key(std::string_view a_name)
    {
        std::string key;
        for (const char c : a_name) {
            const auto u = static_cast<unsigned char>(c);
            if (u >= 0x80) {
                key.push_back(c);
            } else if (u >= 'A' && u <= 'Z') {
                key.push_back(static_cast<char>(u - 'A' + 'a'));
            } else if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9')) {
                key.push_back(c);
            }
        }
        return key;
    }

    struct Target
    {
        std::string id;   // the row's entry id
        std::string mod;  // the MCM's name, as the Mods tab lists it
    };

    // The rows that get "Settings": a row whose name (or, failing that, whose id) is an MCM's name. In the rows' order.
    inline std::vector<Target> Match(const std::vector<Entry>& a_entries, const std::vector<std::string>& a_mcmNames)
    {
        std::vector<Target> targets;
        if (a_mcmNames.empty()) {
            return targets;
        }
        const auto find = [&](std::string_view a_text) -> const std::string* {
            const auto key = Key(a_text);
            if (key.empty()) {
                return nullptr;
            }
            for (const auto& name : a_mcmNames) {
                if (Key(name) == key) {
                    return &name;
                }
            }
            return nullptr;
        };
        for (const auto& entry : a_entries) {
            if (!entry.enabled) {
                continue;
            }
            const auto* mod = find(entry.name);
            if (!mod) {
                mod = find(entry.id);
            }
            if (mod) {
                targets.push_back({ entry.id, *mod });
            }
        }
        return targets;
    }
}
