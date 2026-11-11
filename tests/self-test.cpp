// DHUB-74: the suite self-test's run (src/SelfTest.h), driven with a fake clock and fake modules: who registers, the
// order of a run, one module's turn at a time, step parsing, the lines, the time-out, a module unregistered during its
// turn, and the totals. Built with DovahHub and run after every build (xmake target dhub-self-test-tests).
#include "SelfTest.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

// Always on, whatever the build defines (assert is gone in release builds).
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

using namespace DovahHub::SelfTest;

namespace
{
    std::vector<std::string> g_started;
    void StartA(const char* a_run, void*) { g_started.push_back(std::string("a:") + a_run); }
    void StartB(const char* a_run, void*) { g_started.push_back(std::string("b:") + a_run); }
    void StartHost(const char* a_run, void*) { g_started.push_back(std::string("host:") + a_run); }

    std::string Lines(const std::vector<Record>& a_records)
    {
        std::string out;
        for (const auto& record : a_records) out += record.line + "\n";
        return out;
    }

    std::string Why(const std::string& a_json)
    {
        std::string why;
        CHECK(!ParseStep(a_json, why));
        return why;
    }
}

int main()
{
    // ---- steps ----
    std::string why;
    auto step = ParseStep(R"({"step":"recruit","result":"pass","detail":"Lydia is in the team"})", why);
    CHECK(step && step->step == "recruit" && step->outcome == Outcome::Pass && step->detail == "Lydia is in the team");
    step = ParseStep(R"({"step":"mount.on","result":"SKIP"})", why);
    CHECK(step && step->outcome == Outcome::Skip && step->detail.empty());
    step = ParseStep(R"({"step":"a_b-c.1","result":"fail","detail":null})", why);
    CHECK(step && step->outcome == Outcome::Fail);
    CHECK(Why("not json").find("JSON") != std::string::npos);
    CHECK(Why("[]").find("JSON") != std::string::npos);
    CHECK(Why(R"({"result":"pass"})").find("\"step\"") != std::string::npos);
    CHECK(Why(R"({"step":"has space","result":"pass"})").find("\"step\"") != std::string::npos);
    CHECK(Why(R"({"step":")" + std::string(49, 'x') + R"(","result":"pass"})").find("\"step\"") != std::string::npos);
    CHECK(ParseStep(R"({"step":")" + std::string(48, 'x') + R"(","result":"pass"})", why));
    CHECK(Why(R"({"step":"x","result":"ok"})").find("\"result\"") != std::string::npos);
    CHECK(Why(R"({"step":"x","result":"pass","detail":5})").find("\"detail\"") != std::string::npos);

    // Details: one line, at most 200 bytes, never cut inside a UTF-8 character.
    CHECK(CleanDetail("two\r\nlines\tand  spaces ") == "two lines and spaces");
    CHECK(CleanDetail(std::string(250, 'a')).size() == kMaxDetail);
    std::string accents;
    for (int i = 0; i < 150; ++i) accents += "\xC3\xA9";  // é, two bytes each
    const auto cut = CleanDetail(accents);
    CHECK(cut.size() == 200 && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80);
    std::string odd = "a" + accents;
    const auto oddCut = CleanDetail(odd);
    CHECK(oddCut.size() == 199 && (static_cast<unsigned char>(oddCut.back()) & 0xC0) == 0x80);

    // The shared line format.
    CHECK(StepLine("dfc", Step{ "recruit", Outcome::Pass, "in the team" }) == "SELFTEST dfc recruit PASS in the team");
    CHECK(StepLine("dfc", Step{ "mount", Outcome::Skip, "" }) == "SELFTEST dfc mount SKIP");
    CHECK(DoneLine("dfc", Totals{ 5, 1, 2 }, 48211) == "SELFTEST dfc DONE pass=5 fail=1 skip=2 ms=48211");
    std::tm when{};
    when.tm_year = 126; when.tm_mon = 10; when.tm_mday = 12; when.tm_hour = 10; when.tm_min = 15; when.tm_sec = 0;
    CHECK(RunId(when) == "20261112-101500");

    // ---- registering ----
    Runner runner;
    CHECK(runner.Register(7, "stable", &StartA, nullptr) == Status::Ok);
    CHECK(runner.Register(7, "stable", &StartB, nullptr) == Status::Duplicate);  // the first is kept
    CHECK(runner.Register(8, "chronicle", nullptr, nullptr) == Status::InvalidArgument);
    CHECK(runner.Register(0, "zero", &StartA, nullptr) == Status::InvalidModule);
    CHECK(runner.Register(kHostModule, "x", &StartA, nullptr) == Status::InvalidModule);
    CHECK(runner.Register(9, "DovahHub", &StartA, nullptr) == Status::Duplicate);  // DovahHub's own name
    CHECK(runner.Register(8, "Chronicle", &StartB, nullptr) == Status::Ok);
    CHECK(runner.HasTest(7) && runner.HasTest(8) && !runner.HasTest(9));

    // Outside a run, reports and finishes are NotReady: a mod's own run can call them safely.
    std::vector<Record> out;
    CHECK(runner.Report(7, R"({"step":"x","result":"pass"})", why, out) == Status::NotReady && out.empty());
    CHECK(runner.Finish(7, 0, out) == Status::NotReady);
    CHECK(runner.Report(42, R"({"step":"x","result":"pass"})", why, out) == Status::InvalidModule);
    CHECK(!runner.Next(0));  // no run

    // ---- a run: DovahHub first, then by name (any case), one at a time ----
    const Entry host{ kHostModule, std::string(kHostName), &StartHost, nullptr };
    CHECK(runner.Begin("20261112-101500", host, { "wheel", "Menu" }, 1000));
    CHECK(!runner.Begin("again", host, {}, 1000));  // one run at a time
    CHECK(runner.Running() && runner.RunId() == "20261112-101500");

    auto next = runner.Next(1000);
    CHECK(next && next->id == kHostModule && next->name == "dovahhub");
    CHECK(!runner.Next(1001));  // its turn is still on
    CHECK(runner.Report(7, R"({"step":"x","result":"pass"})", why, out) == Status::NotReady);  // not stable's turn
    CHECK(runner.Report(kHostModule, R"({"step":"pump","result":"pass","detail":"frame thread"})", why, out) == Status::Ok);
    CHECK(runner.Report(kHostModule, R"({"step":"bad step","result":"pass"})", why, out) == Status::InvalidArgument);
    CHECK(runner.Report(kHostModule, R"({"step":"preview","result":"skip","detail":"no save"})", why, out) == Status::Ok);
    CHECK(runner.Finish(kHostModule, 1500, out) == Status::Ok);
    CHECK(runner.Finish(kHostModule, 1500, out) == Status::NotReady);  // once
    CHECK(Lines(out) == "SELFTEST dovahhub pump PASS frame thread\nSELFTEST dovahhub preview SKIP no save\nSELFTEST dovahhub DONE pass=1 fail=0 skip=1 ms=500\n");
    CHECK(out[0].row["n"] == 0 && out[0].row["module"] == "dovahhub" && out[0].row["result"] == "pass" && out[2].row["done"] == true);
    out.clear();

    next = runner.Next(2000);
    CHECK(next && next->id == 8 && next->name == "Chronicle");  // "Chronicle" before "stable"
    next->start("{}", next->user);
    CHECK(g_started.back() == "b:{}");
    CHECK(runner.Report(8, R"({"step":"journal","result":"fail","detail":"entry not read back"})", why, out) == Status::Ok);
    // Nothing for 180 s: one FAIL "timed out", and the turn ends.
    CHECK(runner.Tick(2000 + kTimeoutMs - 1).empty());
    auto timedOut = runner.Tick(2000 + kTimeoutMs);
    CHECK(Lines(timedOut) == "SELFTEST Chronicle timeout FAIL timed out: no FinishSelfTest within 180 s\nSELFTEST Chronicle DONE pass=0 fail=2 skip=0 ms=180000\n");
    CHECK(runner.Report(8, R"({"step":"late","result":"pass"})", why, out) == Status::NotReady);  // after the time-out
    CHECK(runner.Finish(8, 200000, out) == Status::NotReady);
    out.clear();

    // Stable is unregistered during its turn: one FAIL, and the run goes on.
    next = runner.Next(200000);
    CHECK(next && next->id == 7);
    CHECK(runner.Report(7, R"({"step":"records","result":"pass"})", why, out) == Status::Ok);
    auto gone = runner.Forget(7, 200100);
    CHECK(Lines(gone) == "SELFTEST stable unregistered FAIL the module was unregistered during its turn\nSELFTEST stable DONE pass=1 fail=1 skip=0 ms=100\n");
    CHECK(!runner.HasTest(7));
    out.clear();

    // Nobody left: the run is over.
    CHECK(!runner.Next(200200));
    CHECK(!runner.Running());
    const auto summary = runner.Summarise(300000);
    CHECK(summary.finished && !summary.running && summary.modules == 3);
    CHECK(summary.totals == (Totals{ 2, 3, 1 }));  // pass: pump, records; fail: journal, timeout, unregistered; skip: preview
    CHECK(summary.ms == 199200);
    CHECK(summary.without == (std::vector<std::string>{ "Menu", "wheel" }));
    CHECK(summary.timedOut == (std::vector<std::string>{ "Chronicle" }));
    CHECK(summary.rows.size() == 9);
    for (std::size_t i = 0; i < summary.rows.size(); ++i) CHECK(summary.rows[i]["n"] == i);
    CHECK(Runner::SummaryLine(summary) == "SELFTEST RUN 20261112-101500 modules=3 pass=2 fail=3 skip=1 ms=199200 without=Menu,wheel");

    // ---- a second run starts clean; a module unregistered before its turn is left out; Abort ends it ----
    Runner second;
    CHECK(second.Register(3, "alpha", &StartA, nullptr) == Status::Ok);
    CHECK(second.Register(4, "beta", &StartB, nullptr) == Status::Ok);
    CHECK(second.Begin("r1", Entry{}, {}, 0));  // no host entry: modules only
    next = second.Next(0);
    CHECK(next && next->id == 3);
    CHECK(second.Finish(3, 10, out) == Status::Ok);
    CHECK(second.Forget(4, 11).empty());  // not its turn: nothing written
    CHECK(!second.Next(12) && !second.Running());
    CHECK(second.Summarise(12).modules == 1);
    CHECK(second.Register(4, "beta", &StartB, nullptr) == Status::Ok);
    CHECK(second.Begin("r2", Entry{}, {}, 100));
    CHECK(second.Summarise(100).rows.empty() && second.Summarise(100).totals == Totals{});
    next = second.Next(100);
    CHECK(next && next->id == 3);
    auto aborted = second.Abort("DovahHub is unloading", 150);
    CHECK(Lines(aborted) == "SELFTEST alpha aborted FAIL DovahHub is unloading\nSELFTEST alpha DONE pass=0 fail=1 skip=0 ms=50\n");
    CHECK(!second.Running() && !second.Next(160));
    CHECK(second.Summarise(200).modules == 1);  // beta never started

    // A shorter time-out (as the host's own tests use).
    Runner quick;
    quick.SetTimeoutMs(1000);
    CHECK(quick.Register(5, "gamma", &StartA, nullptr) == Status::Ok);
    CHECK(quick.Begin("q", Entry{}, {}, 0) && quick.Next(0));
    CHECK(Lines(quick.Tick(1000)).find("within 1 s") != std::string::npos);

    std::cout << "PASS self-test runs: steps, lines, order (DovahHub first, then by name), one turn at a time, time-out, unregistered, abort, totals" << std::endl;
    return 0;
}
