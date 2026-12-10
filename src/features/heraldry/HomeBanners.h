#pragma once

#include <span>

// The banner in each home the player owns (DHR-32). When a home's cell is loaded with the player in it, the banner
// (DovahHeraldry.esp's static) is placed on the spot core/Homes.cpp gives that home, once: a bought home when the
// cell's owner is the player or the player's faction, a Hearthfire hall once its main hall stands. DHR-80: any other
// home of the player's (an interior whose location is a player house, owned by them, their faction or a faction they
// belong to, as a modded home's own) gets a movable standing banner just inside its door. Its cloth gets the
// player's current texture (Textures) by its own copy of the material, the way DovahStable dresses its horses, every
// time its 3D loads and whenever a new texture is ready. With the setting off, automatic banners are removed.
namespace dovah::HomeBanners
{
    // kDataLoaded: the event sinks and the texture listener
    void Install();

    // Game thread: look at the player's current cell again (after a load, or the setting changed)
    void Refresh();

    RE::TESObjectACTI* StandBase();
    // DHR-107: a home's wall banner that can be taken down (0x812, the wall banner's model with "Take down")
    RE::TESObjectACTI* WallBase();

    // DHR-104: the movable stand (0x811), and the cells whose automatic stand was taken down. Game thread: taking it
    // down as a packed item stops the cell from putting up another; true once the cell is kept so, false only when it
    // can't be (the record is full).
    bool MarkStandPacked(RE::TESObjectCELL* a_cell);

    std::vector<std::uint8_t> WritePackedStands();
    bool ReadPackedStands(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version, const SKSE::SerializationInterface* a_intfc);
    void ClearPackedStands();

    // DHR-83: a change of save: no banner of the game before is kept as waiting for its 3D
    void Reset();
}
