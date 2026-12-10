#include "Harness.h"

#include <set>
#include <string>

#include "core/Json.h"
#include "core/Mail.h"
#include "core/SelfTest.h"

using namespace keepsakes;
using namespace keepsakes::selftest;

TEST("self-test: the steps, in the card's order, cleanup last")
{
    CHECK(kSteps.size() == 9);
    CHECK(kSteps[0].id == "trophy");
    CHECK(kSteps[1].id == "poster");
    CHECK(kSteps[2].id == "letter-open");
    CHECK(kSteps[3].id == "letter-write");
    CHECK(kSteps[4].id == "correspondence");
    CHECK(kSteps[5].id == "courier");  // DKS-70: in place of the home mailbox and the sealed letter dropped
    CHECK(kSteps[6].id == "noticed");
    CHECK(kSteps[7].id == "guesses");
    CHECK(kSteps.back().id == "cleanup");
    std::set<std::string_view> ids;
    for (const auto& s : kSteps) {
        ids.insert(s.id);
        CHECK(!s.what.empty());
        CHECK(s.id.find(' ') == std::string_view::npos);  // one word in the line
        // DovahHub's step names: 1 to 48 of letters, digits, '-', '_' and '.'
        CHECK(!s.id.empty() && s.id.size() <= 48);
        for (const char c : s.id) CHECK((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.');
    }
    CHECK(ids.size() == kSteps.size());
    CHECK(IndexOf("poster") == 1);
    CHECK(IndexOf("nothing") == kSteps.size());
}

TEST("self-test: the shared line format")
{
    CHECK(Line("trophy", Result::Pass, "mounted: plaque, mask, mount") == "SELFTEST keepsakes trophy PASS mounted: plaque, mask, mount");
    CHECK(Line("poster", Result::Fail, "") == "SELFTEST keepsakes poster FAIL");
    CHECK(Line("letter-open", Result::Skip, "letters are switched off") == "SELFTEST keepsakes letter-open SKIP letters are switched off");
    CHECK(DoneLine(4, 1, 1, 12345) == "SELFTEST keepsakes DONE pass=4 fail=1 skip=1 ms=12345");
}

TEST("self-test: a detail is one short line")
{
    CHECK(Detail("  two\r\nlines\tand   spaces  ") == "two lines and spaces");
    const std::string longText(300, 'x');
    const auto        cut = Detail(longText);
    CHECK(cut.size() == 200);  // DovahHub keeps 200
    CHECK(cut.ends_with("..."));
    CHECK(Detail(std::string(200, 'y')).size() == 200);  // 200 fits as it is
    // never cut inside a UTF-8 character: 101 two-byte characters (202 bytes)
    std::string accents;
    for (int i = 0; i < 101; ++i) accents += "\xC3\xA9";  // é
    const auto a = Detail(accents);
    CHECK(a.ends_with("..."));
    CHECK((a.size() - 3) % 2 == 0);
}

TEST("self-test: DovahHub's step JSON")
{
    const auto v = json::Parse(StepJson("letter-write", Result::Pass, "Ralof \"answered\"\nby a shortcut"));
    CHECK(v.has_value());
    CHECK((*v)["step"].AsString() == "letter-write");
    CHECK((*v)["result"].AsString() == "pass");
    CHECK((*v)["detail"].AsString() == "Ralof \"answered\" by a shortcut");
    CHECK(json::Parse(StepJson("x", Result::Fail, ""))->operator[]("result").AsString() == "fail");
    CHECK(json::Parse(StepJson("x", Result::Skip, ""))->operator[]("result").AsString() == "skip");
}

TEST("self-test: DovahHub's run JSON")
{
    const auto r = ParseRun(R"({"runId":"20261112-101500","lang":"de","host":"DovahHub 0.98.0","hubOpen":true,"later":1})");
    CHECK(r.runId == "20261112-101500");
    CHECK(r.lang == "de");
    CHECK(r.hubOpen);
    CHECK(!ParseRun(R"({"runId":"x"})").hubOpen);
    CHECK(ParseRun("not json").runId.empty());
    CHECK(ParseRun("{}").lang.empty());
}

TEST("self-test: the report counts each result")
{
    Report r;
    CHECK(r.Add("trophy", Result::Pass, "ok") == "SELFTEST keepsakes trophy PASS ok");
    r.Add("poster", Result::Fail, "no art");
    r.Add("letter-open", Result::Skip, "off");
    r.Add("cleanup", Result::Pass, "");
    CHECK(r.Count(Result::Pass) == 2);
    CHECK(r.Count(Result::Fail) == 1);
    CHECK(r.Count(Result::Skip) == 1);
    CHECK(r.Has("poster"));
    CHECK(!r.Has("guesses"));
    CHECK(r.Entries().size() == 4);
    CHECK(r.Done(900) == "SELFTEST keepsakes DONE pass=2 fail=1 skip=1 ms=900");
}

TEST("self-test: the Thane guess names each of the nine holds once")
{
    std::set<std::string_view> holds;
    for (const auto stage : mail::kThaneStages) {
        const auto hold = mail::ThaneHold(stage);
        CHECK(!hold.empty());
        holds.insert(hold);
    }
    CHECK(holds.size() == 9);
    CHECK(mail::ThaneHold(15) == "Reach");
    CHECK(mail::ThaneHold(45) == "Whiterun");
    CHECK(mail::ThaneHold(95) == "Falkreath");
    CHECK(mail::ThaneHold(10).empty());   // the objective's own stage, not its end
    CHECK(mail::ThaneHold(5).empty());
    CHECK(mail::ThaneHold(105).empty());
    CHECK(mail::ThaneHold(200).empty());
}

TEST("self-test: a {n} left in a letter is caught")
{
    CHECK(HasPlaceholder("Dear {0},"));
    CHECK(HasPlaceholder("the {12} of them"));
    CHECK(!HasPlaceholder("Dear Ralof,"));
    CHECK(!HasPlaceholder("a {brace} and {} and { 0}"));
    CHECK(!HasPlaceholder("ends with {3"));
}
