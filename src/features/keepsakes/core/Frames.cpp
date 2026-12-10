#include "core/Frames.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "core/CoSave.h"
#include "core/Localization.h"
#include "core/texture/Parchment.h"
#include "core/texture/Text.h"

namespace keepsakes::frames
{
    using texture::Image;
    using texture::ToByte;

    namespace
    {
        void Blend(std::uint8_t* a_px, double a_cover, double a_r, double a_g, double a_b)
        {
            a_px[0] = ToByte(a_px[0] / 255.0 * (1 - a_cover) + a_r * a_cover);
            a_px[1] = ToByte(a_px[1] / 255.0 * (1 - a_cover) + a_g * a_cover);
            a_px[2] = ToByte(a_px[2] / 255.0 * (1 - a_cover) + a_b * a_cover);
        }

        // a hand-ruled line, as the posters' (a little uneven along its length)
        void Rule(Image& a_image, int a_x0, int a_x1, int a_y, int a_thick, const texture::Ink& a_ink)
        {
            for (int y = std::max(0, a_y); y < std::min(a_image.height, a_y + a_thick); ++y)
                for (int x = std::max(0, a_x0); x < std::min(a_image.width, a_x1); ++x)
                    Blend(a_image.At(x, y), a_ink.opacity * (0.75 + 0.25 * texture::ValueNoise(x / 512.0, y / 64.0, 64, 5)), a_ink.r, a_ink.g, a_ink.b);
        }

        void Box(Image& a_image, int a_x, int a_y, int a_w, int a_h, int a_thick, const texture::Ink& a_ink)
        {
            Rule(a_image, a_x, a_x + a_w, a_y, a_thick, a_ink);
            Rule(a_image, a_x, a_x + a_w, a_y + a_h - a_thick, a_thick, a_ink);
            for (int y = a_y; y < a_y + a_h; ++y)
                for (const int x0 : { a_x, a_x + a_w - a_thick })
                    for (int x = x0; x < x0 + a_thick; ++x)
                        if (x >= 0 && x < a_image.width && y >= 0 && y < a_image.height) Blend(a_image.At(x, y), a_ink.opacity, a_ink.r, a_ink.g, a_ink.b);
        }

        // a sample of a picture at (u, v) in 0..1, bilinear, all four channels
        void Sample(const Image& a_image, double a_u, double a_v, double a_out[4])
        {
            const double x = std::clamp(a_u * a_image.width - 0.5, 0.0, a_image.width - 1.0), y = std::clamp(a_v * a_image.height - 0.5, 0.0, a_image.height - 1.0);
            const int    x0 = static_cast<int>(x), y0 = static_cast<int>(y);
            const int    x1 = std::min(x0 + 1, a_image.width - 1), y1 = std::min(y0 + 1, a_image.height - 1);
            const double fx = x - x0, fy = y - y0;
            for (int c = 0; c < 4; ++c) {
                const double top = a_image.At(x0, y0)[c] * (1 - fx) + a_image.At(x1, y0)[c] * fx;
                const double bottom = a_image.At(x0, y1)[c] * (1 - fx) + a_image.At(x1, y1)[c] * fx;
                a_out[c] = (top * (1 - fy) + bottom * fy) / 255.0;
            }
        }

        // the ink (alpha) of a_ink, printed in a_w x a_h at (a_x, a_y)
        void Print(Image& a_image, const Image& a_ink, int a_x, int a_y, int a_w, int a_h, const texture::Ink& a_color)
        {
            for (int y = 0; y < a_h; ++y)
                for (int x = 0; x < a_w; ++x) {
                    double s[4];
                    Sample(a_ink, (x + 0.5) / a_w, (y + 0.5) / a_h, s);
                    if (s[3] > 0) Blend(a_image.At(a_x + x, a_y + y), s[3] * a_color.opacity, a_color.r, a_color.g, a_color.b);
                }
        }

        // a colour picture (the arms) laid over the parchment within a_w x a_h, its shape kept, its alpha honoured
        void Lay(Image& a_image, const Image& a_picture, int a_cx, int a_y, int a_w, int a_h)
        {
            if (a_picture.width <= 0 || a_picture.height <= 0) return;
            // DovahHeraldry's cloth texture is a banner of arms laid out 9:11 across the whole square
            const double aspect = 9.0 / 11.0;
            int          w = a_w, h = static_cast<int>(a_w / aspect);
            if (h > a_h) h = a_h, w = static_cast<int>(a_h * aspect);
            const int x0 = a_cx - w / 2;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    double s[4];
                    Sample(a_picture, (x + 0.5) / w, (y + 0.5) / h, s);
                    Blend(a_image.At(x0 + x, a_y + y), s[3] * 0.95, s[0], s[1], s[2]);
                }
            texture::Ink line;
            line.opacity = 0.8;
            Box(a_image, x0 - 3, a_y - 3, w + 6, h + 6, 2, line);
        }

        void Seal(Image& a_image, int a_cx, int a_cy, int a_r)
        {
            for (int y = a_cy - a_r - 2; y <= a_cy + a_r + 2; ++y)
                for (int x = a_cx - a_r - 2; x <= a_cx + a_r + 2; ++x) {
                    if (x < 0 || y < 0 || x >= a_image.width || y >= a_image.height) continue;
                    const double d = std::hypot(x - a_cx, y - a_cy);
                    // wax: deep red, a lighter ring pressed into it, its edge soft and a little uneven
                    const double edge = a_r * (0.94 + 0.06 * texture::ValueNoise(std::atan2(y - a_cy, x - a_cx) / 6.283 + 0.5, 0.5, 12, 9));
                    const double cover = std::clamp(edge + 0.8 - d, 0.0, 1.0);
                    if (cover <= 0) continue;
                    const bool ring = std::abs(d - a_r * 0.62) < 1.6;
                    Blend(a_image.At(x, y), cover, ring ? 0.66 : 0.50, ring ? 0.20 : 0.12, ring ? 0.16 : 0.09);
                }
        }

        std::string Tr(std::string_view a_key, std::string_view a_language) { return std::string(Translate(a_key, a_language)); }
    }

    // ---- portraits -------------------------------------------------------------------------------------------------

    Image DrawPortrait(const PortraitSpec& a_spec, const poster::Fonts& a_fonts, const Image& a_ink)
    {
        auto               image = texture::Parchment(kPortraitWidth, kPortraitHeight, { .seed = a_spec.seed, .stains = 2 });
        const texture::Ink ink;
        constexpr int      side = 400, x = (kPortraitWidth - side) / 2, y = 52;
        Print(image, a_ink, x, y, side, side, ink);
        Box(image, x - 10, y - 10, side + 20, side + 20, 3, ink);
        a_fonts.heading.DrawCentred(image, a_spec.name, 52, kPortraitWidth / 2.0, y + side + 92, kPortraitWidth - 80, ink, true);
        return image;
    }

    std::string DescribePortrait(const PortraitSpec& a_spec, std::string_view a_inkHash)
    {
        return std::format("portrait v1|{}|{}|{}|{}", a_spec.name, a_spec.language, a_spec.seed, a_inkHash);
    }

    std::string_view CannotCommission(std::int32_t a_gold, std::size_t a_portraits, bool a_hasPicture, bool a_already)
    {
        if (a_already) return "You have a portrait of them already.";
        if (!a_hasPicture) return "DovahHub has no picture of them to paint from.";
        if (a_portraits >= kMostPortraits) return "You have as many portraits as the painter will make.";
        if (a_gold < kPortraitCost) return "You don't have enough gold for that.";
        return {};
    }

    // ---- charters --------------------------------------------------------------------------------------------------

    Image DrawCharter(const CharterSpec& a_spec, const poster::Fonts& a_fonts, const Image* a_arms)
    {
        auto               image = texture::Parchment(kCharterWidth, kCharterHeight, { .seed = a_spec.seed, .stains = 2 });
        const texture::Ink ink;
        const double       cx = kCharterWidth / 2.0, text = kCharterWidth - 100;
        const auto&        lang = a_spec.language;
        const bool         thane = a_spec.kind == CharterKind::Thane;
        a_fonts.heading.DrawCentred(image, Tr(thane ? "Charter" : "Deed", lang), 26, cx, 68, text, ink, true);
        a_fonts.heading.DrawCentred(image, thane ? Format("The Thane of {0}", lang, { a_spec.hold }) : a_spec.home, 46, cx, 116, text, ink, true);
        Rule(image, 60, kCharterWidth - 60, 136, 3, ink);
        int y = 156;
        if (a_arms) {
            Lay(image, *a_arms, static_cast<int>(cx), y, 150, 184);
            y += 184 + 20;
        } else {
            Seal(image, static_cast<int>(cx), y + 60, 46);
            y += 140;
        }
        const std::vector<std::string> lines =
            thane ? std::vector<std::string>{ Format("By the Jarl's hand, {0} is named Thane of {1},", lang, { a_spec.player, a_spec.hold }),
                        Tr("with the rights and the duties of that title,", lang), Tr("and a housecarl sworn to their service.", lang) } :
                    std::vector<std::string>{ Format("This deed grants {0} the house and land", lang, { a_spec.player }),
                        Format("known as {0}, in {1},", lang, { a_spec.home, a_spec.hold }), Tr("to hold as their own.", lang) };
        for (const auto& line : lines) {
            y += 32;
            a_fonts.body.DrawCentred(image, line, 25, cx, y, text, ink);
        }
        y += 46;
        a_fonts.body.DrawCentred(image, Format("Given on the {0}", lang, { a_spec.date }), 25, cx, y, text, ink);
        Rule(image, 150, kCharterWidth - 150, kCharterHeight - 132, 2, ink);
        a_fonts.body.DrawCentred(image, Format(thane ? "The Jarl of {0}" : "The steward of {0}", lang, { a_spec.hold }), 25, cx, kCharterHeight - 100, text, ink);
        Seal(image, static_cast<int>(cx), kCharterHeight - 52, 24);
        return image;
    }

    std::string DescribeCharter(const CharterSpec& a_spec, std::string_view a_armsHash)
    {
        return std::format("charter v1|{}|{}|{}|{}|{}|{}|{}|{}", static_cast<int>(a_spec.kind), a_spec.hold, a_spec.home, a_spec.player, a_spec.date,
            a_spec.language, a_spec.seed, a_armsHash);
    }

    // ---- records ---------------------------------------------------------------------------------------------------

    Image Portrait::Ink() const
    {
        Image image(kInk, kInk);
        if (ink.size() != static_cast<std::size_t>(kInk) * kInk) return image;
        for (std::size_t i = 0; i < ink.size(); ++i) {
            auto* p = image.rgba.data() + i * 4;
            p[0] = p[1] = p[2] = static_cast<std::uint8_t>(255 - ink[i]);
            p[3] = ink[i];
        }
        return image;
    }

    void Portrait::SetInk(const Image& a_ink)
    {
        ink.assign(static_cast<std::size_t>(kInk) * kInk, 0);
        if (a_ink.width <= 0 || a_ink.height <= 0) return;
        for (int y = 0; y < kInk; ++y)
            for (int x = 0; x < kInk; ++x) ink[static_cast<std::size_t>(y) * kInk + x] = a_ink.At(x * a_ink.width / kInk, y * a_ink.height / kInk)[3];
    }

    Portrait& Table::AddPortrait(Portrait a_portrait)
    {
        a_portrait.id = _nextId++;
        _portraits.push_back(std::move(a_portrait));
        return _portraits.back();
    }

    Charter* Table::AddCharter(Charter a_charter)
    {
        if (!a_charter.key.empty() && std::ranges::any_of(_charters, [&](const Charter& c) { return c.key == a_charter.key; })) return nullptr;
        a_charter.id = _nextId++;
        _charters.push_back(std::move(a_charter));
        return &_charters.back();
    }

    WritingBox& Table::BoxFor(std::string_view a_home)
    {
        const auto it = std::ranges::find(_boxes, a_home, &WritingBox::home);
        if (it != _boxes.end()) return *it;
        _boxes.push_back({ _nextId++, std::string(a_home), 0 });
        return _boxes.back();
    }

    Portrait* Table::FindPortrait(std::uint32_t a_id)
    {
        const auto it = std::ranges::find(_portraits, a_id, &Portrait::id);
        return it == _portraits.end() ? nullptr : &*it;
    }

    Charter* Table::FindCharter(std::uint32_t a_id)
    {
        const auto it = std::ranges::find(_charters, a_id, &Charter::id);
        return it == _charters.end() ? nullptr : &*it;
    }

    WritingBox* Table::FindBox(std::uint32_t a_id)
    {
        const auto it = std::ranges::find(_boxes, a_id, &WritingBox::id);
        return it == _boxes.end() ? nullptr : &*it;
    }

    const Portrait* Table::PortraitOf(std::string_view a_key) const
    {
        const auto it = std::ranges::find(_portraits, a_key, &Portrait::key);
        return it == _portraits.end() ? nullptr : &*it;
    }

    void Table::Clear()
    {
        _portraits.clear();
        _charters.clear();
        _boxes.clear();
        _nextId = 1;
    }

    std::vector<std::uint8_t> Table::Write() const
    {
        cosave::Writer w;
        w.U32(_nextId);
        w.U32(static_cast<std::uint32_t>(_portraits.size()));
        for (const auto& p : _portraits) {
            w.U32(p.id);
            w.Str(p.key);
            w.Str(p.name);
            w.F64(p.ordered);
            w.F64(p.ready);
            w.U32(static_cast<std::uint32_t>(p.ink.size()));
            for (const auto b : p.ink) w.U8(b);
            w.U32(p.placed);
            w.Str(p.home);
        }
        w.U32(static_cast<std::uint32_t>(_charters.size()));
        for (const auto& c : _charters) {
            w.U32(c.id);
            w.U8(static_cast<std::uint8_t>(c.kind));
            w.Str(c.hold);
            w.Str(c.home);
            w.Str(c.key);
            w.F64(c.days);
            w.U32(c.placed);
            w.Str(c.homeHung);
        }
        w.U32(static_cast<std::uint32_t>(_boxes.size()));
        for (const auto& b : _boxes) {
            w.U32(b.id);
            w.Str(b.home);
            w.U32(b.placed);
        }
        return w.Bytes();
    }

    bool Table::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kVersion) return false;
        cosave::Reader r(a_bytes);
        Table          t;
        std::uint32_t  count = 0;
        if (!r.U32(t._nextId) || !r.U32(count) || count > 1000) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            Portrait      p;
            std::uint32_t size = 0;
            if (!r.U32(p.id) || !r.Str(p.key) || !r.Str(p.name) || !r.F64(p.ordered) || !r.F64(p.ready) || !r.U32(size) ||
                size > static_cast<std::uint32_t>(kInk) * kInk)
                return false;
            p.ink.resize(size);
            for (auto& b : p.ink)
                if (!r.U8(b)) return false;
            if (!r.U32(p.placed) || !r.Str(p.home)) return false;
            t._nextId = std::max(t._nextId, p.id + 1);
            t._portraits.push_back(std::move(p));
        }
        if (!r.U32(count) || count > 1000) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            Charter      c;
            std::uint8_t kind = 0;
            if (!r.U32(c.id) || !r.U8(kind) || !r.Str(c.hold) || !r.Str(c.home) || !r.Str(c.key) || !r.F64(c.days) || !r.U32(c.placed) || !r.Str(c.homeHung))
                return false;
            if (kind < 1 || kind > 2) return false;
            c.kind = static_cast<CharterKind>(kind);
            t._nextId = std::max(t._nextId, c.id + 1);
            t._charters.push_back(std::move(c));
        }
        if (!r.U32(count) || count > 1000) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            WritingBox b;
            if (!r.U32(b.id) || !r.Str(b.home) || !r.U32(b.placed)) return false;
            t._nextId = std::max(t._nextId, b.id + 1);
            t._boxes.push_back(std::move(b));
        }
        *this = std::move(t);
        return true;
    }
}
