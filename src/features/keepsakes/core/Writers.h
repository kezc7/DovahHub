#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Mail.h"

// Who writes, and about what (DKS-71). The player's playthrough had letters from the same two people, one about a
// nirnroot: the closest friend in a hold always wrote, and every DovahHub milestone sent a letter. Now writers are
// chosen among everyone the player knows there, weighted away from those who wrote lately, one letter a week each at
// most (answers to the player's own letters aside), and only the milestones a person would hear of and write about bring
// one, each in words of its own. Pure: the plugin reads People and DovahHub's story events.
namespace keepsakes::mail
{
    inline constexpr double        kCapDays = 7.0;      // one letter a writer in this many days...
    inline constexpr std::uint32_t kWeeklyCap = 1;      // ...this many
    inline constexpr double        kRecentDays = 30.0;  // who wrote lately, for the weighting

    // a capped letter: one with a named writer that isn't an answer to the player's own letter
    bool Capped(const Letter& a_letter);

    // the capped letters from a writer queued in the last a_days
    std::uint32_t LettersFrom(const std::vector<Letter>& a_all, std::string_view a_key, double a_now, double a_days);

    // the writer has had their week's letter
    bool OverWeeklyCap(const std::vector<Letter>& a_all, std::string_view a_key, double a_now);

    struct Candidate
    {
        std::string key;   // the person's FormKey
        double      rank = 0;  // the game's relationship rank with the player (0 acquaintance .. 4 lover)
    };

    // up to a_count writers from the candidates, never one over the weekly cap: each weighted by (1 + rank) over
    // (1 + 2 x their letters in the last kRecentDays), then drawn without replacement from a_seed, so the same news
    // picks the same writers every time and two pieces of news spread across the hold
    std::vector<std::string> PickWriters(const std::vector<Candidate>& a_candidates, const std::vector<Letter>& a_all, double a_now, std::size_t a_count,
        std::string_view a_seed);

    // A DovahHub milestone ("life:milestone:<title>:<tier>", with or without Keepsakes' own "milestone:" in front)
    struct MilestoneOf
    {
        std::string title;
        int         tier = 0;
    };
    std::optional<MilestoneOf> ParseMilestone(std::string_view a_key);

    // the letter's words (a catalogue key) for a milestone worth a letter, "" for the rest (gathering, collecting,
    // crafting counts, crime, and the first tiers of most): see Writers.cpp for the list
    std::string_view MilestoneLine(std::string_view a_key);

    // every milestone line, for the catalogue (LetterText's AllKeys)
    std::vector<std::string_view> MilestoneLines();

    // the waiting letters an older save kept that these rules would never send: milestones not worth one, and a
    // writer's letters closer together than kCapDays (the first of each week kept)
    std::vector<std::uint32_t> Unsendable(const std::vector<Letter>& a_all);
}
