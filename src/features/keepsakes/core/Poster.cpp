#include "core/Poster.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

#include "core/Localization.h"
#include "core/texture/Parchment.h"

namespace keepsakes::poster
{
    using texture::Image;
    using texture::ToByte;

    namespace
    {
        double Lum(const std::uint8_t* p) { return (0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]) / 255.0; }

        // bilinear sample of a_src at (u, v) in 0..1, luminance only
        double Sample(const Image& a_src, double a_u, double a_v)
        {
            const double x = std::clamp(a_u * a_src.width - 0.5, 0.0, a_src.width - 1.0);
            const double y = std::clamp(a_v * a_src.height - 0.5, 0.0, a_src.height - 1.0);
            const int    x0 = static_cast<int>(x), y0 = static_cast<int>(y);
            const int    x1 = std::min(x0 + 1, a_src.width - 1), y1 = std::min(y0 + 1, a_src.height - 1);
            const double tx = x - x0, ty = y - y0;
            const double top = Lum(a_src.At(x0, y0)) * (1 - tx) + Lum(a_src.At(x1, y0)) * tx;
            const double bottom = Lum(a_src.At(x0, y1)) * (1 - tx) + Lum(a_src.At(x1, y1)) * tx;
            return top * (1 - ty) + bottom * ty;
        }

        // the ink face onto the parchment, multiplied: dark ink where the face is dark
        void Stamp(Image& a_poster, const Image& a_face, int a_x, int a_y, int a_size, const texture::Ink& a_ink)
        {
            for (int y = 0; y < a_size; ++y) {
                for (int x = 0; x < a_size; ++x) {
                    const int    sx = x * a_face.width / a_size, sy = y * a_face.height / a_size;
                    const double ink = a_face.At(sx, sy)[3] / 255.0 * a_ink.opacity;
                    auto*        p = a_poster.At(a_x + x, a_y + y);
                    p[0] = ToByte(p[0] / 255.0 * (1 - ink) + a_ink.r * ink);
                    p[1] = ToByte(p[1] / 255.0 * (1 - ink) + a_ink.g * ink);
                    p[2] = ToByte(p[2] / 255.0 * (1 - ink) + a_ink.b * ink);
                }
            }
        }

        void Rule(Image& a_image, int a_x0, int a_x1, int a_y, int a_thick, const texture::Ink& a_ink)
        {
            for (int y = a_y; y < a_y + a_thick; ++y) {
                for (int x = a_x0; x < a_x1; ++x) {
                    // a hand-ruled line: a little uneven along its length
                    const double cover = a_ink.opacity * (0.75 + 0.25 * texture::ValueNoise(x / 512.0, y / 64.0, 64, 5));
                    auto*        p = a_image.At(x, y);
                    p[0] = ToByte(p[0] / 255.0 * (1 - cover) + a_ink.r * cover);
                    p[1] = ToByte(p[1] / 255.0 * (1 - cover) + a_ink.g * cover);
                    p[2] = ToByte(p[2] / 255.0 * (1 - cover) + a_ink.b * cover);
                }
            }
        }

        void Frame(Image& a_image, int a_x, int a_y, int a_size, const texture::Ink& a_ink)
        {
            Rule(a_image, a_x - 6, a_x + a_size + 6, a_y - 6, 3, a_ink);
            Rule(a_image, a_x - 6, a_x + a_size + 6, a_y + a_size + 3, 3, a_ink);
            for (int y = a_y - 6; y < a_y + a_size + 6; ++y) {
                for (const int x0 : { a_x - 6, a_x + a_size + 3 }) {
                    for (int x = x0; x < x0 + 3; ++x) {
                        auto* p = a_image.At(x, y);
                        for (int c = 0; c < 3; ++c) p[c] = ToByte(p[c] / 255.0 * (1 - a_ink.opacity) + (&a_ink.r)[c] * a_ink.opacity);
                    }
                }
            }
        }
    }

    std::string Gold(std::int32_t a_amount, std::string_view a_language)
    {
        const auto        digits = std::to_string(std::max(0, a_amount));
        const std::string separator = a_language == "fr" ? "\xc2\xa0" : (a_language == "de" || a_language == "it" || a_language == "es" ||
                                                                            a_language == "pl" || a_language == "tr") ? "." : ",";
        std::string out;
        for (std::size_t i = 0; i < digits.size(); ++i) {
            if (i && (digits.size() - i) % 3 == 0) out += separator;
            out += digits[i];
        }
        return out;
    }

    std::string DescriptionKey(std::string_view a_race, bool a_female)
    {
        struct Race
        {
            std::string_view id, man, woman;  // the race's editor ID and the two catalogue keys
        };
        static constexpr std::array<Race, 10> kRaces{ {
            { "NordRace", "A Nord man", "A Nord woman" },
            { "ImperialRace", "An Imperial man", "An Imperial woman" },
            { "BretonRace", "A Breton man", "A Breton woman" },
            { "RedguardRace", "A Redguard man", "A Redguard woman" },
            { "HighElfRace", "A High Elf man", "A High Elf woman" },
            { "WoodElfRace", "A Wood Elf man", "A Wood Elf woman" },
            { "DarkElfRace", "A Dark Elf man", "A Dark Elf woman" },
            { "OrcRace", "An Orc man", "An Orc woman" },
            { "KhajiitRace", "A Khajiit man", "A Khajiit woman" },
            { "ArgonianRace", "An Argonian man", "An Argonian woman" },
        } };
        // a vampire of a race keeps the race's look ("NordRaceVampire")
        const auto base = a_race.ends_with("Vampire") ? a_race.substr(0, a_race.size() - 7) : a_race;
        for (const auto& race : kRaces)
            if (base == race.id) return std::string(a_female ? race.woman : race.man);
        return a_female ? "A woman of unknown origin" : "A man of unknown origin";
    }

    std::pair<std::string_view, std::string_view> FontFiles(std::string_view a_language)
    {
        if (a_language == "zh-CN") return { "NotoSansCJKsc-Regular-subset.otf", "NotoSansCJKsc-Regular-subset.otf" };
        if (a_language == "ja") return { "NotoSansCJKjp-Regular-subset.otf", "NotoSansCJKjp-Regular-subset.otf" };
        if (a_language == "ko") return { "NotoSansCJKkr-Regular-subset.otf", "NotoSansCJKkr-Regular-subset.otf" };
        return { "BarlowCondensed-SemiBold.ttf", "BarlowCondensed-Regular.ttf" };
    }

    std::string Describe(const Spec& a_spec, std::string_view a_faceHash)
    {
        auto out = std::format("poster v1|{}|{}|{}|{}|{}|{}|{}|{}", static_cast<int>(a_spec.tier), a_spec.reward, a_spec.language, a_spec.description,
            a_spec.epithet, a_spec.seed, a_spec.female ? 1 : 0, a_faceHash);
        if (!a_spec.hold.empty()) out += "|hold:" + a_spec.hold;
        if (a_spec.weathering) out += std::format("|weathered:{}", a_spec.weathering);
        return out;
    }

    std::uint8_t Weathering(double a_days)
    {
        if (!(a_days >= 3.0)) return 0;  // and a date from the future, or none
        if (a_days < 10.0) return 1;
        if (a_days < 30.0) return 2;
        return kMostWeathered;
    }

    Image InkFaceAt(const Image& a_photo, int a_size)
    {
        const int size = std::clamp(a_size, 16, 1024);
        Image     face(size, size);
        if (a_photo.width <= 0 || a_photo.height <= 0) return face;
        // The square to draw: around the person, found as what differs from the backdrop on a coarse grid over the whole
        // picture (the backdrop by the picture's border). Head and shoulders fill it; a plain picture falls back to a
        // centred square.
        const int W = a_photo.width, H = a_photo.height;
        double    pr = 0, pg = 0, pb = 0, edge = 0;
        for (int i = 0; i < 64; ++i) {
            for (const auto [x, y] : { std::pair{ i * (W - 1) / 63, 0 }, std::pair{ i * (W - 1) / 63, H - 1 }, std::pair{ 0, i * (H - 1) / 63 },
                     std::pair{ W - 1, i * (H - 1) / 63 } }) {
                const auto* p = a_photo.At(x, y);
                pr += p[0], pg += p[1], pb += p[2], ++edge;
            }
        }
        pr /= edge * 255, pg /= edge * 255, pb /= edge * 255;
        int left = W, right = -1, top = H, bottom = -1;
        constexpr int kGrid = 96;
        for (int gy = 0; gy < kGrid; ++gy) {
            for (int gx = 0; gx < kGrid; ++gx) {
                const int   x = gx * (W - 1) / (kGrid - 1), y = gy * (H - 1) / (kGrid - 1);
                const auto* p = a_photo.At(x, y);
                const double d = std::sqrt(std::pow(p[0] / 255.0 - pr, 2) + std::pow(p[1] / 255.0 - pg, 2) + std::pow(p[2] / 255.0 - pb, 2));
                if (d < 0.12) continue;
                left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
            }
        }
        double side, x0, y0;
        if (right > left && bottom > top) {
            side = std::clamp(std::max<double>(right - left, (bottom - top) * 0.85) * 1.12, std::min(W, H) * 0.3, std::min<double>(W, H));
            x0 = (left + right) / 2.0 - side / 2;
            y0 = top - side * 0.06;
        } else {
            side = std::min(W, H);
            x0 = (W - side) / 2;
            y0 = (H - side) / 2;
        }
        x0 = std::clamp(x0, 0.0, W - side);
        y0 = std::clamp(y0, 0.0, H - side);
        const double u0 = x0 / W, v0 = y0 / H, du = side / W, dv = side / H;
        const std::size_t n = static_cast<std::size_t>(size) * size;
        std::vector<double> lum(n), r(n), g(n), b(n);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                const double u = u0 + du * (x + 0.5) / size, v = v0 + dv * (y + 0.5) / size;
                const auto*  p = a_photo.At(std::clamp(static_cast<int>(u * a_photo.width), 0, a_photo.width - 1),
                     std::clamp(static_cast<int>(v * a_photo.height), 0, a_photo.height - 1));
                const auto   i = static_cast<std::size_t>(y) * size + x;
                lum[i] = Sample(a_photo, u, v);
                r[i] = p[0] / 255.0;
                g[i] = p[1] / 255.0;
                b[i] = p[2] / 255.0;
            }
        }
        // The portrait's backdrop (DovahHub's are a plain dark or light ground) is told by the crop's border: whatever
        // is close to its colour stays paper, so only the person is inked.
        double br = 0, bg = 0, bb = 0, count = 0;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (x < 4 || y < 4 || x >= size - 4) {
                    const auto i = static_cast<std::size_t>(y) * size + x;
                    br += r[i], bg += g[i], bb += b[i], ++count;
                }
        br /= count, bg /= count, bb /= count;
        std::vector<double> mask(n);
        double              lo = 1, hi = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const double d = std::sqrt((r[i] - br) * (r[i] - br) + (g[i] - bg) * (g[i] - bg) + (b[i] - bb) * (b[i] - bb));
            mask[i] = std::clamp((d - 0.06) / 0.12, 0.0, 1.0);
            if (mask[i] > 0.5) {
                lo = std::min(lo, lum[i]);
                hi = std::max(hi, lum[i]);
            }
        }
        if (hi <= lo) lo = 0, hi = 1;
        const double span = std::max(0.05, hi - lo);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                const auto i = static_cast<std::size_t>(y) * size + x;
                double     l = std::clamp((lum[i] - lo) / span, 0.0, 1.0);  // the person's levels stretched
                l = std::pow(l, 0.85);
                l = std::round(l * 4) / 4;  // five tones, like a woodcut
                // fade to the paper towards the edges, in an oval
                const double dx = (x + 0.5) / size - 0.5, dy = (y + 0.5) / size - 0.5;
                const double fade = std::clamp((0.5 - std::sqrt(dx * dx * 1.2 + dy * dy)) / 0.12, 0.0, 1.0);
                const double ink = (0.12 + 0.88 * (1 - l)) * fade * mask[i];
                auto*        p = face.At(x, y);
                p[0] = p[1] = p[2] = ToByte(1 - ink);
                p[3] = ToByte(ink);
            }
        }
        return face;
    }

    Image InkFace(const Image& a_photo) { return InkFaceAt(a_photo, kFace); }

    Image Silhouette(std::uint32_t a_seed)
    {
        Image face(kFace, kFace);
        for (int y = 0; y < kFace; ++y) {
            for (int x = 0; x < kFace; ++x) {
                const double u = (x + 0.5) / kFace, v = (y + 0.5) / kFace;
                // a head (ellipse), a neck and shoulders (a wide curve), hatched diagonally
                const double head = std::pow((u - 0.5) / 0.19, 2) + std::pow((v - 0.38) / 0.24, 2);
                const bool   neck = std::abs(u - 0.5) < 0.09 && v > 0.55 && v < 0.72;
                const double shoulder = std::pow((u - 0.5) / 0.46, 2) + std::pow((v - 1.02) / 0.32, 2);
                const bool   inside = head < 1 || neck || shoulder < 1;
                const bool   hatch = static_cast<int>(std::floor((x + y) / 3.0)) % 2 == 0;
                const double rough = texture::ValueNoise(u, v, 40, a_seed);
                const double ink = inside ? (hatch ? 0.85 : 0.55) * (0.85 + 0.3 * rough) : 0.0;
                auto*        p = face.At(x, y);
                p[0] = p[1] = p[2] = ToByte(1 - ink);
                p[3] = ToByte(std::min(1.0, ink));
            }
        }
        return face;
    }

    std::string FaceHash(const Image& a_face)
    {
        return texture::Hash(std::string_view(reinterpret_cast<const char*>(a_face.rgba.data()), a_face.rgba.size()));
    }

    std::pair<std::string, std::string> HeadingLines(std::string_view a_heading)
    {
        // the first break mark: , : and the full-width ， ： (U+FF0C, U+FF1A) the Chinese and Japanese headings use
        std::size_t at = std::string_view::npos, width = 0;
        for (const std::string_view mark : { std::string_view(","), std::string_view(":"), std::string_view("\xEF\xBC\x8C"), std::string_view("\xEF\xBC\x9A") }) {
            const auto found = a_heading.find(mark);
            if (found < at) at = found, width = mark.size();
        }
        if (at == std::string_view::npos || at == 0 || at + width >= a_heading.size()) return { std::string(a_heading), {} };
        auto rest = a_heading.substr(at + width);
        while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
        if (rest.empty()) return { std::string(a_heading), {} };
        return { std::string(a_heading.substr(0, at)), std::string(rest) };
    }

    namespace
    {
        // DKS-56: days of sun and rain: the sheet yellows, its edges brown further in, and damp blotches come up, more
        // with each step (1 to kMostWeathered); the ink fades a little with the paper
        void Weather(Image& a_image, std::uint8_t a_level, std::uint32_t a_seed)
        {
            const double level = std::min<double>(a_level, kMostWeathered) / kMostWeathered;
            const double w = a_image.width, h = a_image.height;
            for (int y = 0; y < a_image.height; ++y)
                for (int x = 0; x < a_image.width; ++x) {
                    auto*        px = a_image.At(x, y);
                    const double u = x / w, v = y / h;
                    // the distance in from the nearest edge, as a share of the shorter side
                    const double in = std::min(std::min(u, 1 - u) * w, std::min(v, 1 - v) * h) / std::min(w, h);
                    const double edge = std::clamp(1.0 - in / (0.06 + 0.10 * level), 0.0, 1.0);
                    const double damp = std::clamp((texture::ValueNoise(u, v, 5, a_seed + 101) - 0.62) * 4.0, 0.0, 1.0) * level;
                    const double dark = 1.0 - 0.35 * level * edge * edge - 0.18 * damp;
                    const double r = px[0] / 255.0, g = px[1] / 255.0, b = px[2] / 255.0;
                    // towards a warm brown: blue goes first, then green
                    px[0] = texture::ToByte(r * dark * (1.0 - 0.03 * level));
                    px[1] = texture::ToByte(g * dark * (1.0 - 0.08 * level));
                    px[2] = texture::ToByte(b * dark * (1.0 - 0.20 * level));
                }
        }
    }

    Image Draw(const Spec& a_spec, const Fonts& a_fonts, const Image& a_face)
    {
        auto             image = texture::Parchment(kWidth, kHeight, { .seed = a_spec.seed, .nailHoles = true });
        const texture::Ink ink;
        const double     cx = kWidth / 2.0, margin = 56, text = kWidth - 2 * margin;
        const auto       tr = [&](std::string_view a_key) { return std::string(Translate(a_key, a_spec.language)); };

        // the heading: one or two lines (a heading with a comma breaks there: "Wanted," / "dead or alive")
        const auto [first, rest] = HeadingLines(tr(bounty::Heading(a_spec.tier, a_spec.female)));
        if (!rest.empty()) {
            a_fonts.heading.DrawCentred(image, first, 84, cx, 122, text, ink, true);
            a_fonts.heading.DrawCentred(image, rest, 46, cx, 168, text, ink, true);
        } else {
            a_fonts.heading.DrawCentred(image, first, 84, cx, 140, text, ink, true);
        }
        Rule(image, static_cast<int>(margin), static_cast<int>(kWidth - margin), 186, 3, ink);

        // the face, framed
        constexpr int size = 264;
        const int     fx = static_cast<int>(cx) - size / 2, fy = 212;
        Stamp(image, a_face, fx, fy, size, ink);
        Frame(image, fx, fy, size, ink);

        // who
        a_fonts.body.DrawCentred(image, tr(a_spec.description), 36, cx, fy + size + 52, text, ink);
        if (!a_spec.epithet.empty()) a_fonts.body.DrawCentred(image, tr(a_spec.epithet), 30, cx, fy + size + 90, text, ink);

        // the reward
        Rule(image, static_cast<int>(margin), static_cast<int>(kWidth - margin), kHeight - 128, 3, ink);
        a_fonts.heading.DrawCentred(image, Format("Reward: {0} gold", a_spec.language, { Gold(a_spec.reward, a_spec.language) }), 50, cx, kHeight - 72, text,
            ink, true);
        // DKS-56: whose order it hangs by
        if (!a_spec.hold.empty()) a_fonts.body.DrawCentred(image, Format("By order of the Jarl of {0}", a_spec.language, { a_spec.hold }), 24, cx, kHeight - 26, text, ink);
        if (a_spec.weathering) Weather(image, a_spec.weathering, a_spec.seed);
        return image;
    }
}
