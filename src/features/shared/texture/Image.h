#pragma once
// Copied from DovahStable (src/core/coat/Image.h at d0b6ffa), trimmed to the image and its mip chain.
// Keep the two in step; a fix there belongs here too.
// DHUB-217: one copy for DovahHub's features (Heraldry's arms and Keepsakes' pictures), built as texture-shared.

#include <cstdint>
#include <vector>

namespace dovah::texture
{
    // 8-bit RGBA, rows top-down.
    struct Image
    {
        int                       width{ 0 };
        int                       height{ 0 };
        std::vector<std::uint8_t> rgba;

        Image() = default;
        Image(int a_width, int a_height) :
            width(a_width), height(a_height), rgba(static_cast<std::size_t>(a_width) * a_height * 4, 0)
        {}

        std::size_t   Pixels() const noexcept { return static_cast<std::size_t>(width) * height; }
        std::uint8_t* At(int a_x, int a_y) noexcept { return rgba.data() + (static_cast<std::size_t>(a_y) * width + a_x) * 4; }
        const std::uint8_t* At(int a_x, int a_y) const noexcept { return rgba.data() + (static_cast<std::size_t>(a_y) * width + a_x) * 4; }
    };

    inline std::uint8_t ToByte(double a_v) noexcept
    {
        a_v = a_v < 0.0 ? 0.0 : (a_v > 1.0 ? 1.0 : a_v);
        return static_cast<std::uint8_t>(a_v * 255.0 + 0.5);
    }

    // Halves each dimension (box filter) down to 1x1, for mip chains.
    std::vector<Image> MipChain(const Image& a_top);
}
