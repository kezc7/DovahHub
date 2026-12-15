// DHUB-205, DHUB-283: src/RuntimeGate.h: DovahHub runs on Skyrim SE/AE 1.6.1170 and 1.7.104 only, and says so in one
// line on any other.
#include <cstdio>
#include <cstdlib>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#include "RuntimeGate.h"

using namespace DovahHub::RuntimeGate;

int main()
{
    static_assert(Supported(1, 6, 1170));
    static_assert(Supported(1, 7, 104));
    CHECK(Supported(1, 6, 1170));
    CHECK(Supported(1, 7, 104));    // Steam's newest (DHUB-283)
    // Every neighbour of the two stays off: other AE versions, the 1.7 releases before 104, and the mixes of the two.
    CHECK(!Supported(1, 7, 99));
    CHECK(!Supported(1, 7, 103));
    CHECK(!Supported(1, 7, 105));
    CHECK(!Supported(1, 7, 1170));
    CHECK(!Supported(1, 6, 104));
    CHECK(!Supported(1, 6, 1169));
    CHECK(!Supported(1, 6, 1171));
    CHECK(!Supported(1, 6, 1130));
    CHECK(!Supported(1, 6, 640));
    CHECK(!Supported(1, 8, 0));
    CHECK(!Supported(2, 6, 1170));
    CHECK(!Supported(2, 7, 104));
    CHECK(!Supported(1, 5, 97));    // SE: this is an AE-only build
    CHECK(!Supported(1, 4, 15));    // VR
    CHECK(!Supported(0, 0, 0));
    CHECK(UnsupportedLine(1, 7, 99, 0) ==
          "DovahHub does not run on Skyrim 1.7.99.0. It runs on Skyrim SE/AE 1.6.1170 and 1.7.104 only, so it stays off this session.");
    CHECK(UnsupportedLine(1, 5, 97, 0) ==
          "DovahHub does not run on Skyrim 1.5.97.0. It runs on Skyrim SE/AE 1.6.1170 and 1.7.104 only, so it stays off this session.");
    std::puts("PASS runtime gate: 1.6.1170 and 1.7.104 load; everything else gets one line and no load");
    return 0;
}
