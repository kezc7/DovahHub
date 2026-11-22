#pragma once
// The game's main thread. Neither of SKSE's task queues is sure to reach it: in some load orders AddTask runs
// its tasks on worker threads, in others UI tasks do. What always runs on it is the game's frame update, so
// DovahHub hooks that (api/DovahGameThread.h, the pump the suite's mods share) and runs its game work there,
// at the start of a frame.
//
// The pump runs, each frame, only what was queued when the frame started: work queued from inside it waits
// for the next frame, so nothing chains within one. Work that waits for the game tries again through After,
// whose wait is on a thread of its own.
#include "api/DovahGameThread.h"
#include "Boundary.h"
#include "Timer.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <set>
#include <source_location>
#include <string>
#include <thread>

namespace DovahHub::GameThread
{
    // About one frame: the shortest wait for a task that is waiting for the game.
    inline constexpr std::chrono::milliseconds kFrame{ 16 };

    // RE::Main's threadID; 0 until the game has started its main loop.
    inline std::uint32_t MainId()
    {
        const auto* main = RE::Main::GetSingleton();
        return main ? main->threadID : 0;
    }

    // The thread the frame update runs on, once the pump has seen a frame; before that, RE::Main's.
    inline std::uint32_t Id()
    {
        const auto pump = DovahGameThread::Id();
        return pump ? pump : MainId();
    }

    // a_fallback: the thread SKSE loaded the plugin on (the main thread), for the moments before either is known.
    inline bool Here(std::uint32_t a_fallback = 0)
    {
        const auto id = Id();
        return (id ? id : a_fallback) == ::GetCurrentThreadId();
    }

    // "main.cpp:1234": where work was queued, for the pump's slow-frame line. Kept for the session.
    inline const char* Place(const std::source_location& a_where)
    {
        static std::mutex mutex;
        static std::set<std::string> places;
        std::string file = a_where.file_name();
        if (const auto slash = file.find_last_of("\\/"); slash != std::string::npos) file.erase(0, slash + 1);
        const std::lock_guard lock{ mutex };
        return places.insert(file + ":" + std::to_string(a_where.line())).first->c_str();
    }

    // Always later, as AddTask is, but on the game thread: at the next frame.
    inline void Defer(std::function<void()> a_work, std::uint32_t = 0, std::source_location a_where = std::source_location::current())
    {
        DovahGameThread::Post(Place(a_where), std::move(a_work));
    }

    // Now if this is the game thread, otherwise at the next frame.
    inline void Run(std::function<void()> a_work, std::uint32_t a_fallback = 0, std::source_location a_where = std::source_location::current())
    {
        if (Here(a_fallback)) {
            // DHUB-191: caught here as the pump catches queued work, so a throw doesn't reach whoever called in.
            Boundary::Run(Place(a_where), a_work);
            return;
        }
        Defer(std::move(a_work), a_fallback, a_where);
    }

    // On the game thread once a_delay has passed (at least about a frame). For work that waits for the game:
    // a task that tries again this way lets the game run between tries.
    inline Timer::Id After(std::chrono::milliseconds a_delay, std::function<void()> a_work, std::uint32_t a_fallback = 0,
                      std::source_location a_where = std::source_location::current())
    {
        // DHUB-193: on the one timer thread (Timer.h), not a thread of its own per call. Returns the timer's id, for Cancel.
        const auto delay = (std::max)(a_delay, kFrame);
        return Timer::Shared().After(delay, [work = std::move(a_work), a_fallback, a_where]() { Defer(work, a_fallback, a_where); },
                                     Timer::LogName("a wait for the game thread"));
    }

    // DHUB-193: a wait from After that hasn't run yet won't; false when it already ran.
    inline bool Cancel(Timer::Id a_id) { return Timer::Shared().Cancel(a_id); }

    // Logs once per name when work meant for the game thread runs on another one, so DovahHub.log shows it.
    inline void Note(const char* a_what)
    {
        const auto id = Id();
        if (id == 0 || id == ::GetCurrentThreadId()) return;
        static std::mutex mutex;
        static std::set<std::string> told;
        const std::lock_guard lock{ mutex };
        if (told.size() < 64 && told.insert(a_what).second) {
            logger::warn("DovahHub: {} ran on thread {}, not the game thread {}", a_what, ::GetCurrentThreadId(), id);
        }
    }
}
