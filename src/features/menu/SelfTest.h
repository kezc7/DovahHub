#pragma once
// DMN-29: the in-game self-test. It opens DovahMenu, opens each listed mod from it in turn and closes it
// again, closes DovahMenu, and checks the controller combo holds nothing. Each step is one line in
// DovahHub.log (SELFTEST DovahMenu <step> PASS|FAIL|SKIP <detail>, then a DONE line), and goes to DovahHub
// too when DovahHub's Diagnostics started the run. It starts only when asked: [Debug] SelfTest=true in
// DovahHub-Menu.ini (once, after the next load), or DovahHub 0.98.0's Run self-test.

#include <string>

namespace DovahMenu::SelfTest
{
    // Game thread. a_why says who started it, for the log; a_hosted: DovahHub's Diagnostics did.
    // a_delayMs: wait this long first (after a load, so the game has settled). False when one is running.
    bool Start(const char* a_why, bool a_hosted, int a_delayMs = 0);
    inline bool Start(const std::string& a_why, bool a_hosted, int a_delayMs = 0) { return Start(a_why.c_str(), a_hosted, a_delayMs); }

    // A save loaded or a new game began. Starts the run when [Debug] SelfTest=true (once per session), and
    // ends a run that was going, since the load swept away what it was watching. Game thread.
    void GameLoaded(const char* a_why);
    // A save is starting to load: a run that was going ends with one FAIL line. Game thread.
    void Abort(const char* a_why);

    // The input tick (every 25 ms while Busy). Game thread.
    void Tick();
    bool Busy();
}
