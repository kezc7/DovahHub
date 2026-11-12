#pragma once
// DHUB-95/96: the Map's layers and the trail. Pure state and rules, no game pointers, so tests/atlas-state.cpp checks
// them without Skyrim. hub/Atlas.inc samples the player's position and answers the page.
//  - Layers: a checkbox each, remembered per character (the co-save).
//  - The trail: a point every few seconds outdoors, on foot or horseback. A jump too far for a few seconds (fast travel,
//    a load, a door to another worldspace) starts a new leg instead of drawing a line across the map. Interiors add
//    nothing, so an interior counts as the door you entered by.
//  - Each session's legs are simplified (Douglas-Peucker) when it ends and at save. The total kept per character is
//    capped; the oldest sessions then merge into a coarse "ever been here" grid of exterior cells.

#ifdef max
#    undef max
#endif

#include "third_party/nlohmann/json.hpp"
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace DovahHub::Atlas
{
    inline constexpr std::size_t kMaxPoints = 20000;     // per character, every session together
    inline constexpr std::size_t kMaxSessions = 400;
    inline constexpr float kMinStep = 256.0f;            // game units between samples kept (about 3.6 m)
    inline constexpr float kMaxJump = 6000.0f;           // farther in one sample: a new leg (fast travel, a load)
    inline constexpr float kSimplifyTolerance = 160.0f;  // game units a simplified leg may stray from the walked one
    inline constexpr float kGridCell = 4096.0f;          // one exterior cell

    struct Point
    {
        float x = 0, y = 0;
    };

    struct Leg
    {
        std::string world;  // the root worldspace's FormKey
        std::vector<Point> points;
    };

    struct Session
    {
        std::uint32_t id = 0;
        double start = 0, end = 0;  // game days
        std::vector<Leg> legs;
        bool open = false;          // the current session, still being walked
    };

    struct State
    {
        std::uint32_t nextId = 1;
        std::vector<Session> sessions;                                  // oldest first
        std::set<std::tuple<std::string, std::int32_t, std::int32_t>> grid;  // (world, cell x, cell y) ever walked
        std::map<std::string, bool> layers;                             // layer id -> shown
        // DHUB-98: where the player's kills were, counted per cell of kKillCell units, for the "Where you fight" heat map.
        std::map<std::tuple<std::string, std::int32_t, std::int32_t>, std::uint32_t> kills;
    };

    inline constexpr float kKillCell = 2048.0f;
    inline constexpr std::size_t kMaxKillCells = 6000;
    // DHUB-98: a kill at that place. Past the cap, a new cell is left out (the old ones keep counting).
    void Kill(State& state, std::string_view world, float x, float y);
    // [[cell x, cell y, count], ...] in that worldspace, and the cell size.
    nlohmann::json KillsJson(const State& state, std::string_view world);

    // A new session starts (a save loaded, a new game): the last one is finished and simplified.
    void BeginSession(State& state, double days);
    // A sample outdoors. Returns true when it was kept.
    bool Sample(State& state, std::string_view world, float x, float y, double days);
    // The open session's legs simplified (at save; the session stays open).
    void Settle(State& state);
    // Douglas-Peucker on one leg's points.
    std::vector<Point> Simplify(const std::vector<Point>& points, float tolerance);
    std::size_t PointCount(const State& state);
    // Over kMaxPoints or kMaxSessions: the oldest finished sessions go into the grid.
    void Cap(State& state);

    bool LayerOn(const State& state, std::string_view id, bool fallback);
    void SetLayer(State& state, std::string_view id, bool on);

    // For the page: every session's legs in that worldspace, the grid's cells there, and the session list.
    nlohmann::json TrailJson(const State& state, std::string_view world);
    nlohmann::json SessionsJson(const State& state);

    std::string Encode(const State& state);
    bool Decode(std::string_view text, State& state);
}
