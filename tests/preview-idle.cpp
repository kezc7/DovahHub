// DHUB-231: the rules of the idle a person preview keeps playing while a page pauses the game (src/PreviewIdle.h):
// what is baked, the clock and its wraps, the fades, and the rotation maths. Built with DovahHub and run after every
// build (xmake target dhub-test-preview-idle).
#include "PreviewIdle.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

using namespace DovahHub::PreviewIdle;

namespace
{
    bool Near(float a_a, float a_b, float a_tolerance = 1e-4f) { return std::fabs(a_a - a_b) <= a_tolerance; }
}

int main()
{
    // Only clips the graph keeps playing are idles; a short one is baked whole, from where the graph stood.
    CHECK(!MakePlan(4.0f, 1.0f, 0).valid);  // one-shot
    CHECK(!MakePlan(4.0f, 1.0f, 2).valid);  // held
    CHECK(!MakePlan(0.05f, 0.0f, 1).valid);
    CHECK(!MakePlan(NAN, 0.0f, 1).valid);
    auto plan = MakePlan(4.0f, 1.5f, 1);
    CHECK(plan.valid && plan.whole && plan.lo == 0.0f && plan.window == 4.0f && plan.startSec == 1.5f);
    CHECK(plan.frames == 121);
    CHECK(plan.SampleTime(0) == 0.0f && Near(plan.SampleTime(120), 4.0f) && Near(plan.SampleTime(60), 2.0f));
    CHECK(MakePlan(4.0f, 9.0f, 1).startSec == 4.0f);  // a time past the end is held to it
    CHECK(ModeOf(7) == Mode::Looping && ModeOf(3) == Mode::PingPong);

    // A long clip: a window from where the graph stood, wrapping past the clip's end.
    plan = MakePlan(30.0f, 25.0f, 1);
    CHECK(plan.valid && !plan.whole && plan.lo == 25.0f && plan.window == kMaxWindowSec && plan.startSec == 0.0f);
    CHECK(Near(plan.SampleTime(0), 25.0f) && Near(plan.SampleTime(plan.frames - 1), 7.0f));
    CHECK(MakePlan(30.0f, 0.0f, 3).mode == Mode::Looping);

    // Frames: between two, and held at the ends.
    plan = MakePlan(4.0f, 0.0f, 1);
    auto f = FrameAt(plan, 2.0f + 1.0f / 60.0f);
    CHECK(f.i0 == 60 && f.i1 == 61 && Near(f.f, 0.5f, 1e-3f));
    f = FrameAt(plan, 99.0f);
    CHECK(f.i0 == 120 && f.i1 == 120);

    // The clock: a whole loop wraps where the engine wraps it, starting where the graph stood.
    Player player;
    player.Start(MakePlan(4.0f, 3.0f, 1), 1.0f);
    CHECK(Near(player.At(0.5f).windowSec, 3.5f) && Near(player.At(1.5f).windowSec, 0.5f));
    // Ping-pong turns at each end.
    player.Start(MakePlan(4.0f, 3.0f, 3), 1.0f);
    CHECK(Near(player.At(2.0f).windowSec, 3.0f) && Near(player.At(5.5f).windowSec, 0.5f));
    // A window: straight through once, then its tail fades into its head.
    player.Start(MakePlan(30.0f, 0.0f, 1), 1.0f);
    const float period = kMaxWindowSec - kBlendSec;
    auto s = player.At(period - 0.01f);
    CHECK(s.s == 0.0f && Near(s.windowSec, period - 0.01f));
    s = player.At(period + kBlendSec * 0.5f);
    CHECK(Near(s.windowSec, period + kBlendSec * 0.5f, 1e-3f) && Near(s.s, 0.5f, 1e-3f));
    CHECK(s.b.i0 == FrameAt(player.plan, kBlendSec * 0.5f).i0);
    s = player.At(period + kBlendSec + 1.0f);
    CHECK(s.s == 0.0f && Near(s.windowSec, kBlendSec + 1.0f, 1e-3f));

    // Fades: in while paused, out once the game runs; a long frame moves no more than kMaxDeltaSec.
    player.Start(MakePlan(4.0f, 0.0f, 1), 2.0f);
    auto out = player.Advance(1.0f, true);
    CHECK(Near(player.clock, kMaxDeltaSec * 2.0f) && out.weight > 0.0f && out.weight < 1.0f);
    for (int i = 0; i < 10; ++i) out = player.Advance(0.05f, true);
    CHECK(out.weight == 1.0f);
    for (int i = 0; i < 10; ++i) out = player.Advance(0.05f, false);
    CHECK(out.weight == 0.0f && player.Faded());
    CHECK(Speed(-1.5f) == 1.5f && Speed(0.0f) == 1.0f && Speed(NAN) == 1.0f && Speed(20.0f) == 1.0f);

    // Rotations: to a matrix and back, both ways round; the flipped matrix is the transpose.
    const Quat q = Normalised({ 0.2f, -0.4f, 0.1f, 0.9f });
    float m[3][3], t[3][3];
    ToMatrix(q, false, m);
    ToMatrix(q, true, t);
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) CHECK(Near(m[r][c], t[c][r]));
    for (const bool flipped : { false, true }) {
        float k[3][3];
        ToMatrix(q, flipped, k);
        const Quat back = FromMatrix(k, flipped);
        const float dot = back.x * q.x + back.y * q.y + back.z * q.z + back.w * q.w;
        CHECK(Near(std::fabs(dot), 1.0f, 1e-4f));
    }
    // A quarter turn about z turns x into y (column vector, unflipped).
    ToMatrix({ 0.0f, 0.0f, std::sqrt(0.5f), std::sqrt(0.5f) }, false, m);
    CHECK(Near(m[1][0], 1.0f) && Near(m[0][1], -1.0f));
    // Each branch of FromMatrix: half turns about x, y and z.
    for (const Quat half : { Quat{ 1, 0, 0, 0 }, Quat{ 0, 1, 0, 0 }, Quat{ 0, 0, 1, 0 } }) {
        ToMatrix(half, false, m);
        const Quat back = FromMatrix(m, false);
        CHECK(Near(std::fabs(back.x), half.x) && Near(std::fabs(back.y), half.y) && Near(std::fabs(back.z), half.z));
    }
    CHECK(RotationGap(m, m) == 0.0f);

    // Nlerp: the ends, the shorter arc, and unit length.
    const Quat a{}, b = Normalised({ 0.0f, 0.0f, 1.0f, 1.0f });
    CHECK(Near(Nlerp(a, b, 0.0f).w, 1.0f) && Near(Nlerp(a, b, 1.0f).z, b.z));
    const Quat flippedB{ -b.x, -b.y, -b.z, -b.w };
    CHECK(Nlerp(a, flippedB, 0.5f).w > 0.0f);
    CHECK(Usable(Nlerp(a, b, 0.3f)) && !Usable({ 0, 0, 0, 0 }) && !Usable({ NAN, 0, 0, 1 }));

    // The pose the game paused on: at least half of at least eight bones.
    CHECK(PoseMatches(8, 16) && !PoseMatches(7, 16) && !PoseMatches(5, 7));

    std::cout << "PASS preview idle: plans, clock, wraps, fades, rotations" << std::endl;
    return 0;
}
