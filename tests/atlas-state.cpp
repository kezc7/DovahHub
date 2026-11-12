// DHUB-95/96: the Map's layers and the trail (src/AtlasState.h): sampling with a minimum step and a new leg on a jump,
// one session per load, simplifying, the cap folding the oldest sessions into the grid, the page's JSON, the layer
// switches and the co-save. Never Skyrim proof. Build: xmake build dhub-test-atlas-state (runs it).
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "AtlasState.h"

using namespace DovahHub::Atlas;

int main()
{
    const std::string tamriel = "Skyrim.esm|0x3C", solstheim = "Dragonborn.esm|0x1";
    // Sampling: a step too small is dropped; a jump starts a new leg; another world is a new leg.
    State state;
    BeginSession(state, 1.0);
    CHECK(Sample(state, tamriel, 0, 0, 1.0));
    CHECK(!Sample(state, tamriel, 100, 0, 1.001));      // under the minimum step
    CHECK(Sample(state, tamriel, 400, 0, 1.002));
    CHECK(Sample(state, tamriel, 800, 300, 1.003));
    CHECK(Sample(state, tamriel, 60000, 300, 1.004));   // fast travel: a new leg
    CHECK(Sample(state, solstheim, 61000, 300, 1.005)); // another worldspace: a new leg
    CHECK(!Sample(state, "", 0, 0, 1.006) && !Sample(state, tamriel, std::nanf(""), 0, 1.006));
    const auto& session = state.sessions.back();
    CHECK(session.open && session.legs.size() == 3 && session.legs[0].points.size() == 3 && session.legs[1].points.size() == 1 && session.legs[2].world == solstheim);
    CHECK(session.end == 1.005);
    std::cout << "PASS sampling keeps a step of 256 units or more and starts a new leg on a jump or in another world" << std::endl;

    // Simplifying keeps the shape within the tolerance and the ends; a straight walk becomes two points.
    std::vector<Point> straight;
    for (int i = 0; i <= 50; ++i) straight.push_back({ static_cast<float>(i * 300), static_cast<float>(i % 2 ? 20 : -20) });
    CHECK(Simplify(straight, kSimplifyTolerance).size() == 2);
    const std::vector<Point> corner{ { 0, 0 }, { 1000, 0 }, { 2000, 0 }, { 2000, 1000 }, { 2000, 2000 } };
    const auto kept = Simplify(corner, kSimplifyTolerance);
    CHECK(kept.size() == 3 && kept[1].x == 2000 && kept[1].y == 0);
    // A new session finishes the last: simplified, legs of one point dropped.
    BeginSession(state, 2.0);
    CHECK(state.sessions.size() == 2 && !state.sessions[0].open && state.sessions[0].legs.size() == 1 && state.sessions[1].open);
    std::cout << "PASS simplifying keeps corners and ends within 160 units; a load finishes the last session" << std::endl;

    // The page: the legs in one worldspace, and the session list newest first.
    for (int i = 0; i < 10; ++i) Sample(state, tamriel, static_cast<float>(i * 500), static_cast<float>(i * 500), 2.0 + i * 0.001);
    const auto trail = TrailJson(state, tamriel);
    CHECK(trail["sessions"].size() == 2 && trail["sessions"][1]["open"] == true && trail["sessions"][1]["legs"][0].size() == 10);
    CHECK(TrailJson(state, solstheim)["sessions"].empty());  // its one-point leg was dropped
    const auto list = SessionsJson(state);
    CHECK(list.size() == 2 && list[0]["id"] == state.sessions.back().id && list[0]["points"] == 10);
    std::cout << "PASS the page gets one worldspace's legs and the sessions newest first" << std::endl;

    // The cap: the oldest finished sessions fold into the grid of cells they crossed.
    State big;
    for (int s = 0; s < 30; ++s) {
        BeginSession(big, s);
        for (int i = 0; i < 1500; ++i) Sample(big, tamriel, static_cast<float>(i * 300), static_cast<float>((i % 2) * 2000 + s * 50000), s + i * 0.0001);
    }
    BeginSession(big, 31);
    CHECK(PointCount(big) <= kMaxPoints && !big.grid.empty() && big.sessions.back().open);
    std::cout << "PASS over 20,000 points, the oldest sessions fold into the grid; the newest stay as routes" << std::endl;

    // Layers: remembered, with a default when never set.
    CHECK(LayerOn(state, "story", true) && !LayerOn(state, "trail", false));
    SetLayer(state, "trail", true);
    SetLayer(state, "story", false);
    CHECK(LayerOn(state, "trail", false) && !LayerOn(state, "story", true));
    std::cout << "PASS the layer switches are remembered, with a default until set" << std::endl;

    // The co-save: the same state back (loaded sessions are finished); malformed changes nothing.
    big.layers = state.layers;
    const auto text = Encode(big);
    State loaded;
    CHECK(Decode(text, loaded) && loaded.sessions.size() == big.sessions.size() && loaded.grid == big.grid && loaded.layers == big.layers && !loaded.sessions.back().open);
    State untouched = loaded;
    for (const auto& bad : { std::string("{"), std::string(R"({"nextId":1,"sessions":[{"id":1,"start":0,"end":0,"legs":[]}]})"),
                             std::string(R"({"nextId":5,"sessions":[{"id":1,"start":0,"end":0,"legs":[{"world":"","points":[]}]}]})") }) {
        CHECK(!Decode(bad, loaded));
    }
    CHECK(Encode(loaded) == Encode(untouched));
    std::cout << "PASS the co-save round trip, and a malformed record changes nothing" << std::endl;
    return 0;
}
