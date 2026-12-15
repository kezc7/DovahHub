#include "HomesState.h"
#include "Utf8Cut.h"
#include <cmath>
#include <cctype>
#include <set>
#include <vector>

namespace DovahHub::Homes::Storage
{
    namespace
    {
        using Json = nlohmann::json;

        bool ValidIdentityKey(std::string_view key)
        {
            if (key.empty() || key.size() > kMaxHomeKeyLength) return false;
            const auto separator = key.find('|');
            if (separator == std::string_view::npos || separator == 0 || separator + 9 != key.size()) return false;
            for (const auto ch : key.substr(0, separator)) {
                if (std::iscntrl(static_cast<unsigned char>(ch))) return false;
            }
            for (const auto ch : key.substr(separator + 1)) {
                if (!std::isxdigit(static_cast<unsigned char>(ch))) return false;
            }
            return true;
        }

        bool ValidText(const Json& value, std::size_t limit)
        {
            return value.is_string() && value.get_ref<const std::string&>().size() <= limit;
        }

        bool ValidDays(const Json& value)
        {
            if (!value.is_number()) return false;
            const auto days = value.get<double>();
            return std::isfinite(days) && days >= 0;
        }

        bool ValidVersion(const Json& data, std::uint32_t version)
        {
            if (!data.contains("v")) return true;
            const auto& value = data["v"];
            if (!value.is_number_integer() && !value.is_number_unsigned()) return false;
            if (value.is_number_unsigned()) return value.get<std::uint64_t>() == version;
            const auto signedVersion = value.get<std::int64_t>();
            return signedVersion >= 0 && static_cast<std::uint64_t>(signedVersion) == version;
        }

        bool ParseJson(std::string_view text, Json& output)
        {
            if (text.size() > kMaxCoSaveBytes) return false;

            bool duplicateKey = false;
            std::vector<std::set<std::string>> objectKeys;
            const auto callback = [&duplicateKey, &objectKeys](int, Json::parse_event_t event, Json& parsed) {
                switch (event) {
                case Json::parse_event_t::object_start:
                    objectKeys.emplace_back();
                    break;
                case Json::parse_event_t::object_end:
                    if (!objectKeys.empty()) objectKeys.pop_back();
                    break;
                case Json::parse_event_t::key:
                    if (objectKeys.empty() || !parsed.is_string() ||
                        !objectKeys.back().insert(parsed.get<std::string>()).second) {
                        duplicateKey = true;
                    }
                    break;
                default:
                    break;
                }
                return true;
            };

            output = Json::parse(text, callback, false);
            return !duplicateKey && !output.is_discarded();
        }

        bool ValidState(const State& state, std::uint32_t version)
        {
            if (version != 1 && version != 2 && version != 3) return false;
            if (version == 1 && !state.hidden.empty()) return false;
            if (version < 3 && !state.confirmed.empty()) return false;
            if (state.confirmed.size() > kMaxHiddenHomes) return false;
            for (const auto& [key, home] : state.confirmed) {
                if (!ValidIdentityKey(key) || home.name.size() > kMaxNameLength || home.hold.size() > kMaxHoldLength) return false;
            }
            if (state.visits.size() > kMaxVisits || state.hidden.size() > kMaxHiddenHomes) return false;
            for (const auto& [key, visit] : state.visits) {
                if (!ValidIdentityKey(key) || !std::isfinite(visit.days) || visit.days < 0 || visit.date.size() > kMaxDateLength) return false;
            }
            for (const auto& [key, home] : state.hidden) {
                if (!ValidIdentityKey(key) || home.name.size() > kMaxNameLength || home.hold.size() > kMaxHoldLength) return false;
            }
            return true;
        }
    }

    bool Decode(std::string_view text, std::uint32_t version, State& output)
    {
        if (version != 1 && version != 2 && version != 3 || text.size() > kMaxCoSaveBytes) return false;

        Json data;
        if (!ParseJson(text, data) || !data.is_object() || !ValidVersion(data, version)) return false;
        if (!data.contains("visits") || !data["visits"].is_object()) return false;
        if (data["visits"].size() > kMaxVisits) return false;
        if (version == 1 && data.contains("hidden")) return false;

        State parsed;
        for (const auto& [key, visit] : data["visits"].items()) {
            if (!ValidIdentityKey(key) || !visit.is_array() || visit.size() != 2 ||
                !ValidDays(visit[0]) || !ValidText(visit[1], kMaxDateLength)) {
                return false;
            }
            parsed.visits.emplace(key, Visit{ visit[0].get<double>(), visit[1].get<std::string>() });
        }

        // Hidden homes came in with version 2 and may be missing.
        if (data.contains("hidden")) {
            if (!data["hidden"].is_object() || data["hidden"].size() > kMaxHiddenHomes) return false;
            for (const auto& [key, value] : data["hidden"].items()) {
                if (!ValidIdentityKey(key) || !value.is_object()) return false;
                HiddenHome home{ "Hidden home", {} };
                if (value.contains("name") && !ValidText(value["name"], kMaxNameLength)) return false;
                if (value.contains("hold") && !ValidText(value["hold"], kMaxHoldLength)) return false;
                if (value.contains("name")) home.name = value["name"].get<std::string>();
                if (value.contains("hold")) home.hold = value["hold"].get<std::string>();
                parsed.hidden.emplace(key, std::move(home));
            }
        }

        if (data.contains("confirmed")) {
            if (version < 3 || !data["confirmed"].is_object() || data["confirmed"].size() > kMaxHiddenHomes) return false;
            for (const auto& [key, home] : data["confirmed"].items()) {
                if (!ValidIdentityKey(key) || !home.is_object() || !home.contains("name") || !home.contains("hold") ||
                    !ValidText(home["name"], kMaxNameLength) || !ValidText(home["hold"], kMaxHoldLength)) return false;
                parsed.confirmed.emplace(key, HiddenHome{home["name"].get<std::string>(), home["hold"].get<std::string>()});
            }
        }
        if (!ValidState(parsed, version)) return false;
        output = std::move(parsed);
        return true;
    }

    namespace
    {
        // DHUB-282: text as the co-save will read it back: bytes that aren't UTF-8 become U+FFFD (as the record's dump
        // writes them), then cut to a_max on a whole character, so a name can't come back over its limit and lose the
        // whole record.
        std::string Saved(const std::string& a_text, std::size_t a_max)
        {
            auto text = nlohmann::json::parse(nlohmann::json(a_text).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)).get<std::string>();
            DovahHub::Utf8::CutTo(text, a_max);
            return text;
        }
    }

    bool Encode(const State& state, std::uint32_t version, std::string& output)
    {
        if (!ValidState(state, version)) return false;
        nlohmann::json visits = nlohmann::json::object();
        for (const auto& [key, visit] : state.visits) visits[key] = { visit.days, Saved(visit.date, kMaxDateLength) };
        nlohmann::json record{ { "v", version }, { "visits", std::move(visits) } };
        if (version >= 2) {
            nlohmann::json hidden = nlohmann::json::object();
            for (const auto& [key, home] : state.hidden) hidden[key] = { { "name", Saved(home.name, kMaxNameLength) }, { "hold", Saved(home.hold, kMaxHoldLength) } };
            record["hidden"] = std::move(hidden);
        }
        if (version >= 3) {
            record["confirmed"] = nlohmann::json::object();
            for (const auto& [key, home] : state.confirmed)
                record["confirmed"][key] = {{"name", Saved(home.name, kMaxNameLength)}, {"hold", Saved(home.hold, kMaxHoldLength)}};
        }
        const auto text = record.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        if (text.size() > kMaxCoSaveBytes) return false;
        output = text;
        return true;
    }
}
