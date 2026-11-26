#pragma once
// Per-companion history, kept in the co-save.
// No game types here so tests/together-state.cpp can use it directly.
#include "third_party/nlohmann/json.hpp"
#include "JsonRead.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "UiText.h"

namespace DovahHub::Together
{
    using Json = nlohmann::json;
    inline constexpr std::uint32_t kRecord = 0x544F4752;  // TOGR
    inline constexpr std::uint32_t kVersion = 1;
    inline constexpr std::size_t kMaxBytes = 1024 * 1024;
    inline constexpr std::size_t kMaxCompanions = 64;
    inline constexpr std::size_t kMaxMoments = 200;
    inline constexpr std::size_t kMaxTally = 48;
    inline constexpr double kMaxStep = 30.0;  // game days; a longer jump is not counted as time together

    struct Moment
    {
        double days = 0;
        std::string date, kind, text, place;
        bool first = false;
    };

    struct Companion
    {
        std::string key, name;
        double firstDays = -1, lastSeen = -1, daysTogether = 0;
        std::string firstDate, firstPlace;
        unsigned foes = 0, dragons = 0, places = 0, quests = 0, gifts = 0;
        std::map<std::string, unsigned> visits, foesByRace;
        std::vector<Moment> moments;
        bool firstDragon = false, firstQuest = false;
    };

    struct Now
    {
        double days = 0;
        std::string date, place;
    };

    inline std::string Clip(const std::string& value, std::size_t max = 160)
    {
        if (value.size() <= max) return value;
        auto cut = max;
        while (cut && (static_cast<unsigned char>(value[cut]) & 0xC0) == 0x80) --cut;
        return value.substr(0, cut);
    }

    struct Store
    {
        std::map<std::string, Companion> companions;
        std::set<std::string> party;
        double lastTick = -1;
        std::uint64_t revision = 0;

        void Clear() { companions.clear(); party.clear(); lastTick = -1; ++revision; }

        static void Bump(std::map<std::string, unsigned>& tally, const std::string& name)
        {
            if (name.empty()) return;
            if (!tally.count(name) && tally.size() >= kMaxTally) {
                // Room for a new name: the least counted one goes.
                const auto smallest = std::min_element(tally.begin(), tally.end(),
                    [](const auto& a, const auto& b) { return a.second < b.second; });
                tally.erase(smallest);
            }
            ++tally[Clip(name)];
        }

        static void Add(Companion& companion, Moment moment)
        {
            moment.text = Clip(moment.text, 240);
            moment.place = Clip(moment.place);
            companion.moments.push_back(std::move(moment));
            if (companion.moments.size() > kMaxMoments) {
                // Keep the first meeting; drop the oldest of the rest.
                companion.moments.erase(companion.moments.begin() + (companion.moments.front().kind == "met" ? 1 : 0));
            }
        }

        // Who is with you now (key -> name). Everyone who was with you at
        // the last tick and still is gets the time between.
        void Tick(const Now& now, const std::map<std::string, std::string>& present)
        {
            const double step = now.days - lastTick;
            const bool counted = lastTick >= 0 && step > 0 && step <= kMaxStep;
            for (const auto& [key, name] : present) {
                auto it = companions.find(key);
                if (it == companions.end()) {
                    if (companions.size() >= kMaxCompanions) continue;
                    it = companions.emplace(key, Companion{}).first;
                    it->second.key = key;
                }
                auto& companion = it->second;
                if (!name.empty()) companion.name = Clip(name);
                if (companion.firstDays < 0) {
                    companion.firstDays = now.days;
                    companion.firstDate = Clip(now.date);
                    companion.firstPlace = Clip(now.place);
                    Add(companion, { now.days, now.date, "met", Ui("Began travelling with you"), now.place, true });
                } else if (!party.count(key) && companion.lastSeen >= 0 && now.days - companion.lastSeen > 1.0) {
                    Add(companion, { now.days, now.date, "rejoined", Ui("Travelling with you again"), now.place, false });
                } else if (party.count(key) && counted) {
                    companion.daysTogether += step;
                }
                companion.lastSeen = now.days;
            }
            std::set<std::string> next;
            for (const auto& [key, name] : present) if (companions.count(key)) next.insert(key);
            party = std::move(next);
            lastTick = now.days;
            ++revision;
        }

        template <class Fn> void ForParty(Fn&& fn)
        {
            for (const auto& key : party) if (auto it = companions.find(key); it != companions.end()) fn(it->second);
        }

        void Kill(const Now& now, const std::string& victim, const std::string& race, bool dragon)
        {
            ForParty([&](Companion& c) {
                ++c.foes;
                Bump(c.foesByRace, race);
                if (dragon) {
                    ++c.dragons;
                    const bool first = !c.firstDragon;
                    c.firstDragon = true;
                    Add(c, { now.days, now.date, "dragon", victim.empty() ? Ui("Slew a dragon together") : Ui("Slew the dragon {0} together", victim), now.place, first });
                }
            });
            ++revision;
        }

        void Discover(const Now& now, const std::string& name, bool notable)
        {
            ForParty([&](Companion& c) {
                ++c.places;
                if (notable && !name.empty()) Add(c, { now.days, now.date, "discovery", Ui("Discovered {0}", name), name, false });
            });
            ++revision;
        }

        void Quest(const Now& now, const std::string& name)
        {
            if (name.empty()) return;
            ForParty([&](Companion& c) {
                ++c.quests;
                const bool first = !c.firstQuest;
                c.firstQuest = true;
                Add(c, { now.days, now.date, "quest", Ui("Finished “{0}” together", name), now.place, first });
            });
            ++revision;
        }

        void Visit(const std::string& place)
        {
            ForParty([&](Companion& c) { Bump(c.visits, place); });
            ++revision;
        }

        void Gift(const Now& now, const std::string& key, const std::string& item, int count)
        {
            auto it = companions.find(key);
            if (it == companions.end() || item.empty() || count <= 0 || !party.count(key)) return;
            auto& c = it->second;
            c.gifts += static_cast<unsigned>(count);
            const std::string label = count > 1 ? item + " (" + std::to_string(count) + ")" : item;
            static const std::string gave = "You gave them ";
            // Gifts within the same game hour share one moment.
            if (!c.moments.empty() && c.moments.back().kind == "gift" && now.days - c.moments.back().days < 1.0 / 24.0) {
                auto& text = c.moments.back().text;
                if (text.size() < 200) text = text.starts_with(gave) ? Ui("You gave them {0}", text.substr(gave.size()) + ", " + label) : text + ", " + label;
            } else {
                Add(c, { now.days, now.date, "gift", Ui("You gave them {0}", label), now.place, false });
            }
            ++revision;
        }

        // The quest a "quest" moment names, from its text; empty for any other moment.
        static std::string QuestName(const Moment& moment)
        {
            static const std::string open = "Finished “", close = "” together";
            const auto& text = moment.text;
            if (moment.kind != "quest" || text.size() < open.size() + close.size() || text.compare(0, open.size(), open) != 0 ||
                text.compare(text.size() - close.size(), close.size(), close) != 0) return {};
            return text.substr(open.size(), text.size() - open.size() - close.size());
        }

        std::set<std::string> QuestNames() const
        {
            std::set<std::string> names;
            for (const auto& [key, c] : companions) for (const auto& m : c.moments) if (auto name = QuestName(m); !name.empty()) names.insert(name);
            return names;
        }

        // Quests finished before only real ones counted: their moments go and each stops counting once.
        // A dropped "first quest" passes the mark to the next quest moment. Returns the moments dropped.
        unsigned DropQuests(const std::set<std::string>& names)
        {
            unsigned dropped = 0;
            for (auto& [key, c] : companions) {
                bool lostFirst = false;
                const auto before = c.moments.size();
                std::erase_if(c.moments, [&](const Moment& m) {
                    if (!names.count(QuestName(m))) return false;
                    lostFirst = lostFirst || m.first;
                    return true;
                });
                const auto gone = static_cast<unsigned>(before - c.moments.size());
                if (!gone) continue;
                dropped += gone;
                c.quests -= (std::min)(c.quests, gone);
                const auto next = std::find_if(c.moments.begin(), c.moments.end(), [](const Moment& m) { return m.kind == "quest"; });
                if (lostFirst && next != c.moments.end()) next->first = true;
                c.firstQuest = next != c.moments.end() || c.quests > 0;
            }
            if (dropped) ++revision;
            return dropped;
        }

        static std::pair<std::string, unsigned> Top(const std::map<std::string, unsigned>& tally)
        {
            std::pair<std::string, unsigned> best{ "", 0 };
            for (const auto& [name, count] : tally) if (count > best.second) best = { name, count };
            return best;
        }

        // Each companion and when they first travelled with the player.
        Json Joined() const
        {
            Json list = Json::array();
            for (const auto& [key, c] : companions) {
                if (c.firstDays >= 0) list.push_back({ { "key", key }, { "name", c.name }, { "days", c.firstDays }, { "date", c.firstDate }, { "place", c.firstPlace } });
            }
            return list;
        }

        Json Summary() const
        {
            Json list = Json::array();
            for (const auto& [key, c] : companions) list.push_back({ { "key", key }, { "name", c.name }, { "days", std::floor(c.daysTogether) } });
            return list;
        }

        Json View(const std::string& key) const
        {
            const auto it = companions.find(key);
            if (it == companions.end()) return nullptr;
            const auto& c = it->second;
            const auto place = Top(c.visits), foe = Top(c.foesByRace);
            Json moments = Json::array();
            for (auto m = c.moments.rbegin(); m != c.moments.rend() && moments.size() < 80; ++m) {
                moments.push_back({ { "days", m->days }, { "date", m->date }, { "kind", m->kind }, { "text", m->text }, { "place", m->place }, { "first", m->first } });
            }
            return { { "key", key }, { "name", c.name }, { "since", { { "date", c.firstDate }, { "place", c.firstPlace }, { "days", c.firstDays } } },
                { "withYou", party.count(key) > 0 }, { "daysTogether", std::floor(c.daysTogether) }, { "foes", c.foes }, { "dragons", c.dragons },
                { "places", c.places }, { "quests", c.quests }, { "gifts", c.gifts },
                { "favouritePlace", place.second ? Json{ { "name", place.first }, { "count", place.second } } : Json(nullptr) },
                { "mostFought", foe.second ? Json{ { "name", foe.first }, { "count", foe.second } } : Json(nullptr) },
                { "moments", std::move(moments) } };
        }

        std::string Encode() const
        {
            Json list = Json::array();
            for (const auto& [key, c] : companions) {
                Json moments = Json::array();
                for (const auto& m : c.moments) moments.push_back({ m.days, m.date, m.kind, m.text, m.place, m.first });
                list.push_back({ { "k", key }, { "n", c.name }, { "fd", c.firstDays }, { "fdt", c.firstDate }, { "fp", c.firstPlace },
                    { "ls", c.lastSeen }, { "dt", c.daysTogether }, { "fo", c.foes }, { "dr", c.dragons }, { "pl", c.places }, { "qu", c.quests },
                    { "gi", c.gifts }, { "vi", c.visits }, { "fr", c.foesByRace }, { "m", std::move(moments) },
                    { "f1", c.firstDragon }, { "f2", c.firstQuest } });
            }
            return Json{ { "v", kVersion }, { "tick", lastTick }, { "party", party }, { "c", std::move(list) } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        }

        // Lets go of the oldest moments (never a first, nor the meeting) until Encode() is within a_limit bytes; then, only
        // if that isn't enough, the smallest place and foe tallies. A record over the cap isn't written at all, and the
        // next load would have nothing. Returns how many entries went.
        std::size_t TrimToFit(std::size_t a_limit)
        {
            std::size_t gone = 0;
            const auto dumpSize = [](const Json& j) { return j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).size() + 1; };
            for (int pass = 0; pass < 64; ++pass) {
                const auto size = Encode().size();
                if (size <= a_limit) break;
                // What has to go this pass, with some slack so a pass or two is enough.
                const auto excess = size - a_limit + 4096;
                std::size_t freed = 0;
                while (freed < excess) {
                    Companion* who = nullptr;
                    std::size_t at = 0;
                    for (auto& [key, c] : companions) {
                        for (std::size_t i = 0; i < c.moments.size(); ++i) {
                            if (c.moments[i].first || c.moments[i].kind == "met") continue;
                            if (!who || c.moments[i].days < who->moments[at].days) { who = &c; at = i; }
                            break;  // oldest first: a companion's earliest such moment is its candidate
                        }
                    }
                    if (!who) break;
                    const auto& m = who->moments[at];
                    freed += dumpSize(Json{ m.days, m.date, m.kind, m.text, m.place, m.first });
                    who->moments.erase(who->moments.begin() + static_cast<std::ptrdiff_t>(at));
                    ++gone;
                }
                while (freed < excess) {
                    std::map<std::string, unsigned>* tally = nullptr;
                    std::map<std::string, unsigned>::iterator smallest;
                    for (auto& [key, c] : companions) {
                        for (auto* t : { &c.visits, &c.foesByRace }) {
                            if (t->empty()) continue;
                            const auto it = std::min_element(t->begin(), t->end(), [](const auto& a, const auto& b) { return a.second < b.second; });
                            if (!tally || it->second < smallest->second) { tally = t; smallest = it; }
                        }
                    }
                    if (!tally) break;
                    freed += smallest->first.size() + 16;
                    tally->erase(smallest);
                    ++gone;
                }
                if (!freed) break;  // nothing left that may go
            }
            if (gone) ++revision;
            return gone;
        }

        bool Decode(const std::string& text)
        {
            const Json data = Json::parse(text, nullptr, false);
            if (!data.is_object() || DovahHub::JsonRead::Value(data, "v", 0u) != kVersion || !data.contains("c") || !data["c"].is_array()) return false;
            Store next;
            try {
                next.lastTick = DovahHub::JsonRead::Value(data, "tick", -1.0);
                for (const auto& row : data["c"]) {
                    if (next.companions.size() >= kMaxCompanions) break;
                    Companion c;
                    c.key = Clip(row.at("k").get<std::string>());
                    if (c.key.empty()) continue;
                    c.name = Clip(DovahHub::JsonRead::Value(row, "n", std::string{}));
                    c.firstDays = DovahHub::JsonRead::Value(row, "fd", -1.0);
                    c.firstDate = Clip(DovahHub::JsonRead::Value(row, "fdt", std::string{}));
                    c.firstPlace = Clip(DovahHub::JsonRead::Value(row, "fp", std::string{}));
                    c.lastSeen = DovahHub::JsonRead::Value(row, "ls", -1.0);
                    c.daysTogether = (std::max)(0.0, DovahHub::JsonRead::Value(row, "dt", 0.0));
                    c.foes = DovahHub::JsonRead::Value(row, "fo", 0u); c.dragons = DovahHub::JsonRead::Value(row, "dr", 0u); c.places = DovahHub::JsonRead::Value(row, "pl", 0u);
                    c.quests = DovahHub::JsonRead::Value(row, "qu", 0u); c.gifts = DovahHub::JsonRead::Value(row, "gi", 0u);
                    // Held in locals: items() of a temporary would outlive it.
                    const Json visits = DovahHub::JsonRead::Value(row, "vi", Json::object()), foes = DovahHub::JsonRead::Value(row, "fr", Json::object());
                    for (const auto& [name, count] : visits.items()) if (c.visits.size() < kMaxTally) c.visits[Clip(name)] = count.get<unsigned>();
                    for (const auto& [name, count] : foes.items()) if (c.foesByRace.size() < kMaxTally) c.foesByRace[Clip(name)] = count.get<unsigned>();
                    for (const auto& m : DovahHub::JsonRead::Value(row, "m", Json::array())) {
                        if (c.moments.size() >= kMaxMoments || !m.is_array() || m.size() < 6) continue;
                        c.moments.push_back({ m[0].get<double>(), Clip(m[1].get<std::string>()), Clip(m[2].get<std::string>(), 16),
                            Clip(m[3].get<std::string>(), 240), Clip(m[4].get<std::string>()), m[5].get<bool>() });
                    }
                    c.firstDragon = DovahHub::JsonRead::Value(row, "f1", false); c.firstQuest = DovahHub::JsonRead::Value(row, "f2", false);
                    next.companions.emplace(c.key, std::move(c));
                }
                for (const auto& key : DovahHub::JsonRead::Value(data, "party", Json::array())) if (next.companions.count(key.get<std::string>())) next.party.insert(key.get<std::string>());
            } catch (const Json::exception&) {
                return false;
            }
            next.revision = revision + 1;
            *this = std::move(next);
            return true;
        }
    };
}
