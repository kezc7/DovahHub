#include "core/texture/Parchment.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

namespace keepsakes::texture
{
    namespace
    {
        std::uint32_t Mix(std::uint32_t a_x)
        {
            a_x ^= a_x >> 16;
            a_x *= 0x7FEB352Du;
            a_x ^= a_x >> 15;
            a_x *= 0x846CA68Bu;
            a_x ^= a_x >> 16;
            return a_x;
        }

        double Lattice(int a_i, int a_j, std::uint32_t a_seed)
        {
            return Mix(static_cast<std::uint32_t>(a_i) * 73856093u ^ static_cast<std::uint32_t>(a_j) * 19349663u ^ Mix(a_seed)) / 4294967295.0;
        }

        double Smooth(double a_t) { return a_t * a_t * (3 - 2 * a_t); }

        // a small deterministic generator for the stains' places
        struct Rng
        {
            std::uint32_t state;
            double        Next()
            {
                state = Mix(state + 0x9E3779B9u);
                return state / 4294967295.0;
            }
        };

        double Fractal(double a_x, double a_y, std::uint32_t a_seed, int a_octaves, int a_base)
        {
            double total = 0, amp = 1, norm = 0;
            for (int o = 0; o < a_octaves; ++o) {
                total += ValueNoise(a_x, a_y, a_base << o, a_seed + static_cast<std::uint32_t>(o)) * amp;
                norm += amp;
                amp *= 0.5;
            }
            return total / norm;
        }
    }

    double ValueNoise(double a_x, double a_y, int a_cells, std::uint32_t a_seed)
    {
        const double fx = a_x * a_cells, fy = a_y * a_cells;
        const int    x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
        const double tx = Smooth(fx - x0), ty = Smooth(fy - y0);
        const auto   at = [&](int a_i, int a_j) { return Lattice(((a_i % a_cells) + a_cells) % a_cells, ((a_j % a_cells) + a_cells) % a_cells, a_seed); };
        const double top = at(x0, y0) * (1 - tx) + at(x0 + 1, y0) * tx;
        const double bottom = at(x0, y0 + 1) * (1 - tx) + at(x0 + 1, y0 + 1) * tx;
        return top * (1 - ty) + bottom * ty;
    }

    Image Parchment(int a_width, int a_height, const ParchmentStyle& a_style)
    {
        a_width = std::clamp(a_width, 16, 4096);
        a_height = std::clamp(a_height, 16, 4096);
        Image image(a_width, a_height);
        const double aspect = static_cast<double>(a_width) / a_height;

        struct Stain
        {
            double x, y, r;
        };
        std::vector<Stain> stains;
        Rng                rng{ a_style.seed * 2654435761u + 7 };
        for (int i = 0; i < a_style.stains; ++i) stains.push_back({ rng.Next(), rng.Next(), 0.10 + rng.Next() * 0.15 });

        constexpr double kBase[3] = { 0.87, 0.80, 0.64 };
        constexpr double kBrown[3] = { 0.55, 0.40, 0.22 };
        const double     edge = std::max(1e-3, a_style.edge);
        // nail holes sit where the poster mesh's nails are (2.2 units in from a 32 x 44 sheet's corners)
        const double holeX = 2.2 / 32.0, holeY = 2.2 / 44.0, holeR = 0.012;

        for (int py = 0; py < a_height; ++py) {
            const double y = (py + 0.5) / a_height;
            for (int px = 0; px < a_width; ++px) {
                const double x = (px + 0.5) / a_width;
                const double n = Fractal(x, y, a_style.seed, 5, 4);
                const double fibre = ValueNoise(x, y * (1 / aspect), 96, a_style.seed + 40);
                // the edges, measured on the shorter side so a tall sheet darkens evenly all round
                const double ex = std::min(x, 1 - x) * aspect, ey = std::min(y, 1 - y);
                const double e = std::min(std::min(ex, ey) / std::min(1.0, aspect), 1.0);
                const double darken = std::pow(std::clamp(1 - e / edge, 0.0, 1.0), 2) * 0.22;
                double       stain = 0;
                const double wobble = Fractal(x, y, a_style.seed + 20, 3, 6);
                for (const auto& s : stains) {
                    const double d = std::hypot((x - s.x) * aspect, y - s.y) / s.r + (wobble - 0.5) * 0.9;
                    stain += std::pow(std::clamp(1 - d, 0.0, 1.0), 1.5) * 0.07;
                }
                double shade = 0.93 - (n - 0.5) * 0.16 - (fibre - 0.5) * 0.05 - darken - stain;
                const double t = std::clamp(darken * 2.5 + stain * 2.0, 0.0, 1.0);
                double       alpha = 1.0;
                if (a_style.nailHoles) {
                    for (const double cx : { holeX, 1 - holeX }) {
                        for (const double cy : { holeY, 1 - holeY }) {
                            const double d = std::hypot((x - cx) * aspect, y - cy) / holeR;
                            if (d < 1) shade *= 0.25 + 0.5 * d;            // the hole, dark where the nail went through
                            else if (d < 2.2) shade *= 0.92 + 0.08 * (d - 1) / 1.2;  // a bruise round it
                        }
                    }
                }
                if (a_style.tear > 0) {
                    const double margin = a_style.tear * 0.04 * (0.4 + ValueNoise(x * 3, y * 3, 24, a_style.seed + 90));
                    if (std::min(ex, ey) < margin) alpha = 0;
                }
                auto* p = image.At(px, py);
                for (int c = 0; c < 3; ++c) p[c] = ToByte((kBase[c] * (1 - t) + kBrown[c] * t) * shade / 0.93);
                p[3] = ToByte(alpha);
            }
        }
        return image;
    }

    std::string Hash(std::string_view a_bytes)
    {
        std::uint64_t h = 1469598103934665603ull;
        for (const unsigned char c : a_bytes) {
            h ^= c;
            h *= 1099511628211ull;
        }
        return std::format("{:016x}", h);
    }

    std::string TextureFileName(std::string_view a_description, int a_width, int a_height)
    {
        return std::format("{}-{}x{}.dds", Hash(a_description), a_width, a_height);
    }
}
