// The pump's queue (api/DovahGameThread.h): posting order, one snapshot per frame, work posted during a frame
// waits for the next, work posted before the first frame waits for it, and posts from many threads at once.
// DHUB-123: the fallback's held work runs only on a verified game thread, however long it waits: missing IDs, a
// hook that never sees a frame, UI tasks that always run elsewhere, no task interface, frames coming again. It is
// bounded; refused work is freed, never run, and nothing runs twice or leaks.
#define DOVAH_GAME_THREAD_QUEUE_ONLY
#include "api/DovahGameThread.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace
{
    int g_failed = 0;

    void Check(bool a_ok, const char* a_what)
    {
        if (!a_ok) {
            std::printf("FAIL %s\n", a_what);
            ++g_failed;
        }
    }

    using DovahGameThread::detail::Held;
    using DovahGameThread::detail::Job;
    using DovahGameThread::detail::Queue;
    using DovahGameThread::detail::Verified;

    // The thread a simulated pass runs as (the game thread is 111, a worker 222).
    thread_local std::uint32_t t_thread = 0;
    constexpr std::uint32_t kGame = 111, kWorker = 222;

    struct Log
    {
        std::mutex mutex;
        std::vector<int> ran;
        void Add(int a_value)
        {
            const std::lock_guard lock{ mutex };
            ran.push_back(a_value);
        }
    };

    struct Item
    {
        Log* log;
        int value;
        Queue* repost = nullptr;  // posts value + 100 from inside the drain
    };

    void RunItem(void* a_item)
    {
        auto* item = static_cast<Item*>(a_item);
        item->log->Add(item->value);
        if (item->repost) {
            item->repost->Push({ &RunItem, new Item{ item->log, item->value + 100 }, "repost" });
        }
        delete item;
    }

    void Sleep3(void*) { std::this_thread::sleep_for(std::chrono::milliseconds(3)); }
    void Nothing(void*) {}

    // A boxed job that says which thread ran it and counts what's alive, to catch leaks and double runs.
    struct Counted
    {
        static inline std::atomic<int> alive{ 0 };
        static inline std::atomic<int> ran{ 0 };
        static inline std::atomic<int> offThread{ 0 };
        static inline std::atomic<int> dropped{ 0 };
        Log* log;
        int value;
        Counted(Log* a_log, int a_value) : log(a_log), value(a_value) { ++alive; }
        ~Counted() { --alive; }
        static void Run(void* a_self)
        {
            auto* self = static_cast<Counted*>(a_self);
            if (t_thread != kGame) ++offThread;
            ++ran;
            if (self->log) self->log->Add(self->value);
            delete self;
        }
        static void Drop(void* a_self)
        {
            ++dropped;
            delete static_cast<Counted*>(a_self);
        }
        static void Reset()
        {
            alive = 0;
            ran = 0;
            offThread = 0;
            dropped = 0;
        }
    };

    Job CountedJob(Log* a_log, int a_value) { return { &Counted::Run, new Counted(a_log, a_value), "counted", &Counted::Drop }; }

    // A pass as SKSE's UI task or a frame would make it, on simulated thread a_me.
    DovahGameThread::detail::Drained PassAs(Held& a_held, std::uint32_t a_me, std::uint32_t a_frame, std::uint32_t a_main)
    {
        t_thread = a_me;
        const auto drained = a_held.Pass(a_me, a_frame, a_main);
        t_thread = 0;
        return drained;
    }
}

int main()
{
    {
        // Posting order, and nothing runs until a frame drains it (work before the first frame waits).
        Queue queue;
        Log log;
        for (int i = 1; i <= 5; ++i) queue.Push({ &RunItem, new Item{ &log, i }, "order" });
        Check(log.ran.empty() && queue.Size() == 5, "nothing runs before the first frame");
        const auto drained = queue.Drain();
        Check(drained.ran == 5, "the first frame runs all five");
        Check((log.ran == std::vector<int>{ 1, 2, 3, 4, 5 }), "in posting order");
        Check(queue.Size() == 0, "empty after the frame");
        Check(queue.Drain().ran == 0, "an empty frame runs nothing");
    }
    {
        // Work posted while a frame runs waits for the next frame: nothing chains within one.
        Queue queue;
        Log log;
        queue.Push({ &RunItem, new Item{ &log, 1, &queue }, "chain" });
        queue.Push({ &RunItem, new Item{ &log, 2 }, "chain" });
        Check(queue.Drain().ran == 2, "a frame runs only its snapshot");
        Check((log.ran == std::vector<int>{ 1, 2 }), "the repost didn't run in the same frame");
        Check(queue.Size() == 1, "the repost waits");
        Check(queue.Drain().ran == 1, "the next frame runs it");
        Check((log.ran == std::vector<int>{ 1, 2, 101 }), "after the frame's own work");
    }
    {
        // A job that reposts itself every time runs once per frame, not forever.
        struct Self
        {
            Queue* queue;
            int* count;
        };
        Queue queue;
        int count = 0;
        Self self{ &queue, &count };
        static void (*again)(void*) = nullptr;
        again = [](void* a_self) {
            auto* s = static_cast<Self*>(a_self);
            ++*s->count;
            s->queue->Push({ again, s, "self" });
        };
        queue.Push({ again, &self, "self" });
        for (int frame = 0; frame < 10; ++frame) queue.Drain();
        Check(count == 10, "a self-reposting job runs once a frame");
    }
    {
        // The slowest job is named, for the slow-frame line.
        Queue queue;
        queue.Push({ &Nothing, nullptr, "quick" });
        queue.Push({ &Sleep3, nullptr, "slow" });
        queue.Push({ &Nothing, nullptr, "quick" });
        const auto drained = queue.Drain();
        Check(drained.ran == 3, "three ran");
        Check(std::string(drained.slowest.where) == "slow", "the slowest is named");
        Check(drained.slowestMs >= 2.0 && drained.ms >= drained.slowestMs, "its time is measured");
    }
    {
        // Take hands queued work over in posting order (to DovahHub's pump, or to the fallback).
        Queue queue;
        Log log;
        for (int i = 1; i <= 3; ++i) queue.Push({ &RunItem, new Item{ &log, i }, "take" });
        const auto taken = queue.Take();
        Check(taken.size() == 3 && queue.Size() == 0, "all taken");
        for (const auto& job : taken) job.fn(job.ctx);
        Check((log.ran == std::vector<int>{ 1, 2, 3 }), "in order");
    }
    {
        // Many threads posting while frames run: everything runs once, each thread's work in its order.
        Queue queue;
        Log log;
        constexpr int kThreads = 8, kEach = 2000;
        std::atomic<bool> done{ false };
        std::thread frames([&]() {
            while (!done.load()) queue.Drain();
            queue.Drain();
        });
        std::vector<std::thread> posters;
        for (int t = 0; t < kThreads; ++t) {
            posters.emplace_back([&, t]() {
                for (int i = 0; i < kEach; ++i) queue.Push({ &RunItem, new Item{ &log, t * 100000 + i }, "thread" });
            });
        }
        for (auto& poster : posters) poster.join();
        done = true;
        frames.join();
        Check(static_cast<int>(log.ran.size()) == kThreads * kEach, "every post ran once");
        std::vector<int> last(kThreads, -1);
        bool ordered = true;
        for (const auto value : log.ran) {
            const int t = value / 100000, i = value % 100000;
            if (i <= last[t]) ordered = false;
            last[t] = i;
        }
        Check(ordered, "each thread's posts ran in its order");
    }
    {
        // Which thread is the game's: the frames' once seen, RE::Main's before; an unknown thread never.
        static_assert(Verified(kGame, kGame, 0) && Verified(kGame, kGame, kWorker) && Verified(kGame, 0, kGame));
        static_assert(!Verified(kWorker, kGame, 0) && !Verified(kWorker, 0, kGame) && !Verified(kWorker, kGame, kWorker));
        static_assert(!Verified(kGame, 0, 0) && !Verified(0, 0, 0) && !Verified(0, kGame, kGame));
    }
    {
        // Missing IDs (no RE::Main ID, no hook so no frame): nothing ever counts as the game thread, so nothing runs.
        Counted::Reset();
        Held held;
        Log log;
        for (int i = 0; i < 20; ++i) Check(held.Hold(CountedJob(&log, i)), "held while IDs are missing");
        for (int pass = 0; pass < 200; ++pass) {
            PassAs(held, kWorker, 0, 0);
            PassAs(held, kGame, 0, 0);
        }
        Check(Counted::ran == 0 && held.Size() == 20, "missing IDs: nothing runs, everything still held");
        // The hook is installed later after all (or DovahHub's pump appears): its first frame runs them, once.
        Check(PassAs(held, kGame, kGame, 0).ran == 20 && Counted::ran == 20 && Counted::offThread == 0, "the first frame runs them all, on the game thread");
        Check(PassAs(held, kGame, kGame, 0).ran == 0 && held.Size() == 0 && Counted::alive == 0, "once each, nothing left or leaked");
        Check(log.ran.size() == 20 && log.ran.front() == 0 && log.ran.back() == 19, "in posting order");
    }
    {
        // An unpatchable or overwritten hook, with SKSE's UI tasks always on a worker: 10,000 looks, nothing runs.
        Counted::Reset();
        Held held;
        for (int i = 0; i < 50; ++i) held.Hold(CountedJob(nullptr, i));
        for (int pass = 0; pass < 10000; ++pass) PassAs(held, kWorker, 0, kGame);
        Check(Counted::ran == 0 && Counted::offThread == 0 && held.Size() == 50, "UI tasks always off the game thread: nothing runs, however long");
        // The frames' thread, once seen, outranks a stale RE::Main threadID.
        for (int pass = 0; pass < 100; ++pass) PassAs(held, kWorker, kGame, kWorker);
        Check(Counted::ran == 0, "a stale RE::Main threadID doesn't make a worker the game thread");
        // A UI task that does land on the game thread (RE::Main's, before any frame) runs them.
        Check(PassAs(held, kGame, 0, kGame).ran == 50 && Counted::offThread == 0 && Counted::alive == 0, "a UI task on RE::Main's thread runs them");
    }
    {
        // No task interface: no pass at all until frames come again; then all of it, once, in order.
        Counted::Reset();
        Held held;
        Log log;
        for (int i = 0; i < 30; ++i) held.Hold(CountedJob(&log, i));
        Check(Counted::ran == 0 && held.Size() == 30, "no task interface: held");
        held.Return({ CountedJob(&log, -1) });  // the hook's queue, handed over when frames stopped, goes first
        Check(PassAs(held, kGame, kGame, 0).ran == 31 && Counted::offThread == 0, "frames again: all of it runs on the frames' thread");
        Check(log.ran.size() == 31 && log.ran[0] == -1 && log.ran[1] == 0 && log.ran[30] == 29, "handed-over work first, then posting order");
        Check(Counted::alive == 0, "nothing leaked");
    }
    {
        // Bounded: past the limit new work is refused and freed by its drop, never run; earlier work is kept.
        Counted::Reset();
        Held held(8);
        int refused = 0;
        for (int i = 0; i < 12; ++i) {
            if (!held.Hold(CountedJob(nullptr, i))) ++refused;
        }
        Check(refused == 4 && held.Refused() == 4 && Counted::dropped == 4 && held.Size() == 8, "four refused and freed");
        // A job without a drop (DovahHub's RunOnGameThread): refused, its ctx left to the caller.
        auto* mine = new Counted(nullptr, 99);
        Check(!held.Hold({ &Counted::Run, mine, "raw" }) && Counted::alive == 9, "refused raw work isn't freed for the caller");
        delete mine;
        // Accepted work handed over (the hook's queue) is never refused, even past the bound.
        held.Return({ CountedJob(nullptr, 100), CountedJob(nullptr, 101) });
        Check(held.Size() == 10, "handed-over work is kept past the bound");
        Check(PassAs(held, kGame, kGame, 0).ran == 10 && Counted::ran == 10 && Counted::alive == 0, "the rest runs once; nothing leaked");
        Check(held.Hold(CountedJob(nullptr, 1)) && PassAs(held, kGame, kGame, 0).ran == 1, "room again once it has run");
    }
    {
        // Many threads posting, a worker's UI tasks passing all the time, the game thread's frames passing too:
        // every job runs exactly once, every one on the game thread.
        Counted::Reset();
        Held held(1 << 20);
        constexpr int kThreads = 6, kEach = 3000;
        std::atomic<bool> done{ false };
        std::thread worker([&]() {
            while (!done.load()) PassAs(held, kWorker, kGame, kGame);
        });
        std::thread game([&]() {
            while (!done.load()) PassAs(held, kGame, kGame, 0);
            PassAs(held, kGame, kGame, 0);
        });
        std::vector<std::thread> posters;
        for (int t = 0; t < kThreads; ++t) {
            posters.emplace_back([&]() {
                for (int i = 0; i < kEach; ++i) held.Hold(CountedJob(nullptr, i));
            });
        }
        for (auto& poster : posters) poster.join();
        done = true;
        worker.join();
        game.join();
        Check(Counted::ran == kThreads * kEach, "every job ran once");
        Check(Counted::offThread == 0, "none ran off the game thread");
        Check(Counted::alive == 0 && held.Size() == 0, "nothing leaked or left");
    }
    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("PASS game-thread pump queue: posting order, a snapshot per frame, posts during a frame wait for the next, a self-reposting job runs once a frame, the slowest job named, hand-over in order, 8 threads x 2000 posts; the fallback holds work for a verified game thread (missing IDs, a dead hook, off-thread UI tasks, no task interface, frames again), bounded, never off-thread, never twice, nothing leaked\n");
    return EXIT_SUCCESS;
}
