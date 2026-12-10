#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "core/texture/Image.h"

// Parchment drawn in code (DKS-4): the ground of every poster and of the letters' page. Fibrous noise, a few soft
// stains and darker, browner edges, from a seed, so the same seed always gives the same sheet and two posters don't
// look stamped from one plate. The same recipe as tools/texture/make_textures.py, which draws the plain poster.dds that
// ships. Pure work on its inputs; safe on a worker thread.
namespace keepsakes::texture
{
    struct ParchmentStyle
    {
        std::uint32_t seed = 11;
        int           stains = 3;       // soft blotches
        double        edge = 0.08;      // how far in (as a share of the shorter side) the edges darken
        bool          nailHoles = false;  // a pierced hole near each corner, where a poster was nailed
        double        tear = 0.0;       // 0: clean edges; up to 1: a ragged, see-through margin (alpha), for a sheet shown loose
    };

    // a_width x a_height parchment, opaque unless a_style.tear is set. Sizes 16..4096.
    Image Parchment(int a_width, int a_height, const ParchmentStyle& a_style = {});

    // Smooth tiling value noise in 0..1 at (a_x, a_y) in 0..1, with a_cells lattice cells across; deterministic per seed.
    double ValueNoise(double a_x, double a_y, int a_cells, std::uint32_t a_seed);

    // 64-bit FNV-1a of the bytes, as 16 hex digits
    std::string Hash(std::string_view a_bytes);

    // The file name for a texture drawn from a description (everything that decides its pixels): "<hash>-<w>x<h>.dds".
    // A changed drawing gets a new name, which the game needs: it caches textures by path.
    std::string TextureFileName(std::string_view a_description, int a_width, int a_height);
}
