// DHUB-82: where the game-thread pump hooks on each runtime (src/api/DovahGameThread.h): SE 1.5.97, AE and VR pick
// their IDs and the offset tried first, and a call that isn't at its offset is found in the main loop by its target,
// only when there's exactly one. Built with DovahHub and run after every build (xmake target dhub-test-pump-hook-site).
#define DOVAH_GAME_THREAD_QUEUE_ONLY
#include "api/DovahGameThread.h"

#include <cstdlib>
#include <iostream>
#include <vector>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

using namespace DovahGameThread::detail;

namespace
{
    // A 5-byte call at a_at to a_target, in code that starts at a_base.
    void Call(std::vector<std::uint8_t>& a_code, std::uintptr_t a_base, std::size_t a_at, std::uintptr_t a_target)
    {
        a_code[a_at] = 0xE8;
        const auto rel = static_cast<std::int32_t>(static_cast<std::intptr_t>(a_target) - static_cast<std::intptr_t>(a_base + a_at + 5));
        std::memcpy(a_code.data() + a_at + 1, &rel, sizeof(rel));
    }
}

int main()
{
    // Each runtime's IDs and first offset. VR's Address Library is keyed by SE's IDs.
    constexpr auto se = SiteFor(Runtime::SE), ae = SiteFor(Runtime::AE), vr = SiteFor(Runtime::VR);
    static_assert(se.loopId == 35551 && se.updateId == 35565 && se.callOffset == 0x11F);
    static_assert(ae.loopId == 36544 && ae.updateId == 36564 && ae.callOffset == 0x160);
    static_assert(vr.loopId == 35551 && vr.updateId == 35565 && vr.callOffset == 0x11F);
    CHECK(std::string(RuntimeName(Runtime::SE)) == "SE" && std::string(RuntimeName(Runtime::AE)) == "AE" && std::string(RuntimeName(Runtime::VR)) == "VR");

    const std::uintptr_t base = 0x140600000, update = 0x140605EA0, other = 0x140700000;
    constexpr std::uint8_t kNop = 0x90;
    std::vector<std::uint8_t> code(kLoopScanBytes, kNop);

    // A call's target, forwards and backwards.
    Call(code, base, 0x10, update);
    CHECK(CallTarget(code.data(), base, 0x10) == update);
    Call(code, base, 0x20, base);
    CHECK(CallTarget(code.data(), base, 0x20) == base);

    // The one call to Main::Update is found wherever it is; calls elsewhere don't count.
    std::fill(code.begin(), code.end(), kNop);
    Call(code, base, 0x40, other);
    Call(code, base, 0x160, update);
    Call(code, base, 0x200, other);
    CHECK(FindUpdateCall(code.data(), code.size(), base, update) == 0x160);
    // The same code at another address: the displacement still decides.
    CHECK(FindUpdateCall(code.data(), code.size(), base + 0x1000, update) == kNoCall);

    // Two calls to it: not certain, so nothing.
    Call(code, base, 0x11F, update);
    CHECK(FindUpdateCall(code.data(), code.size(), base, update) == kNoCall);

    // None: nothing.
    std::fill(code.begin(), code.end(), kNop);
    Call(code, base, 0x50, other);
    CHECK(FindUpdateCall(code.data(), code.size(), base, update) == kNoCall);

    // A call that would run past the end isn't read.
    std::fill(code.begin(), code.end(), kNop);
    code[code.size() - 3] = 0xE8;
    CHECK(FindUpdateCall(code.data(), code.size(), base, update) == kNoCall);
    Call(code, base, code.size() - 5, update);
    CHECK(FindUpdateCall(code.data(), code.size(), base, update) == code.size() - 5);

    // At SE's (and VR's) offset, it's found there.
    std::fill(code.begin(), code.end(), kNop);
    Call(code, base, 0x11F, update);
    CHECK(FindUpdateCall(code.data(), code.size(), base, update) == 0x11F);

    std::cout << "PASS pump hook site: SE, AE and VR IDs and offsets; the call to Main::Update found by its target, only when it's the only one" << std::endl;
    return 0;
}
