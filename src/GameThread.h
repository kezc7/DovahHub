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

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <queue>
#include <set>
#include <source_location>
#include <string>
#include <thread>
#include <vector>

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
            a_work();
            return;
        }
        Defer(std::move(a_work), a_fallback, a_where);
    }

    namespace detail
    {
        struct TimerItem
        {
            std::chrono::steady_clock::time_point due;
            std::uint64_t seq = 0;
            const char* place = nullptr;
            std::function<void()> work;

            bool operator>(const TimerItem& a_other) const
            {
                if (due != a_other.due) return due > a_other.due;
                return seq > a_other.seq;
            }
        };

        class TimerScheduler
        {
        public:
            TimerScheduler()
            {
                std::thread([this]() { Loop(); }).detach();
            }

            void Schedule(std::chrono::milliseconds a_delay, const char* a_place, std::function<void()> a_work)
            {
                const auto due = std::chrono::steady_clock::now() + a_delay;
                {
                    const std::lock_guard lock{ _mutex };
                    _queue.push({ due, ++_seq, a_place, std::move(a_work) });
                }
                _cv.notify_one();
            }

        private:
            void Loop()
            {
                for (;;) {
                    std::vector<TimerItem> ready;
                    {
                        std::unique_lock lock{ _mutex };
                        for (;;) {
                            if (_queue.empty()) {
                                _cv.wait(lock, [this]() { return !_queue.empty(); });
                            }
                            const auto now = std::chrono::steady_clock::now();
                            const auto nextDue = _queue.top().due;
                            if (nextDue > now) {
                                _cv.wait_until(lock, nextDue);
                                continue;
                            }
                            while (!_queue.empty() && _queue.top().due <= now) {
                                ready.push_back(std::move(const_cast<TimerItem&>(_queue.top())));
                                _queue.pop();
                            }
                            break;
                        }
                    }
                    for (auto& item : ready) {
                        DovahGameThread::Post(item.place, std::move(item.work));
                    }
                }
            }

            std::mutex _mutex;
            std::condition_variable _cv;
            std::uint64_t _seq = 0;
            std::priority_queue<TimerItem, std::vector<TimerItem>, std::greater<TimerItem>> _queue;
        };

        inline TimerScheduler& Scheduler()
        {
            // Heap-allocated and never destroyed at exit (SKSE never unloads plugins).
            static auto* scheduler = new TimerScheduler();
            return *scheduler;
        }
    }

    // On the game thread once a_delay has passed (at least about a frame). For work that waits for the game:
    // a task that tries again this way lets the game run between tries.
    inline void After(std::chrono::milliseconds a_delay, std::function<void()> a_work, std::uint32_t = 0,
                      std::source_location a_where = std::source_location::current())
    {
        const auto delay = (std::max)(a_delay, kFrame);
        detail::Scheduler().Schedule(delay, Place(a_where), std::move(a_work));
    }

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
