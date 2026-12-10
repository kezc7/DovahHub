#include "Harness.h"

#include <filesystem>
#include <fstream>

#include "core/Localization.h"
#include "core/Poster.h"

using namespace keepsakes;
using texture::Image;

namespace
{
    std::vector<std::uint8_t> ReadFile(const std::filesystem::path& a_path)
    {
        std::ifstream in(a_path, std::ios::binary);
        return { std::istreambuf_iterator<char>(in), {} };
    }

    poster::Fonts FontsFor(std::string_view a_language)
    {
        const std::filesystem::path dir = KEEPSAKES_FONT_DIR;
        const auto [heading, body] = poster::FontFiles(a_language);
        poster::Fonts fonts;
        fonts.heading.Load(ReadFile(dir / heading));
        fonts.body.Load(ReadFile(dir / body));
        return fonts;
    }

    // a stand-in photo: a light background with a darker oval "face"
    Image Photo(int a_w, int a_h)
    {
        Image photo(a_w, a_h);
        for (int y = 0; y < a_h; ++y)
            for (int x = 0; x < a_w; ++x) {
                const double dx = (x - a_w / 2.0) / (a_w * 0.2), dy = (y - a_h * 0.45) / (a_h * 0.28);
                const std::uint8_t v = dx * dx + dy * dy < 1 ? 90 : 220;
                auto*              p = photo.At(x, y);
                p[0] = p[1] = p[2] = v;
                p[3] = 255;
            }
        return photo;
    }

    int DarkPixels(const Image& a_image, int a_y0, int a_y1)
    {
        int n = 0;
        for (int y = a_y0; y < a_y1; ++y)
            for (int x = 0; x < a_image.width; ++x) n += a_image.At(x, y)[0] < 100;
        return n;
    }
}

TEST("poster: the fonts load and cover every language's words")
{
    const char* keys[] = { "Wanted", "Wanted, dead or alive", "Wanted for murder", "Reward: {0} gold", "The one they call Dragonborn", "An Argonian woman",
        "A man of unknown origin" };
    for (const auto language : kLanguageCodes) {
        const auto fonts = FontsFor(language);
        CHECK(fonts.heading.Loaded() && fonts.body.Loaded());
        for (const auto* key : keys) CHECK(fonts.heading.Covers(Translate(key, language)) && fonts.body.Covers(Translate(key, language)));
    }
}

TEST("poster: the ink face is square, grey, and inked where the photo is dark")
{
    const auto face = poster::InkFace(Photo(300, 400));
    CHECK(face.width == poster::kFace && face.height == poster::kFace);
    CHECK(face.At(80, 70)[3] > face.At(80, 5)[3]);  // the dark oval holds ink; the light background little
    CHECK(face.At(1, 1)[3] == 0);                    // faded to the paper at the corner
}

TEST("poster: drawn with words, a face and a reward, the same every time")
{
    const auto           fonts = FontsFor("en");
    const poster::Spec   spec{ bounty::Tier::DeadOrAlive, 3200, "en", "A Nord woman", "The one they call Dragonborn", 7, true };
    const auto           face = poster::InkFace(Photo(256, 256));
    const auto           a = poster::Draw(spec, fonts, face);
    CHECK(a.width == poster::kWidth && a.height == poster::kHeight);
    CHECK(DarkPixels(a, 60, 180) > 1500);                          // the heading
    CHECK(DarkPixels(a, poster::kHeight - 115, poster::kHeight - 40) > 800);  // the reward
    CHECK(poster::Draw(spec, fonts, face).rgba == a.rgba);
}

TEST("poster: every language draws, the silhouette stands in for a missing face")
{
    for (const auto language : kLanguageCodes) {
        const auto image = poster::Draw({ bounty::Tier::Murder, 1040, std::string(language), "A Dark Elf man", "", 3 }, FontsFor(language), poster::Silhouette(3));
        CHECK(DarkPixels(image, 60, 180) > 600);
    }
}

TEST("poster: the description, the gold and the texture name")
{
    CHECK(poster::DescriptionKey("NordRace", true) == "A Nord woman");
    CHECK(poster::DescriptionKey("OrcRaceVampire", false) == "An Orc man");
    CHECK(poster::DescriptionKey("SomeModRace", true) == "A woman of unknown origin");
    for (const auto r : { "NordRace", "ImperialRace", "BretonRace", "RedguardRace", "HighElfRace", "WoodElfRace", "DarkElfRace", "OrcRace", "KhajiitRace",
             "ArgonianRace", "x" })
        for (const bool female : { false, true }) CHECK(HasKey(poster::DescriptionKey(r, female)));
    CHECK(poster::Gold(1200, "en") == "1,200");
    CHECK(poster::Gold(1234567, "de") == "1.234.567");
    CHECK(poster::Gold(999, "fr") == "999");
    CHECK(poster::Gold(12000, "fr") == "12\xc2\xa0" "000");
    const poster::Spec spec{ bounty::Tier::Wanted, 1200, "en", "A Nord man", "", 1 };
    auto               other = spec;
    other.reward = 1300;
    CHECK(poster::Describe(spec, "abc") != poster::Describe(other, "abc"));
    CHECK(poster::Describe(spec, "abc") != poster::Describe(spec, "abd"));
}

#include "core/PosterArt.h"

TEST("poster art: kept with the save, the face's ink and all")
{
    poster::ArtTable t;
    poster::Art      a;
    a.hold = "Rift";
    a.spec = { bounty::Tier::Murder, 2040, "de", "An Orc woman", "The one they call Dragonborn", 99, true };
    a.portrait = true;
    a.days = 12.25;
    a.SetFace(poster::Silhouette(5));
    t.Put(a);
    a.hold = "Reach";
    a.portrait = false;
    t.Put(a);
    a.spec.reward = 3000;
    t.Put(a);  // the Reach's again: replaced
    poster::ArtTable back;
    CHECK(back.Read(t.Write(), poster::ArtTable::kVersion));
    CHECK(back.All().size() == 2);
    const auto* rift = back.Find("Rift");
    CHECK(rift && rift->spec.tier == bounty::Tier::Murder && rift->spec.female && rift->portrait && rift->days == 12.25);
    CHECK(rift && rift->spec.description == "An Orc woman" && rift->spec.seed == 99 && rift->spec.language == "de");
    CHECK(rift && rift->Face().rgba == poster::Silhouette(5).rgba);  // the silhouette's grey is its ink, so it comes back whole
    CHECK(back.Find("Reach") && back.Find("Reach")->spec.reward == 3000 && !back.Find("Reach")->portrait);
    CHECK(!back.Read(t.Write(), poster::ArtTable::kVersion + 1));
    CHECK(back.Remove("Rift") && !back.Find("Rift"));
}

TEST("poster: the heading breaks at its first comma or colon in every language, full-width ones too (DKS-51)")
{
    const auto english = poster::HeadingLines("Wanted, dead or alive");
    CHECK(english.first == "Wanted" && english.second == "dead or alive");
    const auto murder = poster::HeadingLines("Wanted for murder");
    CHECK(murder.first == "Wanted for murder" && murder.second.empty());
    const auto japanese = poster::HeadingLines("\xE6\x89\x8B\xE9\x85\x8D\xEF\xBC\x9A\xE7\x94\x9F\xE6\xAD\xBB\xE3\x82\x92\xE5\x95\x8F\xE3\x82\x8F\xE3\x81\x9A");
    CHECK(japanese.first == "\xE6\x89\x8B\xE9\x85\x8D" && japanese.second == "\xE7\x94\x9F\xE6\xAD\xBB\xE3\x82\x92\xE5\x95\x8F\xE3\x82\x8F\xE3\x81\x9A");
    CHECK(poster::HeadingLines("Wanted,").second.empty());
    for (const auto language : kLanguageCodes)
        for (const bool female : { false, true }) {
            const auto two = poster::HeadingLines(Translate(bounty::Heading(bounty::Tier::DeadOrAlive, female), language));
            CHECK(!two.first.empty() && !two.second.empty());
            CHECK(two.first.find(',') == std::string::npos && two.first.find(':') == std::string::npos);
            const auto one = poster::HeadingLines(Translate(bounty::Heading(bounty::Tier::Wanted, female), language));
            CHECK(!one.first.empty() && one.second.empty());
        }
}
