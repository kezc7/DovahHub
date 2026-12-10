#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <string_view>
#include <vector>

// Where the banner hangs in each player home (DHR-31). One spot per home, found from the cell data by
// tools/homes/spots.py (a plain wall face, the banner's box clear of everything else in the cell) or measured by hand
// where the walls are curved or whole-room meshes. The DLL places the banner (DovahHeraldry.esp's static) there at
// run time, so the ESP carries no cell edits and nothing else in the home changes.
namespace dovah::homes
{
    struct Spot
    {
        std::string_view home;     // the cell's editor ID, for logs
        std::string_view cell;     // the interior cell, as "File.esm|0xID"
        float            x, y, z;  // the rod's middle, on the wall (the mesh's origin)
        float            heading;  // degrees, the game's angle: the banner's front faces this way, into the room
        // A Hearthfire hall's banner hangs once its main hall is built: when any of these walls (the variants of one
        // wall, one per choice of wing) is enabled. Empty for a home that is bought whole: there, the cell's owner
        // being the player (or the player's faction) is enough.
        std::span<const std::string_view> anchors;
    };

    std::span<const Spot> Spots();
    const Spot*           SpotForCell(std::string_view a_cell);

    // "File.esm|0x1A2B" into its parts; nullopt for anything else
    struct FormKey
    {
        std::string_view file;
        std::uint32_t    id;
    };
    std::optional<FormKey> ParseFormKey(std::string_view a_key);

    // Cells whose automatic stand was packed by the player. The plugin remaps these IDs on load.
    using PackedStands = std::set<std::uint32_t>;
    inline constexpr std::uint32_t kPackedStandsVersion = 1;
    inline constexpr std::size_t   kMaxPackedStands = 4096;
    std::vector<std::uint8_t>       WritePackedStands(const PackedStands& a_cells);
    std::optional<PackedStands>    ReadPackedStands(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version);
}
