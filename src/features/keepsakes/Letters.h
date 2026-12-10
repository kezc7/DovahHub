#pragma once

#include <string>
#include <vector>

#include "core/Wall.h"

// Letters in the game (DKS-12 to DKS-14). What prompts one (DovahHub's story events: a wedding, a child, a home, a
// milestone; deaths and the game's family records; thirty days from the spouse; a friend's rank rising; becoming Thane;
// wanted posters), the queue and its limits (core/Mail), and their delivery by the game's courier, reading and archive.
namespace keepsakes::letters
{
    // SKSEPlugin_Load: the co-save records (MAIL, MLWT); kDataLoaded: the listeners
    void Register();
    void Install();

    // DHUB-217: DovahHub's story message (kMsgStoryEvent's JSON), told in-process by DovahHub. Any thread.
    void StoryEvent(std::string a_json);

    // game thread: a line for Chronicle's /keepsakes letters
    std::string Report();

    // ---- the self-test (DKS-23), game thread. Its letters are put back with the rest of the records when it ends. ----

    // the Jarl of a_hold's Thane letter, queued as the trigger queues it; its id, or 0 with a_why
    std::uint32_t QueueThaneForTest(std::string_view a_hold, std::string& a_why);

    struct TestBook
    {
        std::uint32_t letter = 0, book = 0;
        RE::FormID    form = 0;  // the book's form
        std::string   why;       // when it couldn't be handed over
    };
    // the letter sealed in a free book and put straight into the player's pack, as when no courier script is found (the
    // courier's walk is the shortcut)
    TestBook HandOverForTest(std::uint32_t a_letter);
    // "" when the book is in the pack, named as its letter, and its note's text is ready and filled; else what isn't
    std::string CheckBook(const TestBook& a_book);
    // the player has opened it (the reader told the letters)
    bool WasRead(std::uint32_t a_letter);
    // opened as the inventory opens a book (equipped), or with a_direct through the reader's own entry; "" or why not
    std::string OpenForTest(const TestBook& a_book, bool a_direct);

    // a letter of thanks to a_actor (a test person), as the page's "Write a letter" makes one, without the paper, ink or
    // postage; its id, or 0 with a_why
    std::uint32_t WriteForTest(RE::Actor* a_actor, std::string_view a_text, std::string& a_why);
    // the self-test's shortcut, logged as one: the days on the road skipped, delivered now as on its day; "" when it was
    // delivered, else what happened
    std::string DeliverNowForTest(std::uint32_t a_outgoing);
    // the answer queued for that letter, or 0
    std::uint32_t AnswerForTest(std::uint32_t a_outgoing);

    // the open guess about becoming Thane: each stage, the hold it picks, and the Jarl's letter's body for it
    struct ThaneGuess
    {
        std::uint16_t stage;
        std::string   hold, holdName, body;
    };
    std::vector<ThaneGuess> ThaneForTest();

    // ---- DKS-24's correspondence, for the self-test ----
    bool AtDeskForTest();
    // an invitation to a_actor, to the home the player stands in, sent as the tab sends it (no paper or postage taken)
    std::uint32_t InviteForTest(RE::Actor* a_actor, std::string_view a_text, std::string& a_why);
    std::string StateForTest(std::uint32_t a_outgoing);  // "on its way", "delivered", "returned" ("sealed" only from an old save)
    struct TestAnswer
    {
        std::string trigger, about, aboutLine, body;
    };
    TestAnswer  AnswerTextForTest(std::uint32_t a_letter);
    // the visit's day brought forward to now (logged as a shortcut) and the player counted as home: "" when they came
    std::string VisitNowForTest(std::uint32_t a_outgoing);
    std::string EndVisitForTest(std::uint32_t a_outgoing);  // as if the player left: "" when they went
    bool        GuestWandersForTest(RE::FormID a_guest);       // on the game's sandbox package now (DKS-25)

    // ---- DKS-70, for the self-test: every letter comes by courier ----
    void          TrySendForTest();  // the timer's send, now
    bool          SentForTest(std::uint32_t a_letter);
    std::uint32_t QueueAnswerForTest(std::string& a_why);  // a waiting answer (outside the limits)
}
