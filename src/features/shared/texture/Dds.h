#pragma once
// Copied from DovahStable (src/core/coat/Dds.h at d0b6ffa): the suite's shared BC3 encoder (docs/DESIGN.md §13).
// Keep the two in step; a fix there belongs here too.
// DHUB-217: one copy for DovahHub's features (Heraldry's arms and Keepsakes' pictures), built as texture-shared.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "shared/texture/Image.h"

namespace dovah::texture
{
    // Reads the top mip of a DDS: BC1, BC2, BC3 (DXT1/3/5) and 32-bit RGBA/BGRA, legacy or DX10 header.
    // Vanilla horse diffuses are BC3. BC7 is not decoded: the caller falls back to a plain base.
    std::optional<Image> DecodeDds(std::span<const std::uint8_t> a_bytes, std::string* a_error = nullptr);

    // BC3 (DXT5) DDS with the given mip chain (largest first). Fast range-fit encoder, good enough for banners.
    std::vector<std::uint8_t> EncodeDdsBC3(const std::vector<Image>& a_mips);

    // single blocks, for tests
    void DecodeBC1Block(const std::uint8_t* a_block, std::uint8_t a_out[16][4], bool a_forceFourColor);
    void DecodeBC3Block(const std::uint8_t* a_block, std::uint8_t a_out[16][4]);
    void EncodeBC3Block(const std::uint8_t a_in[16][4], std::uint8_t* a_block);
}
