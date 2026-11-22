// DHUB-193: src/Timer.h runs every wait on one thread, in deadline order; a cancelled call never runs; a repeating call
// repeats until cancelled; a call that throws doesn't stop the others.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#include "Timer.h"

using namespace std::chrono_literals;
using DovahHub::Timer::Wheel;

namespace
{
    bool WaitFor(const std::function<bool()>& a_done, std::chrono::milliseconds a_limit = 3000ms)
    {
        const auto until = std::chrono::steady_clock::now() + a_limit;
        while (!a_done()) {
            if (std::chrono::steady_clock::now() > until) return false;
            std::this_thread::sleep_for(5ms);
        }
        return true;
    }
}

int main()
{
    Wheel& wheel = *new Wheel();  // never destroyed, as Shared() is: its thread outlives main
    std::mutex mutex;
    std::vector<int> order;
    std::vector<std::thread::id> threads;
    const auto mark = [&](int a_n) {
        return [&, a_n]() {
            const std::lock_guard lock{ mutex };
            order.push_back(a_n);
            threads.push_back(std::this_thread::get_id());
        };
    };

    // Deadline order, not the order they were asked for.
    wheel.After(120ms, mark(3));
    wheel.After(20ms, mark(1));
    wheel.After(70ms, mark(2));
    const auto cancelled = wheel.After(40ms, mark(99));
    CHECK(wheel.Cancel(cancelled));
    CHECK(!wheel.Cancel(cancelled));  // only once
    CHECK(WaitFor([&]() { const std::lock_guard lock{ mutex }; return order.size() == 3; }));
    std::this_thread::sleep_for(60ms);
    {
        const std::lock_guard lock{ mutex };
        CHECK((order == std::vector<int>{ 1, 2, 3 }));
        CHECK(threads.size() == 3 && threads[0] == threads[1] && threads[1] == threads[2]);  // one timer thread
        CHECK(threads[0] != std::this_thread::get_id());
    }
    CHECK(wheel.Pending() == 0);

    // A delay is at least what was asked.
    const auto asked = std::chrono::steady_clock::now();
    std::atomic<bool> late{ false };
    std::chrono::steady_clock::time_point ranAt{};
    wheel.After(80ms, [&]() { ranAt = std::chrono::steady_clock::now(); late = true; });
    CHECK(WaitFor([&]() { return late.load(); }));
    CHECK(ranAt - asked >= 80ms);

    // Repeating until cancelled.
    std::atomic<int> ticks{ 0 };
    const auto every = wheel.Every(15ms, [&]() { ++ticks; });
    CHECK(WaitFor([&]() { return ticks.load() >= 4; }));
    CHECK(wheel.Cancel(every));
    const int stopped = ticks.load();
    std::this_thread::sleep_for(80ms);
    CHECK(ticks.load() <= stopped + 1);  // at most one already under way
    CHECK(wheel.Pending() == 0);

    // A call that throws: the next still runs.
    std::atomic<bool> after{ false };
    wheel.After(5ms, []() { throw std::runtime_error("broken"); });
    wheel.After(30ms, [&]() { after = true; });
    CHECK(WaitFor([&]() { return after.load(); }));

    // A repeating call can cancel itself.
    std::atomic<int> self{ 0 };
    DovahHub::Timer::Id selfId = 0;
    selfId = wheel.Every(10ms, [&]() { if (++self == 2) wheel.Cancel(selfId); });
    CHECK(WaitFor([&]() { return self.load() >= 2; }));
    std::this_thread::sleep_for(60ms);
    CHECK(self.load() == 2);

    CHECK(wheel.After(10ms, nullptr) == 0);  // nothing to run: nothing kept
    CHECK(&DovahHub::Timer::Shared() == &DovahHub::Timer::Shared());

    std::puts("PASS timer: one thread, deadline order, cancel, repeat until cancelled, a throwing call doesn't stop the rest");
    return 0;
}
