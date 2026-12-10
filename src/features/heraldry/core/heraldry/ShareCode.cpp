#include "core/heraldry/ShareCode.h"
#include "core/heraldry/Pack.h"
#include "core/heraldry/Drawn.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace dovah::heraldry
{
    namespace
    {
        constexpr std::uint8_t     kFormat = 2;
        // Format 3 (DHR-33) is format 2 with a line after the division and after each ordinary's tincture. It is used
        // only when a line isn't straight, so arms without lines keep the very code they had.
        constexpr std::uint8_t     kFormatLines = 3;
        constexpr std::uint8_t     kFormatPlaced = 4;  // DHR-40: format 3 and the charges placed by hand
        constexpr std::uint8_t     kFormatCadency = 5;  // DHR-41: format 4 and a mark of cadency
        // DHR-18: format 5 with five bytes after each group's placements: armed, langued and crowned tinctures, the
        // charge held and its tincture (kNone for none); the mark of cadency may be none. Used only when a group has one
        // of them, so other arms keep their codes.
        constexpr std::uint8_t     kFormatArmed = 6;
        // DHR-21: format 6 with each group's posture after its five bytes. Used only when a beast isn't rampant.
        constexpr std::uint8_t     kFormatPosture = 7;
        // DHR-50: format 7 with the achievement at the end, after the mark: helm, crest (kNone for none), its tincture,
        // supporters, and the motto's length and bytes. Used only when the achievement isn't the default.
        constexpr std::uint8_t     kFormatAchievement = 8;
        // DHR-51: format 8, always with the achievement, and each group's pack charge after its posture: its id's length
        // (0 for a built-in charge) and its bytes. Used only when a group bears a pack's charge.
        constexpr std::uint8_t     kFormatPack = 9;
        // DHR-20: format 9 with a Thane's canton at the very end: the hold. Used only when the arms bear one.
        constexpr std::uint8_t     kFormatThane = 10;
        // DHR-20, augmentations: format 10 (its hold kNone when there is none) and the canton of honour after it. Used
        // only when the arms bear one.
        constexpr std::uint8_t     kFormatAugmentation = 11;
        // DHR-23: format 11 (the canton of honour kNone when there is none) with each group's drawing after its pack
        // charge: 0, or 128 and the drawing's bytes. Used only when a group bears a drawn charge.
        constexpr std::uint8_t     kFormatDrawn = 12;
        // Format 13: format 12 followed by the full-shield paint grid.
        constexpr std::uint8_t     kFormatPaint = 13;
        // DHR-99: two coats quarterly: format 14, a byte for whose the second coat is (0 the spouse's, 1 a copy), then
        // each coat's own whole code (its format byte to its check byte) after its length in two bytes, high first; the
        // first coat's is the arms', the second the other coat's. Neither is itself format 14.
        constexpr std::uint8_t     kFormatQuartered = 14;
        constexpr std::uint8_t     kNone = 255;
        constexpr std::uint8_t     kCounter = 254;
        constexpr std::string_view kPrefix = "DH2-";
        constexpr std::string_view kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

        template <class E>
        std::optional<E> Index(std::uint8_t a_byte)
        {
            if (a_byte >= static_cast<std::uint8_t>(E::kCount)) return std::nullopt;
            return static_cast<E>(a_byte);
        }
    }

    namespace codes
    {
        std::uint8_t Check(const std::vector<std::uint8_t>& a_bytes)
        {
            std::uint32_t s = 0x5a;
            for (const auto b : a_bytes) s = (s * 31 + b) & 255;
            return static_cast<std::uint8_t>(s);
        }

        std::string ToB64(const std::vector<std::uint8_t>& a_bytes)
        {
            std::string out;
            for (std::size_t i = 0; i < a_bytes.size(); i += 3) {
                const std::uint32_t n = (a_bytes[i] << 16) | ((i + 1 < a_bytes.size() ? a_bytes[i + 1] : 0) << 8) | (i + 2 < a_bytes.size() ? a_bytes[i + 2] : 0);
                const int           chars = i + 2 < a_bytes.size() ? 4 : i + 1 < a_bytes.size() ? 3 : 2;
                for (int c = 0; c < chars; ++c) out += kB64[(n >> (18 - 6 * c)) & 63];
            }
            return out;
        }

        std::optional<std::vector<std::uint8_t>> FromB64(std::string_view a_text)
        {
            if (a_text.size() % 4 == 1) return std::nullopt;
            std::vector<std::uint8_t> out;
            for (std::size_t i = 0; i < a_text.size(); i += 4) {
                const auto    chunk = a_text.substr(i, 4);
                std::uint32_t n = 0;
                for (std::size_t c = 0; c < 4; ++c) {
                    std::uint32_t v = 0;
                    if (c < chunk.size()) {
                        const auto at = kB64.find(chunk[c]);
                        if (at == std::string_view::npos) return std::nullopt;
                        v = static_cast<std::uint32_t>(at);
                    }
                    n |= v << (18 - 6 * c);
                }
                out.push_back(static_cast<std::uint8_t>(n >> 16));
                if (chunk.size() > 2) out.push_back(static_cast<std::uint8_t>(n >> 8));
                if (chunk.size() > 3) out.push_back(static_cast<std::uint8_t>(n));
            }
            return out;
        }
    }
    using namespace codes;

    std::string Encode(const Arms& a_in)
    {
        if (a_in.marshal != Marshal::None && a_in.quartered.size() == 1) {  // DHR-99
            Arms first = a_in;
            first.marshal = Marshal::None;
            first.quartered.clear();
            std::vector<std::uint8_t> b{ kFormatQuartered, static_cast<std::uint8_t>(a_in.marshal == Marshal::QuarterlySpouse ? 0 : 1) };
            for (const auto& coat : { Encode(first), Encode(a_in.quartered[0]) }) {
                const auto bytes = FromB64(std::string_view(coat).substr(kPrefix.size()));
                if (!bytes) return {};
                b.push_back(static_cast<std::uint8_t>(bytes->size() >> 8));
                b.push_back(static_cast<std::uint8_t>(bytes->size() & 0xFF));
                b.insert(b.end(), bytes->begin(), bytes->end());
            }
            b.push_back(Check(b));
            return std::string(kPrefix) + ToB64(b);
        }
        Arms a = a_in;
        Normalise(a);
        const auto                plain = a.division == Division::Plain;
        const bool                drawn = std::ranges::any_of(a.groups, [](const ChargeGroup& g) { return !g.drawn.empty(); });
        const bool                painted = !a.paint.empty();
        const bool                augmented = painted || drawn || a.augmentation.has_value();
        const bool                thane = augmented || a.thane.has_value();
        const bool                packs = thane || std::ranges::any_of(a.groups, [](const ChargeGroup& g) { return !g.pack.empty(); });
        const bool                achievement = packs || !a.achievement.Default();
        const bool                posture = achievement || std::ranges::any_of(a.groups, [](const ChargeGroup& g) { return g.posture != Posture::Rampant; });
        const bool                armed = posture || std::ranges::any_of(a.groups, [](const ChargeGroup& g) { return g.armed || g.langued || g.crowned || g.holding; });
        const bool                cadency = armed || a.cadency != Cadency::None;
        const bool                placed = cadency || std::ranges::any_of(a.groups, [](const ChargeGroup& g) { return !g.placed.empty(); });
        const bool                lines = placed || a.line != Line::Straight || std::ranges::any_of(a.ordinaries, [](const Ordinary& o) { return o.line != Line::Straight; });
        std::vector<std::uint8_t> b{ painted ? kFormatPaint : drawn ? kFormatDrawn : augmented ? kFormatAugmentation : thane ? kFormatThane : packs ? kFormatPack : achievement ? kFormatAchievement : posture ? kFormatPosture : armed ? kFormatArmed : cadency ? kFormatCadency : placed ? kFormatPlaced : lines ? kFormatLines : kFormat, static_cast<std::uint8_t>(a.shape),
                                     static_cast<std::uint8_t>(a.division) };
        if (lines) b.push_back(static_cast<std::uint8_t>(a.line));
        b.insert(b.end(), { static_cast<std::uint8_t>(a.tinctures[0]), plain ? kNone : static_cast<std::uint8_t>(a.tinctures[1]), static_cast<std::uint8_t>(a.ordinaries.size()) });
        for (const auto& o : a.ordinaries) {
            b.push_back(static_cast<std::uint8_t>(o.type));
            b.push_back(static_cast<std::uint8_t>(o.tincture));
            if (lines) b.push_back(static_cast<std::uint8_t>(o.line));
        }
        b.push_back(static_cast<std::uint8_t>(a.groups.size()));
        for (const auto& g : a.groups) {
            b.push_back(static_cast<std::uint8_t>(g.charge));
            b.push_back(g.counterchanged ? kCounter : static_cast<std::uint8_t>(g.tincture));
            b.push_back(static_cast<std::uint8_t>(g.count));
            b.push_back(static_cast<std::uint8_t>(g.arrangement));
            b.push_back(static_cast<std::uint8_t>(g.place));
            if (placed) {
                b.push_back(static_cast<std::uint8_t>(g.placed.size()));
                for (const auto& p : g.placed) {
                    b.push_back(static_cast<std::uint8_t>(static_cast<std::int8_t>(p.dx)));
                    b.push_back(static_cast<std::uint8_t>(static_cast<std::int8_t>(p.dy)));
                    b.push_back(static_cast<std::uint8_t>(p.size));
                }
            }
            if (armed) {
                b.push_back(g.armed ? static_cast<std::uint8_t>(*g.armed) : kNone);
                b.push_back(g.langued ? static_cast<std::uint8_t>(*g.langued) : kNone);
                b.push_back(g.crowned ? static_cast<std::uint8_t>(*g.crowned) : kNone);
                b.push_back(g.holding ? static_cast<std::uint8_t>(*g.holding) : kNone);
                b.push_back(g.holding ? static_cast<std::uint8_t>(g.held) : kNone);
            }
            if (posture) b.push_back(static_cast<std::uint8_t>(g.posture));
            if (packs) {
                b.push_back(static_cast<std::uint8_t>(g.pack.size()));
                b.insert(b.end(), g.pack.begin(), g.pack.end());
            }
            if (drawn) {
                b.push_back(static_cast<std::uint8_t>(g.drawn.size()));
                b.insert(b.end(), g.drawn.begin(), g.drawn.end());
            }
        }
        if (cadency) b.push_back(static_cast<std::uint8_t>(a.cadency));
        if (achievement) {
            const auto& x = a.achievement;
            b.push_back(static_cast<std::uint8_t>(x.helm));
            b.push_back(x.crest ? static_cast<std::uint8_t>(*x.crest) : kNone);
            b.push_back(static_cast<std::uint8_t>(x.crestTincture));
            b.push_back(static_cast<std::uint8_t>(x.supporters));
            b.push_back(static_cast<std::uint8_t>(x.motto.size()));
            b.insert(b.end(), x.motto.begin(), x.motto.end());
        }
        if (thane) b.push_back(a.thane ? static_cast<std::uint8_t>(*a.thane) : kNone);
        if (augmented) b.push_back(a.augmentation ? static_cast<std::uint8_t>(*a.augmentation) : kNone);
        if (painted) b.insert(b.end(), a.paint.begin(), a.paint.end());
        b.push_back(Check(b));
        return std::string(kPrefix) + ToB64(b);
    }

    std::optional<Arms> Decode(std::string_view a_code)
    {
        while (!a_code.empty() && (a_code.front() == ' ' || a_code.front() == '\t' || a_code.front() == '\r' || a_code.front() == '\n')) a_code.remove_prefix(1);
        while (!a_code.empty() && (a_code.back() == ' ' || a_code.back() == '\t' || a_code.back() == '\r' || a_code.back() == '\n')) a_code.remove_suffix(1);
        if (a_code.size() >= kPrefix.size()) {
            std::string head(a_code.substr(0, kPrefix.size()));
            for (auto& c : head) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
            if (head == kPrefix) a_code.remove_prefix(kPrefix.size());
        }
        // DHR-23: two drawings are 256 bytes; DHR-99: quartered arms are two codes, each held to the one coat's 800
        if (a_code.empty() || a_code.size() > 1700) return std::nullopt;
        const auto bytes = FromB64(a_code);
        if (!bytes || bytes->size() < 8) return std::nullopt;
        std::vector<std::uint8_t> body(bytes->begin(), bytes->end() - 1);
        if ((*bytes)[0] == kFormatQuartered) {
            if (Check(body) != bytes->back() || body[1] > 1) return std::nullopt;
            std::size_t       at = 2;
            std::vector<Arms> coats;
            for (int i = 0; i < 2; ++i) {
                if (at + 2 > body.size()) return std::nullopt;
                const std::size_t n = static_cast<std::size_t>(body[at]) << 8 | body[at + 1];
                at += 2;
                if (n == 0 || at + n > body.size()) return std::nullopt;
                const std::vector<std::uint8_t> inner(body.begin() + static_cast<std::ptrdiff_t>(at), body.begin() + static_cast<std::ptrdiff_t>(at + n));
                if (inner[0] == kFormatQuartered) return std::nullopt;
                auto coat = Decode(std::string(kPrefix) + ToB64(inner));
                if (!coat) return std::nullopt;
                coats.push_back(std::move(*coat));
                at += n;
            }
            if (at != body.size()) return std::nullopt;
            Arms a = std::move(coats[0]);
            a.marshal = body[1] == 0 ? Marshal::QuarterlySpouse : Marshal::QuarterlyCopy;
            a.quartered = { std::move(coats[1]) };
            if (!Structure(a).empty()) return std::nullopt;
            Normalise(a);
            return a;
        }
        const bool paintFormat = (*bytes)[0] == kFormatPaint;
        const bool drawnFormat = (*bytes)[0] == kFormatDrawn || paintFormat;
        const bool augmentationFormat = (*bytes)[0] == kFormatAugmentation || drawnFormat;
        const bool thaneFormat = (*bytes)[0] == kFormatThane || augmentationFormat;
        const bool packFormat = (*bytes)[0] == kFormatPack || thaneFormat;
        const bool achievementFormat = (*bytes)[0] == kFormatAchievement || packFormat;
        const bool postureFormat = (*bytes)[0] == kFormatPosture || achievementFormat;
        const bool armedFormat = (*bytes)[0] == kFormatArmed || postureFormat;
        const bool cadencyFormat = (*bytes)[0] == kFormatCadency || armedFormat;
        const bool placedFormat = (*bytes)[0] == kFormatPlaced || cadencyFormat;
        const bool lines = (*bytes)[0] == kFormatLines || placedFormat;
        if (((*bytes)[0] != kFormat && !lines) || Check(body) != bytes->back()) return std::nullopt;

        std::size_t at = 1;
        const auto  next = [&]() -> std::optional<std::uint8_t> { return at < body.size() ? std::optional<std::uint8_t>(body[at++]) : std::nullopt; };
        Arms        a;
        const auto  shape = next(), division = next();
        const auto  line = lines ? next() : std::optional<std::uint8_t>(0);
        const auto  t0 = next(), t1 = next(), nOrd = next();
        if (!shape || !division || !line || !t0 || !t1 || !nOrd) return std::nullopt;
        const auto fieldLine = Index<Line>(*line);
        if (!fieldLine) return std::nullopt;
        a.line = *fieldLine;
        const auto s = Index<Shape>(*shape);
        const auto d = Index<Division>(*division);
        const auto f0 = Index<Tincture>(*t0);
        if (!s || !d || !f0 || *nOrd > Arms::kMaxOrdinaries) return std::nullopt;
        a.shape = *s;
        a.division = *d;
        a.tinctures[0] = *f0;
        if (a.division != Division::Plain) {
            const auto f1 = Index<Tincture>(*t1);
            if (!f1) return std::nullopt;
            a.tinctures[1] = *f1;
        } else if (*t1 != kNone) {
            return std::nullopt;
        }
        for (int i = 0; i < *nOrd; ++i) {
            const auto type = next(), tincture = next();
            const auto oline = lines ? next() : std::optional<std::uint8_t>(0);
            if (!type || !tincture || !oline) return std::nullopt;
            const auto ot = Index<OrdinaryType>(*type);
            const auto tt = Index<Tincture>(*tincture);
            const auto ol = Index<Line>(*oline);
            if (!ot || !tt || !ol) return std::nullopt;
            a.ordinaries.push_back({ *ot, *tt, *ol });
        }
        const auto nGroups = next();
        if (!nGroups || *nGroups > Arms::kMaxGroups) return std::nullopt;
        for (int i = 0; i < *nGroups; ++i) {
            const auto charge = next(), tincture = next(), count = next(), arrangement = next(), place = next();
            if (!charge || !tincture || !count || !arrangement || !place) return std::nullopt;
            ChargeGroup g;
            const auto  c = Index<Charge>(*charge);
            const auto  ar = Index<Arrangement>(*arrangement);
            const auto  pl = Index<Place>(*place);
            if (!c || !ar || !pl || *count < 1 || *count > MaxCount(*ar)) return std::nullopt;
            g.charge = *c;
            g.arrangement = *ar;
            g.place = *pl;
            g.count = *count;
            if (*tincture == kCounter) g.counterchanged = true;
            else {
                const auto t = Index<Tincture>(*tincture);
                if (!t) return std::nullopt;
                g.tincture = *t;
            }
            if (placedFormat) {
                const auto n = next();
                if (!n || (*n != 0 && *n != g.count)) return std::nullopt;
                for (int k = 0; k < *n; ++k) {
                    const auto dx = next(), dy = next(), size = next();
                    if (!dx || !dy || !size) return std::nullopt;
                    g.placed.push_back({ static_cast<std::int8_t>(*dx), static_cast<std::int8_t>(*dy), *size });
                }
            }
            if (armedFormat) {
                for (auto* slot : { &g.armed, &g.langued, &g.crowned }) {
                    const auto byte = next();
                    if (!byte) return std::nullopt;
                    if (*byte == kNone) continue;
                    const auto t = Index<Tincture>(*byte);
                    if (!t || IsFur(*t)) return std::nullopt;
                    *slot = *t;
                }
                const auto item = next(), held = next();
                if (!item || !held || ((*item == kNone) != (*held == kNone))) return std::nullopt;
                if (*item != kNone) {
                    const auto c = Index<Charge>(*item);
                    const auto t = Index<Tincture>(*held);
                    if (!c || !t || IsFur(*t)) return std::nullopt;
                    g.holding = *c;
                    g.held = *t;
                }
            }
            if (postureFormat) {
                const auto byte = next();
                const auto p = byte ? Index<Posture>(*byte) : std::nullopt;
                if (!p) return std::nullopt;
                g.posture = *p;
            }
            if (packFormat) {
                const auto length = next();
                if (!length || *length > 2 * PackLimits::kMaxName + 1) return std::nullopt;
                std::string id;
                for (int k = 0; k < *length; ++k) {
                    const auto ch = next();
                    if (!ch) return std::nullopt;
                    id += static_cast<char>(*ch);
                }
                if (*length) {
                    g.pack = PackIdOf(id);
                    if (g.pack.empty()) return std::nullopt;
                }
            }
            if (drawnFormat) {
                const auto length = next();
                if (!length || (*length != 0 && *length != kDrawnBytes)) return std::nullopt;
                for (int k = 0; k < *length; ++k) {
                    const auto byte = next();
                    if (!byte) return std::nullopt;
                    g.drawn.push_back(*byte);
                }
                if (!g.drawn.empty()) g.charge = Charge::Tower;
            }
            a.groups.push_back(g);
        }
        if (cadencyFormat) {
            const auto mark = next();
            const auto c = mark ? Index<Cadency>(*mark) : std::nullopt;
            if (!c || (*c == Cadency::None && !armedFormat)) return std::nullopt;
            a.cadency = *c;
        }
        if (achievementFormat) {
            const auto helm = next(), crest = next(), crestT = next(), supporters = next(), length = next();
            if (!helm || !crest || !crestT || !supporters || !length || *length > Achievement::kMaxMotto) return std::nullopt;
            const auto h = Index<Helm>(*helm);
            const auto t = Index<Tincture>(*crestT);
            const auto sup = Index<Supporters>(*supporters);
            if (!h || !t || !sup) return std::nullopt;
            auto& x = a.achievement;
            x.helm = *h;
            if (*crest != kNone) {
                const auto c = Index<Charge>(*crest);
                if (!c) return std::nullopt;
                x.crest = *c;
            }
            x.crestTincture = *t;
            x.supporters = *sup;
            for (int k = 0; k < *length; ++k) {
                const auto ch = next();
                if (!ch) return std::nullopt;
                x.motto += static_cast<char>(*ch);
            }
        }
        if (thaneFormat) {
            const auto byte = next();
            if (!byte) return std::nullopt;
            if (*byte != kNone || !augmentationFormat) {
                const auto hold = Index<Hold>(*byte);
                if (!hold) return std::nullopt;
                a.thane = *hold;
            }
        }
        if (augmentationFormat) {
            const auto byte = next();
            if (!byte) return std::nullopt;
            if (*byte != kNone || !drawnFormat) {
                const auto aug = Index<Augmentation>(*byte);
                if (!aug) return std::nullopt;
                a.augmentation = *aug;
            }
        }
        if (paintFormat) {
            if (body.size() - at != kPaintBytes) return std::nullopt;
            a.paint.assign(body.end() - kPaintBytes, body.end());
            at += kPaintBytes;
        }
        if (at != body.size() || !Structure(a).empty()) return std::nullopt;
        Normalise(a);
        return a;
    }
}
