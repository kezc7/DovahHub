#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// DHR-47: the in-game self-test's runner and its lines, in the suite's shared format (DovahSuite PO's
// SELFTEST-CARDS.md). The steps themselves are the plugin's (src/plugin/SelfTest.cpp): this runs them one frame at a
// time, times them out, and writes each result as
//   SELFTEST DovahHeraldry <step> PASS|FAIL|SKIP <detail>
//   SELFTEST DovahHeraldry DONE pass=N fail=N skip=N ms=N
// and, when DovahHub runs it, as ReportSelfTestStep's {"step":"...","result":"pass","detail":"..."}.
namespace dovah::selftest
{
    inline constexpr std::string_view kMod = "DovahHeraldry";
    inline constexpr std::uint32_t    kBudgetMs = 170'000;  // DovahHub gives each mod 180 s, then calls it timed out

    // The steps, in the order they run (the card's list; set and roll, and the shield and its drop, are a line each).
    // The clean-up is last and always runs.
    inline constexpr std::array<std::string_view, 12> kSteps{ "tab", "set", "roll", "textures", "shield", "tabard", "drop", "names", "family", "dragon", "cosave", "cleanup" };

    enum class Result
    {
        Pass,
        Fail,
        Skip
    };
    std::string_view Word(Result);      // PASS, FAIL, SKIP: the log line's
    std::string_view JsonWord(Result);  // pass, fail, skip: ReportSelfTestStep's

    struct Outcome
    {
        Result      result;
        std::string detail;
    };

    // One line each: a newline in the detail becomes a space, and an empty detail leaves no trailing space.
    std::string Line(std::string_view a_step, Result a_result, std::string_view a_detail);
    std::string StepJson(std::string_view a_step, Result a_result, std::string_view a_detail);

    struct Tally
    {
        int  pass = 0, fail = 0, skip = 0;
        void Add(Result a_result);
    };
    std::string DoneLine(const Tally& a_tally, std::uint64_t a_ms);

    // DHR-61: the drop step's look at the dropped shield where it lies, before any sweep: a_hasFace when its own 3D has
    // the shape ShieldFace, a_shown that shape's diffuse ("" for none), a_want the player's painted arms (nullopt when
    // not drawn). nullopt when it shows them, compared as the game compares paths (any case, either slash); otherwise
    // why not, for the FAIL line.
    std::optional<std::string> GroundFace(bool a_hasFace, std::string_view a_shown, const std::optional<std::string>& a_want);

    // DHR-63: the tab step when DovahHub isn't installed. DovahHeraldry is a DovahHub add-on, so with no DovahHub there
    // is no tab to open: a SKIP that says what still runs, or a FAIL when the one-time notice was never shown in game.
    Outcome WithoutHub(bool a_noticeShown);

    // A step is polled once a frame with the milliseconds since it began, until it gives its outcome. One still going
    // after its time is a FAIL "timed out"; one that throws is a FAIL with what it threw. Once the run is out of time
    // or stopped, every step left is a SKIP, except one marked always (the clean-up), which still runs.
    struct Step
    {
        std::string                                          name;
        std::uint32_t                                        timeoutMs = 10'000;
        std::function<std::optional<Outcome>(std::uint32_t)> poll;
        bool                                                 always = false;
    };

    struct Sinks
    {
        std::function<void(const std::string&)> line;  // each line, for the mod's log
        std::function<void(const std::string&)> step;  // each step's JSON, for DovahHub when it runs the test (may be empty)
    };

    class Run
    {
    public:
        Run(std::vector<Step> a_steps, Sinks a_sinks, std::uint32_t a_budgetMs = kBudgetMs);

        // Once a frame, with the time now in milliseconds. True while there is more to do; the tick that finds
        // nothing left writes the DONE line and returns false.
        bool Tick(std::uint64_t a_nowMs);

        // Cut short: the steps left are a SKIP with this reason, except the always ones
        void Stop(std::string_view a_why);

        bool         Done() const { return _done; }
        const Tally& Totals() const { return _tally; }

    private:
        void Report(const std::string& a_step, Result a_result, std::string_view a_detail);

        std::vector<Step>            _steps;
        Sinks                        _sinks;
        std::uint32_t                _budget;
        std::size_t                  _at = 0;
        std::optional<std::uint64_t> _start;
        std::uint64_t                _stepStart = 0;
        std::string                  _stopped;
        bool                         _done = false;
        Tally                        _tally;
    };

    // The INI's text with bSelfTest=1 turned to 0 and everything else as it was: the flag starts one run, then sets
    // itself off (TEAM-RULES). The text is unchanged when the flag isn't on.
    std::string FlagOff(std::string_view a_ini);

    // A DDS file's width and height from its header, or nullopt when it isn't one
    std::optional<std::pair<std::uint32_t, std::uint32_t>> DdsSize(std::span<const std::uint8_t> a_bytes);
}
