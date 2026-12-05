// DHUB-205: src/RuntimeGate.h: DovahHub runs on Skyrim SE/AE 1.6.1170 only, and says so in one line on any other.
#include <cstdio>
#include <cstdlib>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#include "RuntimeGate.h"

using namespace DovahHub::RuntimeGate;

int main()
{
    static_assert(Supported(1, 6, 1170));
    CHECK(Supported(1, 6, 1170));
    CHECK(!Supported(1, 7, 104));   // Steam's newest
    CHECK(!Supported(1, 6, 1130));
    CHECK(!Supported(1, 6, 640));
    CHECK(!Supported(1, 5, 97));    // SE: this is an AE-only build
    CHECK(!Supported(1, 4, 15));    // VR
    CHECK(!Supported(0, 0, 0));
    CHECK(UnsupportedLine(1, 7, 104, 0) ==
          "DovahHub does not run on Skyrim 1.7.104.0. It runs on Skyrim SE/AE 1.6.1170 only, so it stays off this session.");
    std::puts("PASS runtime gate: 1.6.1170 only; 1.7.104 and the rest get one line and no load");
    return 0;
}
