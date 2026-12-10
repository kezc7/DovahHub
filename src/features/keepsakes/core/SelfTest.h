#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The in-game self-test's steps and its report (DKS-23, the suite's SELFTEST-CARDS.md). Pure: the plugin's SelfTest.cpp
// runs the steps in the game and hands each result here, which words it in the suite's shared format:
//   SELFTEST <mod> <step> PASS|FAIL|SKIP <detail>
//   SELFTEST <mod> DONE pass=N fail=N skip=N ms=N
// and as the JSON DovahHub's ReportSelfTestStep takes: {"step":"...","result":"pass"|"fail"|"skip","detail":"..."}.
namespace keepsakes::selftest
{
    inline constexpr std::string_view kMod = "keepsakes";  // the module id, as DovahHub knows it

    enum class Result : std::uint8_t
    {
        Pass,
        Fail,
        Skip,  // the step can't run here (a feature switched off, no book free): not a failure
    };

    std::string_view Word(Result a_result);  // "PASS", for the log line
    std::string_view Json(Result a_result);  // "pass", for DovahHub

    struct Step
    {
        std::string_view id;    // the <step> of the line
        std::string_view what;  // what it checks, for the log's first line and the docs
    };

    // in the order they run; cleanup is always last and always runs
    inline constexpr std::array<Step, 9> kSteps{ {
        { "trophy", "a test trophy mounted on a test mount, its parts in the world" },
        { "poster", "a bounty of 1000 raises a poster, hung with the portrait or the silhouette; the bounty put back, the poster taken down" },
        { "letter-open", "a letter delivered and opened: a real note, readable" },
        { "letter-write", "a letter written to a test person, delivered by a logged shortcut, and the answer back" },
        { "correspondence", "an invitation sealed and sent with the courier, answered about what it said, and the guest's visit, wandering (DKS-24, DKS-70)" },
        { "courier", "a waiting letter goes out with the courier, at home too: no mailbox keeps it back (DKS-70)" },
        { "noticed", "a person beside the test trophy turns to it and remarks on it (DKS-25)" },
        { "guesses", "what the open guesses pick: the Thane stages and the hold each Thane letter names" },
        { "cleanup", "everything the run made is gone, and Keepsakes' records are as they were" },
    } };

    // a step's place in kSteps, or kSteps.size()
    std::size_t IndexOf(std::string_view a_step);

    // a detail as one short line: newlines and tabs to spaces, runs of spaces to one, trimmed, at most 200 bytes with
    // "..." (DovahHub keeps 200 characters; cut on a whole UTF-8 character)
    std::string Detail(std::string_view a_text);

    std::string Line(std::string_view a_step, Result a_result, std::string_view a_detail);
    std::string DoneLine(std::uint32_t a_pass, std::uint32_t a_fail, std::uint32_t a_skip, std::uint64_t a_ms);
    std::string StepJson(std::string_view a_step, Result a_result, std::string_view a_detail);

    // a {0}, {1}... left unfilled in a text the player would read
    bool HasPlaceholder(std::string_view a_text);

    // DovahHub's runJson: {"runId":"20261112-101500","lang":"en","host":"...","hubOpen":true}; "" (or false) for a field
    // it doesn't have, and keys it doesn't know are ignored
    struct RunInfo
    {
        std::string runId, lang;
        bool        hubOpen = false;
    };
    RunInfo ParseRun(std::string_view a_json);

    // One run: each step's result in, its line out; the tally for the DONE line
    class Report
    {
    public:
        struct Entry
        {
            std::string step;
            Result      result;
            std::string detail;
        };

        // the line to log (and the entry kept); a step reported twice keeps both
        std::string Add(std::string_view a_step, Result a_result, std::string_view a_detail);

        std::uint32_t Count(Result a_result) const;
        std::string   Done(std::uint64_t a_ms) const { return DoneLine(Count(Result::Pass), Count(Result::Fail), Count(Result::Skip), a_ms); }
        const std::vector<Entry>& Entries() const { return _entries; }
        bool                      Has(std::string_view a_step) const;

    private:
        std::vector<Entry> _entries;
    };
}
