// Developer tool: writes what the DLL would draw, as DDS files to look at (texconv turns them into PNGs).
//   build\windows\x64\release\keepsakes-preview.exe <out folder> [a portrait PNG or JPEG] [the name under the portrait]
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "core/Frames.h"
#include "core/Poster.h"
#include "core/texture/Dds.h"
#include "core/texture/Parchment.h"

using namespace keepsakes;
using namespace keepsakes::texture;

namespace
{
    void Write(const std::filesystem::path& a_path, const Image& a_image)
    {
        const auto    dds = EncodeDdsBC3(MipChain(a_image));
        std::ofstream out(a_path, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(dds.data()), static_cast<std::streamsize>(dds.size()));
        std::printf("PREVIEW %s (%dx%d)\n", a_path.string().c_str(), a_image.width, a_image.height);
    }

    std::vector<std::uint8_t> ReadFile(const std::filesystem::path& a_path)
    {
        std::ifstream in(a_path, std::ios::binary);
        return { std::istreambuf_iterator<char>(in), {} };
    }

    poster::Fonts FontsFor(std::string_view a_language)
    {
        const std::filesystem::path dir = "Data/SKSE/Plugins/DovahHubKeepsakes/fonts";
        const auto [heading, body] = poster::FontFiles(a_language);
        poster::Fonts fonts;
        fonts.heading.Load(ReadFile(dir / heading));
        fonts.body.Load(ReadFile(dir / body));
        return fonts;
    }
}

int main(int argc, char** argv)
{
    const std::filesystem::path out = argc > 1 ? argv[1] : "build/previews";
    std::filesystem::create_directories(out);
    Write(out / "parchment-poster.dds", Parchment(512, 704, { .seed = 3, .nailHoles = true }));
    Write(out / "parchment-letter.dds", Parchment(512, 704, { .seed = 8, .stains = 2, .tear = 0.6 }));

    Image face = poster::Silhouette(4);
    if (argc > 2) {
        const auto bytes = ReadFile(argv[2]);
        if (const auto photo = DecodePicture(bytes)) face = poster::InkFace(*photo);
        else std::printf("could not read %s; the silhouette stands in\n", argv[2]);
    }
    Write(out / "poster-en.dds", poster::Draw({ bounty::Tier::DeadOrAlive, 3200, "en", "A Nord woman", "The one they call Dragonborn", 7 }, FontsFor("en"), face));
    Write(out / "poster-de.dds", poster::Draw({ bounty::Tier::Wanted, 1250, "de", "A Dark Elf man", "", 9 }, FontsFor("de"), face));
    Write(out / "poster-pl.dds", poster::Draw({ bounty::Tier::Murder, 2040, "pl", "An Argonian woman", "", 11 }, FontsFor("pl"), face));
    Write(out / "poster-zh.dds", poster::Draw({ bounty::Tier::DeadOrAlive, 4000, "zh-CN", "A Khajiit man", "The one they call Dragonborn", 5 }, FontsFor("zh-CN"), face));
    Write(out / "poster-ja.dds", poster::Draw({ bounty::Tier::Murder, 1040, "ja", "A High Elf woman", "", 2 }, FontsFor("ja"), poster::Silhouette(2)));
    // DKS-56: the hold's line, and the poster as it weathers over a month on the wall
    poster::Spec hold{ bounty::Tier::Wanted, 1250, "en", "A Nord woman", "", 7, true };
    hold.hold = "Whiterun";
    Write(out / "poster-hold.dds", poster::Draw(hold, FontsFor("en"), face));
    for (std::uint8_t step = 1; step <= poster::kMostWeathered; ++step) {
        hold.weathering = step;
        Write(out / ("poster-weathered-" + std::to_string(step) + ".dds"), poster::Draw(hold, FontsFor("en"), face));
    }
    // DKS-62, DKS-63: a framed portrait from the same picture, and a Thane's charter and a deed (with a wax seal)
    if (argc > 2) {
        const auto bytes = ReadFile(argv[2]);
        if (const auto photo = DecodePicture(bytes)) {
            frames::Portrait p;
            p.SetInk(poster::InkFaceAt(*photo, frames::kInk));
            Write(out / "portrait.dds", frames::DrawPortrait({ argc > 3 ? argv[3] : "Lydia", "en", 9 }, FontsFor("en"), p.Ink()));  // DKS-68: a horse's name too
        }
    }
    Write(out / "charter-thane.dds", frames::DrawCharter({ frames::CharterKind::Thane, "Whiterun", "", "Dovahkiin", "17th of Frostfall", "en", 3 }, FontsFor("en"), nullptr));
    Write(out / "charter-deed.dds", frames::DrawCharter({ frames::CharterKind::Deed, "Whiterun", "Breezehome", "Dovahkiin", "4th of Sun's Dusk", "en", 5 }, FontsFor("en"), nullptr));
    return 0;
}
