#ifndef DOVAHHUB_ATLAS_TEST
#include "pch.h"
#endif
#include "JsonRead.h"
#include "AtlasState.h"
#include <algorithm>
#include <cmath>

namespace DovahHub::Atlas
{
    using Json = nlohmann::json;

    namespace
    {
        float Distance(const Point& a_left, const Point& a_right)
        {
            return std::hypot(a_left.x - a_right.x, a_left.y - a_right.y);
        }

        float LineDistance(const Point& a_point, const Point& a_start, const Point& a_end)
        {
            const float dx = a_end.x - a_start.x, dy = a_end.y - a_start.y;
            const float length = dx * dx + dy * dy;
            if (length <= 0.0f) return Distance(a_point, a_start);
            const float t = std::clamp(((a_point.x - a_start.x) * dx + (a_point.y - a_start.y) * dy) / length, 0.0f, 1.0f);
            return Distance(a_point, { a_start.x + t * dx, a_start.y + t * dy });
        }

        // DHUB-165: the same reduction with its own work list, not recursion: a winding trail of thousands of points
        // recursed that deep, on the game's stack (the co-save writes from here).
        void Reduce(const std::vector<Point>& a_points, std::size_t a_first, std::size_t a_last, float a_tolerance, std::vector<bool>& a_keep)
        {
            std::vector<std::pair<std::size_t, std::size_t>> work{ { a_first, a_last } };
            while (!work.empty()) {
                const auto [first, last] = work.back();
                work.pop_back();
                if (last <= first + 1) continue;
                float worst = 0;
                std::size_t at = first;
                for (std::size_t i = first + 1; i < last; ++i) {
                    const auto d = LineDistance(a_points[i], a_points[first], a_points[last]);
                    if (d > worst) {
                        worst = d;
                        at = i;
                    }
                }
                if (worst <= a_tolerance) continue;
                a_keep[at] = true;
                work.emplace_back(at, last);
                work.emplace_back(first, at);
            }
        }

        void Finish(Session& a_session)
        {
            for (auto& leg : a_session.legs) leg.points = Simplify(leg.points, kSimplifyTolerance);
            std::erase_if(a_session.legs, [](const Leg& a_leg) { return a_leg.points.size() < 2; });
            a_session.open = false;
        }

        void Grid(State& a_state, const Session& a_session)
        {
            for (const auto& leg : a_session.legs) {
                for (std::size_t i = 0; i < leg.points.size(); ++i) {
                    // Along each line too, so a long straight stretch marks every cell it crosses.
                    const auto& a = leg.points[i];
                    const auto& b = i + 1 < leg.points.size() ? leg.points[i + 1] : a;
                    const int steps = (std::max)(1, static_cast<int>(Distance(a, b) / (kGridCell / 2)));
                    for (int s = 0; s <= steps; ++s) {
                        const float t = static_cast<float>(s) / static_cast<float>(steps);
                        a_state.grid.insert({ leg.world, static_cast<std::int32_t>(std::floor((a.x + t * (b.x - a.x)) / kGridCell)),
                                              static_cast<std::int32_t>(std::floor((a.y + t * (b.y - a.y)) / kGridCell)) });
                    }
                }
            }
        }
    }

    std::vector<Point> Simplify(const std::vector<Point>& a_points, float a_tolerance)
    {
        if (a_points.size() < 3) return a_points;
        std::vector<bool> keep(a_points.size(), false);
        keep.front() = keep.back() = true;
        Reduce(a_points, 0, a_points.size() - 1, a_tolerance, keep);
        std::vector<Point> out;
        for (std::size_t i = 0; i < a_points.size(); ++i) {
            if (keep[i]) out.push_back(a_points[i]);
        }
        return out;
    }

    void BeginSession(State& a_state, double a_days)
    {
        for (auto& session : a_state.sessions) {
            if (session.open) Finish(session);
        }
        std::erase_if(a_state.sessions, [](const Session& a_session) { return a_session.legs.empty() && !a_session.open; });
        Session fresh;
        fresh.id = a_state.nextId++;
        fresh.start = fresh.end = a_days;
        fresh.open = true;
        a_state.sessions.push_back(std::move(fresh));
        Cap(a_state);
    }

    bool Sample(State& a_state, std::string_view a_world, float a_x, float a_y, double a_days)
    {
        if (!std::isfinite(a_x) || !std::isfinite(a_y) || a_world.empty()) return false;
        if (a_state.sessions.empty() || !a_state.sessions.back().open) BeginSession(a_state, a_days);
        auto& session = a_state.sessions.back();
        const Point here{ a_x, a_y };
        Leg* leg = session.legs.empty() ? nullptr : &session.legs.back();
        if (leg && leg->world == a_world && !leg->points.empty()) {
            const auto step = Distance(leg->points.back(), here);
            if (step < kMinStep) return false;
            if (step > kMaxJump) leg = nullptr;  // fast travel or a load: a new leg, no line across the map
        } else {
            leg = nullptr;
        }
        if (!leg) {
            session.legs.push_back({ std::string(a_world), {} });
            leg = &session.legs.back();
        }
        leg->points.push_back(here);
        session.end = (std::max)(session.end, a_days);
        if (PointCount(a_state) > kMaxPoints + kMaxPoints / 10) {
            Settle(a_state);
            Cap(a_state);
        }
        return true;
    }

    void Settle(State& a_state)
    {
        for (auto& session : a_state.sessions) {
            if (!session.open) continue;
            for (auto& leg : session.legs) leg.points = Simplify(leg.points, kSimplifyTolerance);
        }
    }

    std::size_t PointCount(const State& a_state)
    {
        std::size_t total = 0;
        for (const auto& session : a_state.sessions) {
            for (const auto& leg : session.legs) total += leg.points.size();
        }
        return total;
    }

    void Cap(State& a_state)
    {
        while ((PointCount(a_state) > kMaxPoints || a_state.sessions.size() > kMaxSessions) && !a_state.sessions.empty() && !a_state.sessions.front().open) {
            Grid(a_state, a_state.sessions.front());
            a_state.sessions.erase(a_state.sessions.begin());
        }
        // DHUB-140: the open session alone over the cap (a very long session with no load). Its cells go into the grid,
        // then its oldest legs, and if need be the oldest points of its first leg, give way down to nine tenths of the
        // cap, so the record saved always loads (Decode refuses more than twice the cap) and this runs seldom.
        if (PointCount(a_state) > kMaxPoints && !a_state.sessions.empty() && a_state.sessions.back().open) {
            auto& open = a_state.sessions.back();
            Grid(a_state, open);
            constexpr std::size_t keep = kMaxPoints - kMaxPoints / 10;
            while (PointCount(a_state) > keep && open.legs.size() > 1) {
                open.legs.erase(open.legs.begin());
            }
            if (const auto total = PointCount(a_state); total > keep && !open.legs.empty()) {
                auto& points = open.legs.front().points;
                const auto drop = (std::min)(points.size(), total - keep);
                points.erase(points.begin(), points.begin() + static_cast<std::ptrdiff_t>(drop));
            }
        }
    }

    void Kill(State& a_state, std::string_view a_world, float a_x, float a_y)
    {
        if (a_world.empty() || !std::isfinite(a_x) || !std::isfinite(a_y)) return;
        const auto cell = std::make_tuple(std::string(a_world), static_cast<std::int32_t>(std::floor(a_x / kKillCell)), static_cast<std::int32_t>(std::floor(a_y / kKillCell)));
        const auto it = a_state.kills.find(cell);
        if (it != a_state.kills.end()) {
            ++it->second;
        } else if (a_state.kills.size() < kMaxKillCells) {
            a_state.kills.emplace(cell, 1u);
        }
    }

    Json KillsJson(const State& a_state, std::string_view a_world)
    {
        Json cells = Json::array();
        for (const auto& [cell, count] : a_state.kills) {
            if (std::get<0>(cell) == a_world) cells.push_back({ std::get<1>(cell), std::get<2>(cell), count });
        }
        return { { "cells", std::move(cells) }, { "cell", kKillCell } };
    }

    bool LayerOn(const State& a_state, std::string_view a_id, bool a_fallback)
    {
        const auto it = a_state.layers.find(std::string(a_id));
        return it == a_state.layers.end() ? a_fallback : it->second;
    }

    void SetLayer(State& a_state, std::string_view a_id, bool a_on)
    {
        if (a_id.empty() || a_id.size() > 64) return;
        if (a_state.layers.size() >= 64 && !a_state.layers.contains(std::string(a_id))) return;
        a_state.layers[std::string(a_id)] = a_on;
    }

    Json TrailJson(const State& a_state, std::string_view a_world)
    {
        Json sessions = Json::array();
        for (const auto& session : a_state.sessions) {
            Json legs = Json::array();
            for (const auto& leg : session.legs) {
                if (leg.world != a_world || leg.points.size() < 2) continue;
                Json points = Json::array();
                for (const auto& p : leg.points) points.push_back({ std::round(p.x), std::round(p.y) });
                legs.push_back(std::move(points));
            }
            if (!legs.empty()) sessions.push_back({ { "id", session.id }, { "start", session.start }, { "end", session.end }, { "open", session.open }, { "legs", std::move(legs) } });
        }
        Json grid = Json::array();
        for (const auto& [world, gx, gy] : a_state.grid) {
            if (world == a_world) grid.push_back({ gx, gy });
        }
        return { { "sessions", std::move(sessions) }, { "grid", std::move(grid) }, { "cell", kGridCell } };
    }

    Json SessionsJson(const State& a_state)
    {
        Json out = Json::array();
        for (auto it = a_state.sessions.rbegin(); it != a_state.sessions.rend(); ++it) {
            std::size_t points = 0;
            std::set<std::string> worlds;
            for (const auto& leg : it->legs) {
                points += leg.points.size();
                worlds.insert(leg.world);
            }
            out.push_back({ { "id", it->id }, { "start", it->start }, { "end", it->end }, { "open", it->open }, { "points", points },
                            { "worlds", Json(std::vector<std::string>(worlds.begin(), worlds.end())) } });
        }
        return out;
    }

    std::string Encode(const State& a_state)
    {
        Json sessions = Json::array();
        for (const auto& session : a_state.sessions) {
            Json legs = Json::array();
            for (const auto& leg : session.legs) {
                Json points = Json::array();
                for (const auto& p : leg.points) points.push_back({ std::round(p.x), std::round(p.y) });
                legs.push_back({ { "world", leg.world }, { "points", std::move(points) } });
            }
            sessions.push_back({ { "id", session.id }, { "start", session.start }, { "end", session.end }, { "legs", std::move(legs) } });
        }
        Json grid = Json::array();
        for (const auto& [world, gx, gy] : a_state.grid) grid.push_back({ world, gx, gy });
        Json kills = Json::array();
        for (const auto& [cell, count] : a_state.kills) kills.push_back({ std::get<0>(cell), std::get<1>(cell), std::get<2>(cell), count });
        return Json{ { "nextId", a_state.nextId }, { "sessions", std::move(sessions) }, { "grid", std::move(grid) }, { "layers", a_state.layers }, { "kills", std::move(kills) } }
            .dump(-1, ' ', false, Json::error_handler_t::replace);
    }

    bool Decode(std::string_view a_text, State& a_state)
    {
        try {
            const auto json = Json::parse(a_text);
            if (!json.is_object() || !json.at("sessions").is_array() || json.at("sessions").size() > kMaxSessions) return false;
            State loaded;
            loaded.nextId = json.at("nextId").get<std::uint32_t>();
            std::set<std::uint32_t> ids;
            std::size_t points = 0;
            for (const auto& row : json.at("sessions")) {
                Session session;
                session.id = row.at("id").get<std::uint32_t>();
                if (!session.id || session.id >= loaded.nextId || !ids.insert(session.id).second) return false;
                session.start = row.at("start").get<double>();
                session.end = row.at("end").get<double>();
                if (!std::isfinite(session.start) || !std::isfinite(session.end)) return false;
                for (const auto& legRow : row.at("legs")) {
                    Leg leg;
                    leg.world = legRow.at("world").get<std::string>();
                    if (leg.world.empty() || leg.world.size() > 120) return false;
                    for (const auto& p : legRow.at("points")) {
                        const auto x = p.at(0).get<float>(), y = p.at(1).get<float>();
                        if (!std::isfinite(x) || !std::isfinite(y)) return false;
                        leg.points.push_back({ x, y });
                        if (++points > kMaxPoints * 2) return false;
                    }
                    session.legs.push_back(std::move(leg));
                }
                loaded.sessions.push_back(std::move(session));  // loaded sessions are finished: a load begins a new one
            }
            for (const auto& cell : DovahHub::JsonRead::Value(json, "grid", Json::array())) {
                if (loaded.grid.size() >= 200000) break;
                loaded.grid.insert({ cell.at(0).get<std::string>(), cell.at(1).get<std::int32_t>(), cell.at(2).get<std::int32_t>() });
            }
            for (const auto& cell : DovahHub::JsonRead::Value(json, "kills", Json::array())) {
                if (loaded.kills.size() >= kMaxKillCells) break;
                loaded.kills[{ cell.at(0).get<std::string>(), cell.at(1).get<std::int32_t>(), cell.at(2).get<std::int32_t>() }] = cell.at(3).get<std::uint32_t>();
            }
            for (const auto& [id, on] : DovahHub::JsonRead::Value(json, "layers", Json::object()).items()) {
                if (on.is_boolean()) SetLayer(loaded, id, on.get<bool>());
            }
            a_state = std::move(loaded);
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }
}
