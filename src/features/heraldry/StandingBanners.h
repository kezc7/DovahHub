#pragma once

// The standing banner (DHR-34). Made at a forge as a packed banner (DovahHeraldry.esp's MISC). Drop it, hold Activate
// to drag it, and confirm where it settles to stand it up facing the player. Activating the standing banner packs it
// up again. While standing it persists in the save and shows the player's current cloth texture.
// DHR-41: given to a follower (put in their inventory), they set it up beside them, and it shows their arms; taking it
// down still gives the packed banner back to the player. Who each banner belongs to is kept in the co-save.
namespace dovah::StandingBanners
{
    // kDataLoaded: the event sinks and the texture listener
    void Install();

    // co-save: each follower's banner, as its reference's form id and the follower's key
    inline constexpr std::uint32_t kOwnersVersion = 1;
    std::vector<std::uint8_t>      WriteOwners();
    bool                           ReadOwners(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version, const SKSE::SerializationInterface* a_intfc);
    void                           ClearOwners();
    // a change of save: no prompt pending, no banner of the game before kept as loaded
    void                           Reset();

    // DHR-114: kPostLoadGame (and a new game). The standing banners in the loaded cells are found and dressed: a banner
    // is a reference made in play, which the game sends no 3D-loaded event, so a banner set up in an earlier session was
    // never dressed again. A cell that finishes loading later is looked through the same way.
    void Refresh();

    // Game thread. The placement prompt and the standing banner's activation text use the chosen language.
    void SetLanguage(std::string_view a_language);
}
