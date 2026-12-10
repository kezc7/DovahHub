#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

// Where an object goes on a wall (DKS-5), as pure geometry: the crosshair's hit on a wall in, the object's position and
// heading out. Our wall meshes stand out of the wall towards their +Y with the origin on the wall (keepsake_models.py),
// and the game turns an object's +Y to (sin z, cos z) for heading z, so the heading is the wall's normal.
namespace keepsakes::wall
{
    struct Vec3
    {
        float x = 0, y = 0, z = 0;
    };

    struct Hit
    {
        Vec3 point;   // where the ray met the wall, game units
        Vec3 normal;  // the surface's normal there, towards the viewer
    };

    struct Rules
    {
        float standOff = 0.5f;    // off the wall, so the board never fights the wall for depth
        float minAbove = 60.0f;   // the object's centre at least this far above the player's feet...
        float maxAbove = 220.0f;  // ...and at most this far
        float maxTilt = 0.35f;    // a normal with more up or down than this is a floor, a ceiling or a slope, not a wall
        float reach = 600.0f;     // how far the crosshair's ray looks for a wall
        // DKS-34: true, an aim too low or too high is lifted or lowered to the limits (a trophy's plaque); false, it's
        // refused, so the object always sits where the ray met the wall (the mailbox)
        bool clampHeight = true;
        // DKS-34: half the object's back, across and up from its origin. Above 0, a ray at each corner must meet the
        // same flat surface within flushTolerance, or the wall is refused (a beam, a corner, a gap, a door frame)
        float halfWidth = 0.0f, halfHeight = 0.0f;
        float flushTolerance = 3.0f;
        // DKS-64: a table piece instead: it stands on a flat top (a table, a shelf, the floor), facing the player
        bool surface = false;
    };

    struct Placement
    {
        Vec3  position;
        float heading = 0;  // radians, the game's angle z
    };

    // nullopt, with a_why set ("not a wall", "too far"), when the hit can't take the object. a_feetZ is the player's
    // height above the floor they stand on, for the height limits.
    std::optional<Placement> OnWall(const Hit& a_hit, float a_feetZ, const Rules& a_rules, std::string* a_why = nullptr);

    // DKS-64: where a table piece stands: on a top flat enough (its normal within ~30 degrees of straight up), turned to
    // face a player whose heading is a_playerHeading (the piece's +Y towards them); nullopt with a_why "not a flat top"
    inline constexpr float kFlatTop = 0.85f;
    std::optional<Placement> OnSurface(const Hit& a_hit, float a_playerHeading, std::string* a_why = nullptr);

    // DKS-34: the four corners of the object's back at a_at (across, then up and down), where the flush check casts
    std::array<Vec3, 4> Corners(const Placement& a_at, const Rules& a_rules);

    // DKS-34: whether the rays cast along the wall's normal at the corners met the same flat surface as the centre's hit:
    // each corner hit (nullopt: nothing there) no further in or out than flushTolerance, with a normal close to the
    // centre's. a_why says which way it isn't.
    bool Flush(const Hit& a_centre, const std::array<std::optional<Hit>, 4>& a_corners, const Rules& a_rules, std::string* a_why = nullptr);

    // DKS-54: what the player is told about a refused spot: the catalogue key for a reason from Aim, OnWall or Flush
    // ("too low" -> "Too low. Aim higher."); "" for a reason that isn't the player's to fix ("no camera or world yet")
    std::string_view HintKey(std::string_view a_why);

    // DKS-54: when the hint changes on screen. A reason is said once it has held for kHintHold seconds, and said again
    // only when it changes or kHintRepeat seconds have passed; a good spot clears it. Times in seconds of any clock.
    struct HintClock
    {
        std::string key;           // the reason held now ("" on a good spot)
        double      heldSince = 0;
        std::string shown;         // the last one said
        double      shownAt = -1e9;
    };
    inline constexpr double kHintHold = 0.5, kHintRepeat = 4.0;
    // the key to say now, or "" for nothing new
    std::string Hint(HintClock& a_clock, std::string_view a_key, double a_now);

    // DKS-54: a nudge of the preview's height, in steps of kNudgeStep, kept so the object's centre stays within the
    // rules' height limits above a_feetZ; the height a_z the aim gave, moved by the nudge
    inline constexpr float kNudgeStep = 5.0f, kNudgeMost = 40.0f;
    float Nudged(float a_z, float a_nudge, float a_feetZ, const Rules& a_rules);
    // the nudge after one more step (a_steps +1 up, -1 down), at most kNudgeMost either way
    float Step(float a_nudge, int a_steps);
}
