#pragma once

#include <optional>
#include <initializer_list>
#include <string>
#include <vector>

#include "core/Spots.h"
#include "core/Wall.h"

// Posters on walls (DKS-8): the spots (PosterSpots.json, shipped; PosterSpots-marked.json, a tester's), what each place
// shows (core/Spots: a poster while the hold wants you, torn for a day once the bounty clears, nothing after), tearing
// one down (a crime if a guard sees; a keepsake book, the Library and the story), and the posters page of the tab.
namespace keepsakes::posterwalls
{
    // SKSEPlugin_Load: the co-save records (PSTW spot states, PSTK keepsakes); kDataLoaded: the spots and listeners
    void Register();
    void Install();

    // game thread: every place near the player brought up to date (cell loaded, timer, a bounty or setting changed)
    void Update(std::string_view a_why);

    struct Marked
    {
        bool        ok = false;
        std::string why;   // when not ok: the aim's reason, or "hold" when no hold was named or found
        std::string hold, path;
        float       x = 0, y = 0, z = 0, heading = 0;  // degrees
    };

    // game thread: the wall under the crosshair added to PosterSpots-marked.json for a_hold ("" = the hold the player
    // is in), for Chronicle's /keepsakes.poster.mark
    Marked Mark(std::string_view a_hold);

    struct SpotLine
    {
        std::string hold, kind, tier;
        bool        up = false, torn = false, unusable = false;
    };

    // game thread: every spot and what it shows, for Chronicle's /keepsakes posters
    std::vector<SpotLine> Report();

    // the self-test (DKS-23), game thread: a_ref (a poster) given a_hold's poster texture as a hung poster is; "dressed",
    // "already" (it shows it already), or why not
    std::string DressForTest(RE::TESObjectREFR* a_ref, std::string_view a_hold);

    // DKS-24's mailboxes stand at the inn spots, on the other side of the door from the poster (game thread)
    const std::vector<spots::Spot>& Spots();
    RE::TESObjectREFR*              AnchorOf(const spots::Spot& a_spot);      // its door, or the player, when loaded
    RE::TESObjectCELL*              LoadedCellOf(const spots::Spot& a_spot);  // the cell its wall is in, when loaded
    // the wall beside an approx spot's door, a_firstSide (-1 left, 1 right, facing out) tried first, a_along units out
    std::optional<wall::Placement> WallBesideDoor(const spots::Spot& a_spot, RE::TESObjectCELL* a_cell, float a_firstSide, std::initializer_list<float> a_along);
}
