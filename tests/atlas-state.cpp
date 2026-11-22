// DHUB-95/96: the Map's layers and the trail (src/AtlasState.h): sampling with a minimum step and a new leg on a jump,
// one session per load, simplifying, the cap folding the oldest sessions into the grid, the page's JSON, the layer
// switches and the co-save. Never Skyrim proof. Build: xmake build dhub-test-atlas-state (runs it).
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "AtlasState.h"
#include "MapLayers.h"

#include <algorithm>
#include <cmath>
#include <random>

using namespace DovahHub::Atlas;

namespace
{
    // DHUB-165: the recursive reduction the work-list version replaced, kept here as the reference it must match.
    float RefDistance(const Point& a, const Point& b) { return std::hypot(a.x - b.x, a.y - b.y); }
    float RefLine(const Point& p, const Point& s, const Point& e)
    {
        const float dx = e.x - s.x, dy = e.y - s.y, length = dx * dx + dy * dy;
        if (length <= 0.0f) return RefDistance(p, s);
        const float t = std::clamp(((p.x - s.x) * dx + (p.y - s.y) * dy) / length, 0.0f, 1.0f);
        return RefDistance(p, { s.x + t * dx, s.y + t * dy });
    }
    void RefReduce(const std::vector<Point>& p, std::size_t first, std::size_t last, float tolerance, std::vector<bool>& keep)
    {
        if (last <= first + 1) return;
        float worst = 0;
        std::size_t at = first;
        for (std::size_t i = first + 1; i < last; ++i) {
            const auto d = RefLine(p[i], p[first], p[last]);
            if (d > worst) {
                worst = d;
                at = i;
            }
        }
        if (worst <= tolerance) return;
        keep[at] = true;
        RefReduce(p, first, at, tolerance, keep);
        RefReduce(p, at, last, tolerance, keep);
    }
    std::vector<Point> RefSimplify(const std::vector<Point>& p, float tolerance)
    {
        if (p.size() < 3) return p;
        std::vector<bool> keep(p.size(), false);
        keep.front() = keep.back() = true;
        RefReduce(p, 0, p.size() - 1, tolerance, keep);
        std::vector<Point> out;
        for (std::size_t i = 0; i < p.size(); ++i) if (keep[i]) out.push_back(p[i]);
        return out;
    }
    bool Same(const std::vector<Point>& a, const std::vector<Point>& b)
    {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const Point& x, const Point& y) { return x.x == y.x && x.y == y.y; });
    }
}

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

    // DHUB-165: the reduction runs on its own work list (no recursion) and keeps exactly the points the recursive one did.
    {
        std::mt19937 random(20261122);
        std::uniform_real_distribution<float> step(-600.0f, 600.0f);
        for (int path = 0; path < 300; ++path) {
            std::vector<Point> walk{ { 0, 0 } };
            const int length = 3 + path * 7;
            for (int i = 1; i < length; ++i) walk.push_back({ walk.back().x + step(random), walk.back().y + step(random) });
            for (const float tolerance : { 0.0f, 40.0f, kSimplifyTolerance, 2000.0f }) {
                CHECK(Same(Simplify(walk, tolerance), RefSimplify(walk, tolerance)));
            }
        }
        // A long winding trail, every point a corner (tolerance 0): it comes through whole, ends first and last.
        std::vector<Point> spiral;
        for (int i = 0; i < 200000; ++i) {
            const float angle = i * 0.01f, radius = 10.0f + i * 0.5f;
            spiral.push_back({ radius * std::cos(angle), radius * std::sin(angle) });
        }
        const auto all = Simplify(spiral, 0.0f);
        CHECK(all.size() > 2 && all.front().x == spiral.front().x && all.back().y == spiral.back().y);
    }
    std::cout << "PASS the reduction keeps what the recursive one kept, on 300 random paths, and takes a 200,000-point trail" << std::endl;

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

    // DHUB-140: one very long session with no load: the open session gives way too, so the record it saves loads.
    State marathon;
    BeginSession(marathon, 0);
    for (int i = 0; i < 60000; ++i) {
        // A zigzag simplifying can't shorten, now and then a jump to a new leg.
        Sample(marathon, tamriel, static_cast<float>((i % 400) * 300 + (i / 400) * 10), static_cast<float>((i % 2) * 2000 + (i / 400) * 7000), i * 0.0001);
    }
    CHECK(marathon.sessions.size() == 1 && marathon.sessions.back().open);
    CHECK(PointCount(marathon) <= kMaxPoints + kMaxPoints / 10 && !marathon.grid.empty());
    const auto longText = Encode(marathon);
    State longLoaded;
    CHECK(Decode(longText, longLoaded) && longLoaded.sessions.size() == 1 && longLoaded.grid == marathon.grid);
    std::cout << "PASS one 60,000-sample session stays under the cap, keeps its cells in the grid, and its record loads" << std::endl;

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

    // DHUB-97: a fake provider's answers, as DovahHub cleans them before the page sees them.
    {
        using DovahHub::MapLayers::Clean;
        const auto good = Clean(nlohmann::json::parse(R"({"pins":[{"x":1234.5,"y":-678.9,"title":"Frost","icon":"horse","open":"stable"},
            {"x":1,"y":2,"title":"Odd","icon":"dragon","open":"Not a tab!"},{"x":"far","y":2},{"y":3}],
            "lines":[{"points":[[0,0],[10,10],["x",1],[20,20]],"style":"route"},{"points":[[0,0]]},{"points":[[0,0],[5,5]],"style":"sparkly"}]})"));
        CHECK(good["pins"].size() == 2 && good["pins"][0]["icon"] == "horse" && good["pins"][0]["open"] == "stable");
        CHECK(good["pins"][1]["icon"] == "dot" && !good["pins"][1].contains("open"));  // an unknown icon is a dot; a bad tab id is dropped
        CHECK(good["lines"].size() == 2 && good["lines"][0]["points"].size() == 3 && good["lines"][0]["style"] == "route" && good["lines"][1]["style"] == "link");
        CHECK(Clean(nlohmann::json::parse("[]"))["pins"].empty() && Clean(nlohmann::json())["lines"].empty());
        nlohmann::json many{ { "pins", nlohmann::json::array() } };
        for (int i = 0; i < 600; ++i) many["pins"].push_back({ { "x", i }, { "y", i }, { "title", std::string(200, 'n') } });
        const auto capped = Clean(many);
        CHECK(capped["pins"].size() == DovahHub::MapLayers::kMaxPins && capped["pins"][0]["title"].get<std::string>().size() == 80);
    }
    std::cout << "PASS a provider's map layer is cleaned: known icons, tab ids, finite points, capped counts" << std::endl;

    // DHUB-98: kills counted per cell and worldspace, capped, kept in the co-save.
    {
        State fights;
        Kill(fights, tamriel, 100, 100);
        Kill(fights, tamriel, 2000, 2000);     // the same 2048-unit cell
        Kill(fights, tamriel, -100, 100);      // the next cell west (floor, not truncation)
        Kill(fights, solstheim, 100, 100);
        Kill(fights, "", 0, 0);
        Kill(fights, tamriel, std::nanf(""), 0);
        const auto here = KillsJson(fights, tamriel);
        CHECK(here["cell"] == kKillCell && here["cells"].size() == 2);
        bool twice = false, west = false;
        for (const auto& cell : here["cells"]) {
            if (cell[0] == 0 && cell[1] == 0) twice = cell[2] == 2;
            if (cell[0] == -1 && cell[1] == 0) west = cell[2] == 1;
        }
        CHECK(twice && west && KillsJson(fights, solstheim)["cells"].size() == 1);
        for (std::size_t i = 0; i < kMaxKillCells + 50; ++i) Kill(fights, tamriel, static_cast<float>(i) * kKillCell, 50000);
        CHECK(fights.kills.size() == kMaxKillCells);
        Kill(fights, tamriel, 100, 100);  // past the cap, an old cell still counts
        CHECK((fights.kills[{ tamriel, 0, 0 }] == 3));
        State back;
        CHECK(Decode(Encode(fights), back) && back.kills == fights.kills);
    }
    std::cout << "PASS kills are counted per cell and worldspace, capped at new cells, and kept in the co-save" << std::endl;
    return 0;
}
