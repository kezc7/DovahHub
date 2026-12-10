#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// DHR-23: a charge of the player's own, drawn on a 32 x 32 grid of cells and traced into a smooth outline (docs/DESIGN.md
// §7: a drawn charge fits a share code as a 128-byte bitmap). Cells run row by row from the top, 32 to a row, eight to a
// byte, the leftmost cell in the byte's highest bit.
namespace dovah::heraldry
{
    inline constexpr int         kDrawnSide = 32;
    inline constexpr std::size_t kDrawnBytes = kDrawnSide * kDrawnSide / 8;  // 128

    bool DrawnCell(std::span<const std::uint8_t> a_bits, int a_x, int a_y);  // false outside the grid
    void SetDrawnCell(std::vector<std::uint8_t>& a_bits, int a_x, int a_y, bool a_on);
    // 128 bytes with at least one cell drawn
    bool DrawnValid(std::span<const std::uint8_t> a_bits);

    // The drawing's outline as one path in the 100 x 100 box the other charges use, fitted and centred there: the
    // edges between drawn and empty cells, followed round each shape (and round each hole in one), every corner
    // rounded by a curve through the middle of its two edges. Fill it even-odd, so holes stay holes.
    std::string TraceDrawn(std::span<const std::uint8_t> a_bits);

    // 256 lower-case hex digits, as the arms' JSON keeps a drawing; nullopt for anything else
    std::string                              DrawnHex(std::span<const std::uint8_t> a_bits);
    std::optional<std::vector<std::uint8_t>> DrawnFromHex(std::string_view a_hex);

    // Full-shield paint: same grid, with three bits per cell (0 = background, 1–7 = base tinctures).
    // Each group of eight consecutive cells is a little-endian 24-bit word, leftmost cell first in the low bits.
    inline constexpr std::size_t kPaintBytes = kDrawnSide * kDrawnSide * 3 / 8;
    int PaintCell(std::span<const std::uint8_t> a_paint, int a_cell);
    void SetPaintCell(std::span<std::uint8_t> a_paint, int a_cell, int a_colour);
    std::optional<std::vector<std::uint8_t>> PaintFromHex(std::string_view a_hex);
}
