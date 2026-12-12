// DHUB-192: src/SaveLifecycle.h runs each phase's steps by their own order, refuses two steps at one place, keeps going
// past a step that throws, and drops work queued for a save once another has begun.
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#include "SaveLifecycle.h"

using namespace DovahHub::SaveLifecycle;

int main()
{
    Registry r;
    std::vector<std::string> ran;
    const auto note = [&ran](const char* a_what) { return [&ran, a_what]() { ran.push_back(a_what); }; };

    // The same two parts in opposite orders in two phases, as before a load and after it.
    CHECK(r.Add("wardrobe", "originals back", Phase::PreLoad, 40, note("wardrobe pre")));
    CHECK(r.Add("page", "caches cleared", Phase::PreLoad, 70, note("caches pre")));
    CHECK(r.Add("page", "caches cleared", Phase::PostLoad, 20, note("caches post")));
    CHECK(r.Add("wardrobe", "on load", Phase::PostLoad, 160, note("wardrobe post")));
    CHECK(!r.Add("other", "same place", Phase::PreLoad, 40, note("x")));  // a place is taken once
    CHECK(r.Add("other", "same order, other phase", Phase::Revert, 40, note("revert")));
    CHECK(r.Size() == 5);

    CHECK(r.Run(Phase::PreLoad) == 0);
    CHECK((ran == std::vector<std::string>{ "wardrobe pre", "caches pre" }));
    ran.clear();
    CHECK(r.Run(Phase::PostLoad) == 0);
    CHECK((ran == std::vector<std::string>{ "caches post", "wardrobe post" }));
    ran.clear();
    CHECK(r.Run(Phase::NewGame) == 0);
    CHECK(ran.empty());

    CHECK((r.Plan(Phase::PreLoad) == std::vector<std::string>{ "wardrobe: originals back", "page: caches cleared" }));
    CHECK(r.Has("wardrobe", Phase::PostLoad));
    CHECK(!r.Has("wardrobe", Phase::Revert));

    // A step that throws is skipped and the rest run.
    CHECK(r.Add("bad", "throws", Phase::Revert, 10, []() { throw std::runtime_error("broken"); }));
    ran.clear();
    CHECK(r.Run(Phase::Revert) == 1);
    CHECK((ran == std::vector<std::string>{ "revert" }));

    // The epoch: work queued for one save does nothing once another has begun.
    int done = 0;
    auto first = r.ForSave([&done]() { ++done; });
    first();
    CHECK(done == 1);
    auto stale = r.ForSave([&done]() { ++done; });
    ++r.Epoch();
    stale();
    CHECK(done == 1);
    auto fresh = r.ForSave([&done]() { ++done; });
    fresh();
    CHECK(done == 2);

    // DHUB-206: ForSaveOr: the work for the same save; the refusal, and not the work, once another save has begun
    // (a load bumps the epoch twice, PreLoad then Revert; both count).
    int worked = 0, refused = 0;
    auto same = r.ForSaveOr([&worked]() { ++worked; }, [&refused]() { ++refused; });
    same();
    CHECK(worked == 1 && refused == 0);
    auto queued = r.ForSaveOr([&worked]() { ++worked; }, [&refused]() { ++refused; });
    ++r.Epoch();  // PreLoad
    ++r.Epoch();  // Revert
    queued();
    CHECK(worked == 1 && refused == 1);
    auto after = r.ForSaveOr([&worked]() { ++worked; }, [&refused]() { ++refused; });
    after();
    CHECK(worked == 2 && refused == 1);
    auto noStale = r.ForSaveOr([&worked]() { ++worked; }, nullptr);
    ++r.Epoch();
    noStale();
    CHECK(worked == 2);

    Registry page;
    const auto initial = page.PageEpoch();
    CHECK(page.AcceptPage(initial));
    CHECK(page.Add("save", "advance", Phase::PreLoad, 1, [&]() { ++page.Epoch(); }));
    page.Run(Phase::PreLoad);
    const auto during = page.PageEpoch();
    CHECK(!page.AcceptPage(initial) && !page.AcceptPage(during));
    page.Run(Phase::Revert);
    page.Run(Phase::PostLoad);
    CHECK(!page.AcceptPage(initial) && !page.AcceptPage(during));
    CHECK(page.AcceptPage(page.PageEpoch()));

    std::function<void()> second;
    {
        const PageCall scope(page.PageEpoch());
        ++page.Epoch();  // a revert during parsing on a browser thread
        CHECK(page.OriginEpoch() != page.Epoch().load());
        second = page.ForSaveOr([&]() { ++worked; }, [&]() { ++refused; });
    }
    CHECK(page.OriginEpoch() == page.Epoch().load());
    second();
    CHECK(worked == 2 && refused == 2);

    // The shared registry is one object.
    CHECK(&Lifecycle() == &Lifecycle());

    std::puts("PASS save lifecycle: each phase runs in its own order, places taken once, a throwing step skipped, stale work dropped");
    return 0;
}
