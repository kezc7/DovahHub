#pragma once
// DHUB-74: the suite self-test run (SelfTest.h's Runner) inside the game: the API's three calls, the run started
// from Settings > Diagnostics, each module's start on the game thread, the time-out, the log file and the page.
#include "SelfTest.h"

#include "api/DovahHub_API.h"

#include <string>
#include <string_view>

namespace DovahHub::SelfTestHost
{
    // The API's calls (any thread). a_name is the module's id.
    DOVAHHUB_API::Result Register(DOVAHHUB_API::ModuleId a_module, std::string_view a_name, DOVAHHUB_API::SelfTestStartFn a_start, void* a_user);
    DOVAHHUB_API::Result Report(DOVAHHUB_API::ModuleId a_module, const char* a_stepJson);
    DOVAHHUB_API::Result Finish(DOVAHHUB_API::ModuleId a_module);
    // UnregisterModule: the module's test goes too.
    void Forget(DOVAHHUB_API::ModuleId a_module);
    void Abort(std::string_view a_why);  // DHUB-262: game thread; a load or new game ends a run that is on

    // DovahHub.ini [Debug] bSelfTest, read at startup.
    void SetEnabled(bool a_enabled);
    bool Enabled();

    // Game thread, from the page after its question was answered. "" when the run started, else why not:
    // "off" (bSelfTest=0) or "running".
    std::string Start();
    // {"enabled":true,"running":false,"runId":"...","file":"...","rows":[...],"summary":{...}} for Settings.
    std::string PageJson();

    // DovahHub's own checks report through these (the same lines as a module's).
    void ReportHost(std::string_view a_step, SelfTest::Outcome a_outcome, std::string_view a_detail);
    void FinishHost();
    // The run DovahHub's own checks belong to; 0 when they aren't running. Late callbacks of an older run check it.
    std::uint64_t HostTurn();
}

namespace DovahHub::SelfTestChecks
{
    // Game thread: DovahHub's own checks, in turn (SelfTestChecks.cpp). Ends with SelfTestHost::FinishHost.
    void Start(std::uint64_t a_turn, const std::string& a_runJson);
    // The page's answers to the checks it runs (the theme, the language and the tab sweep).
    void OnPage(const char* a_payload);
}
