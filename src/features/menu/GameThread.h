#pragma once
// Game work runs on the game's main thread: the thread the game's frame update runs on. Neither of SKSE's
// task queues can be trusted to get there (in some load orders AddTask and AddUITask both run on worker
// threads), so this wraps the Dovah suite's shared pump, third_party/dovahhub/DovahGameThread.h: DovahHub's
// pump when DovahHub 0.97.4+ is installed, otherwise its own hook on the main loop's call to Main::Update.
// Places that expect to be on the game thread already call Check, which logs once per place when not.

#include <functional>

namespace DovahMenu::GameThread
{
    // kPostLoad: every plugin is loaded, so DovahHub's pump can be found. Work posted earlier waits.
    void Install();

    // kDataLoaded: log the threads, and post one job that logs the thread it ran on.
    void LogThreads();

    // True on the game thread (false before the first frame).
    bool On();

    // True on the game thread. Otherwise logs a warning once for a_where (a literal) and returns false.
    bool Check(const char* a_where);

    // Runs a_work now on the game thread, otherwise at the next frame. a_where: a literal naming it.
    void Run(const char* a_where, std::function<void()> a_work);

    // Always at the next frame, even from the game thread: for callbacks that must not run inline in
    // their caller's stack (a Papyrus reply) and for timers.
    void Queue(const char* a_where, std::function<void()> a_work);
}
