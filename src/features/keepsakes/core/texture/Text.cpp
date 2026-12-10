#include "core/texture/Text.h"

#include <algorithm>
#include <cmath>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include <stb_image.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

namespace keepsakes::texture
{
    struct Font::Impl
    {
        std::vector<std::uint8_t> bytes;
        stbtt_fontinfo            info{};
    };

    Font::Font() = default;
    Font::~Font() = default;
    Font::Font(Font&&) noexcept = default;
    Font& Font::operator=(Font&&) noexcept = default;

    bool Font::Load(std::vector<std::uint8_t> a_bytes)
    {
        auto impl = std::make_unique<Impl>();
        impl->bytes = std::move(a_bytes);
        if (impl->bytes.empty()) return false;
        const int offset = stbtt_GetFontOffsetForIndex(impl->bytes.data(), 0);
        if (offset < 0 || !stbtt_InitFont(&impl->info, impl->bytes.data(), offset)) return false;
        _impl = std::move(impl);
        return true;
    }

    bool Font::Loaded() const { return _impl != nullptr; }

    std::vector<std::uint32_t> CodePoints(std::string_view a_utf8)
    {
        std::vector<std::uint32_t> out;
        for (std::size_t i = 0; i < a_utf8.size();) {
            const auto    c = static_cast<unsigned char>(a_utf8[i]);
            int           extra = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
            std::uint32_t cp = extra == 0 ? c : extra == 1 ? (c & 0x1F) : extra == 2 ? (c & 0x0F) : (c & 0x07);
            if (extra < 0 || i + extra >= a_utf8.size() + (extra == 0 ? 1 : 0)) {
                out.push_back(0xFFFD);
                ++i;
                continue;
            }
            bool ok = true;
            for (int k = 1; k <= extra; ++k) {
                const auto d = static_cast<unsigned char>(a_utf8[i + k]);
                if ((d & 0xC0) != 0x80) ok = false;
                cp = (cp << 6) | (d & 0x3F);
            }
            out.push_back(ok ? cp : 0xFFFD);
            i += ok ? extra + 1 : 1;
        }
        return out;
    }

    double Font::Width(std::string_view a_utf8, double a_px) const
    {
        if (!_impl) return 0;
        const float scale = stbtt_ScaleForPixelHeight(&_impl->info, static_cast<float>(a_px));
        const auto  cps = CodePoints(a_utf8);
        double      width = 0;
        for (std::size_t i = 0; i < cps.size(); ++i) {
            int advance, bearing;
            stbtt_GetCodepointHMetrics(&_impl->info, static_cast<int>(cps[i]), &advance, &bearing);
            width += advance * scale;
            if (i + 1 < cps.size()) width += stbtt_GetCodepointKernAdvance(&_impl->info, static_cast<int>(cps[i]), static_cast<int>(cps[i + 1])) * scale;
        }
        return width;
    }

    bool Font::Covers(std::string_view a_utf8) const
    {
        if (!_impl) return false;
        for (const auto cp : CodePoints(a_utf8))
            if (cp > 0x20 && stbtt_FindGlyphIndex(&_impl->info, static_cast<int>(cp)) == 0) return false;
        return true;
    }

    double Font::DrawCentred(Image& a_image, std::string_view a_utf8, double a_px, double a_centerX, double a_baseline, double a_maxWidth,
        const Ink& a_ink, bool a_bold) const
    {
        if (!_impl || a_utf8.empty()) return a_px;
        double px = a_px;
        double width = Width(a_utf8, px);
        if (width > a_maxWidth && width > 0) {
            px = std::max(a_px * 0.5, px * a_maxWidth / width);
            width = Width(a_utf8, px);
        }
        const float scale = stbtt_ScaleForPixelHeight(&_impl->info, static_cast<float>(px));
        const auto  cps = CodePoints(a_utf8);
        double      x = a_centerX - width / 2;
        const int   passes = a_bold ? 2 : 1;
        for (std::size_t i = 0; i < cps.size(); ++i) {
            const int cp = static_cast<int>(cps[i]);
            int       advance, bearing;
            stbtt_GetCodepointHMetrics(&_impl->info, cp, &advance, &bearing);
            int  w = 0, h = 0, xoff = 0, yoff = 0;
            const float shift = static_cast<float>(x - std::floor(x));
            unsigned char* bitmap = stbtt_GetCodepointBitmapSubpixel(&_impl->info, scale, scale, shift, 0, cp, &w, &h, &xoff, &yoff);
            if (bitmap) {
                for (int pass = 0; pass < passes; ++pass) {
                    const int ox = static_cast<int>(std::floor(x)) + xoff + pass;
                    const int oy = static_cast<int>(std::lround(a_baseline)) + yoff;
                    for (int gy = 0; gy < h; ++gy) {
                        const int py = oy + gy;
                        if (py < 0 || py >= a_image.height) continue;
                        for (int gx = 0; gx < w; ++gx) {
                            const int px2 = ox + gx;
                            if (px2 < 0 || px2 >= a_image.width) continue;
                            const double cover = bitmap[gy * w + gx] / 255.0 * a_ink.opacity;
                            if (cover <= 0) continue;
                            auto* p = a_image.At(px2, py);
                            p[0] = ToByte(p[0] / 255.0 * (1 - cover) + a_ink.r * cover);
                            p[1] = ToByte(p[1] / 255.0 * (1 - cover) + a_ink.g * cover);
                            p[2] = ToByte(p[2] / 255.0 * (1 - cover) + a_ink.b * cover);
                        }
                    }
                }
                stbtt_FreeBitmap(bitmap, nullptr);
            }
            x += advance * scale;
            if (i + 1 < cps.size()) x += stbtt_GetCodepointKernAdvance(&_impl->info, cp, static_cast<int>(cps[i + 1])) * scale;
        }
        return px;
    }

    std::vector<std::uint8_t> EncodePng(const Image& a_image)
    {
        std::vector<std::uint8_t> out;
        if (a_image.width <= 0 || a_image.height <= 0) return out;
        stbi_write_png_to_func([](void* a_context, void* a_data, int a_size) {
            auto* bytes = static_cast<std::vector<std::uint8_t>*>(a_context);
            bytes->insert(bytes->end(), static_cast<std::uint8_t*>(a_data), static_cast<std::uint8_t*>(a_data) + a_size);
        }, &out, a_image.width, a_image.height, 4, a_image.rgba.data(), a_image.width * 4);
        return out;
    }

    std::optional<Image> DecodePicture(std::span<const std::uint8_t> a_bytes)
    {
        if (a_bytes.empty() || a_bytes.size() > 64u * 1024 * 1024) return std::nullopt;
        int  w = 0, h = 0, channels = 0;
        // DKS-52: the size from the header first, so an oversized picture is never decoded
        if (!stbi_info_from_memory(a_bytes.data(), static_cast<int>(a_bytes.size()), &w, &h, &channels) || w <= 0 || h <= 0 || w > 8192 || h > 8192)
            return std::nullopt;
        auto* pixels = stbi_load_from_memory(a_bytes.data(), static_cast<int>(a_bytes.size()), &w, &h, &channels, 4);
        if (!pixels) return std::nullopt;
        if (w <= 0 || h <= 0 || w > 8192 || h > 8192) {
            stbi_image_free(pixels);
            return std::nullopt;
        }
        Image image(w, h);
        std::copy(pixels, pixels + static_cast<std::size_t>(w) * h * 4, image.rgba.begin());
        stbi_image_free(pixels);
        return image;
    }
}
