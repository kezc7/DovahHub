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
    // The running byte budget (as Your Story keeps one): the record must stay under kMaxBytes or it isn't written at all,
    // and the next save would write the store Revert emptied. Headroom covers the envelope and counts growing a digit.
    inline constexpr std::size_t kBudget = kMaxBytes - 64 * 1024;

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

    inline Json LineRow(const Line& l)
    {
        Json row{ l.days, l.lastDays, l.date, l.place, l.text, l.kind, l.count };
        if (!l.quest.empty()) row.push_back(l.quest);
        return row;
    }
    // What a line adds to Encode(): its row and a comma. An upper bound within a byte or two.
    inline std::size_t LineBytes(const Line& l)
    {
        return LineRow(l).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).size() + 1;
    }
    // A person's own part: {"k":..,"l":[],"n":..} and a comma.
    inline std::size_t PersonBytes(const Person& p)
    {
        return Json{ { "k", p.key }, { "n", p.name }, { "l", Json::array() } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).size() + 1;
    }

    struct Store
    {
        std::map<std::string, Person> people;
        std::uint64_t revision = 0;
        std::size_t encodedBytes = 0;  // Encode()'s size, give or take a few bytes
        std::size_t trimmed = 0;       // lines let go to stay within the budget, this session

        void Clear() { people.clear(); encodedBytes = 0; ++revision; }

        std::size_t Measure() const
        {
            std::size_t bytes = 16;
            for (const auto& [key, person] : people) {
                bytes += PersonBytes(person);
                for (const auto& line : person.lines) bytes += LineBytes(line);
            }
            return bytes;
        }

        // The line said longest ago that isn't someone's first words (those stay, as kMaxLines keeps them). False when
        // there's none left to let go.
        bool DropOldest()
        {
            Person* who = nullptr;
            std::size_t at = 0;
            for (auto& [key, person] : people) {
                for (std::size_t i = 1; i < person.lines.size(); ++i) {
                    if (!who || person.lines[i].days < who->lines[at].days) { who = &person; at = i; }
                }
            }
            if (!who) return false;
            encodedBytes -= (std::min)(encodedBytes, LineBytes(who->lines[at]));
            who->lines.erase(who->lines.begin() + static_cast<std::ptrdiff_t>(at));
            ++trimmed;
            ++revision;
            return true;
        }

        // Within a_limit bytes of Encode(), the oldest lines going first. False only when even everyone's first words
        // don't fit (256 people x one line can't reach the cap, so not in practice).
        bool FitWithin(std::size_t a_limit)
        {
            while (encodedBytes > a_limit) {
                if (!DropOldest()) return false;
            }
            return true;
        }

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
                encodedBytes += PersonBytes(it->second);
            }
            auto& person = it->second;
            if (!name.empty() && person.name != Clip(name, 160)) {
                encodedBytes -= (std::min)(encodedBytes, PersonBytes(person));
                person.name = Clip(name, 160);
                encodedBytes += PersonBytes(person);
            }
            for (auto& line : person.lines) {
                if (line.text == text) {
                    const auto before = LineBytes(line);
                    ++line.count;
                    if (line.quest.empty()) line.quest = Clip(quest, 160);
                    line.lastDays = days;
                    encodedBytes = encodedBytes - (std::min)(encodedBytes, before) + LineBytes(line);
                    FitWithin(kBudget);
                    ++revision;
                    return true;
                }
            }
            if (kind == "chatter") {
                const auto chatter = std::count_if(person.lines.begin(), person.lines.end(), [](const Line& l) { return l.kind == "chatter"; });
                if (static_cast<std::size_t>(chatter) >= kMaxChatter) return false;
            }
            person.lines.push_back({ days, days, Clip(date, 128), Clip(place, 160), std::move(text), kind, 1, Clip(quest, 160) });
            encodedBytes += LineBytes(person.lines.back());
            if (person.lines.size() > kMaxLines) {
                // The first words stay; the oldest of the rest go.
                encodedBytes -= (std::min)(encodedBytes, LineBytes(person.lines[1]));
                person.lines.erase(person.lines.begin() + 1);
            }
            // Past the budget the oldest line anyone said goes, so the record always fits and is written.
            FitWithin(kBudget);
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
                for (const auto& l : person.lines) lines.push_back(LineRow(l));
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
            // A record from before the budget (any size up to kMaxBytes) loads whole; past the budget, the oldest lines
            // go now rather than the whole record at the next save.
            next.encodedBytes = next.Measure();
            next.FitWithin(kBudget);
            next.trimmed += trimmed;
            next.revision = revision + 1;
            *this = std::move(next);
            return true;
        }
    };
}
