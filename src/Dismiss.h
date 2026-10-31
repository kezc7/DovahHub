#pragma once
#include "third_party/nlohmann/json.hpp"

namespace RE { class Actor; }

// Dismissing a companion from the Companions tab. Dovah Follower Control comes first: its members
// leave through its own Dismiss, and the followers it leaves to their own AI are left alone. Then
// Nether's Follower Framework, when installed, dismisses the followers it holds (its own
// RemoveFollower); without it the game's DialogueFollower quest dismisses its follower. Force kick also clears what the game itself marks a follower by:
// the teammate flag, the current-follower faction and waiting. Everything goes through the
// script engine, as those mods' own dismiss does.
namespace DovahHub::Dismiss
{
    // Game thread. {"ok", "route": "dfc" | "own" | "nff" | "game" | "force" | "none", "message"}.
    // DFC's dismiss is done when this returns; the scripts run after it, so the companion leaves a
    // moment later. "dfc" and "own" are never force kicked.
    nlohmann::json Companion(RE::Actor* actor, bool force);
}
