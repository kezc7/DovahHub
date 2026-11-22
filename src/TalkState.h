#pragma once
// Lines named NPCs have said to the player, kept in the co-save.
// No game types here so tests/talk-state.cpp can use it directly.
#include "third_party/nlohmann/json.hpp"
#include "JsonRead.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace DovahHub::Talk
{
    using Json = nlohmann::json;
    inline constexpr std::uint32_t kRecord = 0x54414C4B;  // TALK
    inline constexpr std::uint32_t kVersion = 1;
    inline constexpr std::size_t kMaxBytes = 2 * 1024 * 1024;
    inline constexpr std::size_t kMaxPeople = 256;
    inline constexpr std::size_t kMaxLines = 150;
    inline constexpr std::size_t kMaxChatter = 30;  // idle chatter is plentiful: fewer of those kept
    inline constexpr std::size_t kMaxText = 600;

    // Kinds, from the game's own dialogue topic types. "overheard" is a
    // conversation line said while you weren't the one they were talking to.
    inline bool KnownKind(const std::string& kind)
    {
        return kind == "conversation" || kind == "quest" || kind == "rumour" || kind == "greeting" || kind == "chatter" || kind == "overheard";
    }

    struct Line
    {
        double days = 0, lastDays = 0;
        std::string date, place, text, kind;
        unsigned count = 1;
        std::string quest;  // owning quest ("Plugin|ID"), quest lines only
    };

    struct Person
    {
        std::string key, name;
        std::vector<Line> lines;  // oldest first
    };

    inline std::string Clip(const std::string& value, std::size_t max)
    {
        if (value.size() <= max) return value;
        auto cut = max;
        while (cut && (static_cast<unsigned char>(value[cut]) & 0xC0) == 0x80) --cut;
        return value.substr(0, cut);
    }

    struct Store
    {
        std::map<std::string, Person> people;
        std::uint64_t revision = 0;

        void Clear() { people.clear(); ++revision; }

        // A line said to you. The same words again only count again.
        bool Add(const std::string& key, const std::string& name, double days, const std::string& date, const std::string& place,
            std::string text, const std::string& kind, const std::string& quest = {})
        {
            if (key.empty() || !KnownKind(kind)) return false;
            text = Clip(text, kMaxText);
            if (text.find_first_not_of(" \t\r\n") == std::string::npos) return false;
            auto it = people.find(key);
            if (it == people.end()) {
                if (people.size() >= kMaxPeople) return false;
                it = people.emplace(key, Person{ key, Clip(name, 160), {} }).first;
            }
            auto& person = it->second;
            if (!name.empty()) person.name = Clip(name, 160);
            for (auto& line : person.lines) {
                if (line.text == text) {
                    ++line.count;
                    if (line.quest.empty()) line.quest = Clip(quest, 160);
                    line.lastDays = days;
                    ++revision;
                    return true;
                }
            }
            if (kind == "chatter") {
                const auto chatter = std::count_if(person.lines.begin(), person.lines.end(), [](const Line& l) { return l.kind == "chatter"; });
                if (static_cast<std::size_t>(chatter) >= kMaxChatter) return false;
            }
            person.lines.push_back({ days, days, Clip(date, 128), Clip(place, 160), std::move(text), kind, 1, Clip(quest, 160) });
            if (person.lines.size() > kMaxLines) {
                // The first words stay; the oldest of the rest go.
                person.lines.erase(person.lines.begin() + 1);
            }
            ++revision;
            return true;
        }

        Json View(const std::string& key) const
        {
            const auto it = people.find(key);
            if (it == people.end()) return nullptr;
            const auto& person = it->second;
            Json lines = Json::array(), kinds = Json::object();
            for (auto line = person.lines.rbegin(); line != person.lines.rend(); ++line) {
                lines.push_back({ { "days", line->days }, { "date", line->date }, { "place", line->place }, { "text", line->text },
                    { "kind", line->kind }, { "count", line->count } });
                kinds[line->kind] = kinds.value(line->kind, 0u) + 1;
            }
            Json first = nullptr;
            if (!person.lines.empty()) {
                const auto& line = person.lines.front();
                first = { { "date", line.date }, { "place", line.place }, { "text", line.text } };
            }
            return { { "key", key }, { "name", person.name }, { "total", person.lines.size() }, { "kinds", std::move(kinds) },
                { "first", std::move(first) }, { "lines", std::move(lines) } };
        }

        // A line from this quest's dialogue: the last one said before the event, else the first after.
        Json Quote(const std::string& quest, double days) const
        {
            if (quest.empty()) return nullptr;
            const Person* who = nullptr;
            const Line* best = nullptr;
            bool before = false;
            for (const auto& [key, person] : people) {
                for (const auto& line : person.lines) {
                    if (line.quest != quest) continue;
                    const bool earlier = line.days <= days + 0.05;
                    if (!best || (earlier && (!before || line.days > best->days)) || (!earlier && !before && line.days < best->days)) {
                        best = &line; who = &person; before = earlier;
                    }
                }
            }
            if (!best) return nullptr;
            return { { "speaker", who->name }, { "text", best->text }, { "date", best->date } };
        }

        std::string Encode() const
        {
            Json list = Json::array();
            for (const auto& [key, person] : people) {
                Json lines = Json::array();
                for (const auto& l : person.lines) {
                    Json row{ l.days, l.lastDays, l.date, l.place, l.text, l.kind, l.count };
                    if (!l.quest.empty()) row.push_back(l.quest);
                    lines.push_back(std::move(row));
                }
                list.push_back({ { "k", key }, { "n", person.name }, { "l", std::move(lines) } });
            }
            return Json{ { "v", kVersion }, { "p", std::move(list) } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        }

        bool Decode(const std::string& text)
        {
            const Json data = Json::parse(text, nullptr, false);
            if (!data.is_object() || DovahHub::JsonRead::Value(data, "v", 0u) != kVersion || !data.contains("p") || !data["p"].is_array()) return false;
            Store next;
            try {
                for (const auto& row : data["p"]) {
                    if (next.people.size() >= kMaxPeople) break;
                    Person person{ Clip(row.at("k").get<std::string>(), 160), Clip(DovahHub::JsonRead::Value(row, "n", std::string{}), 160), {} };
                    if (person.key.empty()) continue;
                    const Json lines = DovahHub::JsonRead::Value(row, "l", Json::array());
                    for (const auto& l : lines) {
                        if (person.lines.size() >= kMaxLines || !l.is_array() || l.size() < 7) continue;
                        Line line{ l[0].get<double>(), l[1].get<double>(), Clip(l[2].get<std::string>(), 128), Clip(l[3].get<std::string>(), 160),
                            Clip(l[4].get<std::string>(), kMaxText), l[5].get<std::string>(), (std::max)(1u, l[6].get<unsigned>()) };
                        if (l.size() >= 8 && l[7].is_string()) line.quest = Clip(l[7].get<std::string>(), 160);
                        if (KnownKind(line.kind) && !line.text.empty()) person.lines.push_back(std::move(line));
                    }
                    next.people.emplace(person.key, std::move(person));
                }
            } catch (const Json::exception&) {
                return false;
            }
            next.revision = revision + 1;
            *this = std::move(next);
            return true;
        }
    };
}
