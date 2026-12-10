#pragma once

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Letters the player writes (DKS-22, DovahMail's first slice): written in the Keepsakes tab with a quill, an inkwell
// and a roll of paper, carried by courier for a number of days by distance, and answered by a Keepsakes letter (or
// sent back when nobody can receive it). Pure: the plugin takes the paper and the gold, reads People, delivers and
// writes the reply.
namespace keepsakes::mail
{
    // what a letter is for; its effect is fixed by this, never by the words
    enum class Purpose : std::uint8_t
    {
        KeepInTouch = 1,
        Thank,
        Apologise,
        Gift,    // gold goes with it
        Invite,  // DKS-24: to a home the player owns, on a day they name in their answer
    };
    inline constexpr Purpose kPurposes[] = { Purpose::KeepInTouch, Purpose::Thank, Purpose::Apologise, Purpose::Gift, Purpose::Invite };

    std::string_view PurposeKey(Purpose a_purpose);   // the catalogue key the page shows ("Keep in touch")
    std::string_view PurposeName(Purpose a_purpose);  // for the log and the request ("keep-in-touch")
    std::optional<Purpose> PurposeOf(std::string_view a_name);

    struct Outgoing
    {
        enum class State : std::uint8_t
        {
            OnItsWay = 0,
            Delivered,
            Returned,  // nobody could take it: back to the player, gold and all
            Sealed,    // DKS-24: written and in the player's pack, until it's posted at a mailbox or with an innkeeper
        };
        // an invitation's visit
        enum class Visit : std::uint8_t
        {
            None = 0,
            Accepted,  // they'll come on visitDay
            Declined,
            Arrived,   // at the home now (since arrived)
            Over,      // came and went
            Missed,    // came on the day, and nobody was home
        };

        std::uint32_t id = 0;
        Purpose       purpose = Purpose::KeepInTouch;
        std::string   to;       // the recipient's FormKey (DovahHub's People key)
        std::string   toName;
        std::string   toHold;   // the hold key they were in when it was written ("Whiterun"), "" when not known
        std::string   text;     // the player's own words, kept as written
        std::int32_t  gold = 0;
        double        written = 0, arrives = 0, settled = -1;  // game days; settled: delivered or returned
        State         state = State::OnItsWay;
        // DKS-24
        double        days = 0;              // on the road, once posted
        double        posted = -1;           // when it was posted (-1: sealed, or written before letters were sealed)
        std::uint32_t book = kNoBook;        // the sealed book it's in, while it's sealed
        std::string   home, homeName;        // an invitation: the home's cells (FormKeys, ";" between) and its name
        double        visitDay = -1, arrived = -1;
        Visit         visit = Visit::None;
        static constexpr std::uint32_t kNoBook = 0xFFFFFFFF;
    };

    inline constexpr std::size_t   kMaxText = 600;     // characters of the player's words
    inline constexpr std::int32_t  kMaxGift = 1000;    // gold in one letter
    inline constexpr std::size_t   kMaxOnTheirWay = 8; // letters sealed or on the road at once
    inline constexpr std::uint32_t kSealedBooks = 16;  // the pool of sealed letter books (DKS_Sealed00..15)
    inline constexpr double        kVisitWindow = 2.0;  // a guest waits two days past the day they named
    inline constexpr double        kVisitLength = 0.25; // and stays six hours

    // days on the road: the same hold 1, a neighbouring hold 2, further 3; an unknown hold 2
    double DeliveryDays(std::string_view a_fromHold, std::string_view a_toHold);
    // the courier's fee
    std::int32_t Postage(double a_days);

    // the relationship rank the recipient moves to, or nothing: one step at most, never past friend, so letters can
    // be a kindness but never a way to marry or befriend everyone. a_rank is the game's (-4 to 4).
    std::optional<std::int32_t> RankAfter(Purpose a_purpose, std::int32_t a_rank, std::int32_t a_gold);

    // the player's words as kept: trimmed, at most kMaxText characters (whole UTF-8 characters), "" when empty
    std::string CleanText(std::string_view a_text);
    // the first sentence of the player's words, for a reply that quotes them (at most 80 characters)
    std::string FirstWords(std::string_view a_text);

    // why a letter can't be written now; "" when it can. A desk (an inkwell placed nearby) stands for the player's own
    // quill and inkwell; paper is always the player's.
    struct WriteCheck
    {
        bool          quill = false, inkwell = false;
        std::int32_t  paper = 0, gold = 0;
        std::size_t   onTheirWay = 0;
        bool          desk = false;
    };
    std::string_view CannotSend(const WriteCheck& a_check, std::int32_t a_cost);

    // an invitation is accepted by anyone who isn't against the player (relationship rank 0 or better)
    bool Accepts(std::int32_t a_rank);

    // what a visit does now: the guest arrives (the day has come, within the window, and the player is home), leaves
    // (the visit's hours are over, or the player left), or is missed (the window passed with nobody home)
    enum class VisitStep : std::uint8_t
    {
        Wait,
        Arrive,
        Leave,
        Miss,
    };
    VisitStep NextVisitStep(const Outgoing& a_letter, double a_now, bool a_playerHome);
    // a_cell is one of the invitation's home cells
    bool IsHome(const Outgoing& a_letter, std::string_view a_cell);

    // DKS-35: outside, a mailbox may hang on a home's own walls, within this of a door that leads into it (about 15 m)
    inline constexpr float kHomeDoorReach = 1050.0f;
    struct Door
    {
        std::string into;      // the FormKey of the cell the door leads into
        float       distance;  // from the player, game units
    };
    // the home (an index into a_homes, each its cells with ";" between) whose door is nearest the player within
    // kHomeDoorReach, or nullopt
    std::optional<std::size_t> HomeByDoor(const std::vector<Door>& a_doors, const std::vector<std::string>& a_homes);

    class Outbox
    {
    public:
        static constexpr std::uint32_t kVersion = 3;  // 2: sealed letters and invitations (DKS-24); 3: retired books (DKS-27)

        // on the road from a_now for a_days (DeliveryDays); its id
        std::uint32_t Send(Outgoing a_letter, double a_now, double a_days);
        // sealed in a_book, in the player's pack, until it's posted; its id
        std::uint32_t Seal(Outgoing a_letter, double a_now, double a_days, std::uint32_t a_book);
        // posted: on the road from a_now for its days; false when it wasn't sealed
        bool          Post(std::uint32_t a_id, double a_now);
        // a sealed letter the player tore up (its book lost, or they changed their mind): gone, its book free. The
        // letter as it was, so the plugin can give the gold back; nullopt when it wasn't sealed. DKS-70: the tab no
        // longer offers it (nothing stays sealed); the retired books an older save's tear-ups left are still honoured.
        // DKS-27: a_bookAway (its book wasn't in the pack: dropped, stored or sold) retires the book, so a new letter
        // never lands in a book whose old copy is still out there, while any other book is free.
        std::optional<Outgoing> Tear(std::uint32_t a_id, bool a_bookAway = false);
        bool                    Retired(std::uint32_t a_book) const { return _retired.contains(a_book); }
        // the player has that book in hand again (an old copy picked up): it can be used once more
        void                    Recovered(std::uint32_t a_book) { _retired.erase(a_book); }
        std::vector<Outgoing*> Sealed();
        Outgoing*              ForBook(std::uint32_t a_book);  // the sealed letter in that book
        // a sealed book no sealed letter is in, or nullopt when every one is
        std::optional<std::uint32_t> FreeBook() const;
        // invitations whose visit is still to come or going on
        std::vector<Outgoing*> Visits();

        // letters whose day has come
        std::vector<Outgoing*> Due(double a_now);
        void                   Settle(std::uint32_t a_id, Outgoing::State a_state, double a_now);

        std::size_t                  OnTheirWay() const;  // sealed or on the road
        Outgoing*                    Find(std::uint32_t a_id);
        const std::vector<Outgoing>& All() const { return _letters; }
        void                         Clear();

        std::vector<std::uint8_t> Write() const;
        bool                      Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

    private:
        std::vector<Outgoing>   _letters;
        std::uint32_t           _nextId = 1;
        std::set<std::uint32_t> _retired;  // sealed books whose torn-up letter's copy is somewhere out of the pack
    };
}
