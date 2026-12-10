#pragma once

// THREADS and the pump (PUMP-RULE): game work on the game's main thread. Neither of SKSE's task queues can be trusted
// to get there (in some load orders both run their tasks on worker threads), so game work goes to the suite's
// pump instead: DovahHub's, run from the game's own frame update, or with no DovahHub (or an older one) a hook of our
// own on the same call. DHUB-215: inside DovahHub it is DovahHub's own pump (src/api/DovahGameThread.h), installed by
// DovahHub's SKSEPlugin_Load before the feature starts, so the feature installs none; this only names its uses of it. Pure work (drawing textures, writing our own files) stays on workers and hands
// back with Defer.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>

#include "api/DovahGameThread.h"

// it brings in the Windows headers, whose GetObject macro would rename BGSDefaultObjectManager's GetObject
#ifdef GetObject
#    undef GetObject
#endif

namespace dovah::GameThread
{
    // DHUB-215: nothing to install: DovahHub's pump is there before the feature starts
    inline void Install() {}

    // Now when this is the game thread, otherwise at the next frame. a_where names the place in the log.
    inline void Run(const char* a_where, std::function<void()> a_work) { DovahGameThread::Run(a_where, std::move(a_work)); }

    // Always later, at the next frame, on the game thread (after the event that asked for it has finished)
    inline void Defer(const char* a_where, std::function<void()> a_work) { DovahGameThread::Post(a_where, std::move(a_work)); }

    // Logs once per place when game work finds itself off the game thread (the frame's thread, not RE::Main's)
    inline void Note(const char* a_where) { DovahGameThread::Note(a_where); }

    // DHR-95: which save the game is in, moved on by CoSave's OnRevert, so a delay asked for in one save can tell that
    // another has been loaded since (the handles it holds may name something else there)
    inline std::atomic<std::uint32_t> g_save{ 0 };
    inline std::uint32_t Save() { return g_save.load(); }
    inline void          NewSave() { ++g_save; }

    // DHR-118: Defer, for work that changes the save (sets up or takes down a banner, moves an item): dropped if another
    // save is loaded before the next frame comes, as After's work is. An event can arrive while a load is under way.
    inline void DeferInThisSave(const char* a_where, std::function<void()> a_work)
    {
        DovahGameThread::Post(a_where, [save = Save(), work = std::move(a_work)] {
            if (save != Save()) return;  // another save since
            work();
        });
    }

    // whether a delay's work still runs when another save has been loaded while it waited
    enum class Saves : bool
    {
        ThisOne,  // dropped then: what it checks or dresses belonged to the save before
        Any,      // runs anyway: it is about the session (a notice), not the save
    };

    // DHR-94: on the game thread once a_delay has passed, looked at once a frame on the pump (in place of a thread that
    // sleeps, which may wake while the game exits). From any thread. DHR-95: dropped if another save is loaded first,
    // unless a_saves says Any.
    inline void After(const char* a_where, std::chrono::milliseconds a_delay, std::function<void()> a_work, Saves a_saves = Saves::ThisOne)
    {
        struct Wait
        {
            static void Next(const char* a_at, std::chrono::steady_clock::time_point a_due, std::uint32_t a_save, bool a_any, std::function<void()> a_do)
            {
                DovahGameThread::Post(a_at, [a_at, a_due, a_save, a_any, a_do] {
                    if (!a_any && a_save != Save()) return;  // another save since
                    if (std::chrono::steady_clock::now() < a_due) Next(a_at, a_due, a_save, a_any, a_do);
                    else a_do();
                });
            }
        };
        Wait::Next(a_where, std::chrono::steady_clock::now() + a_delay, Save(), a_saves == Saves::Any, std::move(a_work));
    }
}
