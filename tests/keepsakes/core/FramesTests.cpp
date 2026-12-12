#include "Harness.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "core/Frames.h"
#include "core/Poster.h"
#include "core/Wall.h"

// DKS-62 to DKS-64: portraits, charters and the writing box
using namespace keepsakes;

namespace
{
    std::vector<std::uint8_t> ReadFile(const std::filesystem::path& a_path)
    {
        std::ifstream in(a_path, std::ios::binary);
        return { std::istreambuf_iterator<char>(in), {} };
    }

    poster::Fonts Fonts(std::string_view a_language)
    {
        const std::filesystem::path dir = KEEPSAKES_FONT_DIR;  // DHUB-217: src/features/keepsakes/data/fonts
        const auto [heading, body] = poster::FontFiles(a_language);
        poster::Fonts fonts;
        fonts.heading.Load(ReadFile(dir / heading));
        fonts.body.Load(ReadFile(dir / body));
        return fonts;
    }

    std::size_t Dark(const texture::Image& a_image, int a_x0, int a_y0, int a_x1, int a_y1)
    {
        std::size_t n = 0;
        for (int y = a_y0; y < a_y1; ++y)
            for (int x = a_x0; x < a_x1; ++x)
                if (a_image.At(x, y)[0] < 90) ++n;
        return n;
    }

    texture::Image Photo(int a_w, int a_h)
    {
        // a dark head on a light ground
        texture::Image image(a_w, a_h);
        for (int y = 0; y < a_h; ++y)
            for (int x = 0; x < a_w; ++x) {
                const double dx = (x - a_w / 2.0) / (a_w * 0.2), dy = (y - a_h * 0.45) / (a_h * 0.3);
                auto*        p = image.At(x, y);
                const auto   v = static_cast<std::uint8_t>(dx * dx + dy * dy < 1 ? 50 + (x % 7) * 10 : 220);
                p[0] = p[1] = p[2] = v;
                p[3] = 255;
            }
        return image;
    }
}

TEST("portraits: the likeness is inked at its own size, drawn with the name, the same every time (DKS-62)")
{
    const auto ink = poster::InkFaceAt(Photo(300, 400), frames::kInk);
    CHECK(ink.width == frames::kInk && ink.height == frames::kInk);
    CHECK(poster::InkFace(Photo(300, 400)).width == poster::kFace);  // the posters' own size is unchanged
    frames::Portrait p;
    p.SetInk(ink);
    CHECK(p.ink.size() == static_cast<std::size_t>(frames::kInk) * frames::kInk);
    CHECK(p.Ink().At(128, 120)[3] == ink.At(128, 120)[3]);
    const auto fonts = Fonts("en");
    const frames::PortraitSpec spec{ "Lydia", "en", 9 };
    const auto image = frames::DrawPortrait(spec, fonts, p.Ink());
    CHECK(image.width == frames::kPortraitWidth && image.height == frames::kPortraitHeight);
    CHECK(Dark(image, 156, 150, 356, 350) > 2000);                        // the likeness
    CHECK(Dark(image, 40, 500, 472, 560) > 300);                          // the name
    CHECK(frames::DrawPortrait(spec, fonts, p.Ink()).rgba == image.rgba);
    CHECK(frames::DescribePortrait(spec, "a") != frames::DescribePortrait({ "Ysolda", "en", 9 }, "a"));
}

TEST("portraits: who can sit for one, and what it costs (DKS-62)")
{
    CHECK(frames::CannotCommission(500, 0, true, false).empty());
    CHECK(frames::CannotCommission(99, 0, true, false) == "You don't have enough gold for that.");
    CHECK(frames::CannotCommission(500, 0, false, false) == "DovahHub has no picture of them to paint from.");
    CHECK(frames::CannotCommission(500, 0, true, true) == "You have a portrait of them already.");
    CHECK(frames::CannotCommission(500, frames::kMostPortraits, true, false) == "You have as many portraits as the painter will make.");
    frames::Portrait p;
    p.ready = 10.0;
    CHECK(!p.Ready(9.5) && p.Ready(10.0));
}

TEST("portraits: two orders competing for the final place can only charge once")
{
    std::size_t portraits = frames::kMostPortraits - 1;
    std::int32_t gold = 2 * frames::kPortraitCost;
    const auto finish = [&](bool picture) {
        if (!frames::CannotCommission(gold, portraits, picture, false).empty()) return;
        ++portraits;
        gold -= frames::kPortraitCost;
    };
    finish(false);
    CHECK(gold == 2 * frames::kPortraitCost);
    finish(true);
    finish(true);
    CHECK(portraits == frames::kMostPortraits && gold == frames::kPortraitCost);
}

TEST("charters: a Thane's and a deed, with the arms or a seal, in every language (DKS-63)")
{
    const auto           fonts = Fonts("en");
    frames::CharterSpec thane{ frames::CharterKind::Thane, "Whiterun", "", "Dovahkiin", "17th of Frostfall", "en", 3 };
    const auto           sealed = frames::DrawCharter(thane, fonts, nullptr);
    CHECK(sealed.width == frames::kCharterWidth && sealed.height == frames::kCharterHeight);
    CHECK(Dark(sealed, 60, 60, 452, 140) > 1500);  // the heading
    // arms: a blue square with a clear corner
    texture::Image arms(64, 64);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            auto* q = arms.At(x, y);
            q[0] = 30, q[1] = 60, q[2] = 200, q[3] = (x < 8 && y < 8) ? 0 : 255;
        }
    const auto withArms = frames::DrawCharter(thane, fonts, &arms);
    std::size_t blue = 0;
    for (int y = 160; y < 340; ++y)
        for (int x = 180; x < 332; ++x)
            if (withArms.At(x, y)[2] > withArms.At(x, y)[0] + 60) ++blue;
    CHECK(blue > 10000);
    const frames::CharterSpec deed{ frames::CharterKind::Deed, "Whiterun", "Breezehome", "Dovahkiin", "17th of Frostfall", "en", 3 };
    CHECK(frames::DrawCharter(deed, fonts, nullptr).rgba != sealed.rgba);
    CHECK(frames::DescribeCharter(deed, "") != frames::DescribeCharter(thane, ""));
    CHECK(frames::DescribeCharter(thane, "") != frames::DescribeCharter(thane, "textures\\DovahHeraldry\\arms\\x.dds"));
    for (const auto language : { "de", "zh-CN", "ja", "ko" }) {
        auto spec = thane;
        spec.language = language;
        CHECK(Dark(frames::DrawCharter(spec, Fonts(language), nullptr), 60, 60, 452, 140) > 400);
    }
}

TEST("frames: portraits, charters and writing boxes are kept with the save, each charter once (DKS-62 to DKS-64)")
{
    frames::Table t;
    frames::Portrait p;
    p.key = "Skyrim.esm|0xA2C94";
    p.name = "Lydia";
    p.ordered = 2, p.ready = 3;
    p.SetInk(poster::InkFaceAt(Photo(200, 200), frames::kInk));
    const auto portraitId = t.AddPortrait(p).id;
    frames::Charter c;
    c.kind = frames::CharterKind::Deed;
    c.hold = "Whiterun", c.home = "Breezehome", c.key = "home:abc", c.days = 4;
    CHECK(t.AddCharter(c) != nullptr);
    CHECK(t.AddCharter(c) == nullptr);  // the same letter's charter once
    auto& box = t.BoxFor("Skyrim.esm|0x165A3");
    box.placed = 12;
    CHECK(&t.BoxFor("Skyrim.esm|0x165A3") == &box);
    t.FindPortrait(portraitId)->placed = 7;
    t.FindPortrait(portraitId)->home = "Breezehome";
    frames::Table back;
    CHECK(back.Read(t.Write(), frames::Table::kVersion));
    CHECK(back.Portraits().size() == 1 && back.Portraits()[0].name == "Lydia" && back.Portraits()[0].ink == t.Portraits()[0].ink);
    CHECK(back.Portraits()[0].placed == 7 && back.Portraits()[0].home == "Breezehome");
    CHECK(back.Charters().size() == 1 && back.Charters()[0].kind == frames::CharterKind::Deed && back.Charters()[0].home == "Breezehome");
    CHECK(back.Boxes().size() == 1 && back.Boxes()[0].placed == 12);
    CHECK(back.PortraitOf("Skyrim.esm|0xA2C94") != nullptr && back.PortraitOf("Skyrim.esm|0x13BAB") == nullptr);
    // new ids never meet old ones
    frames::Charter thane;
    thane.key = "thane:Rift";
    const auto* added = back.AddCharter(thane);
    CHECK(added && added->id != portraitId && added->id != back.Charters()[0].id);
    CHECK(!back.Read(t.Write(), frames::Table::kVersion + 1));
}

TEST("writing box: it stands on a flat top, facing the player (DKS-64)")
{
    std::string why;
    const auto  on = wall::OnSurface({ { 10, 20, 80 }, { 0, 0, 1 } }, 0.0f, &why);
    CHECK(on && why.empty());
    CHECK(std::abs(on->heading - 3.14159265f) < 1e-4f);  // the player looks along +Y; the box faces back at them
    CHECK(on->position.z == 80);
    CHECK(!wall::OnSurface({ { 0, 0, 80 }, { 0, 1, 0 } }, 0.0f, &why));  // a wall
    CHECK(why == "not a flat top" && wall::HintKey(why) == "Look at a table or the floor.");
    CHECK(wall::OnSurface({ { 0, 0, 0 }, { 0, 0.4f, 0.9f } }, 1.0f).has_value());     // a slight tilt is still a top
}
