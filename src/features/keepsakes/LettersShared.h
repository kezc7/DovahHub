#pragma once

#include <atomic>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "api/DovahHub_API.h"
#include "core/Json.h"
#include "core/Mail.h"
#include "core/Outbox.h"
#include "core/Senders.h"
#include "core/Writers.h"

// Letters inside the plugin (DKS-24 split Letters.cpp along its seams). Only the letters' own files include this:
//   Letters.cpp         what prompts a letter (story events, deaths, Thane, posters, the days), the timer, Install
//   LettersPeople.cpp   who can write and who they are (DovahHub's People, the game's own facts)
//   LettersStore.cpp    the records: the queue, the player's own letters, what the triggers watch, the co-save
//   LettersPost.cpp     delivery: the pooled books, the courier, and posting the player's sealed letters
//   LettersReading.cpp  reading: a letter opened, the tab's rows, People's section
//   LettersWriting.cpp  writing: the page's requests, the desk, delivery of the player's letters and the answers
//   LettersMailboxes.cpp  the mailboxes taken down from older saves (DKS-70: letters come by courier)
//   LettersVisits.cpp   an invitation's visit (DKS-24)
// Everything here is game thread unless it says otherwise.
namespace keepsakes::letters::detail
{
    // ---- records (LettersStore.cpp) ----
    inline constexpr std::uint32_t kRecord = 'MAIL';
    inline constexpr std::uint32_t kWatchRecord = 'MLWT';
    inline constexpr std::uint32_t kWatchVersion = 1;
    inline constexpr std::uint32_t kOutboxRecord = 'OUTB';  // DKS-22: the player's own letters

    // the vanilla things a letter is written with (Skyrim.esm), and gold
    inline constexpr RE::FormID kQuill = 0x04C3C8;    // Quill01
    inline constexpr RE::FormID kInkwell = 0x04C3C6;  // Inkwell01
    inline constexpr RE::FormID kPaper = 0x033761;    // PaperRoll
    inline constexpr RE::FormID kGold = 0x00000F;     // Gold001
    inline constexpr double     kAwayDays = 30.0;
    // DKS-24: what makes a desk (an inkwell set down, or a noble's writing desk, within reach), and who takes letters
    inline constexpr RE::FormID kNobleDesk1 = 0x0D70EC;  // NobleDesk01 (STAT)
    inline constexpr RE::FormID kNobleDesk2 = 0x0D70ED;  // NobleDesk02 (STAT)
    inline constexpr float      kDeskReach = 250.0f;
    inline constexpr RE::FormID kInnkeepers = 0x05091B;  // JobInnkeeperFaction

    extern mail::Mail   g_mail;    // the letters to the player
    extern mail::Outbox g_outbox;  // the letters the player wrote (DKS-22)

    // what the triggers watch between days: the spouse and children, when the player was last with the spouse, and
    // everyone's rank yesterday
    struct Watch
    {
        std::string                         spouse;
        std::vector<std::string>            children;
        double                              together = -1;
        double                              snapshot = -1;  // the game day of the last rank snapshot
        std::map<std::string, std::int32_t> ranks;
    };
    extern Watch             g_watch;
    extern std::atomic<bool> g_ready;  // a save is loaded and its records read; any thread

    void Log(const mail::Letter& a_letter, std::string_view a_what);
    void Queue(mail::Letter a_letter);
    void RegisterRecords();  // SKSEPlugin_Load: MAIL, MLWT, OUTB

    // ---- people (LettersPeople.cpp) ----
    RE::Actor*                        ActorOf(std::string_view a_key);
    mail::Being                       BeingOf(RE::Actor* a_actor);
    std::string                       CannotWrite(std::string_view a_key);
    void                              AddThreads(json::Value& a_page);  // DKS-55 (LettersReading)
    const DOVAHHUB_API::DovahHubApi1* People();
    std::vector<json::Value>          Met();
    std::vector<json::Value>          Friends(std::size_t a_count, std::string_view a_not = {}, std::string_view a_hold = {});
    // DKS-71: up to a_count writers among the people the player has met with at least a_minRank (in hold a_hold if
    // given, never a_not), spread across them by mail::PickWriters from a_seed (src/core/Writers.h)
    std::vector<json::Value> Writers(std::size_t a_count, double a_minRank, std::string_view a_seed, std::string_view a_not = {},
        std::string_view a_hold = {});
    std::uint32_t                     Variant(std::string_view a_key);
    bool                              Near(const RE::TESObjectREFR* a_one, const RE::TESObjectREFR* a_other, float a_reach);
    bool                              Rough(std::string_view a_key);
    mail::Letter                      From(const json::Value& a_person, mail::Trigger a_trigger, mail::Voice a_voice, std::string a_key);
    std::string                       PlayerName();
    std::int32_t                      RankOf(std::string_view a_key);  // People's game rank, 0 when unknown (LettersWriting.cpp)
    bool                              SetRank(RE::Actor* a_actor, std::int32_t a_rank);

    // ---- what prompts a letter (Letters.cpp) ----
    mail::Letter ThaneLetter(std::string_view a_hold);

    // ---- delivery (LettersPost.cpp) ----
    std::vector<std::uint32_t> BooksInPack();
    void                       NameBook(std::uint32_t a_book, const mail::Letter* a_letter);
    void                       NameBook(const mail::Letter& a_letter);
    void                       NameBooks();  // the letters' and the sealed letters'
    void                       TrySend();
    std::vector<std::uint32_t> SealedInPack();  // the sealed books the player carries (DKS-24)
    void                       NameSealedBooks();
    std::size_t                PostSealed(std::string_view a_by);  // DKS-70: every sealed letter an older save kept goes on the road
    bool                       SendOne();
    void                       InstallSealedWatch();  // DKS-27: a sealed book leaving the pack, or coming back (kDataLoaded)
    void                       FindAwayBooks();       // after a load: which sealed letters' books aren't in the pack
    bool                       BookAway(std::uint32_t a_book);

    // ---- reading (LettersReading.cpp) ----
    std::string DateWords(double a_days);
    void        Read(std::uint32_t a_book);
    json::Value Items();
    json::Value PeopleRows(const json::Value& a_payload);

    // ---- writing (LettersWriting.cpp) ----
    std::string                HoldKeyOf(std::string_view a_hold);
    std::optional<std::string> WriteOptions(const json::Value& a_payload);
    std::optional<std::string> WriteLetter(const json::Value& a_payload);
    void                       DeliverOne(mail::Outgoing* o, double now);
    void                       Deliver();
    bool                       AtDesk();
    struct Home
    {
        std::string name, cells;  // cells: FormKeys, ";" between
    };
    std::vector<Home> Homes();  // DovahHub's owned homes

    // ---- mailboxes (LettersMailboxes.cpp) ----
    void RegisterMailboxes();  // SKSEPlugin_Load: an older save's MLBX read and dropped; its mailboxes taken down on load
    void InstallMailboxes();   // kDataLoaded (nothing now)

    // ---- visits (LettersVisits.cpp) ----
    void Visits(std::optional<bool> a_home = std::nullopt);  // a_home: the self-test says whether the player counts as home
    void EndVisitsOnLoad();
}
