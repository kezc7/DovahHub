// DHUB-225, DHUB-227: the rules of DovahHub's own person views (src/PreviewViews.h): frame formats a view reads, the
// key colour as an sRGB target stores it, view sizes, when a view draws, and the frame's turns under the budget.
// Built with DovahHub and run after every build (xmake target dhub-test-preview-views).
#include "PreviewViews.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

using namespace DovahHub::PreviewViews;

int main()
{
    // Formats: 8-bit both orders and 10-bit read as stored; anything else, or multisampled, is not read.
    CHECK(ClassifyFrame(kR8G8B8A8Unorm, 1).pixels == Pixels::Rgba8);
    CHECK(ClassifyFrame(kR8G8B8A8UnormSrgb, 1).srgbTarget);
    CHECK(ClassifyFrame(kR8G8B8A8UnormSrgb, 1).read == kR8G8B8A8Unorm);
    CHECK(ClassifyFrame(kB8G8R8A8UnormSrgb, 1).typeless == kB8G8R8A8Typeless);
    CHECK(ClassifyFrame(kR10G10B10A2Unorm, 1).pixels == Pixels::Rgb10);
    CHECK(ClassifyFrame(kR8G8B8A8Unorm, 4).pixels == Pixels::Unsupported);
    CHECK(ClassifyFrame(10 /* R16G16B16A16_FLOAT */, 1).pixels == Pixels::Unsupported);

    // The key: unchanged on a UNORM target, encoded on an sRGB one; a pixel within half a step is the key.
    CHECK(StoredChannel(0.25f, false) == 0.25f);
    CHECK(std::fabs(StoredChannel(0.5f, true) - 0.7354f) < 0.001f);
    CHECK(StoredChannel(-1.0f, false) == 0.0f && std::fabs(StoredChannel(2.0f, true) - 1.0f) < 1e-5f);
    const float key[3] = { 0.078f, 0.059f, 0.063f };
    const float same[3] = { 0.078f + 0.4f / 255.0f, 0.059f, 0.063f - 0.4f / 255.0f };
    const float near[3] = { 0.078f + 1.0f / 255.0f, 0.059f, 0.063f };
    CHECK(IsKey(same, key));
    CHECK(!IsKey(near, key));

    // Sizes: page px to device px by the frame's scale, held to the frame and the largest side, at least 16 px.
    auto size = ViewSize(300, 500, 1920, 1080, 3840, 2160);
    CHECK(size.valid && size.w == 600 && size.h == 1000);
    size = ViewSize(3000, 500, 1920, 1080, 1920, 1080);
    CHECK(size.w == 1920);
    CHECK(!ViewSize(10, 10, 1920, 1080, 1920, 1080).valid);
    CHECK(!ViewSize(300, 500, 0, 1080, 1920, 1080).valid);

    // Drawing: always while starting or not yet placed; after settling only on a change, a portrait, or the refresh.
    DrawNeed need;
    CHECK(!NeedsDraw(need));
    need.open = true;
    CHECK(NeedsDraw(need));
    need.drawnOnce = true;
    need.ready = true;
    need.framesSinceStart = kSettleFrames;
    need.signature = need.lastSignature = 7;
    CHECK(!NeedsDraw(need));
    need.signature = 8;
    CHECK(NeedsDraw(need));
    need.signature = 7;
    need.forced = true;
    CHECK(NeedsDraw(need));
    need.forced = false;
    need.framesSinceDraw = kRefreshFrames;
    CHECK(NeedsDraw(need));

    // Signatures: the same bytes the same hash, a change a different one.
    const float a = 1.0f, b = 1.0001f;
    CHECK(MixValue(kSignatureSeed, a) == MixValue(kSignatureSeed, a));
    CHECK(MixValue(kSignatureSeed, a) != MixValue(kSignatureSeed, b));

    // Turns: the newest first, then the longest-waited, within the budget; an overdue view draws anyway; one that
    // wants nothing never draws.
    std::vector<Turn> turns = {
        { 0, true, false, 1, 3.0 },
        { 1, true, true, 0, 3.0 },
        { 2, true, false, 3, 3.0 },
        { 3, false, false, 9, 3.0 },
    };
    auto order = PlanTurns(turns, 7.0);
    CHECK(order.size() == 2 && order[0] == 1 && order[1] == 2);
    turns[0].waited = kMaxWaitFrames;
    order = PlanTurns(turns, 7.0);
    CHECK(order.size() == 2 && order[0] == 1 && order[1] == 0);  // the overdue one goes before the budget runs out
    // A single view draws even when its last draw cost more than the budget.
    order = PlanTurns({ { 2, true, false, 0, 50.0 } }, 4.0);
    CHECK(order.size() == 1 && order[0] == 2);

    CHECK(ClampBudgetMs(0.0) == 0.0 && ClampBudgetMs(-3.0) == 0.0);
    CHECK(ClampBudgetMs(0.1) == 0.5 && ClampBudgetMs(99.0) == 20.0);

    Stats stats;
    CHECK(!stats.Any());
    stats.Drew(2.0);
    stats.Drew(4.0);
    ++stats.skipped;
    CHECK(stats.AverageMs() == 3.0 && stats.worstMs == 4.0);
    CHECK(Describe(stats, 1000.0).find("2.0 drawn/s") == 0);

    std::cout << "preview-views: all checks passed" << std::endl;
    return 0;
}
