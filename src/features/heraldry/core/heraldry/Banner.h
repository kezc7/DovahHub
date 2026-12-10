#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Json.h"
#include "core/heraldry/Arms.h"

// Banners (DHR-27): a free-form design beside the heraldic arms. A background (a shield shape or a flag, and a field
// as the arms have it) and a stack of up to 32 layers, drawn back to front. Each layer is one of the charges or a plain
// shape, placed, sized, turned, mirrored and coloured. No blazon and no rule of tincture.
namespace dovah::heraldry
{
    // Append only: these lists are part of the DH3 share code.
    enum class BannerShape : std::uint8_t { Heater, Kite, Round, Imperial, Banner, Flag, kCount };
    // DHR-45: a library of plain shapes after the first six, all appended, so every older code reads as it did
    enum class ShapeArt : std::uint8_t { Stripe, Roundel, Ring, Star, Chevron, Border, Lozenge, Mascle, Triangle, Cross, Saltire, Crescent, Heart, CrossFormee,
                                         StarSix, Hexagon, kCount };

    std::string_view Name(BannerShape);
    std::string_view Name(ShapeArt);
    template <> std::optional<BannerShape> FromName<BannerShape>(std::string_view a_name);
    template <> std::optional<ShapeArt>    FromName<ShapeArt>(std::string_view a_name);

    // Stripes, chevrons, roundels and rings can be stretched (their height set apart from their width), and so can the
    // lozenge, mascle, triangle, cross, saltire and hexagon (DHR-45).
    bool Stretches(ShapeArt a_shape);
    // Stripes and chevrons can have a line on their edges (DHR-39), as the ordinaries they stand for do.
    bool TakesLine(ShapeArt a_shape);

    struct Layer
    {
        static constexpr int kMaxX = 400, kMaxY = 480;  // in half units of the 200 x 240 box
        static constexpr int kMinSize = 2, kMaxSize = 256;
        static constexpr int kMaxHeight = 510;            // a stretched shape's height, in even units
        static constexpr int kCustom = 7;                 // colour values from here on are custom colours

        bool     isShape = false;
        Charge   charge = Charge::Dragon;
        ShapeArt shape = ShapeArt::Stripe;
        int      x2 = 200, y2 = 240;  // the centre, in half units (x 0..400, y 0..480)
        int      size = 60;           // width, 2..256
        int      height = 0;          // a stretched shape's height (2..510, even); 0 when not stretched
        int      turn = 0;            // degrees, 0..359, clockwise
        bool     mirror = false;      // flipped left to right
        bool     outline = true;
        int      colour = 0;          // 0..6 a tincture (Arms.h order); 7.. an index into the banner's custom colours
        // DHR-39: a fur in place of the colour (Tincture::Ermine or Vair; anything else means none), and a line on a
        // stripe's or chevron's edges
        Tincture fur = Tincture::Or;
        Line     line = Line::Straight;

        bool HasFur() const { return IsFur(fur); }
        bool operator==(const Layer&) const = default;
    };

    struct Banner
    {
        static constexpr int         kVersion = 1;
        static constexpr std::size_t kMaxLayers = 32;
        static constexpr std::size_t kMaxColours = 8;

        BannerShape                shape = BannerShape::Banner;
        Division                   division = Division::Plain;
        std::array<Tincture, 2>    tinctures{ Tincture::Sable, Tincture::Or };  // the second only when divided; a fur may be either
        Line                       line = Line::Straight;                        // the division's line (DHR-33)
        std::vector<std::uint32_t> colours;  // custom colours, 0xRRGGBB, at most 8
        std::vector<Layer>         layers;   // back to front, at most 32
        std::vector<std::uint8_t>   paint;    // Drawn.h: artwork copied from custom arms, behind the layers

        bool operator==(const Banner&) const = default;
    };

    // Fixed values for what nothing reads (a line on a field that takes none, a plain field's second tincture, a charge's or unstretchable shape's
    // height, a stretch equal to the width, a line on a layer that takes none, a fur layer's colour) and custom colours
    // no layer uses dropped, the rest renumbered in order.
    void Normalise(Banner& a_banner);

    // JSON:
    //   {"v":1,"kind":"banner","shape":"banner","field":{"division":"plain","tinctures":["sable"]},"colours":["#7a4a22"],
    //    "layers":[{"art":"dragon","x":100,"y":98,"size":76,"turn":0,"mirror":false,"outline":true,"colour":"gules"},
    //              {"art":"shape:stripe","x":100,"y":120,"size":74,"h":260,"colour":0}]}
    // The field may have "line" (DHR-33) and a fur among its tinctures. A layer's colour is one of the seven tinctures by
    // name, a fur ("ermine", "vair": DHR-39) or a number, the index into "colours"; a stripe or chevron may have "line".
    // Out-of-range numbers are clamped and x, y
    // rounded to half units; an unknown art, shape, tincture or colour, a bad custom colour, or more than 32 layers or
    // 8 colours refuses the banner.
    json::Value           ToJson(const Banner& a_banner);
    std::optional<Banner> BannerFromJson(const json::Value& a_json, std::string* a_why = nullptr);

    // DH3 share code: "DH3-" and base64url of format (3; 4 when the field has a line, which follows the division; 5
    // when any layer has a fur or a line), shape, division, two tinctures (255: none), the custom colour
    // count and each colour's three bytes, the layer count, each layer's 7 bytes (8 when stretched: art 7 bits, x 9,
    // y 9, size 8, turn 9, colour 4, mirror, outline and stretched 1 each, then the height / 2), and a check byte.
    // Format 5 always has the field's line byte, and after each layer one more: its line (3 bits) and fur (0 none,
    // 1 ermine, 2 vair) shifted by 3. Banners without layer furs or lines keep exactly the code they had.
    std::string           EncodeBanner(const Banner& a_banner);
    std::optional<Banner> DecodeBanner(std::string_view a_code);

    // Roll (colours only): every distinct colour the design uses (the field's and the layers') gets a tincture at
    // random, the same one wherever it was used, so the design keeps its shape and its pairings. Custom colours become
    // tinctures.
    class Random;
    Banner RollColours(Random& a_random, const Banner& a_banner);

    // "Make a banner from these arms": a one-way copy. The shape and field carry over; ordinaries become plain shapes
    // (a fess or chief a stripe across, a pale a stripe down, a bend a turned stripe, a chevron a chevron, a cross and a
    // saltire two stripes, a bordure a border) with their lines and furs; every charge becomes a layer where it stood.
    Banner BannerFromArms(const Arms& a_arms);
}
