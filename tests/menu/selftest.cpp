// DMN-29: the self-test's step list, its verdict on one mod's launch, and its lines in the shared format.
#include "features/menu/core/Json.h"
#include "features/menu/core/SelfTest.h"

#include <cstdio>
#include <string>

int RunSelfTestTests()
{
    using namespace DovahMenu::Core;
    namespace ST = DovahMenu::Core::SelfTest;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) {
            ++failures;
            std::printf("FAIL selftest: %s\n", label);
        }
    };
    const auto starts = [](const std::string& text, std::string_view prefix) { return text.rfind(prefix, 0) == 0; };
    const auto has = [](const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; };

    // ---- the step list ----
    const auto entry = [](std::string id, OpenMethod method) {
        Entry e;
        e.id = std::move(id);
        e.name = e.id;
        e.method = method;
        return e;
    };
    const std::vector<Entry> listed{ entry("Chronicle", OpenMethod::Callback), entry("DovahHub", OpenMethod::Callback),
                                     entry("MiniPets", OpenMethod::RelayKey), entry("Odd Folder", OpenMethod::MagelightUIMode) };
    auto plan = ST::Plan(listed, {});
    check(plan.size() == 8, "open, one launch per listed mod, hotkey, close, pad");
    check(plan.front().name == "open" && plan[plan.size() - 3].name == "hotkey" && plan[plan.size() - 2].name == "close" && plan.back().name == "pad",
          "open first, then the hotkey step, close and pad last");
    check(plan[1].name == "launch.Chronicle" && plan[2].name == "launch.DovahHub" && plan[3].name == "launch.MiniPets", "launches keep the list's order");
    check(plan[3].entryId == "MiniPets", "a launch step names the mod it opens");
    check(plan[4].name == "launch.Odd_Folder" && plan[4].entryId == "Odd Folder", "a step name is one word; the mod id is kept as it is");
    bool noSkips = true;
    for (const auto& step : plan) {
        noSkips = noSkips && step.skip.empty();
    }
    check(noSkips, "a run started on its own skips nothing up front");
    plan = ST::Plan(listed, { true });
    check(plan[2].name == "launch.DovahHub" && !plan[2].skip.empty() && plan[1].skip.empty(), "DovahHub's own entry is a SKIP when DovahHub runs the test");
    plan = ST::Plan({ entry("Nothing", OpenMethod::None) }, {});
    check(plan.size() == 5 && !plan[1].skip.empty(), "an entry with no way to open it is a SKIP");
    plan = ST::Plan({}, {});
    check(plan.size() == 4 && plan[1].name == "hotkey" && plan[2].name == "close", "an empty list still opens, presses a key, closes and checks the pad");

    // ---- the lines ----
    ST::Report report;
    check(report.Add("open", ST::Result::Pass, "the page is on screen") == "SELFTEST DovahMenu open PASS the page is on screen", "a PASS line");
    check(report.Add("launch.MiniPets", ST::Result::Fail, "no menu\nopened") == "SELFTEST DovahMenu launch.MiniPets FAIL no menu opened",
          "a FAIL line, its detail on one line");
    check(report.Add("launch.DovahHub", ST::Result::Skip, "") == "SELFTEST DovahMenu launch.DovahHub SKIP", "a SKIP with no detail has no trailing space");
    check(report.Add("pad step", ST::Result::Pass, "  ok  ") == "SELFTEST DovahMenu pad_step PASS ok", "the step is one word; the detail is trimmed");
    check(report.Done(1234) == "SELFTEST DovahMenu DONE pass=2 fail=1 skip=1 ms=1234", "the DONE line counts every step");
    check(report.Count(ST::Result::Pass) == 2 && report.Steps().size() == 4, "the steps are kept for DovahHub");
    check(starts(ST::Report("Other").Add("x", ST::Result::Pass, "y"), "SELFTEST Other x PASS"), "the mod name is the report's");

    const auto json = Json::Parse(ST::Report::StepJson(report.Steps()[1]));
    check(json && json->isObject() && json->text("step") == "launch.MiniPets" && json->text("result") == "fail" && json->text("detail") == "no menu opened",
          "DovahHub's stepJson: step, result in lower case, detail");
    const auto quoted = Json::Parse(ST::Report::StepJson({ "open", ST::Result::Pass, "a \"quoted\" \\ detail" }));
    check(quoted && quoted->text("detail") == "a \"quoted\" \\ detail", "stepJson escapes quotes and backslashes");

    check(ST::OneLine(std::string(400, 'a')).size() == 200 && ST::OneLine(std::string(400, 'a')).ends_with("..."), "a long detail is cut to DovahHub's 200 characters");
    std::string accents;
    for (int i = 0; i < 200; ++i) {
        accents += "\xC3\xA9";  // é, two bytes
    }
    const auto cut = ST::OneLine(accents);
    check(cut.size() <= 200 && cut.ends_with("...") && Json::Parse(Json(cut).dump()).has_value() && (cut.size() - 3) % 2 == 0,
          "a cut never splits a UTF-8 character");
    check(ST::StepName("") == "_" && ST::StepName("a\tb:c") == "a_b_c", "an empty step name, and characters DovahHub refuses");
    const auto longStep = ST::StepName("launch." + std::string(60, 'x'));
    check(longStep.size() == 48 && longStep.starts_with("launch.x"), "a step name is at most 48 characters");
    bool allowed = true;
    for (const char c : ST::StepName("launch.H\xC3\xA9llo World!(1)")) {
        allowed = allowed && ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-');
    }
    check(allowed, "a step name uses only A-Z a-z 0-9 . _ -");

    // ---- one mod's verdict ----
    ST::ModRun run;
    run.method = OpenMethod::RelayKey;
    run.relay = "Shift+B";
    run.answered = true;
    run.accepted = true;
    run.code = "launch.relay";
    run.opened = "PrismaUI_FocusMenu";
    run.openedMs = 140;
    run.closedBy = "Esc";
    run.backMs = 210;
    auto verdict = ST::Judge(run);
    check(verdict.result == ST::Result::Pass, "accepted, opened, closed and input back is a PASS");
    check(has(verdict.detail, "pressed Shift+B") && has(verdict.detail, "PrismaUI_FocusMenu opened 140 ms later") && has(verdict.detail, "closed with Esc") &&
              has(verdict.detail, "input back 210 ms later"),
          "the PASS says how it was opened, what opened, how it closed and when input came back");

    auto noMenu = run;
    noMenu.opened.clear();
    noMenu.waitedMs = 3000;
    noMenu.closedBy.clear();
    verdict = ST::Judge(noMenu);
    check(verdict.result == ST::Result::Fail && has(verdict.detail, "no menu opened within 3000 ms") && has(verdict.detail, "launch.relay"),
          "the DMN-28 case: the key went but no menu opened is a FAIL");

    auto refused = run;
    refused.accepted = false;
    refused.code = "error.timeout";
    verdict = ST::Judge(refused);
    check(verdict.result == ST::Result::Fail && has(verdict.detail, "error.timeout"), "a refused launch is a FAIL with its code");

    auto silent = run;
    silent.answered = false;
    check(ST::Judge(silent).result == ST::Result::Fail, "a launch that never answered is a FAIL");

    auto stuck = run;
    stuck.backMs = -1;
    stuck.closedBy = "Esc twice";
    stuck.stillOpen = "PrismaUI_FocusMenu";
    verdict = ST::Judge(stuck);
    check(verdict.result == ST::Result::Fail && has(verdict.detail, "PrismaUI_FocusMenu was still open") && has(verdict.detail, "Esc twice"),
          "a menu that would not close is a FAIL naming it");

    auto selfClosed = run;
    selfClosed.closedBy.clear();
    verdict = ST::Judge(selfClosed);
    check(verdict.result == ST::Result::Pass && has(verdict.detail, "closed by itself"), "a menu that closed without Esc still passes");

    auto callback = run;
    callback.method = OpenMethod::Callback;
    callback.relay.clear();
    callback.code = "launch.accepted";
    callback.opened = "another mod's Magelight page";
    check(has(ST::Judge(callback).detail, "its callback ran"), "a callback launch says its callback ran");

    ST::ModRun hud;
    hud.method = OpenMethod::MagelightToggleVisible;
    hud.answered = hud.accepted = true;
    hud.code = "launch.accepted";
    hud.closedBy = "toggling it again";
    hud.backMs = 90;
    verdict = ST::Judge(hud);
    check(verdict.result == ST::Result::Pass && has(verdict.detail, "HUD view") && has(verdict.detail, "hid it again"),
          "a HUD view passes on Magelight's IsVisible, with no menu");
    hud.closedBy.clear();
    check(ST::Judge(hud).result == ST::Result::Fail, "a HUD view that would not hide again is a FAIL");

    // ---- DMN-32: close exactly what the launch opened ----
    namespace OC = DovahMenu::Core::OpenCheck;
    // 14 Nov, Sanguine's Trade: Esc sent, its ledger closes 2.2 s later (a deferred close).
    check(ST::kCloseWaitMs >= 4000, "the step waits long enough for a deferred close (2.2 s on 14 Nov) before a second Esc");
    check(ST::PressEscAgain(1, "PrismaUI_FocusMenu", OC::Seen{ { "HUD Menu", "PrismaUI_FocusMenu" }, false }),
          "a second Esc while the menu that opened is still open");
    check(!ST::PressEscAgain(1, "PrismaUI_FocusMenu", OC::Seen{ { "HUD Menu" }, false }),
          "no second Esc once that menu has gone: it would open the Journal");
    check(!ST::PressEscAgain(1, "PrismaUI_FocusMenu", OC::Seen{ { "HUD Menu", "Journal Menu" }, false }),
          "no second Esc for a menu that isn't the one the launch opened");
    check(!ST::PressEscAgain(2, "PrismaUI_FocusMenu", OC::Seen{ { "PrismaUI_FocusMenu" }, false }), "never a third Esc");
    check(!ST::PressEscAgain(1, "", OC::Seen{ { "Journal Menu" }, false }), "no second Esc when nothing was seen opening");
    check(ST::PressEscAgain(1, std::string(OC::kMagelightPage), OC::Seen{ { "MagelightFocus" }, true }) &&
              !ST::PressEscAgain(1, std::string(OC::kMagelightPage), OC::Seen{ { "MagelightFocus" }, false }),
          "a Magelight page: a second Esc only while another mod still holds UI mode");

    const std::vector<std::string> before{ "HUD Menu", "Cursor Menu", "MagelightFocus" };
    auto strays = ST::Strays(before, { "HUD Menu", "Journal Menu" }, "PrismaUI_FocusMenu");
    check(strays.size() == 1 && strays[0] == "Journal Menu", "the Journal a late Esc opened is the step's to close");
    check(ST::Strays(before, { "HUD Menu", "PrismaUI_FocusMenu" }, "PrismaUI_FocusMenu").empty(), "the mod's own menu is never closed by force");
    check(ST::Strays(before, { "HUD Menu", "PrismaUI_FocusMenu" }, "").empty(), "another framework's focus menu is left to its own mod");
    check(ST::Strays({ "HUD Menu", "Journal Menu" }, { "HUD Menu", "Journal Menu" }, "").empty(), "a menu already open before the launch is left alone");
    check(ST::Strays(before, { "HUD Menu", "Fader Menu", "MagelightFocus", "Cursor Menu" }, "").empty(), "menus that come and go are left alone");

    ST::ModRun swept = run;  // Shift+B, PrismaUI_FocusMenu, closed with Esc, input back 210 ms later
    swept.closedStrays = { "Journal Menu" };
    verdict = ST::Judge(swept);
    check(verdict.result == ST::Result::Pass && has(verdict.detail, "DovahMenu then closed Journal Menu, which the test had left open"),
          "a menu the step closed itself is named in the verdict");
    auto sweptStuck = swept;
    sweptStuck.backMs = -1;
    sweptStuck.stillOpen = "Journal Menu";
    verdict = ST::Judge(sweptStuck);
    check(verdict.result == ST::Result::Fail && has(verdict.detail, "Journal Menu was still open") && has(verdict.detail, "DovahMenu then closed"),
          "if it doesn't go, the step fails and says both");

    // ---- DMN-34: Devotion's two screens ----
    plan = ST::Plan(listed, { false, { { "Devotion", "Devotion isn't installed (no PrismaUI view or Magelight folder named Devotion)" },
                                       { "Devotion.BookOfDays", "Devotion isn't installed (no PrismaUI view or Magelight folder named Devotion)" } } });
    check(plan.size() == 10 && plan[5].name == "launch.Devotion" && plan[6].name == "launch.Devotion.BookOfDays" && plan[7].name == "hotkey",
          "without Devotion, both of its screens still get a launch step, after the listed mods");
    check(plan[5].skip.find("Devotion isn't installed") == 0 && plan[6].skip == plan[5].skip && plan[6].entryId == "Devotion.BookOfDays",
          "each is a SKIP that says Devotion isn't installed");
    check(report.Add(plan[6].name, ST::Result::Skip, plan[6].skip) ==
              "SELFTEST DovahMenu launch.Devotion.BookOfDays SKIP Devotion isn't installed (no PrismaUI view or Magelight folder named Devotion)",
          "the SKIP line is a valid step name with the reason");

    ST::ModRun overlay;
    overlay.method = OpenMethod::PapyrusRoute;
    overlay.checkedByLauncher = true;
    overlay.answered = overlay.accepted = true;
    overlay.code = "launch.accepted";
    overlay.closedBy = "its own close calls";
    overlay.backMs = 120;
    verdict = ST::Judge(overlay);
    check(verdict.result == ST::Result::Pass && has(verdict.detail, "the mod said it was showing") && has(verdict.detail, "closed it with its own close calls"),
          "the Book of Days passes on Devotion's own check, with no menu, and is closed with its own close calls");
    overlay.closedBy.clear();
    verdict = ST::Judge(overlay);
    check(verdict.result == ST::Result::Fail && has(verdict.detail, "closing it with its own close calls failed"),
          "a journal that wouldn't close is a FAIL that says so");
    // ---- DMN-36: High King's Crown's Ledger ----
    plan = ST::Plan(listed, { false, { { "BHKSCrownsLedger", "BecomeKingofSkyrimTNG.esp isn't loaded" } } });
    const auto ledgerStep = std::ranges::find_if(plan, [](const ST::PlannedStep& s) { return s.name == "launch.BHKSCrownsLedger"; });
    check(ledgerStep != plan.end() && ledgerStep->skip == "BecomeKingofSkyrimTNG.esp isn't loaded" && ledgerStep->entryId == "BHKSCrownsLedger",
          "DMN-36: without High King, the ledger still gets a launch step, a SKIP saying its plugin isn't loaded");
    check(ledgerStep != plan.end() &&
              report.Add(ledgerStep->name, ST::Result::Skip, ledgerStep->skip) == "SELFTEST DovahMenu launch.BHKSCrownsLedger SKIP BecomeKingofSkyrimTNG.esp isn't loaded",
          "the SKIP line names the step and the reason");

    ST::ModRun ledgerRun;
    ledgerRun.method = OpenMethod::PapyrusRoute;
    ledgerRun.checkedByLauncher = true;
    ledgerRun.answered = true;
    ledgerRun.code = "error.notOpened";
    ledgerRun.why = "Magelight has no view BHKSCrownsLedger/ledger-v3: the mod's own setup hasn't created it";
    verdict = ST::Judge(ledgerRun);
    check(verdict.result == ST::Result::Fail &&
              verdict.detail == "the launch failed (error.notOpened): Magelight has no view BHKSCrownsLedger/ledger-v3: the mod's own setup hasn't created it",
          "a ledger that didn't open is a FAIL that carries the launcher's reason, not just its code");
    ledgerRun.why.clear();
    check(ST::Judge(ledgerRun).detail == "the launch failed (error.notOpened)", "with no reason, the code alone as before");

    ST::ModRun panel = overlay;
    panel.checkedByLauncher = false;
    panel.closedBy = "Esc";
    panel.opened = "PrismaUI_FocusMenu";
    panel.openedMs = 300;
    verdict = ST::Judge(panel);
    check(verdict.result == ST::Result::Pass && has(verdict.detail, "DovahMenu made its own open calls; PrismaUI_FocusMenu opened"),
          "Devotion's panel is still judged by the menu that came up, closed with Esc");

    // ---- DMN-35: the hotkey step ----
    check(ST::kTestKey == 0x64, "the step presses F13, a key nothing in the game uses");
    plan = ST::Plan(listed, { false, {}, "DovahMenu's input hook isn't installed, so it can't press keys" });
    check(plan[5].name == "hotkey" && plan[5].skip.find("input hook") != std::string::npos, "without the input hook the hotkey step is a SKIP that says why");
    ST::KeyRun key;
    check(ST::JudgeKey(key).result == ST::Result::Fail && has(ST::JudgeKey(key).detail, "could not start"), "a press DovahMenu couldn't start is a FAIL");
    key.started = true;
    key.waitedMs = 6000;
    check(has(ST::JudgeKey(key).detail, "never finished within 6000 ms"), "a press that never finished is a FAIL");
    key.answered = true;
    key.detail = "Journal Menu stayed in front of the game, so the key wasn't pressed";
    check(ST::JudgeKey(key).result == ST::Result::Fail && has(ST::JudgeKey(key).detail, "the key wasn't pressed: Journal Menu stayed"),
          "a key held back because a menu stayed open is a FAIL with the press's own words");
    key.sent = true;
    check(has(ST::JudgeKey(key).detail, "no listener on its input dispatcher got it"), "a key that went out but never arrived is a FAIL");
    key.seen = true;
    key.seenMs = 640;
    key.inFront = "MagelightFocus";
    verdict = ST::JudgeKey(key);
    check(verdict.result == ST::Result::Fail && has(verdict.detail, "MagelightFocus was still in front"), "a key that arrived while a menu was open is a FAIL");
    key.inFront.clear();
    verdict = ST::JudgeKey(key);
    check(verdict.result == ST::Result::Pass && has(verdict.detail, "F13 reached the game's input listeners 640 ms after DovahMenu closed, with nothing in front"),
          "a key that arrived with the game clear is a PASS, with the time");

    check(ST::kBudgetMs + 40000 < 180000, "the last launch can still finish within DovahHub's 180 s");
    return failures;
}
