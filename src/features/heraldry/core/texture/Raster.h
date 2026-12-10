#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/texture/Image.h"

// In-world textures (DHR-29, docs/DESIGN.md §13): the renderer's SVG drawn natively with lunasvg, then mips and BC3.
// Chosen over the page drawing into a canvas (DHR-25): it is testable without the game, and works while DovahHub is
// closed. Pure work on its inputs; safe on a worker thread.
namespace dovah::texture
{
    // The document drawn into a_size x a_size, straight (not premultiplied) RGBA, rows top-down. nullopt when lunasvg
    // can't read it or a_size is not 16..4096.
    std::optional<Image> Rasterise(std::string_view a_svg, int a_size);

    // DHR-82: cloth that is woven, not printed on: the colours shaded by threads going over and under each other, each
    // a little thicker or thinner along its length, as dyed cloth is. a_threads thread pairs across the image (and down
    // it); a_depth how much darker a thread's sides are than its crown (0.06 is a fine linen, 0.1 a coarse canvas). It
    // tiles, so it sits on any UVs, and it only darkens, never lifts a colour. Alpha is left alone.
    struct Weave
    {
        int    threads{ 128 };
        double depth{ 0.08 };
        // in a texture's file name, so a woven drawing never reuses an older unwoven file
        std::string Tag() const;
    };
    void WeaveInto(Image& a_image, const Weave& a_weave);

    // DHR-101: the Weathered finish, made here and nowhere else (no overlay textures). On the shield's face: the enamel
    // chipped along the rim to the bare iron, and a few faint diagonal blade scratches. On cloth: faded and darkened
    // towards each panel's edges, most at the hem. Seeded from the drawing, so the same arms always wear the same way.
    struct Wear
    {
        enum class Kind : std::uint8_t { Shield, Cloth };
        Kind        kind{ Kind::Cloth };
        int         panels{ 1 };  // cloth: panels side by side, each worn at its own edges (the tabard's two, the barding's flanks)
        std::string mask;         // shield: an SVG of the face's shape, drawn the texture's size (Render.h's ShieldFaceMask)
        // in a texture's file name, so a worn drawing never reuses an unworn file
        std::string Tag() const;
    };
    void WearInto(Image& a_image, const Wear& a_wear, std::uint32_t a_seed);

    // Rasterise, woven when a_weave is given, worn when a_wear is (DHR-101), the full mip chain, BC3 DDS. Empty when the
    // document can't be drawn.
    std::vector<std::uint8_t> SvgToDds(std::string_view a_svg, int a_size, const Weave* a_weave = nullptr, const Wear* a_wear = nullptr);

    // The file name for a drawing: 16 hex digits of its 64-bit FNV-1a hash and the size, then .dds. A changed drawing
    // gets a new name, which the game needs: it caches textures by path. A woven one hashes its weave's tag too, and a
    // worn one its wear's.
    std::string TextureFileName(std::string_view a_svg, int a_size, const Weave* a_weave = nullptr, const Wear* a_wear = nullptr);
}
