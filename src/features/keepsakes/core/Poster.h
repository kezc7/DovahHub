#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/Bounty.h"
#include "core/texture/Image.h"
#include "core/texture/Text.h"

// The wanted poster as a picture (DKS-7): parchment with nail holes, the tier's heading, the player's face as an ink
// drawing, a description from race and sex, an epithet when the story has one, and the reward. Pure; drawn on the
// texture worker. Every word is a catalogue key in the poster's language.
namespace keepsakes::poster
{
    inline constexpr int kWidth = 512, kHeight = 704;  // the sheet's 32 x 44 in the mesh
    inline constexpr int kFace = 160;                  // the ink face kept per poster, square, grey

    struct Fonts
    {
        texture::Font heading;  // Barlow Condensed SemiBold, or the language's Noto Sans CJK
        texture::Font body;     // Barlow Condensed Regular, or the same Noto Sans CJK
    };

    struct Spec
    {
        bounty::Tier  tier = bounty::Tier::Wanted;
        std::int32_t  reward = 0;
        std::string   language = "en";
        std::string   description;  // catalogue key: "A Nord woman"
        std::string   epithet;      // catalogue key, or ""
        std::uint32_t seed = 1;     // the parchment's
        bool          female = false;  // the heading's words, in languages where they differ
        // DKS-56: the hold's line at the foot ("By order of the Jarl of Whiterun"), "" for none; and how weathered the
        // sheet is (0 fresh to kMostWeathered), from the days it has hung. Neither is in the description when unset, so
        // a poster drawn without them keeps its texture's name.
        std::string   hold;
        std::uint8_t  weathering = 0;
    };

    // DKS-56: how weathered a poster is after hanging a_days: fresh for three days, then a little (10 days), more (30),
    // and worn
    inline constexpr std::uint8_t kMostWeathered = 3;
    std::uint8_t Weathering(double a_days);

    // everything that decides the poster's pixels, for its texture's file name (the face by its own hash)
    std::string Describe(const Spec& a_spec, std::string_view a_faceHash);

    // The player's saved portrait made into a kFace x kFace ink drawing, grey with the ink's darkness in alpha:
    // cropped to a centred square, desaturated, its levels stretched, put into five tones and its edges faded.
    texture::Image InkFace(const texture::Image& a_photo);
    // DKS-62: the same at a_size square (16..1024), for a framed portrait
    texture::Image InkFaceAt(const texture::Image& a_photo, int a_size);

    // when DovahHub has no picture: a head and shoulders in hatched ink, the same size and form as InkFace
    texture::Image Silhouette(std::uint32_t a_seed);

    // the face's bytes hashed, to name the poster's texture
    std::string FaceHash(const texture::Image& a_face);

    // the font files for a language, in Data\SKSE\Plugins\DovahHubKeepsakes\fonts: {heading, body}. Barlow Condensed
    // for the Latin-script languages, the language's own Noto Sans CJK subset for zh-CN, ja and ko.
    std::pair<std::string_view, std::string_view> FontFiles(std::string_view a_language);

    // the poster; a_face from InkFace or Silhouette
    texture::Image Draw(const Spec& a_spec, const Fonts& a_fonts, const texture::Image& a_face);

    // DKS-51: the heading's two lines, broken at its first comma or colon (ASCII or full-width: "Wanted," / "dead or
    // alive", "手配：" / "生死を問わず"), the mark and the spaces after it dropped; second "" when it's one line
    std::pair<std::string, std::string> HeadingLines(std::string_view a_heading);

    // 1200 as the language writes it: "1,200", "1 200", "1.200"
    std::string Gold(std::int32_t a_amount, std::string_view a_language);

    // the description key for a playable race (its editor ID: "NordRace", "DarkElfRace"...) and sex; the key for "of
    // unknown origin" for any other race
    std::string DescriptionKey(std::string_view a_raceEditorId, bool a_female);
}
