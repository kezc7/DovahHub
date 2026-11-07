#pragma once
// The game's main thread. SKSE's AddTask runs its tasks there in most setups but not in all: some load orders
// also run them on worker threads, so the thread a task happened to run on proves nothing. RE::Main records
// the real one. UI tasks run on it (the game draws its menus there), so work that must be on the game
// thread is moved there with a UI task, and checked again when it runs.
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <set>
#include <string>

namespace DovahHub::GameThread
{
    // 0 until the game has started its main loop.
    inline std::uint32_t Id()
    {
        const auto* main = RE::Main::GetSingleton();
        return main ? main->threadID : 0;
    }

    // a_fallback: the thread SKSE loaded the plugin on (the main thread), for the moments before RE::Main has one.
    inline bool Here(std::uint32_t a_fallback = 0)
    {
        const auto id = Id();
        return (id ? id : a_fallback) == ::GetCurrentThreadId();
    }

    // Runs a_work now if this is the game thread, otherwise from a UI task on it. Should a UI task ever run
    // elsewhere, it is tried again a few times, then run with a warning, so nothing is lost.
    inline void Run(std::function<void()> a_work, std::uint32_t a_fallback = 0, int a_tries = 8)
    {
        if (Here(a_fallback)) {
            a_work();
            return;
        }
        SKSE::GetTaskInterface()->AddUITask([work = std::move(a_work), a_fallback, a_tries]() mutable {
            if (Here(a_fallback) || a_tries <= 0) {
                if (!Here(a_fallback)) {
                    logger::warn("DovahHub: game-thread work ran on thread {} (the game's is {}): no UI task reached it", ::GetCurrentThreadId(), Id());
                }
                work();
                return;
            }
            Run(std::move(work), a_fallback, a_tries - 1);
        });
    }

    // Always later, as AddTask is, but on the game thread.
    inline void Defer(std::function<void()> a_work, std::uint32_t a_fallback = 0)
    {
        SKSE::GetTaskInterface()->AddUITask([work = std::move(a_work), a_fallback]() mutable { Run(std::move(work), a_fallback); });
    }

    // Logs once per name when a task meant for the game thread runs on another one, so a load order where
    // AddTask isn't the game thread shows in DovahHub.log.
    inline void Note(const char* a_what)
    {
        if (Here()) return;
        static std::mutex mutex;
        static std::set<std::string> told;
        const std::lock_guard lock{ mutex };
        if (told.size() < 64 && told.insert(a_what).second) {
            logger::warn("DovahHub: {} ran on thread {}, not the game's main thread {}: SKSE ran a task off the game thread", a_what, ::GetCurrentThreadId(), Id());
        }
    }
}
