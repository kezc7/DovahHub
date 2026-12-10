#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/Wall.h"

// Putting things on walls (DKS-5). Main thread throughout, from queued tasks.
//
//   Aim: a ray from the camera along the crosshair to the first wall, snapped flat to it (core/Wall.h).
//   Begin: a placing session with a live preview that follows the aim (shown only on a wall that can take it). The
//     player's Activate confirms; Sneak, opening a menu, or 30 seconds without a confirm cancels.
//   Place: a persistent reference of a form at a placement, logged.
//   Remove: disabled and deleted, logged.
//   OnActivate: when the player activates a reference of one of our forms, its feature hears it.
namespace keepsakes::placement
{
    // SKSEPlugin_Load: the co-save record of the preview a save kept (DKS-39), removed after the load
    void Register();

    // SKSEPlugin_Load / kDataLoaded: the input and menu listeners, the activation listener and the preview's ticker
    void Install();

    // the wall under the crosshair, within a_reach game units, or nullopt with a_why set
    std::optional<wall::Placement> Aim(std::string& a_why, float a_reach = 600.0f, const wall::Rules& a_rules = {});

    // a persistent reference of a_base at a_where (a_out pushes it further out of the wall, a_up raises it); nullptr
    // when it can't be placed. a_what names it in the log.
    RE::TESObjectREFR* Place(RE::TESBoundObject* a_base, const wall::Placement& a_where, std::string_view a_what, float a_out = 0, float a_up = 0);

    // a persistent reference of a_base put beside a_anchor (a reference already in the cell it belongs in, loaded,
    // perhaps not the player's) and moved to a_where; nullptr when it can't be. For places the player isn't standing
    // at: a town's poster spots, anchored on the door they are beside.
    RE::TESObjectREFR* PlaceIn(RE::TESBoundObject* a_base, RE::TESObjectREFR* a_anchor, const wall::Placement& a_where, std::string_view a_what);

    // the first surface between two points in a loaded cell's world (line of sight: actors don't stop it)
    std::optional<wall::Hit> Ray(RE::TESObjectCELL* a_cell, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, std::uint32_t a_filter = 0);

    // gone from the world; a_what names it in the log
    void Remove(RE::TESObjectREFR* a_ref, std::string_view a_what);

    // DKS-54: something else the placing will put down, shown with the preview where it will stand (a standing trophy's
    // pedestal), in the wall's frame: across the wall, out from it, and up from the aimed point
    struct Extra
    {
        RE::TESBoundObject* base = nullptr;
        float               across = 0, out = 0, up = 0;
        bool                onFloor = false;  // up is from the floor below it (found by a ray down), not the aimed point
    };

    struct Session
    {
        RE::TESBoundObject*                          preview = nullptr;  // shown where it would go (our plaque, say)
        std::vector<Extra>                           extras;             // DKS-54: shown with it (gates::kFootprint)
        std::string                                  what;               // for the log
        wall::Rules                                  rules;
        std::function<void(const wall::Placement&)> confirm;            // the player confirmed this spot
        std::function<void()>                        cancel;             // cancelled, timed out, or another began
    };

    // false when one is already running
    bool Begin(Session a_session);
    bool Active();
    void Cancel(std::string_view a_why);

    // the player activated a reference whose base is our form with this local ID
    void OnActivate(std::uint32_t a_local, std::function<void(RE::TESObjectREFR*)> a_handler);
}
