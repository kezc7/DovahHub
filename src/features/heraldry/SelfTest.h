#pragma once

// DHR-47: the in-game self-test. It covers what the headless tests can't reach: the Herald tab in DovahHub, set and
// roll stored, the four textures drawn, a spawned test actor's shield dressed, dropped, falling and picked up, the item
// names in another language, the spouse lookup and the dragon-soul handler, the co-save records read back, and then
// everything put back. It runs only when started: DovahHeraldry.ini [Debug] bSelfTest=1 runs it once, a few seconds
// after the first save loaded that session, and DovahHub's Diagnostics > Run self-test runs it from DovahHub 0.98.0.
// Each step is a line in the log (core/SelfTest.h has the format). PLAYTHROUGH.md's "Self-test" says what each checks.
namespace dovah::SelfTest
{
    // kDataLoaded, after Herald::Install: reads the flag, and registers with DovahHub's Diagnostics when it can
    void Install();

    // kPostLoadGame: with the flag on, the first save loaded this session starts a run
    void OnGameLoaded();

    // a save unloaded (the co-save's revert): a run still going stops, and leaves the next save's arms alone
    void Abandon();
}
