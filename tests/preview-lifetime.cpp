// DHUB-77: when a preview copy built from records may be let go (src/PreviewLifetime.h), with shared_ptr standing in
// for the game's reference-counted nodes: 8 looks kept per module, older ones queued only when nothing uses them, let go
// only after the delay and only while the queue is their last holder, and copies that share anything never let go.
// Built with DovahHub and run after every build (xmake target dhub-test-preview-lifetime).
#include "PreviewLifetime.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <string>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

using namespace DovahHub::PreviewLifetime;
using Copy = std::shared_ptr<int>;

int main()
{
    Cache<Copy> cache;
    std::set<std::string> inUse;
    const auto using_ = [&](const std::string& key) { return inUse.contains(key); };
    const auto holders = [](const Copy& c) { return static_cast<std::uint32_t>(c.use_count()); };
    std::weak_ptr<int> first;

    // Twelve looks for one module: the eight most recent stay.
    for (int i = 0; i < 12; ++i) {
        auto copy = std::make_shared<int>(i);
        if (i == 0) first = copy;
        cache.Put("stable:" + std::to_string(i), "stable", std::move(copy), true);
        cache.Trim("stable", using_, 1000 * i);
    }
    CHECK(cache.Count("stable").held == kKeptPerModule);
    CHECK(cache.Count().queued == 4);
    CHECK(!cache.Find("stable:0") && cache.Find("stable:4") && cache.Find("stable:11"));
    CHECK(!first.expired());  // queued, not yet let go

    // Not before the delay: the last four went in at 8000 to 11000.
    CHECK(cache.Drain(8000 + kReleaseDelayMs - 1, holders).empty());
    // After it: all four go, and the copies are really freed.
    const auto gone = cache.Drain(100000, holders);
    CHECK(gone.size() == 4 && cache.Count().queued == 0 && cache.Count().released == 4);
    CHECK(first.expired());

    // A copy something else still holds waits in the queue.
    Cache<Copy> held;
    Copy kept;
    for (int i = 0; i < 9; ++i) {
        auto copy = std::make_shared<int>(i);
        if (i == 0) kept = copy;  // the 3D surface still holds it
        held.Put("k" + std::to_string(i), "m", std::move(copy), true);
    }
    CHECK(held.Trim("m", using_, 0) == 1);
    CHECK(held.Drain(10000, holders).empty() && held.Count().queued == 1);
    kept.reset();
    CHECK(held.Drain(10001, holders).size() == 1 && held.Count().released == 1);

    // A look a handle uses is never queued; the next oldest goes instead.
    Cache<Copy> handles;
    for (int i = 0; i < 9; ++i) handles.Put("h" + std::to_string(i), "m", std::make_shared<int>(i), true);
    inUse = { "h0" };
    CHECK(handles.Trim("m", using_, 0) == 1);
    CHECK(handles.Find("h0") && !handles.Find("h1"));
    inUse.clear();

    // Copies that share anything are kept for the session, whatever their age.
    Cache<Copy> shared;
    std::weak_ptr<int> sharedFirst;
    for (int i = 0; i < 10; ++i) {
        auto copy = std::make_shared<int>(i);
        if (i == 0) sharedFirst = copy;
        shared.Put("s" + std::to_string(i), "m", std::move(copy), i < 3 ? false : true);
    }
    CHECK(shared.Trim("m", using_, 0) == 2);  // s3 and s4: s0 to s2 are retained
    CHECK(shared.Find("s0") && shared.Find("s1") && shared.Find("s2") && !shared.Find("s3") && !shared.Find("s4"));
    CHECK(shared.Count("m").retained == 3);
    shared.Drain(100000, holders);
    CHECK(!sharedFirst.expired());

    // Using a look again makes it the newest: it outlives older ones.
    Cache<Copy> recent;
    for (int i = 0; i < 8; ++i) recent.Put("r" + std::to_string(i), "m", std::make_shared<int>(i), true);
    CHECK(recent.Find("r0"));
    recent.Put("r8", "m", std::make_shared<int>(8), true);
    CHECK(recent.Trim("m", using_, 0) == 1);
    CHECK(recent.Find("r0") && !recent.Find("r1"));

    // Modules are counted apart; TrimAll trims each.
    Cache<Copy> two;
    for (int i = 0; i < 9; ++i) {
        two.Put("a" + std::to_string(i), "a", std::make_shared<int>(i), true);
        two.Put("b" + std::to_string(i), "b", std::make_shared<int>(i), true);
    }
    CHECK(two.Count("a").held == 9 && two.Count("b").held == 9 && two.Count().held == 18);
    CHECK(two.TrimAll(using_, 0) == 2 && two.Count("a").held == 8 && two.Count("b").held == 8);

    // Building and releasing many looks never holds more than the kept ones plus the queue (the self-test's cycle).
    Cache<Copy> cycle;
    std::size_t peak = 0;
    for (int i = 0; i < 200; ++i) {
        cycle.Put("c" + std::to_string(i), "m", std::make_shared<int>(i), true);
        cycle.Trim("m", using_, i * 100);
        cycle.Drain(i * 100, holders);
        peak = (std::max)(peak, cycle.Count("m").held + cycle.Count().queued);
    }
    CHECK(peak <= kKeptPerModule + kReleaseDelayMs / 100 + 1);
    cycle.Drain(1000000, holders);
    CHECK(cycle.Count().held == kKeptPerModule && cycle.Count().queued == 0 && cycle.Count().released == 192);

    // DHUB-177: a copy put under a key already in use isn't let go there. A private one waits in the queue for the delay;
    // a shared one is kept for the session.
    {
        Cache<Copy> again;
        auto first = std::make_shared<int>(1);
        const std::weak_ptr<int> firstGone = first;
        again.Put("k", "m", std::move(first), true, 1000);
        again.Put("k", "m", std::make_shared<int>(2), true, 1000);
        CHECK(!firstGone.expired() && again.Count().queued == 1 && again.Count().held == 1);
        again.Drain(1000 + kReleaseDelayMs - 1, holders);
        CHECK(!firstGone.expired());
        again.Drain(1000 + kReleaseDelayMs, holders);
        CHECK(firstGone.expired());
        auto shared = std::make_shared<int>(3);
        const std::weak_ptr<int> sharedGone = shared;
        again.Put("s", "m", std::move(shared), false, 0);
        again.Put("s", "m", std::make_shared<int>(4), true, 0);
        again.Drain(1000000, holders);
        CHECK(!sharedGone.expired() && again.Count().queued == 0);
    }

    std::cout << "PASS preview lifetimes: 8 looks kept per module, older ones let go only when unused, after the delay and as the last holder; shared copies kept; a replaced copy is never let go on the spot" << std::endl;
    return 0;
}
