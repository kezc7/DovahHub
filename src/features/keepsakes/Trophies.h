#pragma once

#include <string>
#include <vector>

#include "core/Wall.h"

// Trophies in the game (DKS-9 to DKS-11): a trophy recorded at the moment of a kill (core/Trophy decides), with
// DovahDamage's numbers when it's installed; mounted in a home the player owns (DKS-10); and its story (DKS-11).
namespace keepsakes::trophies
{
    // SKSEPlugin_Load: the co-save record (TROP); kDataLoaded: the listeners
    void Register();
    void Install();

    // DHUB-217: DovahHub's own Heraldry finished a texture (kMsgTextureReady's JSON), told in-process by DovahHub; the
    // plaques take the player's painted arms when it's theirs. Any thread.
    void HeraldryTextureReady(std::string a_json);

    // game thread: a line for Chronicle's /keepsakes trophies
    std::string Report();

    // DKS-57: the home the player stands in, when they own it: {name, cell's FormKey} (game thread)
    std::optional<std::pair<std::string, std::string>> OwnedHomeHere();

    // DKS-25: the mounted trophies whose pieces are loaded in the player's cell, for the world to notice (game thread)
    struct Shown
    {
        std::uint32_t id;
        RE::FormID    piece;
        std::string   name;
        bool          arms;  // its plaque bears the player's arms (DovahHeraldry)
    };
    std::vector<Shown> MountedHere();

    // ---- the self-test (DKS-23), game thread ----
    // A test dragon priest trophy, recorded and mounted through the player's own path on its wall mount, the wall at
    // a_where (in the player's cell). Its record id, or 0 with a_why.
    std::uint32_t MountForTest(const wall::Placement& a_where, std::string& a_why);
    // "" when that trophy is in the world as recorded: plaque, mask and mount placed, enabled, loaded, in the player's
    // cell, the mask held still; else what isn't
    std::string CheckMounted(std::uint32_t a_id);
}
