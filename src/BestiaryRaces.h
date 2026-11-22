#pragma once
// DHUB-72: DovahDamage's per-race records (DovahDamage_API.h v2, GetRacesJson) for the Bestiary. A Bestiary entry
// keeps its race's name as the game shows it; DovahDamage gives each race's FormID. A race's name comes from the game
// for that FormID (DovahDamage's own name only when the race can't be found), so both sides use the same words.
// Several races can share a name (Draugr's variants are all "Draugr"): their records are added together. No game
// types here, so tests/bestiary-races.cpp checks the parsing and the matching.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <tuple>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "third_party/nlohmann/json.hpp"
#include "JsonRead.h"

namespace DovahHub::BestiaryRaces
{
    inline constexpr std::size_t kMaxRaces = 256;  // DovahDamage keeps at most 128

    struct Record
    {
        std::uint32_t formId = 0;
        std::string name;
        std::uint64_t kills = 0;
        std::uint64_t hits = 0;
        double dealt = 0.0;
        double taken = 0.0;
        double biggestHit = 0.0;
        std::string firstKillDate;  // "4E201-08-17", "" when none
    };

    // GetRacesJson's answer. Rows that aren't objects with a FormID are skipped; numbers that aren't finite and
    // non-negative count as 0; a date not in the 4E<year>-<mm>-<dd> form is left out.
    inline std::vector<Record> Parse(std::string_view a_json)
    {
        std::vector<Record> out;
        const auto data = nlohmann::json::parse(a_json.begin(), a_json.end(), nullptr, false);
        if (!data.is_array()) return out;
        const auto number = [](const nlohmann::json& a_row, const char* a_key) {
            const auto it = a_row.find(a_key);
            if (it == a_row.end() || !it->is_number()) return 0.0;
            const double value = it->get<double>();
            return std::isfinite(value) && value >= 0.0 ? value : 0.0;
        };
        for (const auto& row : data) {
            if (out.size() >= kMaxRaces) break;
            if (!row.is_object() || !row.contains("formId") || !row["formId"].is_number_unsigned()) continue;
            Record record;
            record.formId = static_cast<std::uint32_t>(row["formId"].get<std::uint64_t>());
            if (!record.formId) continue;
            record.name = DovahHub::JsonRead::Value(row, "name", std::string());
            record.kills = static_cast<std::uint64_t>(number(row, "kills"));
            record.hits = static_cast<std::uint64_t>(number(row, "hits"));
            record.dealt = number(row, "dealt");
            record.taken = number(row, "taken");
            record.biggestHit = number(row, "biggestHit");
            const auto date = DovahHub::JsonRead::Value(row, "firstKillDate", std::string());
            const bool dated = date.size() >= 9 && date.size() <= 12 && date.starts_with("4E") &&
                               std::all_of(date.begin() + 2, date.end(), [](unsigned char c) { return std::isdigit(c) || c == '-'; });
            if (dated) record.firstKillDate = date;
            out.push_back(std::move(record));
        }
        return out;
    }

    // "4E201-08-17" earlier than "4E201-11-02": by year, then month, then day.
    inline bool Earlier(const std::string& a, const std::string& b)
    {
        const auto parts = [](const std::string& s) {
            int numbers[3]{};
            const char* at = s.data() + (s.starts_with("4E") ? 2 : 0);
            const char* end = s.data() + s.size();
            for (int& number : numbers) {
                const auto [next, error] = std::from_chars(at, end, number);
                if (error != std::errc{}) break;
                at = next < end && *next == '-' ? next + 1 : next;
            }
            return std::tuple{ numbers[0], numbers[1], numbers[2] };
        };
        return parts(a) < parts(b);
    }

    // The race's name in the game, by FormID ("" when the race isn't found): records by that name, added together.
    inline std::map<std::string, Record> ByName(const std::vector<Record>& a_records, const std::function<std::string(std::uint32_t)>& a_nameOf)
    {
        std::map<std::string, Record> out;
        for (const auto& record : a_records) {
            auto name = a_nameOf(record.formId);
            if (name.empty()) name = record.name;
            if (name.empty()) continue;
            auto [it, added] = out.try_emplace(name, record);
            if (added) {
                it->second.name = name;
                continue;
            }
            auto& sum = it->second;
            sum.kills += record.kills;
            sum.hits += record.hits;
            sum.dealt += record.dealt;
            sum.taken += record.taken;
            sum.biggestHit = (std::max)(sum.biggestHit, record.biggestHit);
            if (!record.firstKillDate.empty() && (sum.firstKillDate.empty() || Earlier(record.firstKillDate, sum.firstKillDate))) {
                sum.firstKillDate = record.firstKillDate;
            }
        }
        return out;
    }

    // What the page gets for an entry: {"kills","hits","dealt","taken","biggestHit","firstKillDate"}, damage rounded.
    inline nlohmann::json ToJson(const Record& a_record)
    {
        return { { "kills", a_record.kills }, { "hits", a_record.hits }, { "dealt", std::round(a_record.dealt) },
                 { "taken", std::round(a_record.taken) }, { "biggestHit", std::round(a_record.biggestHit) },
                 { "firstKillDate", a_record.firstKillDate } };
    }
}
