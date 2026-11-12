#pragma once
// DHUB-103: other mods' rows on a phone's Now page. The snapshot builder asks each module with a "now" section at most
// once a second; the rows are cached and served from the snapshot, so a browser never makes a module call for them. A
// module that doesn't answer keeps its last rows, marked stale after 5 seconds. Pure (times are given), so
// tests/now-sections.cpp checks the rate and the staleness.
#include "third_party/nlohmann/json.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace DovahHub::NowSections
{
    inline constexpr std::int64_t kAskEveryMs = 1000;
    inline constexpr std::int64_t kStaleAfterMs = 5000;

    class Cache
    {
    public:
        // Time to ask this module again?
        bool ShouldAsk(const std::string& a_module, std::int64_t a_nowMs) const
        {
            const auto it = entries_.find(a_module);
            return it == entries_.end() || a_nowMs - it->second.asked >= kAskEveryMs;
        }

        // It was asked at a_nowMs; a_rows is its answer, or nullopt-like null when it didn't answer with rows.
        void Answer(const std::string& a_module, const nlohmann::json& a_rows, std::int64_t a_nowMs)
        {
            auto& entry = entries_[a_module];
            entry.asked = a_nowMs;
            if (a_rows.is_array()) {
                entry.rows = a_rows;
                entry.answered = a_nowMs;
                entry.ever = true;
            }
        }

        // A module no longer has a "now" section, or went: its rows go.
        void Forget(const std::string& a_module) { entries_.erase(a_module); }

        // The page's sections: [{module, title, rows, stale, age}] for each module that ever answered with rows.
        nlohmann::json View(const std::map<std::string, std::string>& a_titles, std::int64_t a_nowMs) const
        {
            nlohmann::json out = nlohmann::json::array();
            for (const auto& [module, title] : a_titles) {
                const auto it = entries_.find(module);
                if (it == entries_.end() || !it->second.ever || it->second.rows.empty()) continue;
                const auto age = a_nowMs - it->second.answered;
                nlohmann::json section{ { "module", module }, { "title", title }, { "rows", it->second.rows } };
                if (age > kStaleAfterMs) {
                    section["stale"] = true;
                    section["age"] = age / 1000;
                }
                out.push_back(std::move(section));
            }
            return out;
        }

    private:
        struct Entry
        {
            nlohmann::json rows = nlohmann::json::array();
            std::int64_t asked = 0, answered = 0;
            bool ever = false;
        };
        std::map<std::string, Entry> entries_;
    };
}
