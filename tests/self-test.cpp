// DHUB-74: the suite self-test's run (src/SelfTest.h), driven with a fake clock and fake modules: who registers, the
// order of a run, one module's turn at a time, step parsing, the lines, the time-out, a module unregistered during its
// turn, and the totals. Built with DovahHub and run after every build (xmake target dhub-self-test-tests).
#include "SelfTest.h"

#include <cstdlib>
#include <optional>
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
    CHECK(second.Tick(170).empty() && !second.Next(170));  // DHUB-262: a Tick after the abort does nothing
    CHECK(second.Summarise(200).modules == 1);  // beta never started

    // A shorter time-out (as the host's own tests use).
    Runner quick;
    quick.SetTimeoutMs(1000);
    CHECK(quick.Register(5, "gamma", &StartA, nullptr) == Status::Ok);
    CHECK(quick.Begin("q", Entry{}, {}, 0) && quick.Next(0));
    CHECK(Lines(quick.Tick(1000)).find("within 1 s") != std::string::npos);

    // ---- DHUB-114: a menu one module leaves open is closed and counted against it, not the modules after it ----
    // Which menus count: the Journal Menu or any pausing menu that wasn't open when the run started; never the console,
    // the loading, fading or main-menu screens, or a menu that doesn't pause the game.
    const std::vector<std::string> atStart{ "DovahHub", "HUD Menu" };
    const std::vector<OpenMenu> open{ { "HUD Menu", false },     { "DovahHub", true },   { "Journal Menu", true }, { "Cursor Menu", false },
                                      { "Console", true },       { "Loading Menu", true }, { "Tween Menu", true },  { "Journal Menu", true },
                                      { "Fader Menu", true },    { "", true } };
    CHECK(LeftOpen(atStart, open) == (std::vector<std::string>{ "Journal Menu", "Tween Menu" }));
    CHECK(LeftOpen(atStart, { { "Journal Menu", false } }) == (std::vector<std::string>{ "Journal Menu" }));  // the Journal even unpaused
    CHECK(LeftOpen({ "Journal Menu" }, { { "Journal Menu", true } }).empty());  // open when the run started
    CHECK(LeftOpen(atStart, { { "PrismaUI_FocusMenu", false }, { "HUD Menu", false } }).empty());
    CHECK(NeverLeftOpen("Console") && NeverLeftOpen("Main Menu") && NeverLeftOpen("Mist Menu") && !NeverLeftOpen("Journal Menu"));

    // A run with the check on: a finished turn takes no more steps, and its DONE waits for the check.
    Runner checked;
    checked.SetMenuCheck(true, 500);
    CHECK(checked.Register(3, "menu", &StartA, nullptr) == Status::Ok);
    CHECK(checked.Register(4, "stable", &StartB, nullptr) == Status::Ok);
    CHECK(checked.Register(5, "wheel", &StartB, nullptr) == Status::Ok);
    CHECK(checked.Begin("m", Entry{}, {}, 0));
    next = checked.Next(0);
    CHECK(next && next->name == "menu");
    out.clear();
    CHECK(checked.Report(3, R"({"step":"launch","result":"pass"})", why, out) == Status::Ok);
    CHECK(checked.Finish(3, 1000, out) == Status::Ok);
    CHECK(Lines(out) == "SELFTEST menu launch PASS\n");  // no DONE yet
    CHECK(checked.Report(3, R"({"step":"late","result":"pass"})", why, out) == Status::NotReady);
    CHECK(checked.Finish(3, 1001, out) == Status::NotReady);
    CHECK(!checked.Next(1001));               // the next module waits
    CHECK(!checked.MenuCheckDue(1499));       // the settle time
    CHECK(checked.MenuCheckDue(1500) == std::optional<std::string>("menu"));
    CHECK(checked.Tick(1000 + kTimeoutMs).empty());  // a turn waiting for its check doesn't time out
    // It left the Journal open: one FAIL for it, then its DONE, timed to when it finished.
    auto closed = checked.CloseTurn({ "Journal Menu" });
    CHECK(Lines(closed) == "SELFTEST menu menu.left-open FAIL module menu left Journal Menu open; DovahHub closed it before the next module\n"
                           "SELFTEST menu DONE pass=1 fail=1 skip=0 ms=1000\n");
    CHECK(closed[0].row["module"] == "menu" && closed[0].row["result"] == "fail" && closed[1].row["done"] == true);
    CHECK(checked.CloseTurn({ "Journal Menu" }).empty());  // once
    CHECK(!checked.MenuCheckDue(5000));

    // The next module starts clean and its own steps count as its own.
    next = checked.Next(2000);
    CHECK(next && next->name == "stable");
    CHECK(checked.Report(4, R"({"step":"follow","result":"pass"})", why, out) == Status::Ok);
    CHECK(checked.Finish(4, 2500, out) == Status::Ok);
    CHECK(checked.MenuCheckDue(3000) == std::optional<std::string>("stable"));
    CHECK(Lines(checked.CloseTurn({})) == "SELFTEST stable DONE pass=1 fail=0 skip=0 ms=500\n");  // nothing left open

    // A time-out goes through the check too, and a module unregistered after its turn changes nothing.
    next = checked.Next(3000);
    CHECK(next && next->name == "wheel");
    CHECK(Lines(checked.Tick(3000 + kTimeoutMs)) == "SELFTEST wheel timeout FAIL timed out: no FinishSelfTest within 180 s\n");
    CHECK(checked.Forget(5, 3000 + kTimeoutMs + 1).empty());
    CHECK(checked.MenuCheckDue(3000 + kTimeoutMs + 500) == std::optional<std::string>("wheel"));
    CHECK(Lines(checked.CloseTurn({ "Tween Menu", "Journal Menu" })) ==
          "SELFTEST wheel menu.left-open FAIL module wheel left Tween Menu open; DovahHub closed it before the next module\n"
          "SELFTEST wheel menu.left-open FAIL module wheel left Journal Menu open; DovahHub closed it before the next module\n"
          "SELFTEST wheel DONE pass=0 fail=3 skip=0 ms=180000\n");
    CHECK(!checked.Next(400000) && !checked.Running());
    const auto checkedSummary = checked.Summarise(400000);
    CHECK(checkedSummary.modules == 3 && checkedSummary.totals == (Totals{ 2, 4, 0 }));

    // Abort while a turn waits for its check: its DONE, with no "aborted" FAIL (the module had finished).
    Runner stopping;
    stopping.SetMenuCheck(true);
    CHECK(stopping.Register(6, "camp", &StartA, nullptr) == Status::Ok);
    CHECK(stopping.Begin("s", Entry{}, {}, 0) && stopping.Next(0));
    CHECK(stopping.Finish(6, 40, out) == Status::Ok);
    CHECK(Lines(stopping.Abort("DovahHub is unloading", 100)) == "SELFTEST camp DONE pass=0 fail=0 skip=0 ms=40\n");
    CHECK(!stopping.Running());

    // ---- DHUB-115: a fight one module leaves running is waited out before the next turn, up to 10 s ----
    static_assert(kCombatWaitMs == 10000);
    {
        std::vector<std::string> lines;
        CombatGate gate;
        // Nobody fighting: go at once, nothing written.
        CHECK(gate.Clear({}, "damage", "dfc", false, 0, lines) && lines.empty() && !gate.Waiting());

        // A fight: wait, saying who left it and who is fighting; then it ends and the next turn starts.
        CHECK(!gate.Clear({ "the player", "Lydia" }, "damage", "dfc", false, 1000, lines) && gate.Waiting());
        CHECK(lines.size() == 1 && lines[0] == "waiting for combat to end (left by module damage): the player, Lydia");
        CHECK(!gate.Clear({ "Lydia" }, "damage", "dfc", false, 5000, lines) && lines.size() == 1);  // said once
        CHECK(gate.Clear({}, "damage", "dfc", false, 6200, lines) && !gate.Waiting());
        CHECK(lines.size() == 2 && lines[1] == "combat ended after 5200 ms; module dfc's turn");

        // A fight that doesn't end: 10 s, then the turn starts anyway, saying so (and why, when the game is paused).
        lines.clear();
        CHECK(!gate.Clear({ "Lydia" }, "damage", "dfc", false, 20000, lines));
        CHECK(!gate.Clear({ "Lydia" }, "damage", "dfc", true, 29999, lines));
        CHECK(gate.Clear({ "Lydia" }, "damage", "dfc", true, 30000, lines) && !gate.Waiting());
        CHECK(lines.size() == 2 && lines[1] == "combat didn't end in 10 s (the game is paused); starting module dfc anyway");
        lines.clear();
        CombatGate shortWait(100);
        CHECK(!shortWait.Clear({ "the player" }, "", "dovahhub", false, 0, lines));
        CHECK(lines.size() == 1 && lines[0] == "waiting for combat to end (it was on when the run started): the player");
        CHECK(shortWait.Clear({ "the player" }, "", "dovahhub", false, 100, lines) && lines[1] == "combat didn't end in 0 s; starting module dovahhub anyway");
        // Reset (a new run) forgets a wait.
        CHECK(!shortWait.Clear({ "the player" }, "", "dovahhub", false, 200, lines) && shortWait.Waiting());
        shortWait.Reset();
        CHECK(!shortWait.Waiting());
    }
    {
        // The runner names the turn that would start next and the module whose turn ended last.
        Runner order;
        CHECK(order.Register(7, "damage", &StartA, nullptr) == Status::Ok);
        CHECK(order.Register(8, "dfc", &StartA, nullptr) == Status::Ok);
        CHECK(order.Register(9, "minipets", &StartA, nullptr) == Status::Ok);
        CHECK(!order.Upcoming() && order.LastTurn().empty());
        CHECK(order.Begin("c", Entry{}, {}, 0));
        CHECK(order.Upcoming() == std::optional<std::string>("damage") && order.LastTurn().empty());
        CHECK(order.Next(0) && !order.Upcoming());  // a turn is on
        CHECK(order.Finish(7, 10, out) == Status::Ok);
        CHECK(order.LastTurn() == "damage" && order.Upcoming() == std::optional<std::string>("dfc"));
        order.Forget(8, 20);  // dfc unregistered before its turn: skipped, as Next would
        CHECK(order.Upcoming() == std::optional<std::string>("minipets"));
        // The wait isn't counted in the next module's time: its turn starts when Next is called.
        CHECK(order.Next(10010) && order.Finish(9, 10050, out) == Status::Ok);
        CHECK(out.back().line == "SELFTEST minipets DONE pass=0 fail=0 skip=0 ms=40");
        CHECK(!order.Upcoming() && order.LastTurn() == "minipets");
        CHECK(!order.Next(10060) && !order.Running());
        CHECK(order.Begin("d", Entry{}, {}, 20000) && order.LastTurn().empty());  // a new run starts fresh
    }

    std::cout << "PASS self-test combat wait: a fight one module leaves is waited out before the next turn, up to 10 s, then the turn starts anyway" << std::endl;
    std::cout << "PASS self-test runs: steps, lines, order (DovahHub first, then by name), one turn at a time, time-out, unregistered, abort, totals" << std::endl;
    std::cout << "PASS self-test menu check: a menu a module leaves open is a FAIL for it, after its settle time, before the next module starts" << std::endl;
    return 0;
}
