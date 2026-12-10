#include "core/texture/Raster.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <vector>

#include <lunasvg.h>

#include "core/texture/Dds.h"

namespace dovah::texture
{
    std::optional<Image> Rasterise(std::string_view a_svg, int a_size)
    {
        if (a_size < 16 || a_size > 4096) return std::nullopt;
        const auto document = lunasvg::Document::loadFromData(a_svg.data(), a_svg.size());
        if (!document) return std::nullopt;
        auto bitmap = document->renderToBitmap(static_cast<std::uint32_t>(a_size), static_cast<std::uint32_t>(a_size), 0x00000000);
        if (!bitmap.valid() || bitmap.width() != static_cast<std::uint32_t>(a_size) || bitmap.height() != static_cast<std::uint32_t>(a_size)) return std::nullopt;
        bitmap.convertToRGBA();  // premultiplied ARGB in memory order BGRA, to straight RGBA
        Image out(a_size, a_size);
        for (int y = 0; y < a_size; ++y) {
            const auto* row = bitmap.data() + static_cast<std::size_t>(y) * bitmap.stride();
            std::copy(row, row + static_cast<std::size_t>(a_size) * 4, out.At(0, y));
        }
        return out;
    }

    namespace
    {
        // a thread's own small, fixed wander in thickness: the same for the same thread every time
        double Slub(std::uint32_t a_thread, std::uint32_t a_along, std::uint32_t a_salt)
        {
            std::uint32_t h = a_thread * 0x9E3779B1u ^ (a_along / 3u) * 0x85EBCA77u ^ a_salt * 0xC2B2AE3Du;
            h ^= h >> 15;
            h *= 0x2C1B3C6Du;
            h ^= h >> 12;
            return static_cast<double>(h & 0xFFFFu) / 65535.0;  // 0..1
        }
    }

    std::string Weave::Tag() const { return std::format("|woven:{}:{:.3f}|1", threads, depth); }

    void WeaveInto(Image& a_image, const Weave& a_weave)
    {
        if (a_image.width <= 0 || a_image.height <= 0 || a_weave.threads <= 0 || a_weave.depth <= 0.0) return;
        constexpr double kPi = 3.14159265358979323846;
        // two threads (one each way) per pair, so each thread is half a pair wide
        const double across = static_cast<double>(a_image.width) / (a_weave.threads * 2.0);
        const double down = static_cast<double>(a_image.height) / (a_weave.threads * 2.0);
        for (int y = 0; y < a_image.height; ++y) {
            const double fy = (y + 0.5) / down;
            const auto   j = static_cast<std::uint32_t>(fy);
            const double ry = 0.5 - 0.5 * std::cos(2.0 * kPi * (fy - j));  // 0 at a thread's edge, 1 on its crown
            for (int x = 0; x < a_image.width; ++x) {
                const double fx = (x + 0.5) / across;
                const auto   i = static_cast<std::uint32_t>(fx);
                const double rx = 0.5 - 0.5 * std::cos(2.0 * kPi * (fx - i));
                // a plain weave: at each crossing either the thread across or the one down is on top
                const bool   acrossOnTop = ((i + j) & 1u) == 0u;
                const double crown = acrossOnTop ? ry : rx;               // the visible thread's roundness, across it
                const double slub = acrossOnTop ? Slub(j, i, 1u) : Slub(i, j, 2u);
                const double shade = 1.0 - a_weave.depth * ((1.0 - crown) * 0.75 + slub * 0.25);
                auto*        p = a_image.At(x, y);
                for (int c = 0; c < 3; ++c) p[c] = ToByte(p[c] / 255.0 * shade);
            }
        }
    }

    // ---- DHR-101: wear -------------------------------------------------------------------------------------------------
    namespace
    {
        std::uint32_t Mix(std::uint32_t h)
        {
            h ^= h >> 16;
            h *= 0x7FEB352Du;
            h ^= h >> 15;
            h *= 0x846CA68Bu;
            h ^= h >> 16;
            return h;
        }
        double Unit(std::uint32_t a_h) { return static_cast<double>(Mix(a_h) & 0xFFFFFFu) / 16777215.0; }  // 0..1

        // smooth value noise, about one bump per a_cell texels, the same for the same seed every time
        double Noise(double a_x, double a_y, double a_cell, std::uint32_t a_seed)
        {
            const double fx = a_x / a_cell, fy = a_y / a_cell;
            const auto   ix = static_cast<std::int32_t>(std::floor(fx)), iy = static_cast<std::int32_t>(std::floor(fy));
            const double tx = fx - ix, ty = fy - iy;
            const auto   at = [&](std::int32_t x, std::int32_t y) {
                return Unit(static_cast<std::uint32_t>(x) * 0x9E3779B1u ^ static_cast<std::uint32_t>(y) * 0x85EBCA77u ^ a_seed);
            };
            const auto s = [](double t) { return t * t * (3.0 - 2.0 * t); };
            const double a = at(ix, iy), b = at(ix + 1, iy), c = at(ix, iy + 1), d = at(ix + 1, iy + 1);
            return (a + (b - a) * s(tx)) + ((c + (d - c) * s(tx)) - (a + (b - a) * s(tx))) * s(ty);
        }

        // each texel's distance in texels to the nearest one outside a_inside (a two-pass chamfer, 1 and 1.414)
        std::vector<float> DistanceInside(const std::vector<std::uint8_t>& a_inside, int w, int h)
        {
            constexpr float kFar = 1e9f, kD = 1.41421356f;
            std::vector<float> d(static_cast<std::size_t>(w) * h);
            for (std::size_t i = 0; i < d.size(); ++i) d[i] = a_inside[i] ? kFar : 0.0f;
            const auto at = [&](int x, int y) -> float& { return d[static_cast<std::size_t>(y) * w + x]; };
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    float& v = at(x, y);
                    if (v == 0.0f) continue;
                    // the image's own edge counts as outside
                    if (x == 0 || y == 0) { v = 1.0f; continue; }
                    v = std::min({ v, at(x - 1, y) + 1.0f, at(x, y - 1) + 1.0f, at(x - 1, y - 1) + kD, x + 1 < w ? at(x + 1, y - 1) + kD : kFar });
                }
            for (int y = h - 1; y >= 0; --y)
                for (int x = w - 1; x >= 0; --x) {
                    float& v = at(x, y);
                    if (v == 0.0f) continue;
                    if (x == w - 1 || y == h - 1) { v = 1.0f; continue; }
                    v = std::min({ v, at(x + 1, y) + 1.0f, at(x, y + 1) + 1.0f, at(x + 1, y + 1) + kD, x > 0 ? at(x - 1, y + 1) + kD : kFar });
                }
            return d;
        }

        double Luma(const std::uint8_t* p) { return (0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2]) / 255.0; }
    }

    std::string Wear::Tag() const { return std::format("|worn:{}:{}|1", kind == Kind::Shield ? "shield" : "cloth", panels); }

    void WearInto(Image& a_image, const Wear& a_wear, std::uint32_t a_seed)
    {
        const int w = a_image.width, h = a_image.height;
        if (w <= 0 || h <= 0) return;
        const double scale = w / 1024.0;  // the sizes below are for a 1024 texture
        const auto   texel = [&](int x, int y) { return a_image.At(x, y); };
        if (a_wear.kind == Wear::Kind::Shield) {
            // the face: where the mask is drawn (its alpha), or the whole image without one
            std::vector<std::uint8_t> inside(static_cast<std::size_t>(w) * h, 1);
            if (!a_wear.mask.empty())
                if (const auto mask = Rasterise(a_wear.mask, w); mask && mask->width == w && mask->height == h)
                    for (int y = 0; y < h; ++y)
                        for (int x = 0; x < w; ++x) inside[static_cast<std::size_t>(y) * w + x] = mask->At(x, y)[3] > 127 ? 1 : 0;
            const auto dist = DistanceInside(inside, w, h);
            const double band = 44.0 * scale;  // the rim's reach: chips start inside the gold rim and run a little onto the paint
            // chips: noise over a threshold, likelier nearer the edge, showing dark bare iron with a lighter lip
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const float d = dist[static_cast<std::size_t>(y) * w + x];
                    if (d <= 0.0f || d > band) continue;
                    const double nearness = 1.0 - d / band;                                  // 1 at the edge
                    const double n = Noise(x, y, 16.0 * scale, a_seed) * 0.6 + Noise(x, y, 6.0 * scale, a_seed ^ 0x51u) * 0.3 +
                                     Noise(x, y, 2.0 * scale, a_seed ^ 0x52u) * 0.1;
                    const double cut = 0.66 - 0.22 * nearness;                                // most at the edge, fewer further in
                    if (n < cut) continue;
                    auto*        p = texel(x, y);
                    const bool   lip = n < cut + 0.018;                                       // the paint's broken edge
                    const double iron[3] = { 0.26, 0.245, 0.225 };
                    for (int c = 0; c < 3; ++c) {
                        const double v = p[c] / 255.0;
                        p[c] = ToByte(lip ? std::min(1.0, v * 1.18 + 0.04) : iron[c] * (0.85 + 0.3 * Noise(x, y, 1.5 * scale, a_seed ^ 0x77u)));
                    }
                }
            // scratches: a few long thin strokes at 30 to 60 degrees, lighter and greyer than the paint, fading at both ends
            const int strokes = 4 + static_cast<int>(Unit(a_seed ^ 0xA1u) * 5.0);
            for (int k = 0; k < strokes; ++k) {
                const auto   s = a_seed ^ (static_cast<std::uint32_t>(k + 1) * 0x9E3779B1u);
                const double cx = w * (0.22 + 0.56 * Unit(s ^ 1u)), cy = h * (0.18 + 0.5 * Unit(s ^ 2u));
                const double ang = (30.0 + 30.0 * Unit(s ^ 3u)) * 3.14159265358979323846 / 180.0 * (Unit(s ^ 4u) < 0.5 ? 1.0 : -1.0);
                const double len = w * (0.10 + 0.20 * Unit(s ^ 5u)), width = (0.7 + 0.6 * Unit(s ^ 6u)) * scale;
                const double bend = (Unit(s ^ 7u) - 0.5) * 0.08 * len;                          // a blade's arc, not a ruler's
                const double dx = std::cos(ang), dy = std::sin(ang);
                const int    steps = static_cast<int>(len);
                for (int i = 0; i <= steps; ++i) {
                    const double t = static_cast<double>(i) / steps;                          // 0..1 along
                    // broken where the blade skipped, and fading at both ends
                    const double skip = Noise(i, k * 13.0, 14.0 * scale, s ^ 8u) < 0.38 ? 0.0 : 1.0;
                    const double fade = std::sin(t * 3.14159265358979323846) * (0.5 + 0.5 * Noise(i, k * 13.0, 9.0 * scale, s)) * skip;
                    const double arc = std::sin(t * 3.14159265358979323846) * bend;
                    const double px = cx + (t - 0.5) * len * dx - dy * arc, py = cy + (t - 0.5) * len * dy + dx * arc;
                    for (int oy = -2; oy <= 2; ++oy)
                        for (int ox = -2; ox <= 2; ++ox) {
                            const int x = static_cast<int>(px) + ox, y = static_cast<int>(py) + oy;
                            if (x < 0 || y < 0 || x >= w || y >= h) continue;
                            const float d = dist[static_cast<std::size_t>(y) * w + x];
                            if (d <= band) continue;                                          // not over the rim's chips
                            const double off = std::abs((x + 0.5 - px) * -dy + (y + 0.5 - py) * dx);
                            const double a = std::clamp(1.0 - off / width, 0.0, 1.0) * fade * 0.32;
                            if (a <= 0.0) continue;
                            auto*        p = texel(x, y);
                            const double l = Luma(p);
                            for (int c = 0; c < 3; ++c) {
                                const double v = p[c] / 255.0, scratched = std::min(1.0, l * 0.55 + v * 0.3 + 0.16);
                                p[c] = ToByte(v + (scratched - v) * a);
                            }
                        }
                }
            }
            return;
        }
        // cloth: each panel faded and darkened towards its sides, more at its hem, with a slow noise so the edge isn't a
        // clean gradient; the colours drawn a little towards their own grey
        const int panels = std::max(1, a_wear.panels);
        const double pw = static_cast<double>(w) / panels;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const double u = std::fmod(x + 0.5, pw) / pw, v = (y + 0.5) / h;
                const double side = std::min(u, 1.0 - u), top = v, hem = 1.0 - v;
                const double e = std::min({ side / 0.12, top / 0.05, hem / 0.2 });          // 0 at an edge, 1 beyond the band
                const double wobble = 0.75 + 0.5 * Noise(x, y, 40.0 * w / 1024.0, a_seed);
                const double k = std::clamp(1.0 - e * wobble, 0.0, 1.0);
                if (k <= 0.0) continue;
                auto*        p = texel(x, y);
                const double l = Luma(p);
                for (int c = 0; c < 3; ++c) {
                    const double val = p[c] / 255.0;
                    const double grey = val + (l - val) * 0.4 * k;                            // up to two fifths towards grey
                    p[c] = ToByte(grey * (1.0 - 0.24 * k));                                    // and up to a quarter darker
                }
            }
    }

    std::vector<std::uint8_t> SvgToDds(std::string_view a_svg, int a_size, const Weave* a_weave, const Wear* a_wear)
    {
        auto image = Rasterise(a_svg, a_size);
        if (!image) return {};
        if (a_weave) WeaveInto(*image, *a_weave);
        if (a_wear) {
            std::uint32_t seed = 2166136261u;  // FNV-1a of the drawing: the same arms, the same wear
            for (const unsigned char c : a_svg) seed = (seed ^ c) * 16777619u;
            WearInto(*image, *a_wear, seed);
        }
        return EncodeDdsBC3(MipChain(*image));
    }

    std::string TextureFileName(std::string_view a_svg, int a_size, const Weave* a_weave, const Wear* a_wear)
    {
        std::uint64_t h = 0xcbf29ce484222325ull;
        const auto    mix = [&](std::string_view a_text) {
            for (const unsigned char c : a_text) {
                h ^= c;
                h *= 0x100000001b3ull;
            }
        };
        mix(a_svg);
        if (a_weave) mix(a_weave->Tag());
        if (a_wear) mix(a_wear->Tag());
        return std::format("{:016x}-{}.dds", h, a_size);
    }
}
