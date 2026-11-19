#pragma once
// DHUB-125: the rules behind People's roles, merchant stock, Find Item and Track on map that don't need the game, so
// tests can hold them. The game's side is in hub/PeopleRoles.inc.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::PeopleRoles
{
    // Skyrim.esm's own records, by form ID (the game keeps no editor IDs for factions). Checked against Skyrim.esm.
    inline constexpr std::uint32_t kJobTrainerFaction = 0xE3A49;          // and one per skill, 0xE3A4A to 0xE3A5B
    inline constexpr std::uint32_t kJobTrainerSkillFirst = 0xE3A4A;
    inline constexpr std::uint32_t kJobTrainerSkillLast = 0xE3A5B;
    inline constexpr std::uint32_t kJobInnkeeperFaction = 0x5091B;
    inline constexpr std::uint32_t kJobFenceFaction = 0x806AA;
    inline constexpr std::uint32_t kPotentialMarriageFaction = 0x19809;
    inline constexpr std::uint32_t kCurrentFollowerFaction = 0x5C84E;    // a vendor faction (the follower's trade), not a merchant

    // DovahHub.esp (ESL-flagged): the quest whose one alias holds the tracked person, and its objective.
    inline constexpr std::string_view kPlugin = "DovahHub.esp";
    inline constexpr std::uint32_t kTrackQuest = 0x800;
    inline constexpr std::uint32_t kTrackAlias = 0;
    inline constexpr std::uint16_t kTrackObjective = 10;

    // The skill levels training reaches, by the game's names for them: Novice, Apprentice, Adept, Expert, Master.
    inline const char* TrainingTier(int a_max)
    {
        return a_max >= 90 ? "Master" : a_max >= 75 ? "Expert" : a_max >= 50 ? "Adept" : a_max >= 25 ? "Apprentice" : "Novice";
    }

    // A magic effect's own description with its numbers in it, as the game shows it: <mag> and <dur> replaced by the
    // magnitude and duration (whole numbers, as the game rounds them), and any other <...> tag dropped.
    inline std::string EffectText(std::string_view a_description, float a_magnitude, std::uint32_t a_duration)
    {
        std::string out;
        out.reserve(a_description.size() + 8);
        const auto number = [](float a_value) { return std::format("{}", static_cast<long long>(std::lround(a_value))); };
        for (std::size_t at = 0; at < a_description.size();) {
            if (a_description[at] != '<') {
                out += a_description[at++];
                continue;
            }
            const auto close = a_description.find('>', at);
            if (close == std::string_view::npos) {
                out += a_description.substr(at);
                break;
            }
            std::string tag(a_description.substr(at + 1, close - at - 1));
            std::ranges::transform(tag, tag.begin(), [](unsigned char c) { return static_cast<char>(c < 0x80 ? std::tolower(c) : c); });
            if (tag == "mag") out += number(a_magnitude);
            else if (tag == "dur") out += std::to_string(a_duration);
            at = close + 1;
        }
        // Two spaces where a tag stood alone, and no space before the full stop.
        std::string tidy;
        for (const char c : out) {
            if (c == ' ' && !tidy.empty() && tidy.back() == ' ') continue;
            if ((c == '.' || c == ',') && !tidy.empty() && tidy.back() == ' ') tidy.pop_back();
            tidy += c;
        }
        while (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
        while (!tidy.empty() && tidy.front() == ' ') tidy.erase(tidy.begin());
        return tidy;
    }

    // DHUB-127: the rank People and Relationships show. Lover only from the game's own rank with the player (Lover, rank
    // 4), a marriage, or the player choosing it; nothing else, an OStim encounter included, ever makes someone a Lover.
    inline std::string ShownRank(std::string_view a_gameRank, bool a_married, std::string_view a_chosen)
    {
        if (!a_chosen.empty()) return std::string(a_chosen);
        if (a_married) return "Lover";
        return std::string(a_gameRank);
    }

    // DHUB-128: the game's nine ranks, highest first. A rank order never loses one of them: a custom rank is added beside
    // them, never instead of them.
    inline constexpr const char* kBuiltInRanks[] = { "Lover", "Ally", "Confidant", "Friend", "Acquaintance", "Rival", "Foe", "Enemy", "Archnemesis" };

    // Puts back any built-in rank an order is missing (at the end, in the game's order) and returns the ones put back.
    // An empty order is left empty: it means the game's own order.
    inline std::vector<std::string> RepairRankOrder(std::vector<std::string>& a_order)
    {
        std::vector<std::string> added;
        if (a_order.empty()) return added;
        for (const char* rank : kBuiltInRanks) {
            if (std::ranges::find(a_order, rank) == a_order.end()) {
                a_order.emplace_back(rank);
                added.emplace_back(rank);
            }
        }
        return added;
    }

    // DHUB-129: whether a held entry is a real item to list: a name that isn't empty or the game's "missing name" text.
    // (Leveled lists and empty forms are left out before this, by their form type.)
    inline bool ShowsAsItem(std::string_view a_name, std::string_view a_missingName)
    {
        if (a_name.empty()) return false;
        if (a_name == a_missingName) return false;
        if (a_name.size() >= 2 && a_name.front() == '<' && a_name.back() == '>') return false;  // "<Missing Name>" and kin
        return true;
    }
    // A price to show, or -1 for none: the game reads a negative value for things it can't price.
    inline std::int32_t ShownPrice(std::int32_t a_value) { return a_value >= 0 ? a_value : -1; }

    // DHUB-130: whether someone is following the player, for Companions and People's Following tag.
    //  - DFC with API version 4: its one verdict, IsFollowingPlayer (its party, and followers it doesn't hold that follow
    //    the player now, such as Serana and Inigo; never someone with a job of their own now, such as a steward).
    //  - An older DFC (versions 1 to 3): its party (IsInParty), or a "members" entry of GetPartyJson with
    //    "imported":false (a follower DFC lists but doesn't hold).
    //  - No DFC: a player teammate in CurrentFollowerFaction at rank 0 or above; a leftover rank or teammate flag alone
    //    isn't enough. a_followerRank: -1 or less when not in the faction.
    struct DfcFollow
    {
        int api = 0;              // the newest DFC_API version DFC serves: 0 when DFC isn't installed
        bool verdict = false;     // version 4: IsFollowingPlayer
        bool inParty = false;     // versions 1 to 3: IsInParty
        bool notImported = false; // versions 1 to 3: listed in GetPartyJson with "imported":false
    };
    inline bool Following(const DfcFollow& a_dfc, bool a_teammate, int a_followerRank)
    {
        if (a_dfc.api >= 4) return a_dfc.verdict;
        if (a_dfc.api >= 1) return a_dfc.inParty || a_dfc.notImported;
        return a_teammate && a_followerRank >= 0;
    }

    // DHUB-138: where a following verdict came from, for DovahHub.log.
    inline const char* FollowSource(const DfcFollow& a_dfc)
    {
        if (a_dfc.api >= 4) return "DFC v4 IsFollowingPlayer";
        if (a_dfc.api >= 1) return "DFC party";
        return "fallback, no DFC";
    }

    // DHUB-138: one DovahHub.log line per person at a Companions snapshot: who, the verdict, its source and what it
    // rested on. a_near: in the game's process lists (loaded near the player); Companions only lists those.
    inline std::string FollowLine(std::string_view a_name, std::uint32_t a_formId, bool a_near, const DfcFollow& a_dfc, bool a_teammate, int a_followerRank)
    {
        const bool following = Following(a_dfc, a_teammate, a_followerRank);
        std::string line = std::format("DovahHub: companions: {} ({:08X}): {} by {}", a_name.empty() ? std::string_view("unnamed") : a_name, a_formId,
            following ? "following" : "not following", FollowSource(a_dfc));
        const auto yes = [](bool a_on) { return a_on ? "yes" : "no"; };
        if (a_dfc.api >= 4) {
            line += std::format(" (says {})", yes(a_dfc.verdict));
        } else if (a_dfc.api >= 1) {
            line += std::format(" (in DFC's party: {}; listed, not held: {})", yes(a_dfc.inParty), yes(a_dfc.notImported));
        } else {
            line += std::format(" (teammate: {}; CurrentFollowerFaction rank: {})", yes(a_teammate), a_followerRank >= 0 ? std::to_string(a_followerRank) : std::string("none"));
        }
        if (!a_near) {
            line += "; not loaded near you, so not listed";
        }
        return line;
    }

    // Lower-cased for matching: ASCII letters only, so other languages' text (UTF-8) is compared as it is.
    inline std::string Folded(std::string_view a_text)
    {
        std::string out(a_text);
        std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(c < 0x80 ? std::tolower(c) : c); });
        return out;
    }

    // Find Item: every word of the query is somewhere in the item's name or its effects ("robe", "fortify alteration",
    // "alteration robe"). An empty query matches nothing.
    inline bool Matches(std::string_view a_query, std::string_view a_name, const std::vector<std::string>& a_effects)
    {
        const auto query = Folded(a_query);
        std::string haystack = Folded(a_name);
        for (const auto& effect : a_effects) {
            haystack += '\n';
            haystack += Folded(effect);
        }
        bool any = false;
        for (std::size_t at = 0; at < query.size();) {
            const auto start = query.find_first_not_of(" \t", at);
            if (start == std::string::npos) break;
            const auto end = query.find_first_of(" \t", start);
            const auto word = query.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (haystack.find(word) == std::string::npos) return false;
            any = true;
            at = end == std::string::npos ? query.size() : end;
        }
        return any;
    }

    // Track on map: which journal-active quests to hide while tracking. Every quest the player has active, except
    // DovahHub's own, and none already hidden (so tracking someone else keeps the first list whole).
    struct QuestFlag
    {
        std::uint32_t id = 0;
        bool running = false;
        bool active = false;
    };
    inline std::vector<std::uint32_t> ToHide(const std::vector<QuestFlag>& a_quests, std::uint32_t a_ours, const std::vector<std::uint32_t>& a_hidden)
    {
        std::vector<std::uint32_t> out;
        for (const auto& quest : a_quests) {
            if (quest.id == a_ours || !quest.running || !quest.active) continue;
            if (std::ranges::find(a_hidden, quest.id) != a_hidden.end()) continue;
            out.push_back(quest.id);
        }
        return out;
    }
    // Stop tracking: the hidden ones come back, those still running (a quest finished meanwhile stays as it is).
    inline std::vector<std::uint32_t> ToShow(const std::vector<std::uint32_t>& a_hidden, const std::vector<QuestFlag>& a_quests)
    {
        std::vector<std::uint32_t> out;
        for (const auto id : a_hidden) {
            const auto it = std::ranges::find_if(a_quests, [id](const QuestFlag& q) { return q.id == id; });
            if (it != a_quests.end() && it->running) out.push_back(id);
        }
        return out;
    }
}
