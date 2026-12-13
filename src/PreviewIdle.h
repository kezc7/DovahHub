#pragma once

// DHUB-231: the idle a person preview keeps playing while a page pauses the game. Engine-free rules
// (tests/preview-idle.cpp): which part of the clip is baked into DovahHub's own frames, the clip's clock on our own
// time, the crossfade where a long clip's window wraps, the fade in from the paused pose and back out, the blend of two
// rotations and the conversion between a quaternion and a bone's rotation. The engine side (hub/PersonViews.inc) reads
// the clip the live actor's graph was playing when the game paused, bakes it once, and writes the copy's bones only.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace DovahHub::PreviewIdle
{
    // hkbClipGenerator::PlaybackMode's order.
    enum class Mode : std::uint8_t
    {
        SinglePlay = 0,
        Looping = 1,
        UserControlled = 2,
        PingPong = 3,
    };

    inline constexpr float kFps = 30.0f;            // baked frames a second
    inline constexpr float kMaxWindowSec = 12.0f;   // a longer clip is baked for this long and loops with a crossfade
    inline constexpr float kBlendSec = 0.35f;       // in from the paused pose, out to it, and across a window's wrap
    inline constexpr float kMaxDeltaSec = 0.1f;     // a long frame moves the clock no further
    inline constexpr float kMinDurationSec = 0.1f;
    inline constexpr int kMaxTracks = 512;
    inline constexpr float kCloseRotation = 0.1f;   // a sampled bone within this of the paused pose matches it (matrix entries)

    inline Mode ModeOf(std::uint8_t a_engine)
    {
        return a_engine <= 3 ? static_cast<Mode>(a_engine) : Mode::Looping;
    }

    // Only a clip the graph keeps playing is an idle: a one-shot or a held clip would end or stand still.
    inline bool Plays(Mode a_mode)
    {
        return a_mode == Mode::Looping || a_mode == Mode::PingPong;
    }

    inline const char* ModeName(Mode a_mode)
    {
        switch (a_mode) {
        case Mode::SinglePlay: return "one-shot";
        case Mode::Looping: return "looping";
        case Mode::UserControlled: return "held";
        case Mode::PingPong: return "ping-pong";
        }
        return "?";
    }

    // A speed taken as given (finite, 0.05 to 5); others play at 1. Backward clips play forward.
    inline float Speed(float a_engine)
    {
        const float s = std::fabs(a_engine);
        return std::isfinite(a_engine) && s >= 0.05f && s <= 5.0f ? s : 1.0f;
    }

    inline float Smooth(float a_x)
    {
        const float x = std::clamp(a_x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }

    // What is baked: the whole clip when it is short enough (it wraps as the engine wraps it), or a window of it from
    // where the graph stood, which loops with a crossfade.
    struct Plan
    {
        bool valid = false;
        bool whole = false;
        Mode mode = Mode::Looping;
        float duration = 0.0f;
        float lo = 0.0f;      // the window's start in the clip's own time
        float window = 0.0f;  // seconds baked
        int frames = 0;
        float startSec = 0.0f;  // where the clock starts in the window

        // The clip's own time of baked frame a_i.
        float SampleTime(int a_i) const
        {
            const float t = lo + window * static_cast<float>(a_i) / static_cast<float>((std::max)(frames - 1, 1));
            if (whole) {
                return std::clamp(t, 0.0f, duration);
            }
            return t >= duration ? t - duration : t;
        }
    };

    inline Plan MakePlan(float a_duration, float a_engineTime, std::uint8_t a_mode)
    {
        Plan plan;
        plan.mode = ModeOf(a_mode);
        if (!std::isfinite(a_duration) || a_duration < kMinDurationSec || !Plays(plan.mode)) {
            return plan;
        }
        const float at = std::isfinite(a_engineTime) ? std::clamp(a_engineTime, 0.0f, a_duration) : 0.0f;
        plan.duration = a_duration;
        plan.whole = a_duration <= kMaxWindowSec;
        if (plan.whole) {
            plan.lo = 0.0f;
            plan.window = a_duration;
            plan.startSec = at;
        } else {
            plan.mode = Mode::Looping;  // a window of a long ping-pong clip loops like any other
            plan.lo = at;
            plan.window = kMaxWindowSec;
            plan.startSec = 0.0f;
        }
        plan.frames = static_cast<int>(std::ceil(plan.window * kFps)) + 1;
        plan.valid = true;
        return plan;
    }

    // Two baked frames and how far between them.
    struct FrameLerp
    {
        int i0 = 0, i1 = 0;
        float f = 0.0f;
    };

    inline FrameLerp FrameAt(const Plan& a_plan, float a_windowSec)
    {
        FrameLerp out;
        if (!a_plan.valid || a_plan.frames < 2) {
            return out;
        }
        const float pos = std::clamp(a_windowSec / a_plan.window, 0.0f, 1.0f) * static_cast<float>(a_plan.frames - 1);
        out.i0 = (std::min)(static_cast<int>(pos), a_plan.frames - 1);
        out.i1 = (std::min)(out.i0 + 1, a_plan.frames - 1);
        out.f = pos - static_cast<float>(out.i0);
        return out;
    }

    // One frame's sample: frame a, crossfaded toward frame b by s, laid over the paused pose by weight.
    struct Sample
    {
        FrameLerp a, b;
        float s = 0.0f;
        float weight = 0.0f;
        float windowSec = 0.0f;  // where a is (for the log and the view's signature)
    };

    // The clock: it runs on our own time while the game is paused, fades the clip in over the paused pose, and
    // fades it out again once the game runs (the live pose takes over).
    struct Player
    {
        Plan plan;
        float speed = 1.0f;
        float clock = 0.0f;  // seconds played, at the clip's speed, from the plan's start
        float mix = 0.0f;    // 0: the paused pose, 1: the clip

        void Start(const Plan& a_plan, float a_speed)
        {
            plan = a_plan;
            speed = Speed(a_speed);
            clock = 0.0f;
            mix = 0.0f;
        }

        // The time in the window, wrapping as the plan says; a window crossfades its tail into its head.
        Sample At(float a_clock) const
        {
            Sample out;
            if (!plan.valid) {
                return out;
            }
            const float w = plan.window;
            if (plan.whole) {
                float t = plan.startSec + a_clock;
                if (plan.mode == Mode::PingPong) {
                    const float period = 2.0f * w;
                    t = std::fmod(t, period);
                    t = t > w ? period - t : t;
                } else {
                    t = std::fmod(t, w);
                }
                out.windowSec = std::clamp(t, 0.0f, w);
                out.a = FrameAt(plan, out.windowSec);
                return out;
            }
            const float period = w - kBlendSec;
            if (a_clock < period) {
                out.windowSec = a_clock;
                out.a = FrameAt(plan, out.windowSec);
                return out;
            }
            const float v = std::fmod(a_clock, period);
            if (v < kBlendSec) {
                out.windowSec = v + period;  // the tail, fading into the head
                out.a = FrameAt(plan, out.windowSec);
                out.b = FrameAt(plan, v);
                out.s = Smooth(v / kBlendSec);
            } else {
                out.windowSec = v;
                out.a = FrameAt(plan, v);
            }
            return out;
        }

        // Moves the clock by a_dt (seconds of our own time) and the mix toward the clip while a_paused, back to
        // the paused pose otherwise.
        Sample Advance(float a_dt, bool a_paused)
        {
            const float dt = std::isfinite(a_dt) ? std::clamp(a_dt, 0.0f, kMaxDeltaSec) : 0.0f;
            clock += dt * speed;
            if (clock > 3600.0f) {
                clock = std::fmod(clock, plan.whole ? (plan.mode == Mode::PingPong ? 2.0f * plan.window : plan.window) :
                                                     (std::max)(plan.window - kBlendSec, 0.01f));
            }
            mix = std::clamp(mix + (a_paused ? dt : -dt) / kBlendSec, 0.0f, 1.0f);
            Sample out = At(clock);
            out.weight = Smooth(mix);
            return out;
        }

        bool Faded() const { return mix <= 0.0f; }
    };

    struct Quat
    {
        float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    };

    inline Quat Normalised(const Quat& a_q)
    {
        const float len = std::sqrt(a_q.x * a_q.x + a_q.y * a_q.y + a_q.z * a_q.z + a_q.w * a_q.w);
        if (!(len > 1e-6f) || !std::isfinite(len)) {
            return Quat{};
        }
        return { a_q.x / len, a_q.y / len, a_q.z / len, a_q.w / len };
    }

    // Normalised lerp along the shorter arc; close enough to a slerp between neighbouring frames and over a fade.
    inline Quat Nlerp(const Quat& a_from, const Quat& a_to, float a_t)
    {
        const float dot = a_from.x * a_to.x + a_from.y * a_to.y + a_from.z * a_to.z + a_from.w * a_to.w;
        const float sign = dot < 0.0f ? -1.0f : 1.0f;
        const float t = std::clamp(a_t, 0.0f, 1.0f);
        return Normalised({ a_from.x + (a_to.x * sign - a_from.x) * t, a_from.y + (a_to.y * sign - a_from.y) * t,
                            a_from.z + (a_to.z * sign - a_from.z) * t, a_from.w + (a_to.w * sign - a_from.w) * t });
    }

    // A sampled rotation the view takes: finite and of about unit length.
    inline bool Usable(const Quat& a_q)
    {
        const float len2 = a_q.x * a_q.x + a_q.y * a_q.y + a_q.z * a_q.z + a_q.w * a_q.w;
        return std::isfinite(len2) && len2 > 0.8f && len2 < 1.2f;
    }

    // A rotation as the 3 x 3 a bone keeps (m[row][column]). Unflipped: the matrix that turns a column vector,
    // which is how NiMatrix3 holds it. Flipped: its transpose. The view checks which of the two matches the paused
    // pose before it writes anything.
    inline void ToMatrix(const Quat& a_q, bool a_flipped, float a_m[3][3])
    {
        const Quat q = Normalised(a_q);
        const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
        const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
        const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
        const float m[3][3]{ { 1.0f - 2.0f * (yy + zz), 2.0f * (xy - wz), 2.0f * (xz + wy) },
                             { 2.0f * (xy + wz), 1.0f - 2.0f * (xx + zz), 2.0f * (yz - wx) },
                             { 2.0f * (xz - wy), 2.0f * (yz + wx), 1.0f - 2.0f * (xx + yy) } };
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                a_m[r][c] = a_flipped ? m[c][r] : m[r][c];
            }
        }
    }

    // The quaternion of a bone's rotation (scale already taken out); the inverse of ToMatrix.
    inline Quat FromMatrix(const float a_in[3][3], bool a_flipped)
    {
        float m[3][3];
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                m[r][c] = a_flipped ? a_in[c][r] : a_in[r][c];
            }
        }
        Quat q;
        const float trace = m[0][0] + m[1][1] + m[2][2];
        if (trace > 0.0f) {
            const float s = std::sqrt(trace + 1.0f) * 2.0f;
            q = { (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, 0.25f * s };
        } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
            const float s = std::sqrt(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2.0f;
            q = { 0.25f * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s, (m[2][1] - m[1][2]) / s };
        } else if (m[1][1] > m[2][2]) {
            const float s = std::sqrt(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2.0f;
            q = { (m[0][1] + m[1][0]) / s, 0.25f * s, (m[1][2] + m[2][1]) / s, (m[0][2] - m[2][0]) / s };
        } else {
            const float s = std::sqrt(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2.0f;
            q = { (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25f * s, (m[1][0] - m[0][1]) / s };
        }
        return Normalised(q);
    }

    // The largest gap between two rotations' matrix entries.
    inline float RotationGap(const float a_a[3][3], const float a_b[3][3])
    {
        float gap = 0.0f;
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                gap = (std::max)(gap, std::fabs(a_a[r][c] - a_b[r][c]));
            }
        }
        return std::isfinite(gap) ? gap : 2.0f;
    }

    // Whether a clip, sampled where the graph stood, is the pose the game paused on: enough of its bones match.
    inline bool PoseMatches(int a_close, int a_compared)
    {
        return a_compared >= 8 && a_close * 2 >= a_compared;
    }
}
