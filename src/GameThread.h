#pragma once
// The game's main thread. SKSE's AddTask runs its tasks there in most setups but not in all: some load orders
// also run them on worker threads, so the thread a task happened to run on proves nothing. RE::Main records
// the real one. UI tasks run on it (the game draws its menus there), so work that must be on the game
// thread is moved there with a UI task, and checked again when it runs.
//
// The game runs every UI task in its queue, including ones queued while it runs them, before it goes on. A
// task that queues itself again straight away would run again in the same pass, and never let the game
// draw a frame. Anything that waits for the game goes through After, whose wait is on a thread of its own.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace DovahHub::GameThread
{
    // About one frame: the shortest wait for a task that is waiting for the game.
    inline constexpr std::chrono::milliseconds kFrame{ 16 };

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

    // Queues a_work as a UI task. Should a UI task ever run off the game thread, it is queued again a frame
    // later, a few times, then run with a warning, so nothing is lost.
    inline void Post(std::function<void()> a_work, std::uint32_t a_fallback = 0, int a_tries = 8)
    {
        SKSE::GetTaskInterface()->AddUITask([work = std::move(a_work), a_fallback, a_tries]() mutable {
            if (Here(a_fallback) || a_tries <= 0) {
                if (!Here(a_fallback)) {
                    logger::warn("DovahHub: game-thread work ran on thread {} (the game's is {}): no UI task reached it", ::GetCurrentThreadId(), Id());
                }
                work();
                return;
            }
            std::thread([work = std::move(work), a_fallback, a_tries]() mutable {
                std::this_thread::sleep_for(kFrame);
                Post(std::move(work), a_fallback, a_tries - 1);
            }).detach();
        });
    }

    // Runs a_work now if this is the game thread, otherwise from a UI task on it.
    inline void Run(std::function<void()> a_work, std::uint32_t a_fallback = 0)
    {
        if (Here(a_fallback)) {
            a_work();
            return;
        }
        Post(std::move(a_work), a_fallback);
    }

    // Always later, as AddTask is, but on the game thread.
    inline void Defer(std::function<void()> a_work, std::uint32_t a_fallback = 0)
    {
        Post(std::move(a_work), a_fallback);
    }

    // On the game thread once a_delay has passed (at least about a frame). For work that waits for the game:
    // a task that tries again this way lets the game run between tries.
    inline void After(std::chrono::milliseconds a_delay, std::function<void()> a_work, std::uint32_t a_fallback = 0)
    {
        const auto delay = (std::max)(a_delay, kFrame);
        std::thread([delay, work = std::move(a_work), a_fallback]() mutable {
            std::this_thread::sleep_for(delay);
            Post(std::move(work), a_fallback);
        }).detach();
    }

    // Logs once per name when a task meant for the game thread runs on another one, so a load order where
    // tasks reach DovahHub off the game thread shows in DovahHub.log.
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
