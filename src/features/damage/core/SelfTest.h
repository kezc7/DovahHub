#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The in-game self-test's steps, its verdicts and its lines, kept free of the game so they can be
// tested. The run itself (spawning the target, the casts, the overlay probe) is in src/SelfTest.cpp.
namespace dovah::core::selftest
{
    inline constexpr std::string_view kMod = "DovahDamage";

    // DDA-29: try cleanup after a failed step. If cleanup itself fails, finish the run so it can be started again.
    template <class Cleanup, class Finish>
    void RecoverAfterException(bool cleaningUp, bool& active, Cleanup&& cleanup, Finish&& finish)
    {
        if (!cleaningUp) {
            cleanup();
            return;
        }
        active = false;
        finish();
    }

    // DDA-20: which numbers on the skeever belong to a step. Anything near it may hit it too (the 14 Nov rerun:
    // two other actors' shock while the heal step ran). A damage step counts only the player's damage; the heal
    // step counts only the healing path's numbers.
    enum class Source : std::uint8_t
    {
        PlayerDamage,
        OtherDamage,
        Healing,
    };
    [[nodiscard]] constexpr bool CountsFor(bool healStep, Source source) noexcept
    {
        return healStep ? source == Source::Healing : source == Source::PlayerDamage;
    }
    // the same for a drawn number, known only by its text there: a healing number is drawn with a plus sign
    [[nodiscard]] constexpr bool DrawnCountsFor(bool healStep, std::string_view text) noexcept
    {
        return healStep == (!text.empty() && text.front() == '+');
    }

    // in the order they run and are reported
    inline constexpr std::array<std::string_view, 17> kSteps{
        "hit-physical", "hit-fire", "hit-frost", "hit-shock", "hit-poison", "hit-critical", "heal",
        "numbers", "threads",
        "font-pl", "font-tr", "font-zh-CN", "font-ja", "font-ko",
        "api", "settings", "cleanup",
    };

    // the damage kinds the target is hit with, in step order (hit-<kind>)
    inline constexpr std::array<std::string_view, 6> kKinds{ "physical", "fire", "frost", "shock", "poison", "critical" };

    // the languages with a label font of their own, in step order (font-<code>)
    inline constexpr std::array<std::string_view, 5> kFontLanguages{ "pl", "tr", "zh-CN", "ja", "ko" };

    enum class Result : std::uint8_t
    {
        Pass,
        Fail,
        Skip
    };

    [[nodiscard]] std::string_view ResultWord(Result result) noexcept;   // PASS, FAIL, SKIP
    [[nodiscard]] std::string_view ResultJsonWord(Result result) noexcept;  // pass, fail, skip

    // DovahHub's rule for a step id: 1 to 48 letters, digits, '-', '_' or '.'
    [[nodiscard]] bool ValidStepId(std::string_view step) noexcept;
    // DovahHub shows a step's detail up to this many characters
    inline constexpr std::size_t kDetailLimit = 200;
    // one line, single spaces, at most kDetailLimit characters (whole UTF-8 characters)
    [[nodiscard]] std::string CleanDetail(std::string_view detail);

    struct Step
    {
        std::string step;
        Result result{ Result::Skip };
        std::string detail;
    };

    // The run's results, in the shared format:
    //   SELFTEST DovahDamage <step> PASS|FAIL|SKIP <detail>
    //   SELFTEST DovahDamage DONE pass=N fail=N skip=N ms=N
    class Report
    {
    public:
        // Records a step (a second report of the same step is ignored) and returns its line.
        std::string Add(std::string_view step, Result result, std::string_view detail);
        [[nodiscard]] bool Has(std::string_view step) const noexcept;
        // the steps of kSteps not reported yet, in order
        [[nodiscard]] std::vector<std::string_view> Missing() const;
        [[nodiscard]] std::string DoneLine(std::int64_t ms) const;
        [[nodiscard]] const std::vector<Step>& Steps() const noexcept { return _steps; }
        [[nodiscard]] std::uint32_t Count(Result result) const noexcept;

        [[nodiscard]] static std::string Line(const Step& step);
        // for DovahHub's ReportSelfTestStep: {"step":"hit-fire","result":"pass","detail":"..."}
        [[nodiscard]] static std::string Json(const Step& step);

    private:
        std::vector<Step> _steps;
    };

    // what the hook, the queue and the overlay saw of one damage kind's hits on the test target
    struct KindCount
    {
        std::uint32_t hits{};       // the game's health-damage call on the target, from the player
        std::uint32_t queued{};     // numbers queued for the overlay
        std::uint32_t numbers{};    // numbers the overlay was told to draw
        std::uint32_t confirmed{};  // of those, text fields read back from the movie with the number in them
        // the spell's projectile didn't hit the target, so the step sent the spell's hit event and health-damage
        // call itself, as the physical step does (DDA-19)
        bool sent{};
    };

    // shownAs: the colour the number was given ("physical", "fire", "unknown"); expected: what it should be, or
    // empty when any colour will do
    [[nodiscard]] Step HitVerdict(std::string_view kind, const KindCount& count, std::string_view shownAs, std::string_view expected = {});
    // the heal step: health given back to the target, which should come up as a healing number
    [[nodiscard]] Step HealVerdict(const KindCount& count, std::string_view shownAs);
    // The crit step, from the game's last-hit records read during the run. A crit can't be forced, and the
    // test's swing is simulated, so with nothing matched it's a SKIP that says what was seen.
    struct LastHitCount
    {
        std::uint32_t weaponHits{};
        std::uint32_t read{};
        std::uint32_t matched{};
        std::uint32_t critical{};
    };
    [[nodiscard]] Step CritVerdict(const LastHitCount& count);
    // every kind together: the 0.4.2 fault is hits > 0, numbers = 0
    [[nodiscard]] Step NumbersVerdict(const KindCount& total);

    struct FrameCount
    {
        std::uint32_t gameThread{};      // the pump's thread id
        std::uint32_t onGameThread{};    // overlay updates that arrived on it
        std::uint32_t elsewhere{};       // and on other threads
        std::uint32_t drawn{};           // frames the overlay drew, on whichever thread its update came
        std::uint32_t prepared{};        // snapshots the game thread prepared
        std::vector<std::uint32_t> otherThreads;  // the first few other thread ids
    };
    [[nodiscard]] Step ThreadVerdict(const FrameCount& frames);

    // One character's measurement from the overlay's probe: its advance and, when Scaleform's
    // getExactCharBoundaries is there, its ink box.
    struct Glyph
    {
        double width{};
        std::optional<std::array<double, 4>> box;
    };
    struct GlyphProbe
    {
        std::vector<Glyph> inFont;   // each character in the label font
        Glyph missing;               // U+E000, which no label font has
        std::vector<Glyph> noFont;   // each character in a font the movie doesn't have
    };
    // The overlay's answer: "<glyph>;<glyph>;...;<missing>#<glyph>;..." with each glyph "width,x,y,w,h"
    // (x,y,w,h are "-" without getExactCharBoundaries). Empty when it isn't that shape or the count is wrong.
    [[nodiscard]] std::optional<GlyphProbe> ParseGlyphProbe(std::string_view answer, std::size_t characters);

    // the distinct characters of a language's labels (spaces left out), from {"label.x":"text",...}
    [[nodiscard]] std::u32string LabelCharacters(std::string_view labelsJson);
    [[nodiscard]] std::string Utf8(std::u32string_view text);

    [[nodiscard]] Step GlyphVerdict(std::string_view language, std::string_view font, std::u32string_view characters,
                                    std::string_view answer);

    struct ApiCheck
    {
        bool found{};                // DovahDamage_RequestApi(2) answered
        bool actorFound{};           // GetActor knew the target
        std::uint32_t hitsTaken{};   // GetActor: the target's hits taken
        double taken{};              // and damage taken
        std::uint32_t totalsGained{};     // GetTotals: the player's hits dealt, after minus before
        std::uint64_t saveHitsGained{};   // GetSaveTotals, the same in the save's own record
    };
    [[nodiscard]] Step ApiVerdict(const ApiCheck& check, std::uint32_t testHits);

    // DDA-21: the run draws no one into a fight and leaves none. The skeever is made neutral as it's placed, so
    // neither the player's followers nor DovahFollowerControl's assist go after it, and any fight on it is ended
    // as soon as it's seen. A real spell hit still puts the player's side and the skeever in combat for a moment
    // (0.4.13's run), and the game may still read the skeever as hostile to the player: both are logged, not
    // judged. The cleanup then waits, at most kCalmSeconds, for the player and the followers to be out of
    // combat, so the next module's self-test doesn't start in a fight (14 Nov 05:54: DFC's "ready" failed with
    // "the player is in combat").
    inline constexpr double kCalmSeconds = 10.0;
    struct CombatCount
    {
        std::uint32_t fights{};             // fights on the skeever the test found and ended
        std::uint32_t drawnIn{};            // anyone else the test drew into one, each stopped
        // actors already in a fight nearby, one the test didn't start, who turned on the skeever (each stopped):
        // not the test's doing (14 Nov 15:03: 000846DC, hit by 000DC54E before the skeever drew anyone)
        std::uint32_t nearby{};
        bool stillOnSkeever{};              // a fight on it was still there when the wait ended
        bool playerFighting{};              // the player in combat when the wait ended
        std::uint32_t followersFighting{};  // followers in combat when the wait ended
        bool fightingBefore{};              // the player was already in combat when the skeever was placed
        std::int64_t waitedMs{};            // how long the cleanup waited for everyone to be out of combat
    };
    struct CombatPart
    {
        std::string done;                   // for the cleanup's list of what it did; empty when the party isn't calm
        std::vector<std::string> problems;  // each fails the cleanup
        std::string note;                   // said after, without failing it
    };
    [[nodiscard]] CombatPart CombatCleanup(const CombatCount& count);

    // The cleanup's line: its problems first, then what it did, then the notes, then the test's hits left in the
    // save. `full` is all of it, for the log; `shown` leaves out the hits when they'd take it past kDetailLimit,
    // so DovahHub's cut never lands in what matters (0.4.13's second problem was cut off).
    struct CleanupLine
    {
        std::string shown;
        std::string full;
    };
    [[nodiscard]] CleanupLine CleanupDetail(const std::vector<std::string>& problems, const std::vector<std::string>& done,
                                            std::string_view note, std::uint32_t hits);

    // Seconds the run may take before the remaining steps are given up; DovahHub's time-out is 180.
    inline constexpr double kBudgetSeconds = 165.0;
}
