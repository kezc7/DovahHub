#include "core/Writers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace keepsakes::mail
{
    namespace
    {
        // FNV-1a, so a draw never changes between loads or builds
        std::uint64_t Hash(std::string_view a_text)
        {
            std::uint64_t h = 1469598103934665603ull;
            for (const auto c : a_text) {
                h ^= static_cast<unsigned char>(c);
                h *= 1099511628211ull;
            }
            return h;
        }

        struct Worthy
        {
            std::string_view title;
            int              from;   // the first tier worth a letter
            std::string_view line;   // its words
            std::string_view later;  // the words from the next tier on, when they differ ("" for the same)
        };
        // DKS-71: the milestones people would hear of and write to the player about. Every other milestone (gathering,
        // collecting, crafting, reading, crime, skills, the counters of small jobs) and the first tiers of these bring
        // no letter.
        constexpr std::array<Worthy, 11> kWorthy{ {
            { "Dragon Hunter", 1, "They're saying you killed a dragon and something of it went into you. I don't pretend to understand it, but I'm glad you're the one still standing.",
                "More dragons fallen, they say. Folk in {3} have started watching the sky for you instead of for them." },
            { "Guild Master", 1, "Word came that you saw a long, hard business through to its end. That's no small thing. I hope they thanked you properly.", "" },
            { "Hero", 2, "Half of {3} seems to owe you a favour by now. I hear your name more often than the Jarl's.", "" },
            { "Long Road", 3, "A year since you came to Skyrim. I remember thinking you wouldn't last the winter. I'm glad I was wrong.",
                "Two years now. You've become part of the place, whether you meant to or not." },
            { "Wanderer", 4, "Is there a road in Skyrim you haven't walked yet? A traveller swore he'd met you at the very edge of the map.", "" },
            { "Delver", 3, "They say you've been down more barrows and caves than anyone alive. Come up for air now and then.", "" },
            { "Monster Slayer", 3, "The roads around {3} are quieter than I remember. People say that's your doing.", "" },
            { "Grave Warden", 3, "The priests say you've put more of the restless dead to sleep than their whole temple. Arkay keep you.", "" },
            { "Daedra Bane", 3, "I hear you've been sending daedra back where they came from. Be careful what follows you home.", "" },
            { "Wealthy", 3, "Rumour has it you carry more gold than the Jarl's treasury. Mind the roads, and don't forget your friends.", "" },
            { "Investor", 2, "The merchants of {3} speak well of you. Gold that keeps a shop's doors open is gold well spent.", "" },
        } };
    }

    bool Capped(const Letter& a_letter) { return !a_letter.from.empty() && !IsAnswer(a_letter.trigger); }

    std::uint32_t LettersFrom(const std::vector<Letter>& a_all, std::string_view a_key, double a_now, double a_days)
    {
        std::uint32_t n = 0;
        for (const auto& l : a_all)
            if (Capped(l) && l.from == a_key && a_now - l.queued < a_days) ++n;
        return n;
    }

    bool OverWeeklyCap(const std::vector<Letter>& a_all, std::string_view a_key, double a_now)
    {
        return !a_key.empty() && LettersFrom(a_all, a_key, a_now, kCapDays) >= kWeeklyCap;
    }

    std::vector<std::string> PickWriters(const std::vector<Candidate>& a_candidates, const std::vector<Letter>& a_all, double a_now, std::size_t a_count,
        std::string_view a_seed)
    {
        // weighted draws without replacement: each candidate's key u^(1/w), the largest keys win
        std::vector<std::pair<double, std::string>> keyed;
        for (const auto& c : a_candidates) {
            if (c.key.empty() || OverWeeklyCap(a_all, c.key, a_now)) continue;
            if (std::ranges::any_of(keyed, [&](const auto& k) { return k.second == c.key; })) continue;
            const double weight = (1.0 + std::max(0.0, c.rank)) / (1.0 + 2.0 * LettersFrom(a_all, c.key, a_now, kRecentDays));
            const double u = (static_cast<double>(Hash(std::string(a_seed) + "|" + c.key) >> 11) + 0.5) / 9007199254740992.0;  // (0, 1)
            keyed.emplace_back(std::log(u) / weight, c.key);
        }
        std::ranges::sort(keyed, [](const auto& a, const auto& b) { return a.first > b.first; });
        std::vector<std::string> out;
        for (const auto& [score, key] : keyed) {
            if (out.size() >= a_count) break;
            out.push_back(key);
        }
        return out;
    }

    std::optional<MilestoneOf> ParseMilestone(std::string_view a_key)
    {
        while (a_key.starts_with("milestone:")) a_key.remove_prefix(10);
        if (!a_key.starts_with("life:milestone:")) return std::nullopt;
        a_key.remove_prefix(15);
        const auto colon = a_key.rfind(':');
        if (colon == std::string_view::npos || colon == 0 || colon + 1 >= a_key.size()) return std::nullopt;
        int tier = 0;
        for (const auto c : a_key.substr(colon + 1)) {
            if (c < '0' || c > '9') return std::nullopt;
            tier = tier * 10 + (c - '0');
        }
        if (tier < 1) return std::nullopt;
        return MilestoneOf{ std::string(a_key.substr(0, colon)), tier };
    }

    std::string_view MilestoneLine(std::string_view a_key)
    {
        const auto m = ParseMilestone(a_key);
        if (!m) return {};
        for (const auto& w : kWorthy)
            if (w.title == m->title && m->tier >= w.from) return m->tier > w.from && !w.later.empty() ? w.later : w.line;
        return {};
    }

    std::vector<std::string_view> MilestoneLines()
    {
        std::vector<std::string_view> out;
        for (const auto& w : kWorthy) {
            out.push_back(w.line);
            if (!w.later.empty()) out.push_back(w.later);
        }
        return out;
    }

    std::vector<std::uint32_t> Unsendable(const std::vector<Letter>& a_all)
    {
        std::vector<std::uint32_t> out;
        std::vector<const Letter*> order;
        for (const auto& l : a_all) order.push_back(&l);
        std::ranges::stable_sort(order, [](const Letter* a, const Letter* b) { return a->queued < b->queued; });
        std::map<std::string, double, std::less<>> last;  // each writer's last letter kept (sent, or waiting and kept)
        for (const auto* l : order) {
            const bool waiting = l->sent < 0;
            if (waiting && l->trigger == Trigger::Milestone && MilestoneLine(l->key).empty()) {
                out.push_back(l->id);
                continue;
            }
            if (!Capped(*l)) continue;
            const auto it = last.find(l->from);
            if (waiting && it != last.end() && l->queued - it->second < kCapDays) {
                out.push_back(l->id);
                continue;
            }
            last[l->from] = l->queued;
        }
        return out;
    }
}
