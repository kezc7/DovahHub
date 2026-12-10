#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Letters (DKS-12 to DKS-14), as pure rules and records: what prompts a letter, who writes and in what voice, the queue
// and its limits, and the pooled books. The plugin hears the game and DovahHub, delivers by courier and shows them.
namespace keepsakes::mail
{
    enum class Trigger : std::uint8_t
    {
        Married = 1,     // friends
        Adopted,         // friends
        BoughtHome,      // the hold's steward
        Thane,           // the Jarl
        KilledKin,       // a parent, sibling, child or spouse of someone the player killed, whom the player has met
        FollowerDied,    // the follower's family
        LongAway,        // the spouse (and children) after thirty days apart
        FriendRankRose,  // that friend
        Milestone,       // someone of the hold it happened in
        Posters,         // a friend in that hold
        Warranty,        // the stablemaster who sold the player a horse, seven days later (DKS-17)
        Nazeem,          // Nazeem, once the player rises in Whiterun (DKS-18)
        Belethor,        // Belethor's advert, after the player first trades with him (DKS-20)
        // DKS-22: answers to the player's own letters (src/core/Outbox.h), one per purpose, and a letter that came back
        ReplyKeepInTouch,
        ReplyThank,
        ReplyApology,
        ReplyGift,
        Returned,        // the courier, with a letter nobody could take
        // DKS-24: an invitation to the player's home, answered yes or no, and a guest who came when nobody was home
        ReplyInvite,
        ReplyInviteDeclined,
        MissedVisit,
    };

    // an answer to the player's own letter: it arrives whatever the day's and the week's limits, and doesn't count
    // against them (the player asked for it)
    bool IsAnswer(Trigger a_trigger);

    // news of something the player has just done (DKS-33): a wedding, a child taken in, a home bought, a title earned.
    // It goes ahead of the queue with the next delivery, whatever the day's and the week's limits, and doesn't count
    // against them, so a crowded queue never holds back the letter the player is waiting for.
    bool IsPrompt(Trigger a_trigger);

    // What an answer picks up from the player's own words (DKS-24): a question they asked, someone they named, or a
    // place. Without another writer (SkyrimNet), this is how an answer shows it read the letter.
    enum class Topic : std::uint8_t
    {
        None = 0,
        Question,  // what: the question, as they wrote it
        Person,    // what: the name, as People has it
        Place,     // what: the place, as they wrote it
    };
    struct About
    {
        Topic       topic = Topic::None;
        std::string what;
    };
    // the first of: a sentence ending in "?" (at most 80 characters); a name from a_people the letter names (not
    // a_writer's own); a place from a_places it names. A name or place counts as a whole word, ignoring case (a name
    // with letters outside ASCII, as written). A place may be written without its "The " or " Hold".
    About ReadAbout(std::string_view a_text, const std::vector<std::string>& a_people, const std::vector<std::string>& a_places,
        std::string_view a_writer);

    enum class Voice : std::uint8_t
    {
        Formal = 0,  // Jarls and stewards
        Warm,        // friends and family
        Rough,       // soldiers, bandits, housecarls
        Child,       // the player's children
        Grieving,
        Threat,
        Snob,        // Nazeem (DKS-18)
        Merchant,    // Belethor's advert (DKS-20)
    };

    // Nazeem's base NPC in Skyrim.esm, and the one key his letter has: once a playthrough
    inline constexpr std::string_view kNazeem = "Skyrim.esm|0x13BBF";
    inline constexpr std::string_view kNazeemKey = "nazeem";

    // Belethor's base NPC in Skyrim.esm, and his advert's key: once a playthrough
    inline constexpr std::string_view kBelethor = "Skyrim.esm|0x13BA1";
    inline constexpr std::string_view kBelethorKey = "belethor";

    // the most important waits least: a death in the family before a new house
    int Priority(Trigger a_trigger);

    std::string_view Name(Trigger a_trigger);  // for the log

    struct Letter
    {
        std::uint32_t id = 0;
        Trigger       trigger = Trigger::Married;
        Voice         voice = Voice::Warm;
        std::uint32_t variant = 0;
        std::string   from;        // the sender's FormKey, "" for a role ("the steward of Whiterun")
        std::string   fromName;    // as the player knows them, or a role key filled with the hold
        std::string   subject;     // who or what it is about: the spouse, the child, the home, the dead
        std::string   place;       // the hold or town it concerns
        std::string   extra;       // a line they once said to the player, a title, an amount
        std::string   key;         // what it's about, so the same news is written once ("married:Skyrim.esm|0x13BBF")
        std::int32_t  gold = 0;    // a gift with it
        double        queued = 0, sent = -1, read = -1;  // game days; -1: not yet
        double        after = 0;   // game days: not sent before this (the warranty letter waits a week)
        std::uint32_t book = kNoBook;  // the pooled book it travels in
        About         about;           // DKS-24: what an answer picks up from the player's letter
        std::uint8_t  care = 0;        // DKS-65: the trade whose care package comes with it (mail::Trade), 0 for none
        static constexpr std::uint32_t kNoBook = 0xFFFFFFFF;
    };

    // A horse bought from a stablemaster, as DovahStable tells DovahHub's story (DST-37): source "stable", kind
    // "acquired" (or "joined"), key "horse:<horse>:bought:<seller>", the seller as a FormKey ("Skyrim.esm|0x1A6A3").
    // The seller is "" when the key doesn't name one.
    struct HorseSale
    {
        std::string horse;   // DovahStable's id for the horse
        std::string seller;  // the stablemaster's FormKey
    };
    std::optional<HorseSale> HorseSaleOf(std::string_view a_source, std::string_view a_kind, std::string_view a_key);

    // the warranty letter's key: one a playthrough ("warranty"), or one for each horse when the setting asks
    std::string WarrantyKey(const HorseSale& a_sale, bool a_everyHorse);

    inline constexpr double kWarrantyDays = 7.0;

    // Becoming Thane: FavorJarlsMakeFriends (Skyrim.esm 0x087E24). Its objective N0 is "Assist the people of <hold>" and
    // stage N0 + 5 closes it; the hold each stage names, or "" for a stage that isn't one of those. Read from the quest
    // and the game's strings, not yet seen in game: the self-test logs what it picks (DKS-23).
    std::string_view ThaneHold(std::uint16_t a_stage);
    inline constexpr std::array<std::uint16_t, 9> kThaneStages{ 15, 25, 35, 45, 55, 65, 75, 85, 95 };  // the stablemaster writes a week after the sale

    // DKS-33: where a letter is, for the Letters page. Waiting: still in the queue, not anywhere in the world yet.
    // InPack: sent, and its book is in the player's inventory unread, whoever brought it (the courier, Skald's Mail's
    // mailbox, a mod that hands items over). Away: sent, but its book isn't in the pack (with the
    // courier, in a mailbox, or put down). Read: read at least once.
    enum class Whereabouts : std::uint8_t
    {
        Waiting,
        InPack,
        Away,
        Read,
    };
    // a_booksInPack: the pooled letter books (0 to 63) the player's inventory holds now
    Whereabouts Where(const Letter& a_letter, const std::vector<std::uint32_t>& a_booksInPack);

    struct Limits
    {
        std::uint32_t perDay = 1, perWeek = 3;
    };

    class Mail
    {
    public:
        static constexpr std::uint32_t kVersion = 4;  // 2: a letter's "not before" day; 3: what an answer is about; 4: its care package
        static constexpr std::size_t   kMaxWaiting = 20;     // more than this and the least important waiting goes
        static constexpr double        kStaleDays = 60.0;    // news this old isn't written any more

        // queued unless the same news (key) was already queued or sent; the letter, or nullptr
        Letter* Queue(Letter a_letter, double a_now);

        // the letter to send now, if the limits allow one: the most important, then the oldest (one whose day hasn't
        // come yet waits)
        Letter* Next(double a_now, const Limits& a_limits);

        // how many were sent in the last day and week
        std::uint32_t SentSince(double a_since) const;

        // DKS-33: when each waiting letter should arrive, in game days from a_now, if the limits stay as they are and
        // nothing new comes first: 0 for the next delivery. A letter that would go stale before its turn isn't listed.
        struct Arrival
        {
            std::uint32_t id = 0;
            double        days = 0;
        };
        std::vector<Arrival> Arrivals(double a_now, const Limits& a_limits) const;

        void    MarkSent(std::uint32_t a_id, std::uint32_t a_book, double a_now);
        // a letter that waits and won't be sent (its sender died meanwhile): gone; false when it isn't waiting
        bool    Drop(std::uint32_t a_id);
        Letter* MarkRead(std::uint32_t a_id, double a_now);  // the letter when it was read for the first time

        // the pooled book for a new letter: one never used, else one whose letter was read and that the player no longer
        // has (a_inPack lists the books they have), else the oldest read one (the player then gives it back)
        std::optional<std::uint32_t> FreeBook(std::uint32_t a_books, const std::vector<std::uint32_t>& a_inPack) const;

        Letter*                    Find(std::uint32_t a_id);
        Letter*                    ForBook(std::uint32_t a_book);  // the newest letter sent in that book
        const std::vector<Letter>& All() const { return _letters; }
        std::size_t                Waiting() const;
        void                       Clear();

        std::vector<std::uint8_t> Write() const;
        bool                      Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

        // what was dropped in the last Queue or Next (stale or crowded out), for the log
        std::vector<Letter> dropped;

    private:
        std::vector<Letter> _letters;
        std::uint32_t       _nextId = 1;
    };
}
