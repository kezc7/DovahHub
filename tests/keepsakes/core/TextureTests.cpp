#include "Harness.h"

#include <cstdlib>
#include <set>

#include "core/texture/Dds.h"
#include "core/texture/Parchment.h"

using namespace keepsakes::texture;

namespace
{
    double Mean(const Image& a_image, int a_channel)
    {
        double sum = 0;
        for (std::size_t i = 0; i < a_image.Pixels(); ++i) sum += a_image.rgba[i * 4 + a_channel];
        return sum / a_image.Pixels();
    }
}

TEST("parchment: the same seed gives the same sheet, another seed another")
{
    const auto a = Parchment(64, 88, { .seed = 3 });
    const auto b = Parchment(64, 88, { .seed = 3 });
    const auto c = Parchment(64, 88, { .seed = 4 });
    CHECK(a.width == 64 && a.height == 88);
    CHECK(a.rgba == b.rgba);
    CHECK(a.rgba != c.rgba);
}

TEST("parchment: cream, opaque, and darker at the edges than in the middle")
{
    const auto p = Parchment(128, 176, { .seed = 9, .stains = 0 });
    CHECK(Mean(p, 0) > Mean(p, 2) + 20);  // warm: more red than blue
    CHECK(Mean(p, 3) == 255.0);
    const int mid = p.At(64, 88)[0], corner = p.At(1, 1)[0];
    CHECK(corner + 25 < mid);
}

TEST("parchment: nail holes are dark near each corner")
{
    const auto plain = Parchment(320, 440, { .seed = 5, .stains = 0 });
    const auto holed = Parchment(320, 440, { .seed = 5, .stains = 0, .nailHoles = true });
    const int  hx = static_cast<int>(2.2 / 32.0 * 320), hy = static_cast<int>(2.2 / 44.0 * 440);
    for (const auto [x, y] : { std::pair{ hx, hy }, std::pair{ 319 - hx, hy }, std::pair{ hx, 439 - hy }, std::pair{ 319 - hx, 439 - hy } }) {
        CHECK(holed.At(x, y)[0] + 60 < plain.At(x, y)[0]);
    }
    CHECK(holed.At(160, 220)[0] == plain.At(160, 220)[0]);  // the middle is untouched
}

TEST("parchment: a torn sheet is see-through at its ragged margin only")
{
    const auto p = Parchment(128, 128, { .seed = 2, .tear = 1.0 });
    CHECK(p.At(0, 64)[3] == 0);
    CHECK(p.At(64, 64)[3] == 255);
}

TEST("parchment: sizes are kept in range")
{
    const auto p = Parchment(4, 9999);
    CHECK(p.width == 16 && p.height == 4096);
}

TEST("texture: BC3 DDS has every mip and decodes back close to the drawing")
{
    const auto p = Parchment(64, 64, { .seed = 1 });
    const auto dds = EncodeDdsBC3(MipChain(p));
    CHECK(dds.size() > 128);
    CHECK(dds[0] == 'D' && dds[1] == 'D' && dds[2] == 'S');
    const auto back = DecodeDds(dds);
    CHECK(back && back->width == 64 && back->height == 64);
    if (!back) return;
    int worst = 0;
    for (std::size_t i = 0; i < p.rgba.size(); ++i) worst = std::max(worst, std::abs(int(p.rgba[i]) - int(back->rgba[i])));
    CHECK(worst < 40);  // BC3 is lossy; parchment is smooth
}

TEST("texture: file names follow the description and the size")
{
    const auto a = TextureFileName("poster riften wanted 1200 seed 3", 512, 704);
    CHECK(a == TextureFileName("poster riften wanted 1200 seed 3", 512, 704));
    CHECK(a != TextureFileName("poster riften wanted 1300 seed 3", 512, 704));
    CHECK(a != TextureFileName("poster riften wanted 1200 seed 3", 256, 352));
    CHECK(a.ends_with("-512x704.dds") && a.size() == 16 + 12);
    std::set<std::string> names;
    for (int i = 0; i < 200; ++i) names.insert(TextureFileName("letter " + std::to_string(i), 64, 64));
    CHECK(names.size() == 200);
}
