// Developer tool: an in-world texture from arms or banner JSON (the API's GetArmsJson shape, or a share code), as the
// DLL writes it, plus a BMP of the top mip decoded back from the DDS, for checking by eye.
//   dovahheraldry-texture <arms.json | DH2-... | DH3-... | drawing.svg> <out-stem> [size] [cloth | painted | cape | barding | tabard] [worn]
// writes <out-stem>.dds, <out-stem>.bmp and the drawing as <out-stem>.svg. "painted" draws arms for the shield's face
// (DHR-35), "cape" for the cape (DHR-36), "barding" for a horse's barding (DHR-42) and "tabard" for the tabard (DHR-23)
// instead of cloth. The cloth kinds are woven as the DLL weaves them (DHR-82); "worn" adds the Weathered finish's wear
// (DHR-101), the drawing in Enamel.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Banner.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"
#include "core/texture/Dds.h"
#include "core/texture/Raster.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    void WriteBmp(const std::string& a_path, const texture::Image& a_img)
    {
        const int          row = a_img.width * 3 + (4 - a_img.width * 3 % 4) % 4;
        const std::uint32_t size = 54 + static_cast<std::uint32_t>(row) * a_img.height;
        std::ofstream      out(a_path, std::ios::binary);
        const auto         u32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
        const auto         u16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
        out.write("BM", 2);
        u32(size); u32(0); u32(54); u32(40);
        u32(static_cast<std::uint32_t>(a_img.width)); u32(static_cast<std::uint32_t>(a_img.height));
        u16(1); u16(24); u32(0); u32(size - 54); u32(2835); u32(2835); u32(0); u32(0);
        std::string line(static_cast<std::size_t>(row), '\0');
        for (int y = a_img.height - 1; y >= 0; --y) {
            for (int x = 0; x < a_img.width; ++x) {
                const auto* p = a_img.At(x, y);
                line[x * 3] = static_cast<char>(p[2]); line[x * 3 + 1] = static_cast<char>(p[1]); line[x * 3 + 2] = static_cast<char>(p[0]);
            }
            out.write(line.data(), row);
        }
    }
}

int main(int argc, char** argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: dovahheraldry-texture <arms.json | code> <out-stem> [size] [cloth | painted | cape | barding | tabard] [worn]\n"); return 2; }
    std::string input = argv[1];
    if (std::ifstream file(input); file) input.assign(std::istreambuf_iterator<char>(file), {});
    const int size = argc > 3 ? std::atoi(argv[3]) : 1024;

    RenderOptions options;
    options.id = "dhr-tex-";
    const std::string kind = argc > 4 ? argv[4] : "cloth";
    options.cloth = kind == "cloth";
    options.shield = kind == "painted";
    options.cape = kind == "cape";
    options.barding = kind == "barding";
    options.tabard = kind == "tabard";
    const bool worn = argc > 5 && std::string(argv[5]) == "worn";
    if (worn) options.finish = Finish::Weathered;
    std::string svg;
    if (input.starts_with("<svg")) svg = input;  // a drawing as it is: the plain linen the banner ships with
    else if (const auto code = DecodeBanner(input)) svg = RenderBanner(*code, options);
    else if (const auto arms = Decode(input)) svg = RenderSvg(*arms, options);
    else if (const auto parsed = json::Parse(input)) {
        if (const auto banner = BannerFromJson(*parsed); banner && input.find("\"banner\"") != std::string::npos) svg = RenderBanner(*banner, options);
        else if (const auto a = FromJson(*parsed)) svg = RenderSvg(*a, options);
    }
    if (svg.empty()) { std::fprintf(stderr, "not arms, a banner or a share code\n"); return 1; }

    // as the DLL's Textures.cpp: canvas for banners, linen for what is worn, the shield's face plain
    const texture::Weave canvas{ 128, 0.10 }, linen{ 170, 0.06 };
    const texture::Weave* weave = options.shield ? nullptr : kind == "cloth" ? &canvas : &linen;
    const texture::Wear   face{ texture::Wear::Kind::Shield, 1, ShieldFaceMask() }, one{ texture::Wear::Kind::Cloth, 1, {} }, two{ texture::Wear::Kind::Cloth, 2, {} };
    const texture::Wear*  wear = !worn ? nullptr : options.shield ? &face : options.tabard || options.barding ? &two : &one;
    const auto dds = texture::SvgToDds(svg, size, weave, wear);
    if (dds.empty()) { std::fprintf(stderr, "lunasvg couldn't draw it\n"); return 1; }
    std::ofstream(std::string(argv[2]) + ".dds", std::ios::binary).write(reinterpret_cast<const char*>(dds.data()), static_cast<std::streamsize>(dds.size()));
    if (const auto back = texture::DecodeDds(dds)) WriteBmp(std::string(argv[2]) + ".bmp", *back);
    std::ofstream(std::string(argv[2]) + ".svg", std::ios::binary) << svg;
    std::printf("%s (%zu bytes)\n", texture::TextureFileName(svg, size, weave, wear).c_str(), dds.size());
    return 0;
}
