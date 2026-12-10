#pragma once
// DMN-29: DovahMenu's in-game self-test, the parts that need no game: the step list, the verdict on one
// mod's launch, and the lines in the suite's shared format:
//   SELFTEST DovahMenu <step> PASS|FAIL|SKIP <detail>
//   SELFTEST DovahMenu DONE pass=N fail=N skip=N ms=N
// The plugin (src/plugin/SelfTest.cpp) drives the game and feeds what it saw into these.

#include "features/menu/core/Catalog.h"
#include "features/menu/core/OpenCheck.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace DovahMenu::Core::SelfTest
{
    enum class Result
    {
        Pass,
        Fail,
        Skip,
    };

    const char* Word(Result a_result);      // "PASS", "FAIL", "SKIP"
    const char* JsonWord(Result a_result);  // "pass", "fail", "skip" (DovahHub's stepJson)

    // DovahHub's step names: 1 to 48 of A-Z a-z 0-9 . _ -. Anything else becomes '_', longer is cut, and an
    // empty one is "_".
    inline constexpr std::size_t kStepMax = 48;
    std::string StepName(std::string_view a_text);
    // A detail is one line: line breaks and control characters become spaces, at most 200 characters (DovahHub's).
    inline constexpr std::size_t kDetailMax = 200;
    std::string OneLine(std::string_view a_text);

    struct Step
    {
        std::string name;
        Result result = Result::Pass;
        std::string detail;
    };

    class Report
    {
    public:
        explicit Report(std::string a_mod = "DovahMenu") : m_mod(std::move(a_mod)) {}

        // Records a step and returns its log line.
        std::string Add(std::string_view a_step, Result a_result, std::string_view a_detail);
        // The closing line, with the counts so far.
        std::string Done(std::uint64_t a_ms) const;
        // {"step":"...","result":"pass","detail":"..."} for DovahHub's ReportSelfTestStep.
        static std::string StepJson(const Step& a_step);

        const std::vector<Step>& Steps() const { return m_steps; }
        int Count(Result a_result) const;

    private:
        std::string m_mod;
        std::vector<Step> m_steps;
    };

    // ---- the step list ----------------------------------------------------------------------

    struct PlanOptions
    {
        bool hostedByDovahHub = false;  // DovahHub's Diagnostics started the run
        // DMN-34: built-in route entries that aren't listed (Catalog's RouteAbsences): a launch.<id> SKIP each,
        // with the reason, so a run without the mod still says why its screens weren't opened.
        std::vector<std::pair<std::string, std::string>> absent;
        // DMN-35: not empty, the hotkey step is a SKIP with this reason (DovahMenu's input hook isn't installed).
        std::string hotkeySkip;
    };

    struct PlannedStep
    {
        std::string name;     // "open", "launch.<id>", "close", "pad"
        std::string entryId;  // the mod a launch step opens
        std::string skip;     // not empty: the step is a SKIP with this reason, decided up front
    };

    // open, then launch.<id> for each listed mod in list order, then hotkey (DMN-35), close and pad. DovahHub's own entry
    // is a SKIP when DovahHub runs the test (its runner is on screen and its own test opens its window).
    std::vector<PlannedStep> Plan(const std::vector<Entry>& a_listed, const PlanOptions& a_options);

    // ---- one mod's launch -------------------------------------------------------------------

    // What the plugin saw while opening one mod from DovahMenu and closing it again.
    struct ModRun
    {
        OpenMethod method = OpenMethod::None;
        std::string relay;         // the chord pressed for a relay ("Shift+B"), "" otherwise
        bool answered = false;     // the launcher answered before the step gave up waiting
        bool accepted = false;     // the launcher's answer: the callback ran, the key went, the view changed
        std::string code;          // its code: "launch.accepted", "launch.relay", "error.timeout", ...
        std::string opened;        // the menu that came up in front of the game, "" for none
        int openedMs = -1;         // after the launcher's answer
        int waitedMs = 0;          // how long the step watched for a menu
        std::string closedBy;      // "Esc", "Esc twice", "toggling it again"; "" when nothing needed closing
        std::string stillOpen;     // a menu still in front of the game when the step stopped
        int backMs = -1;           // the game had its input back this long after closing; -1 = it did not
        std::vector<std::string> closedStrays;  // menus the step closed itself: open after it, not before, not the mod's
        // DMN-34: the launcher checked the screen itself (a HUD view, or an overlay such as Devotion's Book of Days),
        // so no menu is expected; it's closed the same way it was checked.
        bool checkedByLauncher = false;
        std::string why;           // DMN-36: why the launch failed, as the launcher logged it
    };

    struct Verdict
    {
        Result result = Result::Fail;
        std::string detail;
    };

    // ---- DMN-35: the hotkey step ---------------------------------------------------------------
    // F13: a key the game doesn't use and no mod in the suite's test list binds, so pressing it is harmless.
    inline constexpr std::uint32_t kTestKey = 0x64;

    // The step picks a hotkey on kTestKey as the player would from the Hotkeys section: DovahMenu closes, then
    // the key goes into the game's input. A listener on the game's input dispatcher, like any mod's, says
    // whether it arrived and what was in front of the game then.
    struct KeyRun
    {
        bool started = false;   // DovahMenu took the request (it was open and not busy)
        bool answered = false;  // the press finished, or said why not
        bool sent = false;      // its key-down and key-up went to the game
        std::string detail;     // the press's own words
        bool seen = false;      // the listener got the key-down
        std::string inFront;    // a menu in front of the game when it did, "" for none
        int seenMs = -1;        // after DovahMenu started closing
        int waitedMs = 0;
    };
    Verdict JudgeKey(const KeyRun& a_run);

    // PASS when the launch was accepted, a menu opened (or, for a HUD view, the view changed), it closed,
    // and the game had its input back. Otherwise FAIL, saying which of those did not happen.
    Verdict Judge(const ModRun& a_run);

    // ---- closing what the launch opened (DMN-32) -------------------------------------------

    // Some mods close on a delay after Esc (Sanguine's Trade's ledger took 2.2 s on 14 Nov), so the step waits
    // this long for the game to be clear before it thinks about a second Esc.
    inline constexpr int kCloseWaitMs = 5000;

    // Whether the step may press Esc again: only once more, and only while the menu the launch opened is still
    // open. A second Esc after that menu has gone opens the game's Journal (pause) menu instead.
    bool PressEscAgain(int a_escPresses, std::string_view a_opened, const OpenCheck::Seen& a_now);

    // Menus open now that weren't open before the launch, apart from the mod's own (a_opened), the ones that come
    // and go (OpenCheck::Ignored) and other UI frameworks' focus menus, which only their own mod may close.
    // The step closes these itself through the game's UI message queue, never with a key.
    std::vector<std::string> Strays(const std::vector<std::string>& a_before, const std::vector<std::string>& a_now, std::string_view a_opened);

    // A run must end within DovahHub's 180 s. No launch starts after this long (one can take up to about
    // 40 s when nothing answers, the mod closes slowly and Esc has to be pressed twice); later ones are a SKIP.
    inline constexpr int kBudgetMs = 130000;
}
