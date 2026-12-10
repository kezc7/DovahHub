#include <algorithm>
#include <format>
#include <stdexcept>
#include <string>
#include <vector>

#include "Harness.h"
#include "core/Settings.h"
#include "core/SelfTest.h"

using namespace dovah;
using namespace dovah::selftest;

namespace
{
    // a run whose lines and step JSON are kept
    struct Kept
    {
        std::vector<std::string> lines, steps;
        Sinks                    Sinks_()
        {
            return { [this](const std::string& a_line) { lines.push_back(a_line); }, [this](const std::string& a_json) { steps.push_back(a_json); } };
        }
    };

    Step Done(std::string a_name, Result a_result, std::string a_detail = "")
    {
        return { std::move(a_name), 1000, [a_result, a_detail](std::uint32_t) { return std::optional(Outcome{ a_result, a_detail }); } };
    }
}

TEST("self-test: the step list is the card's, in order, the clean-up last")
{
    CHECK(kSteps.front() == "tab");
    CHECK(kSteps.back() == "cleanup");
    const std::vector<std::string_view> order(kSteps.begin(), kSteps.end());
    const auto at = [&](std::string_view a_name) { return std::ranges::find(order, a_name) - order.begin(); };
    // set before roll, roll before the textures it draws, the shield before its drop, the co-save after every change
    CHECK(at("set") < at("roll") && at("roll") < at("textures") && at("shield") < at("tabard") && at("tabard") < at("drop"));
    CHECK(at("cosave") == static_cast<std::ptrdiff_t>(order.size()) - 2);
    for (const auto name : kSteps) {
        CHECK(!name.empty() && name.find(' ') == std::string_view::npos && name != "DONE");
        CHECK(std::ranges::count(order, name) == 1);
    }
}

TEST("self-test: a dropped shield passes only when its own face shows the player's painted arms (DHR-61)")
{
    const std::optional<std::string> mine = "textures\\DovahHeraldry\\arms\\290ae277ec2fd6c1-1024.dds";
    // the game's own spelling of the same path: any case, either slash
    CHECK(!GroundFace(true, "Textures/dovahheraldry/ARMS/290ae277ec2fd6c1-1024.dds", mine));
    CHECK(!GroundFace(true, *mine, mine));
    // the 14 Nov run: it lay showing its plain face, which must fail, naming what it showed and what it should
    const auto plain = GroundFace(true, "textures\\DovahHeraldry\\shield.dds", mine);
    CHECK(plain && plain->find("showing textures\\DovahHeraldry\\shield.dds") != std::string::npos && plain->find(*mine) != std::string::npos);
    // another wearer's arms (the test actor's) aren't the player's
    CHECK(GroundFace(true, "textures\\DovahHeraldry\\arms\\4ef50073073fab08-1024.dds", mine).has_value());
    // no texture, no face shape, or the player's arms not drawn: each a FAIL saying so
    const auto none = GroundFace(true, "", mine);
    CHECK(none && none->find("showing no texture") != std::string::npos);
    const auto noFace = GroundFace(false, "", mine);
    CHECK(noFace && noFace->find("no shape \"ShieldFace\"") != std::string::npos);
    const auto undrawn = GroundFace(true, *mine, std::nullopt);
    CHECK(undrawn && undrawn->find("isn't drawn") != std::string::npos);
}

TEST("self-test: lines in the shared format")
{
    CHECK(Line("tab", Result::Pass, "the page asked for its state") == "SELFTEST DovahHeraldry tab PASS the page asked for its state");
    CHECK(Line("drop", Result::Fail, "it didn't fall\r\nat all") == "SELFTEST DovahHeraldry drop FAIL it didn't fall  at all");
    CHECK(Line("shield", Result::Skip, "") == "SELFTEST DovahHeraldry shield SKIP");
    CHECK(StepJson("names", Result::Pass, "named in \"de\"") == R"({"step":"names","result":"pass","detail":"named in \"de\""})");
    CHECK(StepJson("tab", Result::Skip, "a\nb") == R"({"step":"tab","result":"skip","detail":"a b"})");
    Tally t;
    t.Add(Result::Pass);
    t.Add(Result::Pass);
    t.Add(Result::Fail);
    t.Add(Result::Skip);
    CHECK(DoneLine(t, 4210) == "SELFTEST DovahHeraldry DONE pass=2 fail=1 skip=1 ms=4210");
}

TEST("self-test: a run reports each step once, in order, then DONE")
{
    Kept k;
    Run  run({ Done("a", Result::Pass, "fine"), Done("b", Result::Skip, "not here"), Done("c", Result::Fail, "broken") }, k.Sinks_());
    std::uint64_t now = 1000;
    int           ticks = 0;
    while (run.Tick(now) && ticks < 20) {
        now += 16;
        ++ticks;
    }
    CHECK(run.Done());
    CHECK(k.lines.size() == 4);
    CHECK(k.lines[0] == "SELFTEST DovahHeraldry a PASS fine");
    CHECK(k.lines[1] == "SELFTEST DovahHeraldry b SKIP not here");
    CHECK(k.lines[2] == "SELFTEST DovahHeraldry c FAIL broken");
    CHECK(k.lines[3] == std::format("SELFTEST DovahHeraldry DONE pass=1 fail=1 skip=1 ms={}", now - 1000));
    CHECK(k.steps.size() == 3 && k.steps[1] == R"({"step":"b","result":"skip","detail":"not here"})");
    CHECK(!run.Tick(now + 100) && k.lines.size() == 4);  // nothing more once done
}

TEST("self-test: a step waits across frames, and times out")
{
    Kept k;
    int  polls = 0;
    Step slow{ "slow", 500, [&](std::uint32_t a_ms) -> std::optional<Outcome> {
                  ++polls;
                  return a_ms >= 200 ? std::optional(Outcome{ Result::Pass, "ready" }) : std::nullopt;
              } };
    Step stuck{ "stuck", 300, [](std::uint32_t) -> std::optional<Outcome> { return std::nullopt; } };
    Run  run({ slow, stuck }, k.Sinks_());
    for (std::uint64_t now = 0; run.Tick(now) && now < 5000; now += 50) {}
    CHECK(polls >= 4);
    CHECK(k.lines.size() == 3);
    CHECK(k.lines[0] == "SELFTEST DovahHeraldry slow PASS ready");
    CHECK(k.lines[1] == "SELFTEST DovahHeraldry stuck FAIL timed out after 1 s");
}

TEST("self-test: a throw is a FAIL, and the run goes on")
{
    Kept k;
    Step bad{ "bad", 1000, [](std::uint32_t) -> std::optional<Outcome> { throw std::runtime_error("no form"); } };
    Run  run({ bad, Done("next", Result::Pass) }, k.Sinks_());
    for (std::uint64_t now = 0; run.Tick(now) && now < 1000; now += 16) {}
    CHECK(k.lines.size() == 3 && k.lines[0] == "SELFTEST DovahHeraldry bad FAIL threw: no form" && k.lines[1] == "SELFTEST DovahHeraldry next PASS");
}

TEST("self-test: out of time or stopped, the rest is SKIP but the clean-up still runs")
{
    {
        Kept k;
        Step wait{ "wait", 100'000, [](std::uint32_t) -> std::optional<Outcome> { return std::nullopt; } };
        Step clean = Done("cleanup", Result::Pass, "put back");
        clean.always = true;
        Run run({ wait, Done("later", Result::Pass), clean }, k.Sinks_(), 1000);
        for (std::uint64_t now = 0; run.Tick(now) && now < 10'000; now += 100) {}
        CHECK(k.lines.size() == 4);
        CHECK(k.lines[0] == "SELFTEST DovahHeraldry wait SKIP out of time");
        CHECK(k.lines[1] == "SELFTEST DovahHeraldry later SKIP out of time");
        CHECK(k.lines[2] == "SELFTEST DovahHeraldry cleanup PASS put back");
        CHECK(run.Totals().pass == 1 && run.Totals().skip == 2 && run.Totals().fail == 0);
    }
    {
        Kept k;
        Step clean = Done("cleanup", Result::Pass);
        clean.always = true;
        Run run({ Done("a", Result::Pass), Done("b", Result::Pass), clean }, k.Sinks_());
        run.Tick(0);  // a
        run.Stop("another save was loaded");
        for (std::uint64_t now = 16; run.Tick(now) && now < 1000; now += 16) {}
        CHECK(k.lines.size() == 4 && k.lines[1] == "SELFTEST DovahHeraldry b SKIP another save was loaded" && k.lines[2] == "SELFTEST DovahHeraldry cleanup PASS");
    }
    {
        // no DovahHub: only the log gets lines
        std::vector<std::string> lines;
        Run                      run({ Done("a", Result::Pass) }, { [&](const std::string& a_line) { lines.push_back(a_line); }, {} });
        for (std::uint64_t now = 0; run.Tick(now) && now < 1000; now += 16) {}
        CHECK(lines.size() == 2);
    }
}

TEST("self-test: the DDS header's size")
{
    std::vector<std::uint8_t> dds(128, 0);
    dds[0] = 'D', dds[1] = 'D', dds[2] = 'S', dds[3] = ' ';
    dds[4] = 124;
    dds[12] = 0x00, dds[13] = 0x02;  // height 512
    dds[16] = 0x00, dds[17] = 0x04;  // width 1024
    const auto size = DdsSize(dds);
    CHECK(size && size->first == 1024 && size->second == 512);
    dds[0] = 'P';
    CHECK(!DdsSize(dds));
    CHECK(!DdsSize(std::vector<std::uint8_t>(8, 0)));
}

TEST("self-test: the flag sets itself off, and leaves the rest of the INI as it was")
{
    const std::string ini = "[General]\r\nsLanguage=de\r\n\r\n[Debug]\r\n; run it once\r\nbSelfTest=1\r\n";
    CHECK(FlagOff(ini) == "[General]\r\nsLanguage=de\r\n\r\n[Debug]\r\n; run it once\r\nbSelfTest=0\r\n");
    CHECK(FlagOff("bSelfTest = 1\n") == "bSelfTest = 0\n");
    CHECK(FlagOff("bSelfTest=1") == "bSelfTest=0");
    CHECK(FlagOff("bSelfTest=0\r\n") == "bSelfTest=0\r\n");
    CHECK(FlagOff("; bSelfTest=1 is how to start it\r\n") == "; bSelfTest=1 is how to start it\r\n");
    CHECK(FlagOff("bSelfTestOther=1\r\n") == "bSelfTestOther=1\r\n");
    CHECK(!Settings::FromIni(FlagOff(ini)).selfTest && Settings::FromIni(FlagOff(ini)).language == "de");
}

TEST("self-test: the INI flag, off unless set, kept when settings are written")
{
    CHECK(!Settings{}.selfTest);
    CHECK(!Settings::FromIni("[General]\r\nsLanguage=de\r\n").selfTest);
    CHECK(Settings::FromIni("[Debug]\r\nbSelfTest=1\r\n").selfTest);
    CHECK(!Settings::FromIni("[Debug]\r\nbSelfTest=yes\r\n").selfTest);
    Settings s;
    s.selfTest = true;
    CHECK(Settings::FromIni(s.ToIni()).selfTest);
    CHECK(s.ToIni().find("[Debug]\r\n") != std::string::npos);
    s.selfTest = false;
    CHECK(!Settings::FromIni(s.ToIni()).selfTest);
}
