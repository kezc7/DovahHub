#pragma once

#include <functional>
#include <string>

#include "core/Bounty.h"

// The holds' bounties in the game (DKS-6): read on the main thread when a cell attaches and every ten seconds, made
// into tiers by core/Bounty, kept in the co-save (record BNTY), and each tier change logged and told to listeners.
namespace keepsakes::bounties
{
    struct HoldInfo
    {
        std::string_view key;         // "Whiterun"
        std::uint32_t    faction;     // the hold's crime faction in Skyrim.esm
        std::uint32_t    location;    // the hold's location in Skyrim.esm
    };

    // the nine holds of Skyrim
    std::span<const HoldInfo> Holds();
    const HoldInfo*           Info(std::string_view a_key);

    // the hold's name as the game shows it ("The Rift"), in the game's language
    std::string HoldName(std::string_view a_key);

    // the hold the player is in now, or ""
    std::string PlayerHold();

    // SKSEPlugin_Load: the co-save section; kDataLoaded: the listeners and the timer
    void Register();
    void Install();

    // the table as it stands (game thread)
    const bounty::Table& Table();

    // game thread, after each tier change
    void OnChange(std::function<void(const bounty::Change&)> a_listener);

    // read every hold now (game thread)
    void Poll(std::string_view a_why);

    // the settings changed (game thread)
    void Reapply();
}
