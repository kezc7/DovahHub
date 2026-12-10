#include "core/Wall.h"

#include <algorithm>
#include <cmath>

namespace keepsakes::wall
{
    std::optional<Placement> OnWall(const Hit& a_hit, float a_feetZ, const Rules& a_rules, std::string* a_why)
    {
        const auto fail = [&](const char* a_reason) -> std::optional<Placement> {
            if (a_why) *a_why = a_reason;
            return std::nullopt;
        };
        const float length = std::sqrt(a_hit.normal.x * a_hit.normal.x + a_hit.normal.y * a_hit.normal.y + a_hit.normal.z * a_hit.normal.z);
        if (!(length > 1e-4f)) return fail("no surface");
        const float nz = a_hit.normal.z / length;
        if (std::abs(nz) > a_rules.maxTilt) return fail(nz > 0 ? "a floor, not a wall" : "a ceiling, not a wall");
        // flat to the wall: its normal laid level, so the object hangs upright even on a slightly leaning wall
        const float flat = std::sqrt(a_hit.normal.x * a_hit.normal.x + a_hit.normal.y * a_hit.normal.y);
        const float nx = a_hit.normal.x / flat, ny = a_hit.normal.y / flat;
        Placement p;
        p.heading = std::atan2(nx, ny);
        if (p.heading < 0) p.heading += 6.28318530718f;
        if (!a_rules.clampHeight) {
            if (a_hit.point.z < a_feetZ + a_rules.minAbove) return fail("too low");
            if (a_hit.point.z > a_feetZ + a_rules.maxAbove) return fail("too high");
        }
        p.position = { a_hit.point.x + nx * a_rules.standOff, a_hit.point.y + ny * a_rules.standOff,
            std::clamp(a_hit.point.z, a_feetZ + a_rules.minAbove, a_feetZ + a_rules.maxAbove) };
        if (a_why) a_why->clear();
        return p;
    }

    std::optional<Placement> OnSurface(const Hit& a_hit, float a_playerHeading, std::string* a_why)
    {
        const float length = std::sqrt(a_hit.normal.x * a_hit.normal.x + a_hit.normal.y * a_hit.normal.y + a_hit.normal.z * a_hit.normal.z);
        if (!(length > 1e-4f) || a_hit.normal.z / length < kFlatTop) {
            if (a_why) *a_why = "not a flat top";
            return std::nullopt;
        }
        Placement p;
        p.position = a_hit.point;
        // the player looks along their heading; the piece faces back at them
        p.heading = std::fmod(a_playerHeading + 3.14159265f, 6.28318530718f);
        if (p.heading < 0) p.heading += 6.28318530718f;
        if (a_why) a_why->clear();
        return p;
    }

    std::array<Vec3, 4> Corners(const Placement& a_at, const Rules& a_rules)
    {
        // across the wall: the heading's +X, (cos z, -sin z)
        const float rx = std::cos(a_at.heading), ry = -std::sin(a_at.heading);
        const float w = a_rules.halfWidth, h = a_rules.halfHeight;
        const auto& c = a_at.position;
        return { Vec3{ c.x - rx * w, c.y - ry * w, c.z - h }, Vec3{ c.x + rx * w, c.y + ry * w, c.z - h },
            Vec3{ c.x - rx * w, c.y - ry * w, c.z + h }, Vec3{ c.x + rx * w, c.y + ry * w, c.z + h } };
    }

    bool Flush(const Hit& a_centre, const std::array<std::optional<Hit>, 4>& a_corners, const Rules& a_rules, std::string* a_why)
    {
        const auto fail = [&](const char* a_reason) {
            if (a_why) *a_why = a_reason;
            return false;
        };
        const auto& n = a_centre.normal;
        const float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        if (!(length > 1e-4f)) return fail("no surface");
        for (const auto& corner : a_corners) {
            if (!corner) return fail("the wall doesn't reach its edge");
            const Vec3  d{ corner->point.x - a_centre.point.x, corner->point.y - a_centre.point.y, corner->point.z - a_centre.point.z };
            const float out = (d.x * n.x + d.y * n.y + d.z * n.z) / length;
            if (out > a_rules.flushTolerance) return fail("something stands out of the wall there");
            if (out < -a_rules.flushTolerance) return fail("the wall falls away there");
            const auto& m = corner->normal;
            const float mLength = std::sqrt(m.x * m.x + m.y * m.y + m.z * m.z);
            if (!(mLength > 1e-4f) || (m.x * n.x + m.y * n.y + m.z * n.z) / (mLength * length) < 0.94f) return fail("the wall bends there");
        }
        if (a_why) a_why->clear();
        return true;
    }

    std::string_view HintKey(std::string_view a_why)
    {
        if (a_why.empty() || a_why == "no camera or world yet") return {};
        if (a_why == "nothing within reach" || a_why == "no surface") return "Look at a wall within reach.";
        if (a_why == "a floor, not a wall") return "That's the floor. Look at a wall.";
        if (a_why == "a ceiling, not a wall") return "That's the ceiling. Look at a wall.";
        if (a_why == "too low") return "Too low. Aim higher.";
        if (a_why == "too high") return "Too high. Aim lower.";
        if (a_why == "the wall doesn't reach its edge" || a_why == "the wall falls away there") return "Not enough flat wall here.";
        if (a_why == "something stands out of the wall there") return "Something is in the way on the wall.";
        if (a_why == "the wall bends there") return "The wall bends here.";
        if (a_why == "not a flat top") return "Look at a table or the floor.";
        return "That isn't a wall that can take it. Look at a wall.";
    }

    std::string Hint(HintClock& a_clock, std::string_view a_key, double a_now)
    {
        if (a_key != a_clock.key) {
            a_clock.key = std::string(a_key);
            a_clock.heldSince = a_now;
        }
        if (a_key.empty()) {
            a_clock.shown.clear();  // a good spot: the next refusal is news again
            return {};
        }
        if (a_now - a_clock.heldSince < kHintHold) return {};
        if (a_clock.shown == a_key && a_now - a_clock.shownAt < kHintRepeat) return {};
        a_clock.shown = std::string(a_key);
        a_clock.shownAt = a_now;
        return a_clock.shown;
    }

    float Nudged(float a_z, float a_nudge, float a_feetZ, const Rules& a_rules)
    {
        return std::clamp(a_z + a_nudge, a_feetZ + a_rules.minAbove, a_feetZ + a_rules.maxAbove);
    }

    float Step(float a_nudge, int a_steps) { return std::clamp(a_nudge + kNudgeStep * static_cast<float>(a_steps), -kNudgeMost, kNudgeMost); }
}
