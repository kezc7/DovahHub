#include "core/heraldry/Banner.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include "core/heraldry/Drawn.h"
#include "core/heraldry/Generator.h"
#include "core/heraldry/ShareCode.h"

namespace dovah::heraldry
{
    namespace
    {
        constexpr std::string_view kBannerShapes[] = { "heater", "kite", "round", "imperial", "banner", "flag" };
        constexpr std::string_view kShapeArts[] = { "stripe", "roundel", "ring", "star", "chevron", "border", "lozenge", "mascle", "triangle", "cross", "saltire",
                                                    "crescent", "heart", "crossFormee", "starSix", "hexagon" };
        static_assert(std::size(kBannerShapes) == static_cast<std::size_t>(BannerShape::kCount));
        static_assert(std::size(kShapeArts) == static_cast<std::size_t>(ShapeArt::kCount));
        constexpr std::string_view kShapePrefix = "shape:";
        constexpr std::string_view kPrefix = "DH3-";
        constexpr std::uint8_t     kFormat = 3;
        constexpr std::uint8_t     kFormatLine = 4;  // DHR-33: a line byte after the division; only when it isn't straight
        constexpr std::uint8_t     kFormatLayers = 5;  // DHR-39: as 4 (the line byte always there), and a byte per layer
        constexpr std::uint8_t     kFormatPaint = 6;   // as 5, followed by the full-shield paint grid
        constexpr std::uint8_t     kNone = 255;
        constexpr int              kFieldTinctures = static_cast<int>(Tincture::kCount);  // the field may be a fur
        constexpr int              kTinctures = kBaseTinctures;                            // a layer, a roll: never
        constexpr int              kShapeBase = 64;  // art values from here on are plain shapes

        template <class E, std::size_t N>
        std::optional<E> Find(const std::string_view (&a_names)[N], std::string_view a_name)
        {
            for (std::size_t i = 0; i < N; ++i)
                if (a_names[i] == a_name) return static_cast<E>(i);
            return std::nullopt;
        }

        int Clamp(double a_v, int a_lo, int a_hi)
        {
            if (!std::isfinite(a_v)) return a_lo;
            return static_cast<int>(std::clamp(std::lround(a_v), static_cast<long>(a_lo), static_cast<long>(a_hi)));
        }

        std::string Hex(std::uint32_t a_rgb)
        {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "#%06x", static_cast<unsigned>(a_rgb & 0xffffff));
            return buf;
        }

        std::optional<std::uint32_t> ParseHex(std::string_view a_text)
        {
            if (a_text.size() != 7 || a_text[0] != '#') return std::nullopt;
            std::uint32_t v = 0;
            for (std::size_t i = 1; i < 7; ++i) {
                const char c = a_text[i];
                int        d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
                if (d < 0) return std::nullopt;
                v = v * 16 + static_cast<std::uint32_t>(d);
            }
            return v;
        }

        int ArtValue(const Layer& l) { return l.isShape ? kShapeBase + static_cast<int>(l.shape) : static_cast<int>(l.charge); }

        bool SetArt(Layer& l, int a_value)
        {
            if (a_value >= kShapeBase) {
                if (a_value - kShapeBase >= static_cast<int>(ShapeArt::kCount)) return false;
                l.isShape = true;
                l.shape = static_cast<ShapeArt>(a_value - kShapeBase);
                return true;
            }
            if (a_value >= static_cast<int>(Charge::kCount)) return false;
            l.isShape = false;
            l.charge = static_cast<Charge>(a_value);
            return true;
        }
    }

    std::string_view Name(BannerShape a_s) { return kBannerShapes[static_cast<int>(a_s)]; }
    std::string_view Name(ShapeArt a_s) { return kShapeArts[static_cast<int>(a_s)]; }
    template <> std::optional<BannerShape> FromName<BannerShape>(std::string_view a_n) { return Find<BannerShape>(kBannerShapes, a_n); }
    template <> std::optional<ShapeArt> FromName<ShapeArt>(std::string_view a_n) { return Find<ShapeArt>(kShapeArts, a_n); }

    bool Stretches(ShapeArt a_shape)
    {
        switch (a_shape) {
        case ShapeArt::Stripe:
        case ShapeArt::Chevron:
        case ShapeArt::Roundel:
        case ShapeArt::Ring:
        case ShapeArt::Lozenge:
        case ShapeArt::Mascle:
        case ShapeArt::Triangle:
        case ShapeArt::Cross:
        case ShapeArt::Saltire:
        case ShapeArt::Hexagon: return true;
        default: return false;
        }
    }
    bool TakesLine(ShapeArt a_shape) { return a_shape == ShapeArt::Stripe || a_shape == ShapeArt::Chevron; }

    void Normalise(Banner& b)
    {
        if (!TakesLine(b.division)) b.line = Line::Straight;
        if (b.division == Division::Plain) b.tinctures[1] = Tincture::Or;
        for (auto& l : b.layers) {
            if (!l.isShape) l.shape = ShapeArt::Stripe;
            else l.charge = Charge::Dragon;
            if (!l.isShape || !Stretches(l.shape) || l.height == l.size) l.height = 0;
            if (!l.isShape || !TakesLine(l.shape) || l.line > Line::Nebuly) l.line = Line::Straight;  // a layer's line has three bits: the first eight
            if (!l.HasFur()) l.fur = Tincture::Or;
            else l.colour = 0;  // a fur layer's colour is never read
        }
        // custom colours: only those in use, in the order first used
        std::vector<std::uint32_t> kept;
        std::map<int, int>         renumber;
        for (auto& l : b.layers) {
            if (l.colour < Layer::kCustom) continue;
            const int old = l.colour - Layer::kCustom;
            if (!renumber.contains(old)) {
                renumber[old] = static_cast<int>(kept.size());
                kept.push_back(b.colours[static_cast<std::size_t>(old)]);
            }
            l.colour = Layer::kCustom + renumber[old];
        }
        b.colours = std::move(kept);
    }

    json::Value ToJson(const Banner& b)
    {
        using json::Value;
        auto v = Value::Obj();
        v.Set("v", Value::Num(Banner::kVersion));
        v.Set("kind", Value::Str("banner"));
        v.Set("shape", Value::Str(std::string(Name(b.shape))));
        auto field = Value::Obj();
        field.Set("division", Value::Str(std::string(Name(b.division))));
        auto tinctures = Value::Arr();
        tinctures.Push(Value::Str(std::string(Name(b.tinctures[0]))));
        if (b.division != Division::Plain) tinctures.Push(Value::Str(std::string(Name(b.tinctures[1]))));
        field.Set("tinctures", std::move(tinctures));
        if (b.line != Line::Straight) field.Set("line", Value::Str(std::string(Name(b.line))));
        v.Set("field", std::move(field));
        auto colours = Value::Arr();
        for (const auto c : b.colours) colours.Push(Value::Str(Hex(c)));
        v.Set("colours", std::move(colours));
        auto layers = Value::Arr();
        for (const auto& l : b.layers) {
            auto o = Value::Obj();
            o.Set("art", Value::Str(l.isShape ? std::string(kShapePrefix) + std::string(Name(l.shape)) : std::string(Name(l.charge))));
            o.Set("x", Value::Num(l.x2 / 2.0));
            o.Set("y", Value::Num(l.y2 / 2.0));
            o.Set("size", Value::Num(l.size));
            if (l.height) o.Set("h", Value::Num(l.height));
            o.Set("turn", Value::Num(l.turn));
            o.Set("mirror", Value::Boolean(l.mirror));
            o.Set("outline", Value::Boolean(l.outline));
            if (l.HasFur()) o.Set("colour", Value::Str(std::string(Name(l.fur))));
            else if (l.colour < Layer::kCustom) o.Set("colour", Value::Str(std::string(Name(static_cast<Tincture>(l.colour)))));
            else o.Set("colour", Value::Num(l.colour - Layer::kCustom));
            if (l.line != Line::Straight) o.Set("line", Value::Str(std::string(Name(l.line))));
            layers.Push(std::move(o));
        }
        v.Set("layers", std::move(layers));
        if (!b.paint.empty()) v.Set("paint", Value::Str(DrawnHex(b.paint)));
        return v;
    }

    std::optional<Banner> BannerFromJson(const json::Value& j, std::string* a_why)
    {
        const auto fail = [&](std::string a_reason) -> std::optional<Banner> {
            if (a_why) *a_why = std::move(a_reason);
            return std::nullopt;
        };
        if (!j.IsObject()) return fail("not an object");
        Banner b;
        if (const auto& paint = j["paint"]; !paint.IsNull()) {
            auto grid = PaintFromHex(paint.IsString() ? std::string_view(paint.AsString()) : std::string_view());
            if (!grid) return fail("paint");
            b.paint = std::move(*grid);
        }
        const auto shape = FromName<BannerShape>(j["shape"].IsString() ? j["shape"].AsString() : std::string("banner"));
        if (!shape) return fail("shape");
        b.shape = *shape;
        const auto& field = j["field"];
        if (!field.IsNull()) {
            const auto division = FromName<Division>(field["division"].IsString() ? field["division"].AsString() : std::string("plain"));
            if (!division) return fail("division");
            b.division = *division;
            const auto& t = field["tinctures"];
            if (!t.IsArray() || t.Size() < 1 || t.Size() > 2) return fail("tinctures");
            for (std::size_t i = 0; i < t.Size(); ++i) {
                const auto tincture = t[i].IsString() ? FromName<Tincture>(t[i].AsString()) : std::nullopt;
                if (!tincture) return fail("tincture");
                b.tinctures[i] = *tincture;
            }
            if (b.division != Division::Plain && t.Size() != 2) return fail("tinctures");
            if (!field["line"].IsNull()) {
                const auto line = field["line"].IsString() ? FromName<Line>(field["line"].AsString()) : std::nullopt;
                if (!line) return fail("line");
                b.line = *line;
            }
        }
        const auto& colours = j["colours"];
        if (!colours.IsNull()) {
            if (!colours.IsArray() || colours.Size() > Banner::kMaxColours) return fail("colours");
            for (std::size_t i = 0; i < colours.Size(); ++i) {
                const auto c = colours[i].IsString() ? ParseHex(colours[i].AsString()) : std::nullopt;
                if (!c) return fail("colour");
                b.colours.push_back(*c);
            }
        }
        const auto& layers = j["layers"];
        if (!layers.IsNull()) {
            if (!layers.IsArray() || layers.Size() > Banner::kMaxLayers) return fail("layers");
            for (std::size_t i = 0; i < layers.Size(); ++i) {
                const auto& o = layers[i];
                if (!o.IsObject() || !o["art"].IsString()) return fail("layer");
                Layer       l;
                const auto& art = o["art"].AsString();
                if (art.starts_with(kShapePrefix)) {
                    const auto s = FromName<ShapeArt>(std::string_view(art).substr(kShapePrefix.size()));
                    if (!s) return fail("art");
                    l.isShape = true;
                    l.shape = *s;
                } else {
                    const auto c = FromName<Charge>(art);
                    if (!c) return fail("art");
                    l.charge = *c;
                }
                l.x2 = Clamp(o["x"].AsNumber(100) * 2, 0, Layer::kMaxX);
                l.y2 = Clamp(o["y"].AsNumber(120) * 2, 0, Layer::kMaxY);
                l.size = Clamp(o["size"].AsNumber(60), Layer::kMinSize, Layer::kMaxSize);
                if (o["h"].IsNumber()) l.height = Clamp(o["h"].AsNumber() / 2, 1, Layer::kMaxHeight / 2) * 2;
                const int turn = Clamp(o["turn"].AsNumber(0), -100000, 100000);
                l.turn = ((turn % 360) + 360) % 360;
                l.mirror = o["mirror"].AsBool(false);
                l.outline = o["outline"].AsBool(true);
                const auto& colour = o["colour"];
                if (colour.IsString()) {
                    const auto t = FromName<Tincture>(colour.AsString());
                    if (!t) return fail("colour");
                    if (IsFur(*t)) l.fur = *t;
                    else l.colour = static_cast<int>(*t);
                } else if (colour.IsNumber()) {
                    const double n = colour.AsNumber();
                    if (n < 0 || n != std::floor(n) || n >= static_cast<double>(b.colours.size())) return fail("colour");
                    l.colour = Layer::kCustom + static_cast<int>(n);
                } else if (!colour.IsNull()) {
                    return fail("colour");
                }
                if (!o["line"].IsNull()) {
                    const auto line = o["line"].IsString() ? FromName<Line>(o["line"].AsString()) : std::nullopt;
                    if (!line) return fail("line");
                    l.line = *line;
                }
                b.layers.push_back(l);
            }
        }
        Normalise(b);
        return b;
    }

    std::string EncodeBanner(const Banner& a_in)
    {
        Banner b = a_in;
        Normalise(b);
        const bool                plain = b.division == Division::Plain;
        const bool                painted = !b.paint.empty();
        const bool                extras = painted || std::ranges::any_of(b.layers, [](const Layer& l) { return l.HasFur() || l.line != Line::Straight; });
        const bool                lined = extras || b.line != Line::Straight;
        std::vector<std::uint8_t> out{ painted ? kFormatPaint : extras ? kFormatLayers : lined ? kFormatLine : kFormat, static_cast<std::uint8_t>(b.shape), static_cast<std::uint8_t>(b.division) };
        if (lined) out.push_back(static_cast<std::uint8_t>(b.line));
        out.insert(out.end(), { static_cast<std::uint8_t>(b.tinctures[0]), plain ? kNone : static_cast<std::uint8_t>(b.tinctures[1]), static_cast<std::uint8_t>(b.colours.size()) });
        for (const auto c : b.colours) {
            out.push_back(static_cast<std::uint8_t>(c >> 16));
            out.push_back(static_cast<std::uint8_t>(c >> 8));
            out.push_back(static_cast<std::uint8_t>(c));
        }
        out.push_back(static_cast<std::uint8_t>(b.layers.size()));
        for (const auto& l : b.layers) {
            // art 7, x 9, y 9, size 8, turn 9, colour 4, mirror, outline, stretched: 49 bits, high first in 7 bytes
            std::uint64_t bits = 0;
            const auto    put = [&](std::uint64_t a_value, int a_width) { bits = (bits << a_width) | (a_value & ((1ull << a_width) - 1)); };
            put(static_cast<std::uint64_t>(ArtValue(l)), 7);
            put(static_cast<std::uint64_t>(l.x2), 9);
            put(static_cast<std::uint64_t>(l.y2), 9);
            put(static_cast<std::uint64_t>(l.size - 1), 8);
            put(static_cast<std::uint64_t>(l.turn), 9);
            put(static_cast<std::uint64_t>(l.colour), 4);
            put(l.mirror, 1);
            put(l.outline, 1);
            put(l.height != 0, 1);
            bits <<= 56 - 49;
            for (int i = 6; i >= 0; --i) out.push_back(static_cast<std::uint8_t>(bits >> (8 * i)));
            if (l.height) out.push_back(static_cast<std::uint8_t>(l.height / 2));
            if (extras)
                out.push_back(static_cast<std::uint8_t>(static_cast<int>(l.line) | (l.fur == Tincture::Ermine ? 1 : l.fur == Tincture::Vair ? 2 : l.fur == Tincture::Potent ? 3 : 0) << 3));
        }
        if (painted) out.insert(out.end(), b.paint.begin(), b.paint.end());
        out.push_back(codes::Check(out));
        return std::string(kPrefix) + codes::ToB64(out);
    }

    std::optional<Banner> DecodeBanner(std::string_view a_code)
    {
        while (!a_code.empty() && (a_code.front() == ' ' || a_code.front() == '\t' || a_code.front() == '\n' || a_code.front() == '\r')) a_code.remove_prefix(1);
        while (!a_code.empty() && (a_code.back() == ' ' || a_code.back() == '\t' || a_code.back() == '\n' || a_code.back() == '\r')) a_code.remove_suffix(1);
        if (a_code.starts_with(kPrefix)) a_code.remove_prefix(kPrefix.size());
        else if (a_code.starts_with("dh3-")) a_code.remove_prefix(4);
        const auto bytes = codes::FromB64(a_code);
        if (!bytes || bytes->size() < 8) return std::nullopt;
        std::vector<std::uint8_t> body(bytes->begin(), bytes->end() - 1);
        const bool painted = body[0] == kFormatPaint;
        const bool extras = body[0] == kFormatLayers || painted;
        const bool lined = body[0] == kFormatLine || extras;
        if (codes::Check(body) != bytes->back() || (body[0] != kFormat && !lined)) return std::nullopt;
        std::size_t at = 1;
        const auto  next = [&]() -> std::optional<std::uint8_t> {
            if (at >= body.size()) return std::nullopt;
            return body[at++];
        };
        Banner     b;
        const auto shape = next(), division = next();
        const auto line = lined ? next() : std::optional<std::uint8_t>(0);
        const auto t0 = next(), t1 = next(), colours = next();
        if (!shape || !division || !line || !t0 || !t1 || !colours) return std::nullopt;
        if (*shape >= static_cast<int>(BannerShape::kCount) || *division >= static_cast<int>(Division::kCount) || *line >= static_cast<int>(Line::kCount) ||
            *t0 >= kFieldTinctures)
            return std::nullopt;
        b.line = static_cast<Line>(*line);
        b.shape = static_cast<BannerShape>(*shape);
        b.division = static_cast<Division>(*division);
        b.tinctures[0] = static_cast<Tincture>(*t0);
        if (b.division != Division::Plain) {
            if (*t1 >= kFieldTinctures) return std::nullopt;
            b.tinctures[1] = static_cast<Tincture>(*t1);
        } else if (*t1 != kNone) {
            return std::nullopt;
        }
        if (*colours > Banner::kMaxColours) return std::nullopt;
        for (int i = 0; i < *colours; ++i) {
            const auto r = next(), g = next(), bl = next();
            if (!r || !g || !bl) return std::nullopt;
            b.colours.push_back((static_cast<std::uint32_t>(*r) << 16) | (static_cast<std::uint32_t>(*g) << 8) | *bl);
        }
        const auto count = next();
        if (!count || *count > Banner::kMaxLayers) return std::nullopt;
        for (int i = 0; i < *count; ++i) {
            if (at + 7 > body.size()) return std::nullopt;
            std::uint64_t bits = 0;
            for (int k = 0; k < 7; ++k) bits = (bits << 8) | body[at++];
            bits >>= 56 - 49;
            const auto take = [&](int a_shift, int a_width) { return static_cast<int>((bits >> a_shift) & ((1ull << a_width) - 1)); };
            Layer      l;
            // from the top: art 7 (42), x 9 (33), y 9 (24), size 8 (16), turn 9 (7), colour 4 (3), mirror (2), outline (1), stretched (0)
            if (!SetArt(l, take(42, 7))) return std::nullopt;
            l.x2 = take(33, 9);
            l.y2 = take(24, 9);
            l.size = take(16, 8) + 1;
            l.turn = take(7, 9);
            l.colour = take(3, 4);
            l.mirror = take(2, 1);
            l.outline = take(1, 1);
            if (l.x2 > Layer::kMaxX || l.y2 > Layer::kMaxY || l.size < Layer::kMinSize || l.turn > 359) return std::nullopt;
            if (l.colour >= Layer::kCustom + static_cast<int>(b.colours.size()) || (l.colour >= kTinctures && l.colour < Layer::kCustom)) return std::nullopt;
            if (take(0, 1)) {
                const auto h = next();
                if (!h || *h == 0) return std::nullopt;
                l.height = *h * 2;
            }
            if (extras) {
                const auto x = next();
                if (!x || (*x & 7) >= static_cast<int>(Line::kCount) || (*x >> 3) > 3) return std::nullopt;
                l.line = static_cast<Line>(*x & 7);
                l.fur = (*x >> 3) == 1 ? Tincture::Ermine : (*x >> 3) == 2 ? Tincture::Vair : (*x >> 3) == 3 ? Tincture::Potent : Tincture::Or;
            }
            b.layers.push_back(l);
        }
        if (painted) {
            if (body.size() - at != kPaintBytes) return std::nullopt;
            b.paint.assign(body.end() - kPaintBytes, body.end());
            at += kPaintBytes;
        }
        if (at != body.size()) return std::nullopt;
        Normalise(b);
        return b;
    }

    Banner RollColours(Random& r, const Banner& a_banner)
    {
        Banner b = a_banner;
        // each distinct colour in use gets one tincture, wherever it was used; a layer's colour that differed from the
        // field's never lands on the field's, so nothing vanishes into the background
        std::map<int, int> to;
        std::vector<int>   field;
        const auto         pick = [&](int a_colour, const std::vector<int>& a_avoid) {
            if (to.contains(a_colour)) return to[a_colour];
            int t = static_cast<int>(r.Next() * kTinctures);
            for (int tries = 0; tries < kTinctures && std::ranges::find(a_avoid, t) != a_avoid.end(); ++tries) t = (t + 1) % kTinctures;
            to[a_colour] = t;
            return t;
        };
        // DHR-88: from Layer::kCustom on, a field's numbers are furs and a layer's custom colours, so the field's are kept
        // apart: a custom colour never takes a fur field's new tincture and vanishes into it. A base tincture is the
        // same colour on both, and shares its new one.
        const auto fieldKey = [](Tincture a_tincture) { return static_cast<int>(a_tincture) < Layer::kCustom ? static_cast<int>(a_tincture) : 1000 + static_cast<int>(a_tincture); };
        b.tinctures[0] = static_cast<Tincture>(pick(fieldKey(b.tinctures[0]), {}));
        field.push_back(static_cast<int>(b.tinctures[0]));
        if (b.division != Division::Plain) {
            b.tinctures[1] = static_cast<Tincture>(pick(fieldKey(b.tinctures[1]), field));  // the halves stay apart
            field.push_back(static_cast<int>(b.tinctures[1]));
        }
        for (auto& l : b.layers)
            if (!l.HasFur()) l.colour = pick(l.colour, field);  // a fur isn't a colour: it stays
        if (!b.paint.empty())
            for (int i = 0; i < kDrawnSide * kDrawnSide; ++i)
                if (const int colour = PaintCell(b.paint, i))
                    SetPaintCell(b.paint, i, pick(colour - 1, field) + 1);
        b.colours.clear();
        Normalise(b);
        return b;
    }
}
