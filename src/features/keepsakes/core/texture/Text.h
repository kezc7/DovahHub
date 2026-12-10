#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "core/texture/Image.h"

// Words drawn into an image (DKS-7), with stb_truetype: a poster's heading, its lines and its reward. Pure; safe on a
// worker thread. A font is the bytes of a TTF or OTF file.
namespace keepsakes::texture
{
    struct Ink
    {
        double r = 0.17, g = 0.11, b = 0.06;  // iron-gall brown-black
        double opacity = 0.92;
    };

    class Font
    {
    public:
        Font();
        ~Font();
        Font(Font&&) noexcept;
        Font& operator=(Font&&) noexcept;

        // false when the bytes aren't a font stb_truetype reads; the font keeps its own copy
        bool Load(std::vector<std::uint8_t> a_bytes);
        bool Loaded() const;

        // the width of the text at a_px pixels high (ascent to descent)
        double Width(std::string_view a_utf8, double a_px) const;

        // true when every character of the text has a glyph (spaces aside)
        bool Covers(std::string_view a_utf8) const;

        // Draws the text centred on a_centerX with its baseline at a_baseline. When it is wider than a_maxWidth it is
        // drawn smaller to fit (never below half of a_px). Returns the size it was drawn at. a_bold thickens it.
        double DrawCentred(Image& a_image, std::string_view a_utf8, double a_px, double a_centerX, double a_baseline, double a_maxWidth,
            const Ink& a_ink, bool a_bold = false) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };

    // the UTF-8 text as code points; a malformed byte becomes U+FFFD
    std::vector<std::uint32_t> CodePoints(std::string_view a_utf8);

    // the image as a PNG file's bytes (stb_image_write)
    std::vector<std::uint8_t> EncodePng(const Image& a_image);

    // a PNG or JPEG file's bytes as an image, or nullopt
    std::optional<Image> DecodePicture(std::span<const std::uint8_t> a_bytes);
}
