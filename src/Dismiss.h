#pragma once
#include "third_party/nlohmann/json.hpp"

namespace RE { class Actor; }

// Dismissing a companion from the Companions tab. Nether's Follower Framework, when installed,
// dismisses the followers it holds (its own RemoveFollower); without it the game's DialogueFollower
// quest dismisses its follower. Force kick also clears what the game itself marks a follower by:
// the teammate flag, the current-follower faction and waiting. Everything goes through the
// script engine, as those mods' own dismiss does.
namespace DovahHub::Dismiss
{
    // Game thread. {"ok", "route": "nff" | "game" | "force" | "none", "message"}. The scripts run
    // after this returns, so the companion leaves a moment later.
    nlohmann::json Companion(RE::Actor* actor, bool force);
}
