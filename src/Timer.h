#pragma once
// DHUB-193: one thread for every wait DovahHub has. Before, each delayed call (GameThread::After, a retry, a refresh a
// moment later) slept on a thread of its own, and each poll had its own sleeping loop. Here one timer thread keeps
// them all in deadline order and runs each when it's due:
//
//   Timer::Shared().After(700ms, fn)    fn once, about 700 ms from now
//   Timer::Shared().Every(300ms, fn)    fn every 300 ms, the first 300 ms from now
//   Timer::Shared().Cancel(id)          it won't run (again); false when it already ran or was never there
//
// fn runs on the timer thread, so it must be short: queue game work with GameThread::Defer, disk work on a WorkQueue.
// A fn that throws is logged through Boundary and the timer carries on. The timer is made once and never destroyed,
// and its thread only sleeps between deadlines, so nothing touches a destroyed object while the game quits.
// No game types here, so tests/timer.cpp checks it.
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>

#include "Boundary.h"

namespace DovahHub::Timer
{
    using Id = std::uint64_t;
    using Clock = std::chrono::steady_clock;

    // What a call is, for the log only (a throw is logged with it). Marked so the translation check knows it isn't shown.
    constexpr const char* LogName(const char* a_text) { return a_text; }

    class Wheel
    {
    public:
        Wheel() = default;
        Wheel(const Wheel&) = delete;
        Wheel& operator=(const Wheel&) = delete;

        Id After(std::chrono::milliseconds a_delay, std::function<void()> a_work, const char* a_what = LogName("a timed call"))
        {
            return Schedule(a_delay, {}, std::move(a_work), a_what);
        }

        Id Every(std::chrono::milliseconds a_period, std::function<void()> a_work, const char* a_what = LogName("a repeating call"))
        {
            const auto period = (std::max)(a_period, std::chrono::milliseconds(1));
            return Schedule(period, period, std::move(a_work), a_what);
        }

        bool Cancel(Id a_id)
        {
            const std::lock_guard lock{ _mutex };
            const auto it = _entries.find(a_id);
            if (it == _entries.end()) return false;
            if (!it->second.running) _due.erase(it->second.slot);
            _entries.erase(it);
            return true;
        }

        // Calls still to run (repeating ones count once).
        std::size_t Pending() const
        {
            const std::lock_guard lock{ _mutex };
            return _entries.size();
        }

    private:
        struct Entry
        {
            std::function<void()> work;
            std::chrono::milliseconds period{ 0 };  // 0: once
            const char* what = "";
            std::multimap<Clock::time_point, Id>::iterator slot;
            bool running = false;
        };

        Id Schedule(std::chrono::milliseconds a_delay, std::chrono::milliseconds a_period, std::function<void()> a_work, const char* a_what)
        {
            if (!a_work) return 0;
            const std::lock_guard lock{ _mutex };
            const Id id = ++_next;
            auto& entry = _entries[id];
            entry.work = std::move(a_work);
            entry.period = a_period;
            entry.what = a_what ? a_what : "";
            entry.slot = _due.emplace(Clock::now() + (std::max)(a_delay, std::chrono::milliseconds(0)), id);
            if (!_started) {
                _started = true;
                std::thread([this]() { Run(); }).detach();
            }
            _wake.notify_one();
            return id;
        }

        void Run()
        {
            std::unique_lock lock{ _mutex };
            for (;;) {
                if (_due.empty()) {
                    _wake.wait(lock);
                    continue;
                }
                const auto next = _due.begin();
                if (Clock::now() < next->first) {
                    _wake.wait_until(lock, next->first);
                    continue;
                }
                const Id id = next->second;
                _due.erase(next);
                auto found = _entries.find(id);
                if (found == _entries.end()) continue;
                found->second.running = true;
                auto work = found->second.work;  // a copy: Cancel may drop the entry while it runs
                const char* what = found->second.what;
                lock.unlock();
                Boundary::Run(what, work);
                lock.lock();
                found = _entries.find(id);
                if (found == _entries.end()) continue;  // cancelled while it ran
                if (found->second.period.count() == 0) {
                    _entries.erase(found);
                } else {
                    found->second.running = false;
                    found->second.slot = _due.emplace(Clock::now() + found->second.period, id);
                }
            }
        }

        mutable std::mutex _mutex;
        std::condition_variable _wake;
        std::multimap<Clock::time_point, Id> _due;
        std::unordered_map<Id, Entry> _entries;
        Id _next = 0;
        bool _started = false;
    };

    // DovahHub's one timer: never destroyed (see above).
    inline Wheel& Shared()
    {
        static Wheel* wheel = new Wheel();
        return *wheel;
    }
}
