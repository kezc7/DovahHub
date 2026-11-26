#pragma once
// DHUB-104/105: the Ledger, every change to the player's gold with a category and a note. Pure state and rules, no
// game pointers, so tests/ledger-state.cpp checks them without Skyrim. hub/Ledger.inc does the game side: the gold
// watcher's ring, reading the place and the merchant, and the page.
//  - A change is classified by what the game was doing when it happened (Classify).
//  - Changes in one barter session with one merchant collapse into one entry (net, with items sold and bought).
//  - Entries older than the kept days are rolled up into daily totals, so the record doesn't grow without limit.
//  - DHUB-106: a sibling's entry labels a matching gold change that arrives within a moment; one with no gold
//    change is an asset note (Assets only).

#ifdef max
#    undef max
#endif

#include "third_party/nlohmann/json.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::Ledger
{
    inline constexpr std::size_t kMaxEntries = 4000;   // beyond this the oldest roll up early
    inline constexpr std::size_t kMaxDaily = 3650;     // ten game years of daily totals
    inline constexpr std::size_t kMaxNotes = 400;      // asset notes from siblings
    inline constexpr double kBarterGapDays = 1.0 / 24.0 / 4.0;  // 15 game minutes between changes still one barter

    // What the game was doing when the gold changed (the watcher's flags).
    enum Flag : std::uint32_t
    {
        kBarter = 1 << 0,     // the barter menu was open
        kTraining = 1 << 1,   // the training menu was open
        kContainer = 1 << 2,  // a container or a body's inventory was open (or QuickLoot's)
        kWorld = 1 << 3,      // picked up from the world (a coin purse, a pile of coins)
        kDialogue = 1 << 4,   // in dialogue
        kQuest = 1 << 5,      // a quest stage advanced a moment before
        kBounty = 1 << 6,     // the player's bounty went down with it
        kTheft = 1 << 7,      // taken from another's container while sneaking (stolen)
    };

    struct ItemMove
    {
        std::string name;
        std::int32_t count = 1;
        std::int64_t value = 0;  // the item's base value times the count
        bool toPlayer = false;   // bought (true) or sold (false)
    };

    struct Change
    {
        double days = 0;         // game days passed
        std::int64_t amount = 0; // + gained, - spent
        std::int64_t balance = 0;// the player's gold after it
        std::uint32_t flags = 0;
        std::string place, who;  // where, and the merchant, trainer or speaker
        std::vector<ItemMove> items;  // items that moved in the same barter moment
    };

    struct Entry
    {
        std::uint64_t id = 0;
        double days = 0;
        std::int64_t amount = 0, balance = 0;
        std::string category, note, place, who;
        std::uint32_t sold = 0, bought = 0;   // items, in a barter entry
        std::string bestName;                 // the best single sale in it
        std::int64_t bestValue = 0;
        std::int64_t boughtBestValue = -1;    // dearest purchase while open
        std::uint32_t session = 0;
        std::string module;                   // DHUB-106: the sibling that labelled it
        bool open = false;                    // a barter still being merged
    };

    struct Daily
    {
        std::int64_t day = 0;  // floor(days)
        std::map<std::string, std::int64_t> income, spending;
        std::int64_t balance = 0;  // at the end of that day
        std::uint32_t count = 0;   // entries rolled into it
    };

    // DHUB-106: an entry with no gold change, for Assets (a foal born, DovahWorks credits).
    struct Note
    {
        double days = 0;
        std::string module, category, note, key;
        std::int64_t amount = 0;
    };

    struct Settings
    {
        bool enabled = true;
        std::uint32_t keepDays = 90;  // 0 = keep every entry
    };

    struct Records
    {
        bool passed10k = false, passed100k = false;
        std::int64_t biggestPurchase = 0;  // as a positive number
        std::string biggestPurchaseName;
    };

    // DHUB-107: a run, from going into a dungeon to coming out to an exterior. The haul is the gold found plus the
    // sale value of what was carried out, less what was spent trading in the game day before going in.
    inline constexpr std::size_t kMaxRuns = 60;
    inline constexpr double kBoughtBeforeDays = 1.0;
    struct Run
    {
        std::string place;
        double start = 0, end = 0;
        std::int64_t goldIn = 0, goldOut = 0, valueIn = 0, valueOut = 0, boughtBefore = 0;
        bool cleared = false;
        std::string locationKey;  // DHUB-111: the open run's location (DovahHub's FormKey), so "cleared" is known after a load
        std::int64_t Haul() const { return (goldOut - goldIn) + (valueOut - valueIn) - boughtBefore; }
    };

    struct State
    {
        std::uint64_t nextId = 1;
        std::uint32_t session = 0;
        std::vector<Entry> entries;  // oldest first
        std::vector<Daily> daily;    // oldest first
        std::vector<Note> notes;
        Settings settings;
        Records records;
        std::vector<Run> runs;       // DHUB-107, oldest first
        bool inRun = false;
        Run open;                    // the run under way
    };

    // DHUB-107: going in (a dungeon interior) and coming out (any exterior). A second "in" during a run keeps the first
    // (a dungeon of several cells is one run). Ending one with nothing to show (no change, under a minute) isn't kept.
    void BeginRun(State& state, const std::string& place, double days, std::int64_t gold, std::int64_t value);
    // Returns true when the run was kept.
    bool EndRun(State& state, double days, std::int64_t gold, std::int64_t value, bool cleared);
    // What was spent trading in the game day before a_days (for a run's haul).
    std::int64_t SpentTradingBefore(const State& state, double days);

    // A moment for Your Story the last Add earned.
    struct Moment
    {
        std::string kind;  // "achieved" or "acquired"
        std::string key, subject;
        std::int64_t value = 0;
    };

    std::string Classify(std::uint32_t flags, std::int64_t amount);
    // Adds a change: merged into the open barter entry when it continues it, else a new entry. Returns the
    // Your Story moments it earned (first 10,000, first 100,000, a new biggest purchase).
    std::vector<Moment> Add(State& state, const Change& change);
    // The barter menu closed: the open entry is finished (its biggest-purchase record is judged then).
    std::vector<Moment> CloseOpen(State& state);
    // Entries older than the kept days (and any beyond kMaxEntries) become daily totals.
    void RollUp(State& state, double nowDays);
    // DHUB-106: a sibling's entry. When the newest entry is a gold change within a moment that matches the amount
    // (and isn't labelled yet), it takes the sibling's category and note; otherwise it's kept as an asset note.
    // Returns true when it labelled a gold change.
    bool Label(State& state, const std::string& module, const std::string& category, const std::string& note, const std::string& key,
               std::int64_t amount, double nowDays);

    // The page's view: rows for the range and category, totals by category, the balance by day and this session.
    // range: "session", "week" (seven game days) or "all".
    nlohmann::json Query(const State& state, std::string_view range, std::string_view category, double nowDays, std::size_t limit, std::size_t offset);

    std::string Encode(const State& state);
    bool Decode(std::string_view text, State& state);
}
