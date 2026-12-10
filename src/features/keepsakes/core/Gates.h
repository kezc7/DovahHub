#pragma once

// Changes a player would see, built ahead of the player's look at their mockup or preview render. Each stays off in a
// cut until the player has seen it and said yes; the logic and data behind them are built and tested either way.
// 0.1.27: the player approved every one (22 Nov), so all are on.
namespace keepsakes::gates
{
    inline constexpr bool kPlacingHints = true;         // DKS-54: the reason a spot is refused, said while aiming
    inline constexpr bool kFootprint = true;            // DKS-54: a standing trophy's pedestal shown while aiming
    inline constexpr bool kHeightNudge = true;          // DKS-54: raising or lowering the preview by a step
    inline constexpr bool kPosterHoldLine = true;       // DKS-56: "By order of the Jarl of ..." on the poster
    inline constexpr bool kPosterWeathering = true;     // DKS-56: a poster yellows and stains as the days pass
    inline constexpr bool kInscriptionOnPlaque = true;  // DKS-59: the player's inscription in the plaque's name
}
