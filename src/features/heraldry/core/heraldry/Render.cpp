#include "core/heraldry/Render.h"
#include "core/heraldry/Pack.h"
#include "core/heraldry/Drawn.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <tuple>

namespace dovah::heraldry
{
    namespace
    {
        enum class PartKind : std::uint8_t { Body, Dark, Line, Armed, Langued };  // the last two: DHR-18
        struct ChargePart
        {
            PartKind    kind;
            const char* d;
            const char* hide = nullptr;  // DHR-21: the pieces in front of this one, where its outline is masked out
        };
#include "core/heraldry/Charges.inc"
        static_assert(std::size(kChargeArt) == static_cast<std::size_t>(Charge::kCount));

        // Painted, not neon: the colours of enamel and dyed cloth (as the page's reference).
        constexpr std::string_view kHex[] = { "#d4a63a", "#e9e6dc", "#a8282d", "#2c5c9b", "#2f6e3f", "#22201d", "#6a3b78", "#e9e6dc", "#2c5c9b", "#2c5c9b" };
        // the enamel finishes: deeper, warmer colours, the same order
        constexpr std::string_view kEnamel[] = { "#cf9f35", "#ebe6d8", "#962227", "#204d8c", "#245c38", "#1d1a17", "#583068", "#ebe6d8", "#204d8c", "#204d8c" };
        // the furs' Hex is their ground (ermine argent, vair and potent azure); drawn, they are patterns (FurFill)
        static_assert(std::size(kHex) == static_cast<std::size_t>(Tincture::kCount) && std::size(kEnamel) == static_cast<std::size_t>(Tincture::kCount));
        constexpr std::string_view kInk = "#15120f";        // outlines
        constexpr std::string_view kWarmInk = "#2b1e14";    // outlines in the enamel finishes
        constexpr std::string_view kLinen = "#d9cfb8";      // undyed cloth round a banner design, in the world
        constexpr std::string_view kClothBox = "M10 10H190V230H10Z";  // the Imperial shape's box: arms on cloth fill it
        constexpr std::string_view kInkOnSable = "#8d8a84"; // detail lines on a sable charge
        constexpr std::string_view kFinishNames[] = { "enamelPaint", "enamel", "quiet", "flat", "weathered" };
        static_assert(std::size(kFinishNames) == static_cast<std::size_t>(Finish::kCount));
        constexpr double           kBig = 600;

        struct ShapeDef
        {
            std::string_view d;
            double           x0, y0, x1, y1;  // the box
            double           fx, fy;          // the fess point
            double           ox, oy, os;      // a lone charge
        };
        constexpr ShapeDef kShapes[] = {
            { "M10 8H190V100C190 168 150 208 100 232C50 208 10 168 10 100Z", 10, 8, 190, 232, 100, 104, 100, 110, 118 },
            { "M100 6C150 6 188 26 188 66C188 132 142 192 100 236C58 192 12 132 12 66C12 26 50 6 100 6Z", 12, 6, 188, 236, 100, 92, 100, 92, 112 },
            { "M6 120A94 94 0 1 1 194 120A94 94 0 1 1 6 120Z", 6, 26, 194, 214, 100, 120, 100, 120, 116 },
            { "M24 10H176L190 24V216L176 230H24L10 216V24Z", 10, 10, 190, 230, 100, 116, 100, 118, 126 },
            { "M22 6H178V232L100 206L22 232Z", 22, 6, 178, 232, 100, 106, 100, 106, 116 },
        };
        static_assert(std::size(kShapes) == static_cast<std::size_t>(Shape::kCount));
        // a banner's flag: a plain rectangle, 3:2
        constexpr ShapeDef kFlag{ "M4 56H196V184H4Z", 4, 56, 196, 184, 100, 120, 100, 120, 100 };
        const ShapeDef&    BannerShapeDef(BannerShape a_s) { return a_s == BannerShape::Flag ? kFlag : kShapes[static_cast<int>(a_s)]; }

        // The area a layout uses: the whole shield, or with a chief the part below it (the main ordinary and the field
        // group are laid out there, so nothing runs under the chief).
        struct Frame
        {
            double x0, y0, x1, y1, W, Ht, fx, fy, ox, oy, os;
        };

        double ChiefBottom(const ShapeDef& s) { return s.y0 + (s.y1 - s.y0) * 0.28; }

        // The chevron's outer point and its vertical thickness. Below a chief the area is shorter, so the chevron rises
        // and slims to leave room for its charges.
        struct Chevron
        {
            double apex, thick;
        };

        Frame Whole(const ShapeDef& s) { return { s.x0, s.y0, s.x1, s.y1, s.x1 - s.x0, s.y1 - s.y0, s.fx, s.fy, s.ox, s.oy, s.os }; }

        Chevron ChevronIn(const Frame& f, bool a_underChief)
        {
            if (!a_underChief) return { f.fy - f.Ht * 0.1, f.W * 0.22 * std::numbers::sqrt2 };
            return { f.fy - f.Ht * 0.18, std::min(f.W * 0.22, f.Ht * 0.2) * std::numbers::sqrt2 };
        }

        Frame FieldFrame(const Arms& a)
        {
            const auto& s = kShapes[static_cast<int>(a.shape)];
            Frame       f = Whole(s);
            if (!a.Find(OrdinaryType::Chief)) return f;
            const double top = ChiefBottom(s), k = (s.y1 - top) / (s.y1 - s.y0);
            f.y0 = top;
            f.Ht = s.y1 - top;
            f.fy = top + (s.fy - s.y0) * k;
            f.oy = top + (s.oy - s.y0) * k;
            f.os = s.os * k;
            return f;
        }

        // numbers as the reference writes them: one decimal at most, no trailing ".0", no "-0"
        std::string N(double a_v)
        {
            double v = std::round(a_v * 10) / 10;
            if (v == 0) v = 0;
            char buf[32];
            if (v == std::floor(v)) std::snprintf(buf, sizeof(buf), "%.0f", v);
            else std::snprintf(buf, sizeof(buf), "%.1f", v);
            return buf;
        }

        // a scale factor: three decimals, trailing zeros dropped
        std::string K3(double a_v)
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.3f", a_v);
            std::string s = buf;
            while (s.size() > 1 && s.back() == '0') s.pop_back();
            if (s.back() == '.') s.pop_back();
            return s;
        }

        std::string Pts(std::initializer_list<std::pair<double, double>> a_points)
        {
            std::string d = "M";
            bool        first = true;
            for (const auto& [x, y] : a_points) {
                if (!first) d += 'L';
                first = false;
                d += N(x) + ' ' + N(y);
            }
            return d + 'Z';
        }

        // DHR-21: a small figure drawn in unit coordinates about a centre, k to 1: 'M' and 'L' take one point, 'Q' two, 'Z'
        // none
        struct Step
        {
            char   op = 0;
            double v = 0;
            Step(char a_op) : op(a_op) {}
            Step(double a_v) : v(a_v) {}
        };
        std::string Path(double cx, double cy, double k, std::initializer_list<Step> a_steps)
        {
            std::string d;
            bool        x = true;
            for (const auto& s : a_steps) {
                if (s.op) {
                    d += s.op;
                    x = true;
                    continue;
                }
                if (!x) d += " ";
                d += N((x ? cx : cy) + s.v * k);
                if (!x) d += " ";
                x = !x;
            }
            return d;
        }

        // a whole circle as a path, for figures made of round parts
        std::string Circle(double x, double y, double r)
        {
            return "M" + N(x - r) + " " + N(y) + "A" + N(r) + " " + N(r) + " 0 1 0 " + N(x + r) + " " + N(y) + "A" + N(r) + " " + N(r) + " 0 1 0 " + N(x - r) + " " + N(y) + "Z";
        }

        std::string Rect(double x, double y, double w, double h) { return Pts({ { x, y }, { x + w, y }, { x + w, y + h }, { x, y + h } }); }

        // a band of width w along the line through (cx, cy) in direction (dx, dy)
        std::string Band(double cx, double cy, double dx, double dy, double w)
        {
            const double l = std::hypot(dx, dy), ux = dx / l, uy = dy / l, nx = -uy * w / 2, ny = ux * w / 2;
            return Pts({ { cx - ux * kBig + nx, cy - uy * kBig + ny }, { cx + ux * kBig + nx, cy + uy * kBig + ny }, { cx + ux * kBig - nx, cy + uy * kBig - ny },
                { cx - ux * kBig - nx, cy - uy * kBig - ny } });
        }

        // ---- lines of partition (DHR-33) ----------------------------------------------------------------------------------
        // A division or ordinary is a set of straight polygons ("M x yLx y...Z", from Pts). Lined() draws each edge again in
        // the chosen line where it crosses the shield (edges far outside it stay straight: they are clipped away), with the
        // pattern's points or scallops facing out of the polygon. Engrailed: scallops curving in, points out; invected the
        // reverse; indented small teeth, dancetty large ones; embattled square merlons; wavy and nebuly waves and lobes.
        struct LineStyle
        {
            double amp, period;
        };

        LineStyle StyleOf(Line a_line)
        {
            switch (a_line) {
            case Line::Wavy: return { 5, 30 };
            case Line::Embattled: return { 6, 20 };
            case Line::Indented: return { 5, 12 };
            case Line::Engrailed: return { 4, 20 };
            case Line::Invected: return { 4, 20 };
            case Line::Dancetty: return { 11, 44 };
            case Line::Nebuly: return { 4.5, 26 };
            case Line::Raguly: return { 6, 22 };
            case Line::Dovetailed: return { 6, 24 };
            default: return { 0, 1 };
            }
        }

        struct Pt
        {
            double x, y;
        };
        Pt   operator+(Pt a, Pt b) { return { a.x + b.x, a.y + b.y }; }
        Pt   operator-(Pt a, Pt b) { return { a.x - b.x, a.y - b.y }; }
        Pt   operator*(Pt a, double k) { return { a.x * k, a.y * k }; }
        // a closed outline through the points (DHR-45's shapes)
        std::string Poly(const std::vector<Pt>& a_points)
        {
            std::string d;
            for (std::size_t i = 0; i < a_points.size(); ++i) d += (i ? "L" : "M") + N(a_points[i].x) + " " + N(a_points[i].y);
            return d + "Z";
        }
        std::string P(Pt a) { return N(a.x) + ' ' + N(a.y); }

        // the part of p..q (as distances along it, 0..len) inside the box the shield sits in, or none
        bool Visible(Pt p, Pt q, double& a_t0, double& a_t1)
        {
            constexpr double x0 = -15, x1 = 215, y0 = -15, y1 = 255;
            const Pt         d = q - p;
            double           lo = 0, hi = 1;
            const double     tests[4][2] = { { -d.x, p.x - x0 }, { d.x, x1 - p.x }, { -d.y, p.y - y0 }, { d.y, y1 - p.y } };
            for (const auto& [num, room] : tests) {
                if (num == 0) {
                    if (room < 0) return false;
                    continue;
                }
                const double t = room / num;
                if (num < 0) lo = std::max(lo, t);
                else hi = std::min(hi, t);
            }
            if (lo >= hi) return false;
            const double len = std::hypot(d.x, d.y);
            a_t0 = lo * len;
            a_t1 = hi * len;
            return true;
        }

        // a_shieldOnly: pattern only the part inside the shield's box (the ordinaries' polygons reach far outside it); a
        // banner layer, drawn round its own centre, is patterned along the whole edge
        void Edge(std::string& out, Pt p, Pt q, Pt n, Line a_line, bool a_shieldOnly = true)
        {
            double t0 = 0, t1 = 0;
            const double len = std::hypot(q.x - p.x, q.y - p.y);
            const auto   style = StyleOf(a_line);
            const bool   seen = a_shieldOnly ? Visible(p, q, t0, t1) : (t1 = len, true);
            if (len < 1 || !seen || t1 - t0 < style.period * 0.6) {
                out += 'L' + P(q);
                return;
            }
            const Pt  u = (q - p) * (1 / len);
            const int k = std::max(1, static_cast<int>(std::lround((t1 - t0) / style.period)));
            const double per = (t1 - t0) / k, a = style.amp;
            if (t0 > 0) out += 'L' + P(p + u * t0);
            for (int i = 0; i < k; ++i) {
                const Pt A = p + u * (t0 + i * per), B = A + u * per, M = A + u * (per / 2);
                switch (a_line) {
                case Line::Wavy:
                    out += 'Q' + P(A + u * (per / 4) + n * (a * 2)) + ' ' + P(M);
                    out += 'Q' + P(M + u * (per / 4) - n * (a * 2)) + ' ' + P(B);
                    break;
                case Line::Nebuly:
                    out += 'C' + P(A + n * (a * 2.2) - u * (per * 0.12)) + ' ' + P(M + n * (a * 2.2) + u * (per * 0.12)) + ' ' + P(M);
                    out += 'C' + P(M - n * (a * 2.2) - u * (per * 0.12)) + ' ' + P(B - n * (a * 2.2) + u * (per * 0.12)) + ' ' + P(B);
                    break;
                case Line::Embattled:
                    out += 'L' + P(A + n * a) + 'L' + P(M + n * a) + 'L' + P(M) + 'L' + P(B);
                    break;
                case Line::Indented:
                case Line::Dancetty:
                    out += 'L' + P(M + n * a) + 'L' + P(B);
                    break;
                // DHR-17: raguly, battlements leaning the same way; dovetailed, tabs wider at their tops than their feet
                case Line::Raguly: out += 'L' + P(A + u * (per * 0.18) + n * a) + 'L' + P(M + u * (per * 0.18) + n * a) + 'L' + P(M) + 'L' + P(B); break;
                case Line::Dovetailed:
                    out += 'L' + P(A + u * (per * 0.1)) + 'L' + P(A + n * a) + 'L' + P(M + n * a) + 'L' + P(A + u * (per * 0.4)) + 'L' + P(B);
                    break;
                case Line::Engrailed: out += 'Q' + P(M - n * (a * 2)) + ' ' + P(B); break;
                case Line::Invected: out += 'Q' + P(M + n * (a * 2)) + ' ' + P(B); break;
                default: out += 'L' + P(B); break;
                }
            }
            if (t1 < len) out += 'L' + P(q);
        }

        std::string Lined(const std::string& a_d, Line a_line, bool a_shieldOnly = true)
        {
            if (a_line == Line::Straight || a_d.empty()) return a_d;
            std::string out;
            std::vector<Pt> poly;
            const auto flush = [&] {
                if (poly.size() < 3) return;
                double area = 0;
                for (std::size_t i = 0; i < poly.size(); ++i) {
                    const auto& a = poly[i];
                    const auto& b = poly[(i + 1) % poly.size()];
                    area += a.x * b.y - b.x * a.y;
                }
                out += 'M' + P(poly[0]);
                for (std::size_t i = 0; i < poly.size(); ++i) {
                    const Pt     p = poly[i], q = poly[(i + 1) % poly.size()];
                    const double len = std::hypot(q.x - p.x, q.y - p.y);
                    if (len == 0) continue;
                    // outward: (dy, -dx) when the shoelace sum is positive (as Pts winds in screen coordinates)
                    const Pt n = area > 0 ? Pt{ (q.y - p.y) / len, -(q.x - p.x) / len } : Pt{ -(q.y - p.y) / len, (q.x - p.x) / len };
                    Edge(out, p, q, n, a_line, a_shieldOnly);
                }
                out += 'Z';
                poly.clear();
            };
            std::size_t i = 0;
            const auto  number = [&]() {
                while (i < a_d.size() && a_d[i] == ' ') ++i;
                std::size_t end = i;
                while (end < a_d.size() && (std::isdigit(static_cast<unsigned char>(a_d[end])) || a_d[end] == '-' || a_d[end] == '.')) ++end;
                const double v = std::strtod(std::string(a_d.substr(i, end - i)).c_str(), nullptr);
                i = end;
                return v;
            };
            while (i < a_d.size()) {
                const char c = a_d[i++];
                if (c == 'M') {
                    flush();
                    const double x = number(), y = number();
                    poly.push_back({ x, y });
                } else if (c == 'L') {
                    const double x = number(), y = number();
                    poly.push_back({ x, y });
                } else if (c == 'Z') {
                    flush();
                }
            }
            flush();
            return out;
        }

        // ---- furs (DHR-33): patterns in the document's own defs, once each -----------------------------------------------
        std::string FurFill(std::string& a_defs, const std::string& a_id, Tincture a_t, Finish a_finish, bool a_tabard = false)
        {
            const bool        ermine = a_t == Tincture::Ermine, potent = a_t == Tincture::Potent;
            const std::string pid = a_id + (ermine ? "fE" : potent ? "fP" : "fV");
            const std::string xform = a_tabard ? " patternTransform=\"scale(.708 1)\"" : "";
            if (a_defs.find("id=\"" + pid + "\"") == std::string::npos) {
                const std::string argent(Hex(Tincture::Argent, a_finish)), sable(Hex(Tincture::Sable, a_finish)), azure(Hex(Tincture::Azure, a_finish));
                if (ermine) {
                    // black spots on argent, staggered: a tail and three dots above it, each spot our own drawing
                    std::string spots;
                    // about six across a shield
                    for (const auto [x, y] : { std::pair{ 8.0, 6.0 }, std::pair{ 23.0, 24.0 } }) {
                        spots += "M" + N(x - 3.4) + " " + N(y + 3) + "L" + N(x + 3.4) + " " + N(y + 3) + "L" + N(x + 1.1) + " " + N(y + 11.5) + "L" + N(x) + " " + N(y + 14) + "L" +
                                 N(x - 1.1) + " " + N(y + 11.5) + "Z";
                        for (const auto [dx, dy] : { std::pair{ -3.2, 0.6 }, std::pair{ 3.2, 0.6 }, std::pair{ 0.0, -2.1 } })
                            spots += "M" + N(x + dx - 2) + " " + N(y + dy) + "a2 2 0 1 0 4 0a2 2 0 1 0 -4 0Z";
                    }
                    a_defs += "<pattern id=\"" + pid + "\" width=\"30\" height=\"36\" patternUnits=\"userSpaceOnUse\"" + xform + "><rect width=\"30\" height=\"36\" fill=\"" + argent +
                              "\"/><path d=\"" + spots + "\" fill=\"" + sable + "\"/></pattern>";
                } else if (potent) {
                    // DHR-17: rows of blue crutches (a T) on argent: each T's bar two thirds of the step from one to the next,
                    // so the argent between them makes the turned-over Ts that interlock with them; each row half a step along
                    // from the last, so a blue stem stands on argent; about seven across a shield
                    a_defs += "<pattern id=\"" + pid + "\" width=\"27\" height=\"36\" patternUnits=\"userSpaceOnUse\"" + xform + "><rect width=\"27\" height=\"36\" fill=\"" + argent +
                              "\"/><path d=\"M0 0H18V9H13.5V18H4.5V9H0ZM13.5 18H27V27H13.5ZM0 18H4.5V27H0ZM18 27H27V36H18Z\" fill=\"" + azure + "\"/></pattern>";
                } else {
                    // rows of blue bells on argent, each row half a bell along from the last: four or five across a shield
                    std::string bells;
                    const auto  v = [](double a_v) { return N(a_v * 5 / 3); };
                    for (const auto [x, y] : { std::pair{ 0, 0 }, std::pair{ 12, 12 }, std::pair{ -12, 12 }, std::pair{ 24, 0 } })
                        bells += "M" + v(x) + " " + v(y + 12) + "V" + v(y + 8) + "L" + v(x + 3) + " " + v(y + 6) + "V" + v(y + 2) + "L" + v(x + 6) + " " + v(y) + "L" + v(x + 9) + " " +
                                 v(y + 2) + "V" + v(y + 6) + "L" + v(x + 12) + " " + v(y + 8) + "V" + v(y + 12) + "Z";
                    a_defs += "<pattern id=\"" + pid + "\" width=\"40\" height=\"40\" patternUnits=\"userSpaceOnUse\"" + xform + "><rect width=\"40\" height=\"40\" fill=\"" + argent +
                              "\"/><path d=\"" + bells + "\" fill=\"" + azure + "\"/></pattern>";
                }
            }
            return "url(#" + pid + ")";
        }

        // ---- inside a shield: every shape is symmetrical about x = 100 ------------------------------------------------
        using Table = std::array<std::pair<double, double>, 49>;  // (y, half-width), by y

        Table Cubic(double x0, double y0, double x1, double y1, double x2, double y2, double x3, double y3)
        {
            Table out{};
            for (int i = 0; i <= 48; ++i) {
                const double t = i / 48.0, u = 1 - t;
                const double x = u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x3;
                const double y = u * u * u * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y3;
                out[i] = { y, std::fabs(x - 100) };
            }
            std::ranges::sort(out);
            return out;
        }

        double Lookup(const Table& a_table, double a_y)
        {
            if (a_y < a_table.front().first || a_y > a_table.back().first) return -1;
            for (std::size_t i = 1; i < a_table.size(); ++i)
                if (a_y <= a_table[i].first) {
                    const auto [ya, ha] = a_table[i - 1];
                    const auto [yb, hb] = a_table[i];
                    return yb == ya ? hb : ha + (hb - ha) * (a_y - ya) / (yb - ya);
                }
            return a_table.back().second;
        }

        const Table& HeaterFoot() { static const Table t = Cubic(190, 100, 190, 168, 150, 208, 100, 232); return t; }
        const Table& KiteTop() { static const Table t = Cubic(100, 6, 150, 6, 188, 26, 188, 66); return t; }
        const Table& KiteFoot() { static const Table t = Cubic(188, 66, 188, 132, 142, 192, 100, 236); return t; }

        // ---- fields and ordinaries ----------------------------------------------------------------------------------------
        // the second tincture's part of a divided field, as one path
        std::string FieldRegion(Division a_d, const ShapeDef& s)
        {
            const double x0 = s.x0, y0 = s.y0, W = s.x1 - s.x0, Ht = s.y1 - s.y0, fx = s.fx, fy = s.fy;
            std::string  d;
            switch (a_d) {
            case Division::PerPale: return Rect(fx, -kBig, kBig, 2 * kBig);
            case Division::PerFess: return Rect(-kBig, fy, 2 * kBig, kBig);
            case Division::PerBend: return Pts({ { fx - kBig, fy - kBig }, { fx + kBig, fy + kBig }, { fx - kBig, fy + kBig } });
            case Division::PerBendSinister: return Pts({ { fx + kBig, fy - kBig }, { fx - kBig, fy + kBig }, { fx + kBig, fy + kBig } });
            case Division::Quarterly: return Rect(fx, -kBig, kBig, kBig + fy) + Rect(-kBig, fy, kBig + fx, kBig);
            case Division::PerChevron: {
                const double ay = fy - Ht * 0.06;
                return Pts({ { fx, ay }, { fx + kBig, ay + kBig }, { fx - kBig, ay + kBig } });
            }
            case Division::Gyronny:
                for (int k = 1; k < 8; k += 2) {
                    const double a1 = k * std::numbers::pi / 4 - std::numbers::pi / 2, a2 = (k + 1) * std::numbers::pi / 4 - std::numbers::pi / 2;
                    d += Pts({ { fx, fy }, { fx + std::cos(a1) * kBig, fy + std::sin(a1) * kBig }, { fx + std::cos(a2) * kBig, fy + std::sin(a2) * kBig } });
                }
                return d;
            case Division::Paly:
                for (int k = 1; k < 6; k += 2) d += Rect(x0 + k * W / 6, -kBig, W / 6, 2 * kBig);
                return d;
            case Division::Barry:
                for (int k = 1; k < 6; k += 2) d += Rect(-kBig, y0 + k * Ht / 6, 2 * kBig, k == 5 ? kBig : Ht / 6);
                return d;
            // DHR-17: per saltire (the second tincture in the flanks), and bendy of six either way
            case Division::PerSaltire:
                return Pts({ { fx, fy }, { fx - kBig, fy - kBig }, { fx - kBig, fy + kBig } }) + Pts({ { fx, fy }, { fx + kBig, fy + kBig }, { fx + kBig, fy - kBig } });
            case Division::Bendy:
            case Division::BendySinister: {
                // six bands across the shield's diagonal, the second, fourth and sixth in the second tincture
                const double s1 = a_d == Division::Bendy ? 1 : -1, w = (W + Ht) / (6 * std::numbers::sqrt2);
                const double nx = 1 / std::numbers::sqrt2, ny = -s1 / std::numbers::sqrt2;  // across the bands, from the dexter chief side
                for (int k = 1; k < 6; k += 2) {
                    const double off = (k - 2.5) * w;
                    d += Band(fx + nx * off, fy + ny * off, 1, s1, w);
                }
                return d;
            }
            case Division::Chequy: {
                const double c = W / 6;
                const int    rows = static_cast<int>(std::ceil(Ht / c));
                for (int r = 0; r < rows; ++r)
                    for (int k = 0; k < 6; ++k)
                        if ((r + k) % 2 == 1) d += Rect(x0 + k * c, y0 + r * c, c, c);
                return d;
            }
            default: return {};
            }
        }

        std::string OrdinaryPath(OrdinaryType a_type, const Frame& f, const ShapeDef& s, bool a_underChief)
        {
            switch (a_type) {
            case OrdinaryType::Chief: return Rect(-kBig, -kBig, 2 * kBig, kBig + ChiefBottom(s));
            case OrdinaryType::Fess: return Rect(-kBig, f.fy - f.W * 0.15, 2 * kBig, f.W * 0.3);
            case OrdinaryType::Pale: return Rect(f.fx - f.W * 0.15, -kBig, f.W * 0.3, 2 * kBig);
            case OrdinaryType::Bend: return Band(f.fx, f.fy, 1, 1, f.W * 0.26);
            case OrdinaryType::Cross: return Rect(f.fx - f.W * 0.1, -kBig, f.W * 0.2, 2 * kBig) + Rect(-kBig, f.fy - f.W * 0.1, 2 * kBig, f.W * 0.2);
            case OrdinaryType::Saltire: return Band(f.fx, f.fy, 1, 1, f.W * 0.2) + Band(f.fx, f.fy, 1, -1, f.W * 0.2);
            case OrdinaryType::Chevron: {
                const auto [ay, t] = ChevronIn(f, a_underChief);
                return Pts({ { f.fx - kBig, ay + kBig }, { f.fx, ay }, { f.fx + kBig, ay + kBig }, { f.fx + kBig, ay + kBig + t }, { f.fx, ay + t }, { f.fx - kBig, ay + kBig + t } });
            }
            // DHR-17: the canton in the dexter chief, a third of the field across; the pile, a wedge from the top to near
            // the base; the pall, a Y: two arms from the upper corners meeting a pale at the fess point
            case OrdinaryType::Canton: return Rect(-kBig, -kBig, kBig + f.x0 + f.W / 3, kBig + f.y0 + f.W / 3);
            // DHR-17: pairs of the diminutives, each about half its ordinary's width, side by side where it would lie
            case OrdinaryType::Bars: return Rect(-kBig, f.fy - f.W * 0.2, 2 * kBig, f.W * 0.12) + Rect(-kBig, f.fy + f.W * 0.08, 2 * kBig, f.W * 0.12);
            case OrdinaryType::Bendlets: {
                const double off = f.W * 0.095, n = 1 / std::numbers::sqrt2;
                return Band(f.fx + off * n, f.fy - off * n, 1, 1, f.W * 0.12) + Band(f.fx - off * n, f.fy + off * n, 1, 1, f.W * 0.12);
            }
            case OrdinaryType::Chevronels: {
                const auto [ay, t0] = ChevronIn(f, a_underChief);
                const double t = t0 * 0.42;  // the pair spans what one chevron does, so the charges keep their room
                std::string d;
                for (const double top : { ay - t0 * 0.15, ay + t0 * 0.62 })
                    d += Pts({ { f.fx - kBig, top + kBig }, { f.fx, top }, { f.fx + kBig, top + kBig }, { f.fx + kBig, top + kBig + t }, { f.fx, top + t }, { f.fx - kBig, top + kBig + t } });
                return d;
            }
            case OrdinaryType::Pile: return Pts({ { f.fx - f.W * 0.22, f.y0 - 60 }, { f.fx + f.W * 0.22, f.y0 - 60 }, { f.fx, f.y1 - f.Ht * 0.16 } });
            case OrdinaryType::Pall: {
                const double h = f.W * 0.09, k = h * std::numbers::sqrt2;
                return Pts({ { f.fx - kBig, f.fy - kBig - k }, { f.fx, f.fy - k }, { f.fx + kBig, f.fy - kBig - k }, { f.fx + kBig, f.fy - kBig + k }, { f.fx + h, f.fy + k - h },
                             { f.fx + h, f.fy + kBig }, { f.fx - h, f.fy + kBig }, { f.fx - h, f.fy + k - h }, { f.fx - kBig, f.fy - kBig + k } });
            }
            default: return {};
            }
        }

        // ---- charge placement -------------------------------------------------------------------------------------------------
        struct Want
        {
            double x, y, size;
            double ax, ay;           // where to ease towards while shrinking
            double minY = -kBig;     // the charge's box stays below this as well
        };

        // shrink a spot, easing it towards its anchor, until the charge's box (inset: drawings don't fill their corners)
        // clears the shield's edge and the band [a_minY, a_maxY] by a margin
        Spot Fit(Shape a_shape, Want w, double a_margin, double a_minY, double a_maxY)
        {
            double cx = w.x, cy = w.y, s = w.size;
            for (int i = 0; i < 30; ++i) {
                const double r = s * 0.43;
                const std::array<std::pair<double, double>, 8> probes{ { { -r, -r }, { r, -r }, { -r, r }, { r, r }, { 0, -r * 1.08 }, { 0, r * 1.08 }, { -r * 1.08, 0 }, { r * 1.08, 0 } } };
                bool ok = true;
                for (const auto& [dx, dy] : probes) {
                    const double k = 1 + a_margin / std::max(1.0, std::hypot(dx, dy));
                    const double px = cx + dx * k, py = cy + dy * k;
                    if (!InsideShield(a_shape, px, py) || py < std::max(a_minY, w.minY) || py > a_maxY) { ok = false; break; }
                }
                if (ok) break;
                s *= 0.96;
                cx += (w.ax - cx) * 0.04;
                cy += (w.ay - cy) * 0.04;
            }
            return { cx, cy, s };
        }
    }

    std::string_view ShieldPath(Shape a_shape) { return kShapes[static_cast<int>(a_shape)].d; }
    std::array<double, 4> ShieldBox(Shape a_shape)
    {
        const auto f = Whole(kShapes[static_cast<int>(a_shape)]);
        return { f.x0, f.y0, f.W, f.Ht };
    }
    std::string_view Hex(Tincture a_t, Finish a_finish) { return (a_finish == Finish::Flat ? kHex : kEnamel)[static_cast<int>(a_t)]; }

    std::string_view Name(Finish a_finish) { return kFinishNames[static_cast<int>(a_finish)]; }

    std::optional<Finish> FinishNamed(std::string_view a_name)
    {
        for (std::size_t i = 0; i < std::size(kFinishNames); ++i)
            if (kFinishNames[i] == a_name) return static_cast<Finish>(i);
        return std::nullopt;
    }

    bool InsideShield(Shape a_shape, double x, double y)
    {
        const double d = std::fabs(x - 100);
        switch (a_shape) {
        case Shape::Heater: return y >= 8 && y <= 232 && d <= (y <= 100 ? 90 : std::max(0.0, Lookup(HeaterFoot(), y)));
        case Shape::Kite: return y >= 6 && y <= 236 && d <= (y <= 66 ? Lookup(KiteTop(), y) : Lookup(KiteFoot(), y));
        case Shape::Round: return (x - 100) * (x - 100) + (y - 120) * (y - 120) <= 94 * 94;
        case Shape::Imperial:
            if (y < 10 || y > 230 || d > 90) return false;
            return y < 24 ? d <= 76 + (y - 10) : y > 216 ? d <= 76 + (230 - y) : true;
        case Shape::Banner: return d <= 78 && y >= 6 && y <= 206 + (d / 78) * 26;
        default: return false;
        }
    }

    std::vector<Spot> ChargeSpots(const Arms& a, Place a_place)
    {
        const auto* g = a.Group(a_place);
        if (!g) return {};
        const auto& s = kShapes[static_cast<int>(a.shape)];
        std::vector<Want> want;
        std::vector<Spot> seme;
        double            margin = 5, minY = -kBig, maxY = kBig;

        if (a_place == Place::OnChief) {
            const double W = s.x1 - s.x0, Ht = s.y1 - s.y0, mid = s.y0 + Ht * 0.14;
            maxY = ChiefBottom(s) - 2;
            margin = 3;
            if (g->count == 3)
                for (int k = -1; k <= 1; ++k) want.push_back({ s.fx + k * W * 0.29, mid, std::min(Ht * 0.21, W * 0.24), s.fx, mid });
            else
                want.push_back({ s.fx, mid, Ht * 0.21, s.fx, mid });
        } else {
            const Frame f = FieldFrame(a);
            const auto  W = f.W, Ht = f.Ht, fx = f.fx, fy = f.fy, y0 = f.y0, y1 = f.y1;
            minY = a.Find(OrdinaryType::Chief) ? f.y0 + 2 : -kBig;
            if (a.Find(OrdinaryType::Bordure)) margin = (s.x1 - s.x0) * 0.1 + 5;
            const auto add = [&](double x, double y, double size) { want.push_back({ x, y, size, fx, fy }); };
            if (const auto* main = a.Main()) {
                switch (main->type) {
                case OrdinaryType::Fess: {
                    const double up = (y0 + fy - W * 0.15) / 2, down = fy + W * 0.15 + (y1 - fy - W * 0.15) * 0.38, z = W * 0.34;
                    add(fx - W * 0.24, up, z);
                    add(fx + W * 0.24, up, z);
                    add(fx, down, z);
                    break;
                }
                case OrdinaryType::Pale: add(fx - W * 0.33, fy, W * 0.32); add(fx + W * 0.33, fy, W * 0.32); break;
                case OrdinaryType::Bend: add(fx + W * 0.25, fy - Ht * 0.21, W * 0.36); add(fx - W * 0.25, fy + Ht * 0.2, W * 0.36); break;
                case OrdinaryType::Chevron:
                    add(fx - W * 0.27, y0 + Ht * 0.18, W * 0.3);
                    add(fx + W * 0.27, y0 + Ht * 0.18, W * 0.3);
                    {
                        // below the chevron's inner point, shrinking in place: never up into the chevron, never down
                        // into a narrowing foot
                        const auto   cv = ChevronIn(f, a.Find(OrdinaryType::Chief) != nullptr);
                        const double inner = cv.apex + cv.thick;
                        const double y = inner + (y1 - inner) * 0.42;
                        want.push_back({ fx, y, W * 0.28, fx, y, inner + 2 });
                    }
                    break;
                case OrdinaryType::Cross: {
                    const double z = W * 0.3, dx = W * 0.27;
                    add(fx - dx, fy - Ht * 0.21, z);
                    add(fx + dx, fy - Ht * 0.21, z);
                    add(fx - dx, fy + Ht * 0.19, z);
                    add(fx + dx, fy + Ht * 0.19, z);
                    break;
                }
                case OrdinaryType::Saltire: {
                    const double z = W * 0.25;
                    add(fx, y0 + Ht * 0.13, z);
                    add(fx - W * 0.36, fy, z);
                    add(fx + W * 0.36, fy, z);
                    add(fx, fy + Ht * 0.33, z);
                    break;
                }
                // DHR-17: two bars: as round a fess, clear of the bars' wider span; two bendlets: as beside a bend
                case OrdinaryType::Bars: {
                    const double up = (y0 + fy - W * 0.2) / 2, down = fy + W * 0.2 + (y1 - fy - W * 0.2) * 0.38, z = W * 0.3;
                    add(fx - W * 0.24, up, z);
                    add(fx + W * 0.24, up, z);
                    add(fx, down, z);
                    break;
                }
                case OrdinaryType::Bendlets: add(fx + W * 0.27, fy - Ht * 0.22, W * 0.32); add(fx - W * 0.27, fy + Ht * 0.21, W * 0.32); break;
                case OrdinaryType::Chevronels: {
                    add(fx - W * 0.27, y0 + Ht * 0.18, W * 0.28);
                    add(fx + W * 0.27, y0 + Ht * 0.18, W * 0.28);
                    const auto   cv = ChevronIn(f, a.Find(OrdinaryType::Chief) != nullptr);
                    const double inner = cv.apex + cv.thick * 1.05;
                    const double y = inner + (y1 - inner) * 0.42;
                    want.push_back({ fx, y, W * 0.26, fx, y, inner + 2 });
                    break;
                }
                // DHR-17: one each side of the pile, low where it has narrowed; three in the pall's openings
                case OrdinaryType::Pile: add(fx - W * 0.31, fy + Ht * 0.12, W * 0.3); add(fx + W * 0.31, fy + Ht * 0.12, W * 0.3); break;
                case OrdinaryType::Pall: {
                    const double z = W * 0.26;
                    add(fx, y0 + Ht * 0.14, z);
                    add(fx - W * 0.3, fy + Ht * 0.22, z);
                    add(fx + W * 0.3, fy + Ht * 0.22, z);
                    break;
                }
                default: break;
                }
            } else {
                const double ox = f.ox, oy = f.oy, os = f.os;
                switch (g->arrangement) {
                case Arrangement::Two: add(fx - W * 0.22, oy, W * 0.36); add(fx + W * 0.22, oy, W * 0.36); break;
                case Arrangement::ThreeTwoAndOne:
                    add(fx - W * 0.22, oy - Ht * 0.13, W * 0.32);
                    add(fx + W * 0.22, oy - Ht * 0.13, W * 0.32);
                    add(fx, oy + Ht * 0.17, W * 0.32);
                    break;
                case Arrangement::InPale:
                    for (int k = -1; k <= 1; ++k) add(fx, oy + k * Ht * 0.25, Ht * 0.21);
                    break;
                case Arrangement::InFess:
                    for (int k = -1; k <= 1; ++k) add(fx + k * W * 0.3, oy, W * 0.27);
                    break;
                // DHR-18: three down the line of a bend, from the dexter chief
                case Arrangement::InBend:
                    for (int k = -1; k <= 1; ++k) add(fx + k * W * 0.28, oy + k * Ht * 0.24, W * 0.3);
                    break;
                // eight round the edge, as an orle lies: three in chief, two down each flank, one in base
                case Arrangement::InOrle: {
                    const double z = W * 0.19;
                    for (int k = -1; k <= 1; ++k) add(fx + k * W * 0.31, y0 + Ht * 0.11, z);
                    for (const double side : { -1.0, 1.0 }) {
                        add(fx + side * W * 0.37, y0 + Ht * 0.36, z);
                        add(fx + side * W * 0.3, y0 + Ht * 0.6, z);
                    }
                    add(fx, y1 - Ht * 0.14, z);
                    break;
                }
                // powdered over the field in staggered rows; only whole charges are kept, none cut by the edge, a
                // chief, a bordure or a canton
                case Arrangement::Seme: {
                    const double step = W * 0.22, z = W * 0.135;
                    const bool   canton = a.Find(OrdinaryType::Canton) || a.thane || a.augmentation;  // DHR-20: a Thane's canton, a canton of honour
                    const double cx1 = f.x0 + f.W / 3 + z * 0.5, cy1 = f.y0 + f.W / 3 + z * 0.5;
                    int          row = 0;
                    for (double y = y0 + step * 0.45; y < y1; y += step * 0.87, ++row)
                        for (double x = fx - step * (row % 2 ? 2.5 : 3); x <= fx + W; x += step) {
                            if (canton && x < cx1 && y < cy1) continue;
                            const Want w{ x, y, z, x, y };
                            const auto sp = Fit(a.shape, w, margin, minY, maxY);
                            if (sp.size >= z * 0.999) seme.push_back(sp);
                        }
                    break;
                }
                default: want.push_back({ ox, oy, os * 1.3, ox, oy }); break;
                }
            }
        }
        if (!seme.empty()) return seme;  // a pattern: not fitted again, never placed by hand
        std::vector<Spot> out;
        for (const auto& w : want) out.push_back(Fit(a.shape, w, margin, minY, maxY));
        // placed by hand (DHR-40): moved and sized from there, and not fitted again: the player puts it where they like
        if (g->placed.size() == out.size())
            for (std::size_t k = 0; k < out.size(); ++k) {
                out[k].x += g->placed[k].dx;
                out[k].y += g->placed[k].dy;
                out[k].size *= g->placed[k].size / 100.0;
            }
        return out;
    }

    namespace
    {
        // the first tincture of a kind the arms bear, field first (a fur counts as neither), or a_else: the mantling's
        // colour and lining (DHR-50)
        Tincture FirstBorne(const Arms& a, bool a_metal, Tincture a_else)
        {
            std::vector<Tincture> borne{ a.tinctures[0] };
            if (a.division != Division::Plain) borne.push_back(a.tinctures[1]);
            for (const auto& o : a.ordinaries) borne.push_back(o.tincture);
            for (const auto& g : a.groups)
                if (!g.counterchanged) borne.push_back(g.tincture);
            const auto it = std::ranges::find_if(borne, [&](Tincture t) { return !IsFur(t) && IsMetal(t) == a_metal; });
            return it == borne.end() ? a_else : *it;
        }

        // DHR-23, the tabard's trim: Or, unless the arms bear argent and no Or anywhere (the field, the ordinaries, the
        // charges and their details, a canton), then argent. Arms with no metal at all get Or too.
        Tincture TabardTrim(const Arms& a)
        {
            std::vector<Tincture> borne{ a.tinctures[0] };
            if (a.division != Division::Plain) borne.push_back(a.tinctures[1]);
            for (const auto& o : a.ordinaries) borne.push_back(o.tincture);
            for (const auto& g : a.groups) {
                if (!g.counterchanged) borne.push_back(g.tincture);
                for (const auto& t : { g.armed, g.langued, g.crowned })
                    if (t) borne.push_back(*t);
                if (g.holding) borne.push_back(g.held);
            }
            if (a.thane) {
                const auto design = CantonOf(*a.thane);
                borne.insert(borne.end(), design.tinctures.begin(), design.tinctures.end());
            }
            if (a.augmentation) borne.push_back(Tincture::Or);  // the dragon, or its head, Or
            const auto bears = [&](Tincture t) { return std::ranges::find(borne, t) != borne.end(); };
            return bears(Tincture::Argent) && !bears(Tincture::Or) ? Tincture::Argent : Tincture::Or;
        }

        std::string Stitches(std::string_view a_path, std::string_view a_thread, std::string_view a_width, std::string_view a_dash)
        {
            return "<path d=\"" + std::string(a_path) + "\" fill=\"none\" stroke=\"" + std::string(a_thread) + "\" stroke-width=\"" +
                   std::string(a_width) + "\" stroke-dasharray=\"" + std::string(a_dash) + "\"/>";
        }

        // The finish (light, grain) over everything inside the shape, the edge (rim or outline) round it, and the
        // document round both. Arms and banners end the same way.
        std::string Finished(std::string defs, std::string body, const std::string& id, std::string_view a_shape, const std::string& ink, const RenderOptions& a_options,
                             bool a_banner, const std::string& a_capeColour = {}, const std::string& a_hemColour = {})
        {
            if (a_options.tabard) {
                // the tabard's two panels (DHR-23), in the units of tabard_model.py's texture: a panel is 100 wide for
                // the 29 the mesh's panel is across, and 200 long for its 81 from the caps' crest to the hem. Fit the
                // complete 180 x 220 design to y 32.6–94.6, below the neckline and above the belt's upper edge at y 98.
                // The trim is 1.2 wide on the body: 4.14 across and 2.96 down. The neck opening is the
                // middle half of a panel; its edge, a parabola in the mesh, is a quadratic curve here: on the front from
                // 22.22 at its sides to 29.63 at the middle, on the back to 24.69 (see front_top and back_top there).
                const std::string& field = a_capeColour;
                const std::string& metal = a_hemColour;
                std::string out = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 200 200\" preserveAspectRatio=\"none\"><defs>" + defs + "<g id=\"" + id +
                                  "arms\"><g transform=\"translate(0 32.6) scale(.55556 .28182) translate(-10 -10)\"><g clip-path=\"url(#" + id + "s)\">" + body +
                                  "</g></g></g></defs><rect width=\"200\" height=\"200\" fill=\"" + field + "\"/><use href=\"#" + id + "arms\"/><use href=\"#" + id +
                                  "arms\" transform=\"translate(100 0)\"/>";
                for (const double x0 : { 0.0, 100.0 }) {
                    const double control = x0 == 0 ? 40.0 : 30.12;  // the curve's middle at 32.59 and 27.65: the neckline plus the trim
                    const std::string neck = "M" + N(x0 + 20.7) + " 0V25.18H" + N(x0 + 25) + "Q" + N(x0 + 50) + " " + N(control) + " " + N(x0 + 75) + " 25.18H" + N(x0 + 79.3) + "V0";
                    const std::string sides = "M" + N(x0 + 4.14) + " 0V197.04H" + N(x0 + 95.86) + "V0";
                    out += "<path d=\"M" + N(x0) + " 0H" + N(x0 + 4.14) + "V197.04H" + N(x0 + 95.86) + "V0H" + N(x0 + 100) + "V200H" + N(x0) + "Z" + neck + "Z\" fill=\"" + metal + "\"/>";
                    out += "<path d=\"" + sides + neck + "\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\".5\"/>";
                    out += Stitches("M" + N(x0 + 2.05) + " 2V198.5H" + N(x0 + 97.95) + "V2", ink, ".55", "1.7 2.6");
                }
                return out + "</svg>";
            }
            if (a_options.cloth) {
                // in-world cloth: no light, rim or grain; arms cropped to their box, a banner design on undyed linen
                const std::string view = a_banner ? "0 0 200 240" : "10 10 180 220";
                std::string       out = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"" + view + "\" preserveAspectRatio=\"none\"><defs>" + defs + "</defs>";
                if (a_banner) out += "<rect width=\"200\" height=\"240\" fill=\"" + std::string(kLinen) + "\"/>";
                out += "<g clip-path=\"url(#" + id + "s)\">" + body + "</g>";
                if (a_banner) out += "<path d=\"" + std::string(a_shape) + "\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"2.4\" stroke-linejoin=\"round\"/>";
                // The leather edge on both banners covers the outer 1.4 percent. Sew just inside it.
                out += Stitches(a_banner ? "M4 5H196V235H4Z" : "M14 15H186V225H14Z", "#dac093", ".8", "2.1 2.3");
                return out + "</svg>";
            }
            const auto finish = a_options.finish;
            const bool flat = finish == Finish::Flat;
            // the light: a soft falloff from the upper left and a faint darkening towards the lower right, over everything
            // inside the shield (Quiet's is softer). Not on a shield in the world: the game lights it.
            if (!flat && !a_options.shield && !a_options.cape && !a_options.barding) {
                const double strength = finish == Finish::Quiet ? 0.7 : 1.0;
                defs += "<radialGradient id=\"" + id + "L\" cx=\"30%\" cy=\"22%\" r=\"85%\"><stop offset=\"0\" stop-color=\"#fff\" stop-opacity=\"" + K3(0.22 * strength) +
                        "\"/><stop offset=\".55\" stop-color=\"#fff\" stop-opacity=\"0\"/><stop offset=\"1\" stop-color=\"#000\" stop-opacity=\"" + K3(0.28 * strength) +
                        "\"/></radialGradient>";
                body += "<rect width=\"200\" height=\"240\" fill=\"url(#" + id + "L)\"/>";
            }
            // the grain: faint paint texture, on the large shield only
            if (finish == Finish::EnamelPaint && a_options.large) {
                defs += "<filter id=\"" + id + "G\" x=\"0\" y=\"0\" width=\"100%\" height=\"100%\"><feTurbulence type=\"fractalNoise\" baseFrequency=\".85\" numOctaves=\"2\" "
                        "seed=\"7\" stitchTiles=\"stitch\"/><feColorMatrix type=\"matrix\" values=\"0 0 0 0 .5  0 0 0 0 .4  0 0 0 0 .3  0 0 0 .09 0\"/></filter>";
                body += "<rect width=\"200\" height=\"240\" filter=\"url(#" + id + "G)\"/>";
            }

            // the edge: a narrow gold rim inside the outline (bevelled with a light line), or a plain outline
            const std::string d(a_shape);
            std::string       edge;
            if (finish == Finish::EnamelPaint || finish == Finish::Enamel || finish == Finish::Weathered)
                edge = "<g clip-path=\"url(#" + id + "s)\"><path d=\"" + d + "\" fill=\"none\" stroke=\"#b8892e\" stroke-width=\"9\"/><path d=\"" + d +
                       "\" fill=\"none\" stroke=\"#f0d58a\" stroke-width=\"2.2\" stroke-opacity=\".8\" transform=\"translate(-.6 -.6)\"/></g><path d=\"" + d +
                       "\" fill=\"none\" stroke=\"#1a130c\" stroke-width=\"3.2\" stroke-linejoin=\"round\"/>";
            else
                edge = "<path d=\"" + d + "\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"3\" stroke-linejoin=\"round\"/>";

            if (a_options.barding) {
                // One flank; the other is mirrored. The larger shield clears the saddle opening above and the binding below.
                const std::string flank = "<g id=\"" + id + "flank\"><rect width=\"340\" height=\"200\" fill=\"" + a_capeColour + "\"/><rect y=\"186\" width=\"340\" height=\"14\" fill=\"" +
                                          a_hemColour + "\"/><path d=\"M0 0V200H340V0M0 186H340\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"3\"/>" +
                                          Stitches("M5 7V195H335V7", "#dac093", "1.15", "3.2 2.8") +
                                          "<g transform=\"translate(110 82) scale(.6 .43)\"><g clip-path=\"url(#" + id +
                                          "s)\">" + body + "</g>" + edge + "</g></g>";
                return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 680 200\" preserveAspectRatio=\"none\"><defs>" + defs + flank + "</defs><use href=\"#" + id +
                       "flank\"/><use href=\"#" + id + "flank\" transform=\"translate(680 0) scale(-1 1)\"/></svg>";
            }
            if (a_options.cape) {
                return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 200 480\" preserveAspectRatio=\"none\"><defs>" + defs + "</defs><rect width=\"200\" height=\"480\" fill=\"" +
                       a_capeColour + "\"/><rect x=\"2\" y=\"4\" width=\"196\" height=\"472\" fill=\"none\" stroke=\"#302821\" stroke-width=\"5\"/>" +
                       Stitches("M6 9H194V471H6Z", a_hemColour, "1.55", "3.5 3") +
                       "<g transform=\"translate(35 36) scale(.65)\"><g clip-path=\"url(#" + id + "s)\">" + body + "</g>" + edge + "</g></svg>";
            }
            if (a_options.shield) {
                const bool        rim = finish == Finish::EnamelPaint || finish == Finish::Enamel || finish == Finish::Weathered;
                const std::string around = rim ? "#b8892e" : ink;
                return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"10 8 180 224\" preserveAspectRatio=\"none\"><defs>" + defs + "</defs><rect width=\"200\" height=\"240\" fill=\"" +
                       around + "\"/><g clip-path=\"url(#" + id + "s)\">" + body + "</g>" + edge + "</svg>";
            }
            std::string size;
            if (a_options.width > 0) size = " width=\"" + std::to_string(a_options.width) + "\" height=\"" + std::to_string(a_options.width * 6 / 5) + "\"";
            return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 200 240\"" + size + "><defs>" + defs + "</defs><g clip-path=\"url(#" + id + "s)\">" + body +
                   "</g>" + edge + "</svg>";
        }

        // a charge drawn once per document: its fill parts and its outline, as two groups to place with <use>
        // DHR-18: where a beast wears a crown (the crown's foot) and holds a sword or axe (its grip), in its 100 x 100 box,
        // with the turn and size of the item there
        struct Anchor
        {
            double x, y, turn, scale;
        };
        struct Grip
        {
            Anchor crown, paw;
        };

        // DHR-21: the drawing of a charge as it stands: a whole beast in another posture is built from shared limbs
        std::span<const ChargePart> ArtOf(Charge a_charge, Posture a_posture)
        {
            if (a_posture == Posture::Rampant || !HasPosture(a_charge, a_posture)) return kChargeArt[static_cast<int>(a_charge)];
            return kPostureArt[static_cast<int>(a_charge) - static_cast<int>(Charge::WolfRampant)][static_cast<int>(a_posture) - 1];
        }

        const Grip* HoldOf(Charge a_charge, Posture a_posture)
        {
            if (a_posture != Posture::Rampant && CanBeArmed(a_charge) && HasPosture(a_charge, a_posture)) {
                // worked out with the drawing (tools/charges/gen-charges.cjs): the crown's foot, the forepaw's grip
                static const auto holds = [] {
                    std::array<std::array<Grip, static_cast<std::size_t>(Posture::kCount) - 1>, std::size(kPostureHold)> out{};
                    for (std::size_t b = 0; b < std::size(kPostureHold); ++b)
                        for (std::size_t p = 0; p + 1 < static_cast<std::size_t>(Posture::kCount); ++p) {
                            const auto& h = kPostureHold[b][p];
                            out[b][p] = { { h[0], h[1], h[2], h[3] }, { h[4], h[5], h[6], h[7] } };
                        }
                    return out;
                }();
                return &holds[static_cast<int>(a_charge) - static_cast<int>(Charge::WolfRampant)][static_cast<int>(a_posture) - 1];
            }
            static constexpr Grip kWolf{ { 24, 13.5, -18, 0.2 }, { 21, 49.5, -40, 0.42 } };
            static constexpr Grip kBear{ { 20, 15.5, -26, 0.2 }, { 17, 51.5, -40, 0.42 } };
            static constexpr Grip kSabreCat{ { 17, 7.5, -16, 0.19 }, { 15.5, 51, -40, 0.42 } };
            switch (a_charge) {
            case Charge::WolfRampant: return &kWolf;
            case Charge::BearRampant: return &kBear;
            case Charge::SabreCatRampant: return &kSabreCat;
            default: return nullptr;
            }
        }

        void ArtDefs(std::string& defs, const std::string& key, std::span<const ChargePart> a_art, bool a_overlays);

        void ChargeDefs(std::string& defs, const std::string& key, Charge a_charge, bool a_overlays = false, Posture a_posture = Posture::Rampant)
        {
            ArtDefs(defs, key, ArtOf(a_charge, a_posture), a_overlays);
        }

        // DHR-51: a pack's charge, from the registry, or a plain roundel standing in when its pack isn't loaded
        void PackDefs(std::string& defs, const std::string& key, const std::string& a_id, bool a_overlays)
        {
            static constexpr ChargePart kStandIn[] = { { PartKind::Body, "M50 8C73.2 8 92 26.8 92 50C92 73.2 73.2 92 50 92C26.8 92 8 73.2 8 50C8 26.8 26.8 8 50 8Z" } };
            const auto charge = PackRegistry::Global().Find(a_id);
            if (!charge) return ArtDefs(defs, key, kStandIn, a_overlays);
            std::vector<ChargePart> art;
            for (const auto& p : charge->parts) {
                const auto kind = p.kind == PackPartKind::Dark ? PartKind::Dark : p.kind == PackPartKind::Line ? PartKind::Line : p.kind == PackPartKind::Armed ? PartKind::Armed
                                  : p.kind == PackPartKind::Langued                                         ? PartKind::Langued : PartKind::Body;
                art.push_back({ kind, p.d.c_str() });
            }
            ArtDefs(defs, key, art, a_overlays);  // the strings are the registry's, held by charge for the call
        }

        void ArtDefs(std::string& defs, const std::string& key, std::span<const ChargePart> a_art, bool a_overlays)
        {
            if (defs.find("id=\"" + key + "f\"") != std::string::npos) return;
            std::string fills = "<g id=\"" + key + "f\">", outline = "<g id=\"" + key + "o\" fill=\"none\">";
            // DHR-18: claws and teeth (a), the tongue (l): drawn as the body, and again on their own when the arms
            // give them a tincture
            std::string armed, langued;
            int        masks = 0;
            const auto art = a_art;
            // DHR-21: a drawing built from limbs names its body parts, so a mask can draw the ones in front again by
            // reference; the hand-drawn charges stay exactly as they were
            const bool limbs = std::ranges::any_of(art, [](const ChargePart& p) { return p.hide != nullptr; });
            for (std::size_t n = 0; n < art.size(); ++n) {
                const auto&       part = art[n];
                const std::string d = part.d;
                if (part.kind == PartKind::Armed || part.kind == PartKind::Langued) {
                    // too small for the charge's outline, which would cover them: a fine line of their own
                    const auto drawn = "<path d=\"" + d + "\" fill-rule=\"evenodd\" stroke=\"currentColor\" stroke-width=\"0.45\" stroke-linejoin=\"round\"/>";
                    fills += drawn;
                    (part.kind == PartKind::Armed ? armed : langued) += drawn;
                } else if (part.kind == PartKind::Body) {
                    fills += "<path" + (limbs ? " id=\"" + key + "p" + std::to_string(n) + "\"" : std::string()) + " d=\"" + d + "\" fill-rule=\"evenodd\"/>";
                    if (part.hide) {
                        // a limb behind another: its outline stops where the ones in front cover it
                        const auto mask = key + "m" + std::to_string(masks++);
                        std::string front;
                        for (std::string_view list = part.hide; !list.empty();) {
                            const auto comma = list.find(',');
                            front += "<use href=\"#" + key + "p" + std::string(list.substr(0, comma)) + "\" fill=\"#000\"/>";
                            list.remove_prefix(comma == std::string_view::npos ? list.size() : comma + 1);
                        }
                        outline += "<mask id=\"" + mask + "\" maskUnits=\"userSpaceOnUse\" x=\"-20\" y=\"-20\" width=\"140\" height=\"140\"><rect x=\"-20\" y=\"-20\" "
                                   "width=\"140\" height=\"140\" fill=\"#fff\"/>" + front + "</mask><path d=\"" + d + "\" mask=\"url(#" + mask + ")\"/>";
                    } else {
                        outline += "<path d=\"" + d + "\"/>";
                    }
                } else if (part.kind == PartKind::Dark) {
                    fills += "<path d=\"" + d + "\" fill=\"currentColor\"/>";
                } else {
                    fills += "<path d=\"" + d + "\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"1.4\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>";
                }
            }
            defs += fills + "</g>" + outline + "</g>";
            if (a_overlays && !armed.empty()) defs += "<g id=\"" + key + "a\">" + armed + "</g>";
            if (a_overlays && !langued.empty()) defs += "<g id=\"" + key + "l\">" + langued + "</g>";
        }
    }

    namespace
    {
        // DHR-21: one coat's drawing, without the document round it, for impalement: each coat is drawn on the whole
        // shield and then narrowed into its half (sx), its charges kept in proportion
        struct Parts
        {
            std::string defs, body, ink;
        };
        std::string Render(const Arms& a, const RenderOptions& a_options, Parts* a_parts, double a_sx, const std::string& a_undo = {});
    }

    std::string RenderSvg(const Arms& a, const RenderOptions& a_options)
    {
        // DHR-99: marshalled arms are drawn quarterly, in every form (no close-ups or spots: the whole shield)
        if (a.marshal != Marshal::None && a.quartered.size() == 1) {
            Arms first = a;
            first.marshal = Marshal::None;
            first.quartered.clear();
            return RenderQuartered(first, a.quartered[0], a_options);
        }
        return Render(a, a_options, nullptr, 1);
    }

    namespace
    {
    std::string RenderPaint(std::span<const std::uint8_t> a_paint, const Frame& a_frame, Finish a_finish)
    {
        if (a_paint.size() != kPaintBytes) return {};
        std::array<std::string, kBaseTinctures> paths;
        for (int y = 0; y < kDrawnSide; ++y) {
            for (int x = 0; x < kDrawnSide;) {
                const int first = x;
                const int colour = PaintCell(a_paint, y * kDrawnSide + x++);
                while (x < kDrawnSide && PaintCell(a_paint, y * kDrawnSide + x) == colour) ++x;
                if (colour)
                    paths[colour - 1] += "M" + std::to_string(first) + " " + std::to_string(y) + "H" + std::to_string(x) + "v1H" + std::to_string(first) + "Z";
            }
        }
        std::string svg = "<g transform=\"translate(" + N(a_frame.x0) + " " + N(a_frame.y0) + ") scale(" +
                          K3(a_frame.W / kDrawnSide) + " " + K3(a_frame.Ht / kDrawnSide) + ")\" shape-rendering=\"crispEdges\">";
        for (int i = 0; i < kBaseTinctures; ++i)
            if (!paths[i].empty()) svg += "<path d=\"" + paths[i] + "\" fill=\"" + std::string(Hex(static_cast<Tincture>(i), a_finish)) + "\"/>";
        return svg + "</g>";
    }

    // a_undo: in a narrowed coat, the transform back to the whole shield, for the bordure: it runs round the shield's own
    // edge and stops at the line of impalement
    std::string Render(const Arms& a, const RenderOptions& a_options, Parts* a_parts, double a_sx, const std::string& a_undo)
    {
        std::string id;
        for (const char c : a_options.id)
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') id += c;
        if (id.empty()) id = "dh";
        // on cloth the arms are laid out as on the Imperial shape, nearly a rectangle, and fill its box
        if ((a_options.cloth || a_options.tabard) && a.shape != Shape::Imperial) {
            Arms c = a;
            c.shape = Shape::Imperial;
            return Render(c, a_options, a_parts, a_sx, a_undo);
        }
        // the shield in the world is a heater (DHR-35), and so are the arms on the cape (DHR-36)
        if ((a_options.shield || a_options.cape || a_options.barding) && !a_options.cloth && !a_options.tabard && a.shape != Shape::Heater) {
            Arms c = a;
            c.shape = Shape::Heater;
            return Render(c, a_options, a_parts, a_sx, a_undo);
        }
        const auto&  s = kShapes[static_cast<int>(a.shape)];
        const std::string outline(a_options.cloth || a_options.tabard ? kClothBox : s.d);
        const Frame  whole = Whole(s), field = FieldFrame(a);
        const bool   divided = a.division != Division::Plain;
        const auto   region = divided ? Lined(FieldRegion(a.division, s), a.line) : std::string();
        const auto   finish = a_options.finish;
        const bool   flat = finish == Finish::Flat;
        const std::string ink(flat ? kInk : kWarmInk);
        std::string  defs, body;
        const auto   colour = [&](Tincture a_t) { return IsFur(a_t) ? FurFill(defs, id, a_t, finish, a_options.tabard) : std::string(Hex(a_t, finish)); };

        defs += "<clipPath id=\"" + id + "s\"><path d=\"" + outline + "\"/></clipPath>";

        // the field (DHR-102: none under the marks alone)
        if (!a_options.marksOnly) {
            body += "<rect x=\"0\" y=\"0\" width=\"200\" height=\"240\" fill=\"" + colour(a.tinctures[0]) + "\"/>";
            if (divided) body += "<path d=\"" + region + "\" fill=\"" + colour(a.tinctures[1]) + "\" stroke=\"" + ink + "\" stroke-width=\"1\"/>";
            body += RenderPaint(a.paint, whole, finish);
        }

        // ordinaries: the main one, then the bordure over it, then the chief over both (DHR-44): the chief surmounts the
        // bordure, as English heraldry has it, so it runs edge to edge across the top of the shield, its line whole, and
        // the bordure runs round the rest
        const auto ordinary = [&](const Ordinary& o) {
            const auto d = Lined(OrdinaryPath(o.type, o.type == OrdinaryType::Chief ? whole : field, s, a.Find(OrdinaryType::Chief) != nullptr), o.line);
            const bool crossed = o.line != Line::Straight && (o.type == OrdinaryType::Cross || o.type == OrdinaryType::Saltire);
            if (crossed) {
                // two lined bands: the outline at twice the width first, the fill over it, so the outline shows only round
                // the outside and not where one band's edge runs across the other
                body += "<path d=\"" + d + "\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"" + (flat ? "3.2" : "2.6") + "\" stroke-linejoin=\"round\"/>";
                body += "<path d=\"" + d + "\" fill=\"" + colour(o.tincture) + "\"/>";
                return;
            }
            body += "<path d=\"" + d + "\" fill=\"" + colour(o.tincture) + "\" stroke=\"" + ink + "\" stroke-width=\"" + (flat ? "1.6" : "1.3") + "\" stroke-linejoin=\"round\"/>";
        };
        if (const auto* main = a.Main()) ordinary(*main);
        if (const auto* bordure = a.Find(OrdinaryType::Bordure)) {
            const double w = whole.W * (a_options.tabard && a_undo.empty() ? 0.14 : 0.2);
            const auto undo = a_undo.empty() ? std::string() : " transform=\"" + a_undo + "\"";
            body += "<path d=\"" + outline + "\"" + undo + " fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"" + N(w + 3.2) + "\"/>";
            body += "<path d=\"" + outline + "\"" + undo + " fill=\"none\" stroke=\"" + colour(bordure->tincture) + "\" stroke-width=\"" + N(w) + "\"/>";
        }
        if (const auto* canton = a.Find(OrdinaryType::Canton)) ordinary(*canton);  // DHR-17: over the bordure, under a chief
        // DHR-20: a Thane's canton lies where a canton does: its hold's partition, in its two tinctures, kept to the canton
        if (a.thane) {
            const auto   design = CantonOf(*a.thane);
            const auto   box = OrdinaryPath(OrdinaryType::Canton, field, s, a.Find(OrdinaryType::Chief) != nullptr);
            const double side = field.W / 3;
            ShapeDef     sub = s;
            sub.x0 = field.x0, sub.y0 = field.y0, sub.x1 = field.x0 + side, sub.y1 = field.y0 + side;
            sub.fx = field.x0 + side / 2, sub.fy = field.y0 + side / 2;
            std::string part;
            if (design.division == Division::Chequy) {
                // three checks across, as large as a small canton allows; one row and column more up and to the dexter, under a bordure
                const double c = side / 3;
                for (int r = -1; r < 3; ++r)
                    for (int k = -1; k < 3; ++k)
                        if ((r + k + 2) % 2 == 1) part += Rect(sub.x0 + k * c, sub.y0 + r * c, c, c);
            } else {
                part = FieldRegion(design.division, sub);
            }
            defs += "<clipPath id=\"" + id + "t\"><path d=\"" + box + "\"/></clipPath>";
            body += "<path d=\"" + box + "\" fill=\"" + colour(design.tinctures[0]) + "\"/>";
            body += "<path d=\"" + part + "\" fill=\"" + colour(design.tinctures[1]) + "\" clip-path=\"url(#" + id + "t)\"/>";
            body += "<path d=\"" + box + "\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"" + (flat ? "1.6" : "1.3") + "\" stroke-linejoin=\"round\"/>";
        }
        // DHR-20, augmentations: a canton gules charged with a dragon displayed Or, or a dragon's head erased Or, in the
        // canton's place
        if (a.augmentation) {
            const auto   box = OrdinaryPath(OrdinaryType::Canton, field, s, a.Find(OrdinaryType::Chief) != nullptr);
            const double side = field.W / 3, k = side * 0.8 / 100;
            const bool   head = a.augmentation == Augmentation::DragonHead;
            const auto   key = id + (head ? "cdragonhead" : "cdragon");
            if (head) ArtDefs(defs, key, kDragonHeadParts, false);
            else ChargeDefs(defs, key, Charge::Dragon);
            body += "<path d=\"" + box + "\" fill=\"" + colour(Tincture::Gules) + "\" stroke=\"" + ink + "\" stroke-width=\"" + (flat ? "1.6" : "1.3") + "\" stroke-linejoin=\"round\"/>";
            const auto at = " transform=\"translate(" + N(field.x0 + side * 0.1) + " " + N(field.y0 + side * 0.1) + ") scale(" + K3(k) + ")\"";
            body += "<use href=\"#" + key + "f\"" + at + " fill=\"" + colour(Tincture::Or) + "\" color=\"" + ink + "\"/>";
            body += "<use href=\"#" + key + "o\"" + at + " stroke=\"" + ink + "\" stroke-width=\"" + N(1.5 / k) + "\" stroke-linejoin=\"round\"/>";
        }
        if (const auto* chief = a.Find(OrdinaryType::Chief)) ordinary(*chief);

        // charges: each drawing once in <defs> (its fill parts and its outline), placed with <use>
        bool regionClip = false;
        // DHR-20: a canton (plain, a Thane's or of honour) lies over the field's charges, as heraldry has it: they are kept
        // out of its corner, so none is drawn over it
        const bool cantoned = a.Find(OrdinaryType::Canton) || a.thane || a.augmentation;
        for (const auto place : { Place::Field, Place::OnChief }) {
            const auto* g = a.Group(place);
            if (!g) continue;
            const auto start = body.size();
            std::string key;
            if (!g->drawn.empty()) {
                // DHR-23: the player's drawing, traced; one per place
                key = id + "w" + (place == Place::Field ? "f" : "c");
                const auto        d = TraceDrawn(g->drawn);
                const ChargePart  art[] = { { PartKind::Body, d.c_str() } };
                ArtDefs(defs, key, art, false);
            } else if (g->pack.empty()) {
                key = id + "c" + std::string(Name(g->charge)) + (g->posture == Posture::Rampant ? std::string() : std::string(Name(g->posture)));
                ChargeDefs(defs, key, g->charge, g->armed || g->langued, g->posture);
            } else {
                // DHR-51: ids keep letters, digits and '-': the pack's '/' becomes '_'
                key = id + "k" + g->pack;
                std::ranges::replace(key, '/', '_');
                PackDefs(defs, key, g->pack, g->armed || g->langued);
            }
            const auto spots = ChargeSpots(a, place);
            const bool spotted = a_options.spots && g->arrangement != Arrangement::Seme;  // a semé is a pattern: never moved by hand
            // a_key's drawing at each spot; a_inner places a smaller drawing inside the charge's box (DHR-18: a crown on
            // the head, a sword in the paw), a_scale its size there
            const auto put = [&](const std::string& a_key, Tincture a_t, char a_part, const std::string& a_inner, double a_scale) {
                std::string out;
                for (std::size_t n = 0; n < spots.size(); ++n) {
                    const auto&  sp = spots[n];
                    const double k = sp.size / 100;
                    const double kx = a_options.tabard ? k * 0.7085 : k, ky = k * a_sx;
                    // the main view: each charge in a group the page can move while it is dragged (DHR-40)
                    if (spotted)
                        out += "<g data-spot=\"" + std::string(place == Place::Field ? "F" : "C") + std::to_string(n) + "\" transform=\"translate(" + N(sp.x) + " " + N(sp.y) +
                               ")\"><use href=\"#" + a_key + a_part + "\" transform=\"scale(" + K3(k) + ") translate(-50 -50)" + a_inner + "\"";
                    else if (kx != ky)
                        // in a narrowed coat (DHR-21) or on the tabard: as tall as it is wide once fitted, so the charge keeps its shape
                        out += "<use href=\"#" + a_key + a_part + "\" transform=\"translate(" + N(sp.x - 50 * kx) + " " + N(sp.y - 50 * ky) + ") scale(" +
                               K3(kx) + " " + K3(ky) + ")" + a_inner + "\"";
                    else
                        out += "<use href=\"#" + a_key + a_part + "\" transform=\"translate(" + N(sp.x - sp.size / 2) + " " + N(sp.y - sp.size / 2) + ") scale(" +
                               K3(k) + ")" + a_inner + "\"";
                    if (a_part != 'o') out += " fill=\"" + colour(a_t) + "\" color=\"" + (a_t == Tincture::Sable ? std::string(kInkOnSable) : ink) + "\"/>";
                    // the outline 1.5 wide once the coat is fitted (narrowed, or stretched back by the tabard's mesh)
                    else out += " stroke=\"" + ink + "\" stroke-width=\"" + N(1.5 / (ky * a_scale)) + "\" stroke-linejoin=\"round\"/>";
                    if (spotted) out += "</g>";
                }
                return out;
            };
            const auto uses = [&](Tincture a_t, char a_part) { return put(key, a_t, a_part, {}, 1); };
            if (g->counterchanged && divided && place == Place::Field) {
                body += uses(a.tinctures[1], 'f');
                body += "<g clip-path=\"url(#" + id + "r)\">" + uses(a.tinctures[0], 'f') + "</g>";
                regionClip = true;
            } else {
                body += uses(g->tincture, 'f');
            }
            // DHR-18: claws and teeth, then the tongue, in their own tinctures, under the outline
            if (g->armed && (CanBeArmed(g->charge) || !g->pack.empty())) body += uses(*g->armed, 'a');
            if (g->langued && (CanBeLangued(g->charge) || !g->pack.empty())) body += uses(*g->langued, 'l');
            body += uses(Tincture::Or, 'o');
            // DHR-18: a crown on the head, then what the beast holds in its lower forepaw, over the beast
            if (const auto* hold = g->pack.empty() ? HoldOf(g->charge, g->posture) : nullptr) {
                const auto item = [&](Charge a_item, Tincture a_t, const Anchor& a_at, double a_cx, double a_cy) {
                    const auto itemKey = id + "c" + std::string(Name(a_item));
                    ChargeDefs(defs, itemKey, a_item);
                    // an axe's head faces away from the beast, so it is mirrored
                    const auto inner = " translate(" + N(a_at.x) + " " + N(a_at.y) + ") rotate(" + N(a_at.turn) + ") scale(" + (a_item == Charge::Axe ? "-" : "") +
                                       K3(a_at.scale) + " " + K3(a_at.scale) + ") translate(" + N(-a_cx) + " " + N(-a_cy) + ")";
                    body += put(itemKey, a_t, 'f', inner, a_at.scale) + put(itemKey, Tincture::Or, 'o', inner, a_at.scale);
                };
                if (g->crowned) item(Charge::Crown, *g->crowned, hold->crown, 50, 80);
                if (g->holding) item(*g->holding, g->held, hold->paw, 49, 77);
            }
            if (cantoned && place == Place::Field) {
                body.insert(start, "<g clip-path=\"url(#" + id + "k)\">");
                body += "</g>";
            }
        }
        if (cantoned) {
            const double x1 = field.x0 + field.W / 3, y1 = field.y0 + field.W / 3, far = 2 * kBig;
            defs += "<clipPath id=\"" + id + "k\"><path d=\"" + Pts({ { x1, -far }, { far, -far }, { far, far }, { -far, far }, { -far, y1 }, { x1, y1 } }) + "\"/></clipPath>";
        }
        if (regionClip) defs += "<clipPath id=\"" + id + "r\"><path d=\"" + region + "\"/></clipPath>";

        // a mark of cadency (DHR-41): small, at the top of the shield (on the chief when there is one), over everything
        if (a.cadency != Cadency::None) {
            const double W = whole.W;
            const double cx = (whole.x0 + whole.x1) / 2;
            const double cy = a.Find(OrdinaryType::Chief) ? (whole.y0 + ChiefBottom(s)) / 2 : whole.y0 + whole.Ht * 0.12;
            std::string  d;
            switch (a.cadency) {
            case Cadency::Label: {
                // a bar with three points hanging from it
                const double half = W * 0.2, t = W * 0.035, top = cy - W * 0.05;
                d = Pts({ { cx - half, top }, { cx + half, top }, { cx + half, top + t }, { cx - half, top + t } });
                for (const double k : { -0.13, 0.0, 0.13 }) {
                    const double x = cx + W * k, a0 = W * 0.025, a1 = W * 0.04, l = W * 0.09;
                    d += Pts({ { x - a0, top + t }, { x + a0, top + t }, { x + a1, top + t + l }, { x - a1, top + t + l } });
                }
                break;
            }
            case Cadency::Crescent: {
                // horns up: the outer circle's lower arc, back along the inner circle set higher
                const double R = W * 0.075, r = R * 0.82, dd = R * 0.38;
                const double y = (r * r - R * R - dd * dd) / (2 * dd), x = std::sqrt(std::max(0.0, R * R - y * y));
                d = "M" + N(cx - x) + " " + N(cy + y) + "A" + N(R) + " " + N(R) + " 0 1 0 " + N(cx + x) + " " + N(cy + y) + "A" + N(r) + " " + N(r) + " 0 0 1 " +
                    N(cx - x) + " " + N(cy + y) + "Z";
                break;
            }
            case Cadency::Mullet: {
                for (int i = 0; i < 10; ++i) {
                    const double ang = -std::numbers::pi / 2 + i * std::numbers::pi / 5, k = (i % 2 ? 0.4 : 1.0) * W * 0.07;
                    d += (i ? "L" : "M") + N(cx + std::cos(ang) * k) + " " + N(cy + std::sin(ang) * k);
                }
                d += "Z";
                break;
            }
            case Cadency::Martlet: {
                // a bird with no feet, facing dexter, its tail forked
                const double k = W * 0.1;
                d = Path(cx, cy, k, { 'M', -0.95, -0.12, 'Q', -0.8, -0.38, -0.5, -0.32, 'Q', -0.15, -0.62, 0.25, -0.4, 'Q', 0.12, -0.22, 0.32, -0.12, 'L', 1.0, -0.38, 'L', 0.62,
                                       0.0, 'L', 1.0, 0.3, 'L', 0.3, 0.12, 'Q', -0.1, 0.34, -0.5, 0.12, 'Q', -0.72, 0.04, -0.95, -0.12, 'Z' });
                break;
            }
            case Cadency::Annulet: {
                // a ring: the outer circle one way, the inner the other, so the middle stays open
                const double R = W * 0.065, r = R * 0.62;
                d = "M" + N(cx - R) + " " + N(cy) + "A" + N(R) + " " + N(R) + " 0 1 1 " + N(cx + R) + " " + N(cy) + "A" + N(R) + " " + N(R) + " 0 1 1 " + N(cx - R) + " " + N(cy) +
                    "Z" + "M" + N(cx - r) + " " + N(cy) + "A" + N(r) + " " + N(r) + " 0 1 0 " + N(cx + r) + " " + N(cy) + "A" + N(r) + " " + N(r) + " 0 1 0 " + N(cx - r) + " " +
                    N(cy) + "Z";
                break;
            }
            case Cadency::FleurDeLis: {
                // the middle petal, the two curling out, the band and the foot
                const double k = W * 0.08;
                d = Path(cx, cy, k, { 'M', 0.0, -1.0, 'Q', 0.36, -0.45, 0.13, 0.06, 'L', -0.13, 0.06, 'Q', -0.36, -0.45, 0.0, -1.0, 'Z' }) +
                    Path(cx, cy, k, { 'M', 0.12, 0.02, 'Q', 0.55, -0.6, 0.86, -0.26, 'Q', 0.98, 0.1, 0.6, 0.26, 'Q', 0.76, 0.0, 0.55, -0.1, 'Q', 0.34, -0.06, 0.24, 0.12, 'Z' }) +
                    Path(cx, cy, k, { 'M', -0.12, 0.02, 'Q', -0.55, -0.6, -0.86, -0.26, 'Q', -0.98, 0.1, -0.6, 0.26, 'Q', -0.76, 0.0, -0.55, -0.1, 'Q', -0.34, -0.06, -0.24, 0.12, 'Z' }) +
                    Path(cx, cy, k, { 'M', -0.44, 0.06, 'L', 0.44, 0.06, 'L', 0.44, 0.22, 'L', -0.44, 0.22, 'Z' }) +
                    Path(cx, cy, k, { 'M', -0.13, 0.22, 'L', 0.13, 0.22, 'L', 0.27, 0.62, 'L', 0.0, 0.46, 'L', -0.27, 0.62, 'Z' });
                break;
            }
            case Cadency::Rose:
            case Cadency::Octofoil: {
                // round petals about a middle: five for the rose, eight for the octofoil
                const bool   rose = a.cadency == Cadency::Rose;
                const int    n = rose ? 5 : 8;
                const double k = W * 0.07, r = k * (rose ? 0.44 : 0.32), out = k * (rose ? 0.56 : 0.66);
                for (int i = 0; i < n; ++i) {
                    const double ang = -std::numbers::pi / 2 + i * 2 * std::numbers::pi / n;
                    d += Circle(cx + std::cos(ang) * out, cy + std::sin(ang) * out, r);
                }
                d += Circle(cx, cy, k * (rose ? 0.34 : 0.4));
                break;
            }
            case Cadency::CrossMoline: {
                // a cross whose four ends split and curl back, each arm the first one turned
                const double w = W * 0.014, L = W * 0.07;
                const std::pair<double, double> arm[] = { { w, -w }, { w, -0.55 * L }, { 2.3 * w, -L }, { 0.0, -L + 1.3 * w }, { -2.3 * w, -L }, { -w, -0.55 * L }, { -w, -w } };
                bool first = true;
                for (int turn = 0; turn < 4; ++turn)
                    for (auto [x, y] : arm) {
                        for (int t = 0; t < turn; ++t) std::tie(x, y) = std::pair{ y, -x };
                        d += (first ? "M" : "L") + N(cx + x) + " " + N(cy + y);
                        first = false;
                    }
                d += "Z";
                break;
            }
            default: break;
            }
            body += "<path d=\"" + d + "\" fill=\"" + colour(a_options.markTincture ? *a_options.markTincture : CadencyTincture(a)) + "\" stroke=\"" + ink +
                    "\" stroke-width=\"1.2\" stroke-linejoin=\"round\"/>";
        }

        if (a_parts) {
            *a_parts = { std::move(defs), std::move(body), ink };
            return {};
        }
        std::string capeColour = a_options.cape || a_options.barding || a_options.tabard ? colour(a.tinctures[0]) : std::string();
        std::string hemColour = a_options.barding ? std::string(Hex(IsMetal(a.tinctures[0]) ? Tincture::Gules : Tincture::Or, finish))
                              : a_options.tabard || a_options.cape ? std::string(Hex(TabardTrim(a), finish))
                                                 : std::string();
        auto svg = Finished(std::move(defs), std::move(body), id, outline, ink, a_options, false, capeColour, hemColour);
        const bool chief = a.Find(OrdinaryType::Chief) != nullptr;
        if (a_options.view != View::Whole && !a_options.cloth && !a_options.shield && !a_options.cape && !a_options.barding && !a_options.tabard &&
            (a_options.view == View::Centre || chief)) {
            // DHR-43: a close-up of where the choice is
            const double W = s.x1 - s.x0;
            double       x = 0, y = 0, w = 0, h = 0;
            if (a_options.view == View::ChiefCharge) x = s.fx - W * 0.2, y = s.y0 - 2, w = W * 0.4, h = ChiefBottom(s) - s.y0 + 12;
            else if (a_options.view == View::Chief) x = s.x0 - 2, y = s.y0 - 2, w = W + 4, h = ChiefBottom(s) - s.y0 + 16;
            else if (a_options.view == View::ChiefEdge) x = s.fx - W * 0.2, y = ChiefBottom(s) - W * 0.15, w = W * 0.4, h = W * 0.3;
            else {
                const double half = std::min(field.W, field.Ht) * 0.32;
                x = field.fx - half, y = field.fy - half, w = h = 2 * half;
            }
            const std::string from = "viewBox=\"0 0 200 240\"";
            if (const auto at = svg.find(from); at != std::string::npos)
                svg.replace(at, from.size(), "viewBox=\"" + N(x) + " " + N(y) + " " + N(w) + " " + N(h) + "\"");
        }
        return svg;
    }
    }

    // DHR-21: two coats on one shield, the dexter (a_dexter's, on the left as the shield is seen) and the sinister,
    // each narrowed into its half with its charges kept in proportion, the line of impalement between them
    std::string RenderImpaled(const Arms& a_dexter, const Arms& a_sinister, const RenderOptions& a_options)
    {
        std::string id;
        for (const char c : a_options.id)
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') id += c;
        if (id.empty()) id = "dh";
        RenderOptions one = a_options;
        one.spots = false;
        one.view = View::Whole;
        one.cloth = one.shield = one.cape = one.barding = one.tabard = false;
        Arms dexter = a_dexter, sinister = a_sinister;
        sinister.shape = dexter.shape;
        const auto&  s = kShapes[static_cast<int>(dexter.shape)];
        const double mid = (s.x0 + s.x1) / 2;
        Parts        left, right;
        one.id = id + "d";
        Render(dexter, one, &left, 0.5, "translate(" + N(s.x0) + " 0) scale(2 1) translate(" + N(-s.x0) + " 0)");
        one.id = id + "i";
        Render(sinister, one, &right, 0.5, "translate(" + N(s.x0) + " 0) scale(2 1) translate(" + N(-mid) + " 0)");
        std::string defs = left.defs + right.defs;
        defs += "<clipPath id=\"" + id + "s\"><path d=\"" + std::string(s.d) + "\"/></clipPath>";
        defs += "<clipPath id=\"" + id + "L\"><rect x=\"0\" y=\"0\" width=\"" + N(mid) + "\" height=\"240\"/></clipPath>";
        defs += "<clipPath id=\"" + id + "R\"><rect x=\"" + N(mid) + "\" y=\"0\" width=\"" + N(200 - mid) + "\" height=\"240\"/></clipPath>";
        std::string body;
        body += "<g clip-path=\"url(#" + id + "L)\"><g transform=\"translate(" + N(s.x0) + " 0) scale(0.5 1) translate(" + N(-s.x0) + " 0)\">" + left.body + "</g></g>";
        body += "<g clip-path=\"url(#" + id + "R)\"><g transform=\"translate(" + N(mid) + " 0) scale(0.5 1) translate(" + N(-s.x0) + " 0)\">" + right.body + "</g></g>";
        body += "<path d=\"M" + N(mid) + " 0V240\" fill=\"none\" stroke=\"" + left.ink + "\" stroke-width=\"1.6\"/>";
        return Finished(std::move(defs), std::move(body), id, s.d, left.ink, a_options, false);
    }

    // DHR-99: two coats quarterly, a_first's in the first and fourth quarters and a_second's in the second and third,
    // divided at the fess point. Each coat is laid out as on the Imperial shape (nearly a rectangle) and set into its
    // quarter, its charges kept in proportion (the impaled coats' squeeze, both ways here). The in-world forms as for one coat: the shield's face and the cape on a heater, cloth and the
    // tabard on the Imperial box; the cape's, tabard's and barding's cloth in the first quarter's field.
    std::string RenderQuartered(const Arms& a_first, const Arms& a_second, const RenderOptions& a_options)
    {
        std::string id;
        for (const char c : a_options.id)
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') id += c;
        if (id.empty()) id = "dh";
        const bool  cloth = a_options.cloth || a_options.tabard;
        const Shape shape = cloth ? Shape::Imperial : a_options.shield || a_options.cape || a_options.barding ? Shape::Heater : a_first.shape;
        const auto& s = kShapes[static_cast<int>(shape)];
        const std::string outline(cloth ? kClothBox : s.d);
        const auto& box = kShapes[static_cast<int>(Shape::Imperial)];  // each coat's own frame
        const double bw = box.x1 - box.x0, bh = box.y1 - box.y0;
        const double mx = (s.x0 + s.x1) / 2, my = cloth ? (box.y0 + box.y1) / 2 : s.fy;
        struct Quarter
        {
            double x, y, w, h;
            bool   second;
        };
        const Quarter quarters[] = { { s.x0, s.y0, mx - s.x0, my - s.y0, false }, { mx, s.y0, s.x1 - mx, my - s.y0, true },
            { s.x0, my, mx - s.x0, s.y1 - my, true }, { mx, my, s.x1 - mx, s.y1 - my, false } };
        RenderOptions one = a_options;
        one.spots = false;
        one.view = View::Whole;
        one.cloth = one.shield = one.cape = one.barding = one.tabard = false;
        std::string defs, body, ink;
        defs += "<clipPath id=\"" + id + "s\"><path d=\"" + outline + "\"/></clipPath>";
        int n = 0;
        for (const auto& q : quarters) {
            // each quarter drawn for its own size (on a heater the lower two run into the point and are taller), its
            // charges squeezed to stay in proportion once the coat is fitted to the quarter
            Arms coat = q.second ? a_second : a_first;
            coat.shape = Shape::Imperial;
            coat.thane.reset();  // the bearer's, over the whole shield (DHR-99's note)
            coat.augmentation.reset();
            coat.cadency = Cadency::None;
            const std::string tag = id + "q" + std::to_string(++n);
            const double      kx = q.w / bw, ky = q.h / bh;
            Parts             parts;
            one.id = tag + "-";
            Render(coat, one, &parts, kx / ky);
            if (ink.empty()) ink = parts.ink;
            defs += parts.defs;
            defs += "<clipPath id=\"" + tag + "\"><rect x=\"" + N(q.x) + "\" y=\"" + N(q.y) + "\" width=\"" + N(q.w) + "\" height=\"" + N(q.h) + "\"/></clipPath>";
            body += "<g clip-path=\"url(#" + tag + ")\"><g transform=\"translate(" + N(q.x) + " " + N(q.y) + ") scale(" + N(kx) + " " + N(ky) + ") translate(" +
                    N(-box.x0) + " " + N(-box.y0) + ")\">" + parts.body + "</g></g>";
        }
        body += "<path d=\"M" + N(mx) + " 0V240M0 " + N(my) + "H200\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"1.6\"/>";
        // DHR-102: the bearer's own canton (a Thane's, or of honour) in the first quarter's corner of the whole shield, and
        // their mark of cadency at its top, over the quarters; each coat's own were left out of its quarters
        if (a_first.thane || a_first.augmentation || a_first.cadency != Cadency::None) {
            Arms marks;
            marks.shape = shape;
            marks.tinctures = a_first.tinctures;  // the mark's tincture is chosen against the first coat's field
            marks.thane = a_first.thane;
            marks.augmentation = a_first.augmentation;
            marks.cadency = a_first.cadency;
            RenderOptions over = one;
            over.id = id + "m-";
            over.marksOnly = true;
            // DHR-103: the mark's tincture against both quarters it lies across
            Arms whole = a_first;
            whole.marshal = Marshal::QuarterlyCopy;
            whole.quartered = { a_second };
            over.markTincture = CadencyTincture(whole);
            Parts parts;
            Render(marks, over, &parts, 1);
            defs += parts.defs;
            body += parts.body;
        }
        const auto   finish = a_options.finish;
        const auto   field = a_first.tinctures[0];
        const std::string capeColour = a_options.cape || a_options.barding || a_options.tabard ? std::string(Hex(field, finish)) : std::string();
        const std::string hemColour = a_options.barding ? std::string(Hex(IsMetal(field) ? Tincture::Gules : Tincture::Or, finish))
                                    : a_options.tabard || a_options.cape ? std::string(Hex(TabardTrim(a_first), finish))
                                                                         : std::string();
        return Finished(std::move(defs), std::move(body), id, outline, ink, a_options, false, capeColour, hemColour);
    }

    std::string ShieldFaceMask()
    {
        return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"10 8 180 224\" preserveAspectRatio=\"none\"><path d=\"" +
               std::string(kShapes[static_cast<int>(Shape::Heater)].d) + "\" fill=\"#fff\"/></svg>";
    }

    std::string RenderAchievement(const Arms& a, const RenderOptions& a_options)
    {
        std::string id;
        for (const char c : a_options.id)
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') id += c;
        if (id.empty()) id = "dh";
        const auto        finish = a_options.finish;
        const std::string ink(finish == Finish::Flat ? kInk : kWarmInk);
        const auto        hex = [&](Tincture a_t) { return std::string(Hex(IsFur(a_t) ? Tincture::Argent : a_t, finish)); };
        const auto&       x = a.achievement;
        std::string       defs, body;

        // the mantling's colour and its lining's metal: the first of each the arms bear, field first
        const Tincture colourT = FirstBorne(a, false, Tincture::Gules), metalT = FirstBorne(a, true, Tincture::Argent);
        const bool     helmed = x.helm != Helm::None;

        // a charge's drawing, placed in a box at (a_x, a_y) a_size across; turned to face the shield when a_mirror
        const auto place = [&](const std::string& a_key, Charge a_charge, Tincture a_t, double a_x, double a_y, double a_size, bool a_mirror) {
            ChargeDefs(defs, a_key, a_charge);
            const double k = a_size / 100;
            const auto   t = a_mirror ? "translate(" + N(a_x + a_size) + " " + N(a_y) + ") scale(" + K3(-k) + " " + K3(k) + ")"
                                      : "translate(" + N(a_x) + " " + N(a_y) + ") scale(" + K3(k) + ")";
            body += "<use href=\"#" + a_key + "f\" transform=\"" + t + "\" fill=\"" + hex(a_t) + "\" color=\"" + (a_t == Tincture::Sable ? std::string(kInkOnSable) : ink) + "\"/>";
            body += "<use href=\"#" + a_key + "o\" transform=\"" + t + "\" stroke=\"" + ink + "\" stroke-width=\"" + N(1.5 / k) + "\" stroke-linejoin=\"round\"/>";
        };

        // behind everything: the mantling, lined, hanging from the helm
        if (helmed) {
            body += "<path d=\"" + std::string(kAchLining) + "\" fill=\"" + hex(metalT) + "\" stroke=\"" + ink + "\" stroke-width=\"1.5\" stroke-linejoin=\"round\"/>";
            body += "<path d=\"" + std::string(kAchMantle) + "\" fill=\"" + hex(colourT) + "\" stroke=\"" + ink + "\" stroke-width=\"1.5\" stroke-linejoin=\"round\"/>";
        }
        // the compartment the supporters stand on
        if (x.supporters != Supporters::None) {
            body += "<path d=\"" + std::string(kAchCompartment) + "\" fill=\"" + hex(Tincture::Vert) + "\" stroke=\"" + ink + "\" stroke-width=\"1.5\"/>";
            body += "<path d=\"" + std::string(kAchGrass) + "\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"1.2\" stroke-linecap=\"round\"/>";
        }
        // the helm, iron or gold, with its torse and the crest on it
        if (helmed) {
            const auto metal = x.helm == Helm::Gold ? hex(Tincture::Or) : std::string(finish == Finish::Flat ? "#9a9ea4" : "#8c9096");
            for (const auto& part : kAchHelm) {
                if (part.kind == PartKind::Body) body += "<path d=\"" + std::string(part.d) + "\" fill=\"" + metal + "\" stroke=\"" + ink + "\" stroke-width=\"1.4\" stroke-linejoin=\"round\"/>";
                else if (part.kind == PartKind::Dark) body += "<path d=\"" + std::string(part.d) + "\" fill=\"" + ink + "\"/>";
                else body += "<path d=\"" + std::string(part.d) + "\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"1.2\" stroke-linecap=\"round\"/>";
            }
            for (std::size_t i = 0; i < std::size(kAchTorse); ++i)
                body += "<path d=\"" + std::string(kAchTorse[i]) + "\" fill=\"" + hex(i % 2 ? colourT : metalT) + "\" stroke=\"" + ink + "\" stroke-width=\"1\"/>";
            if (x.crest) place(id + "cr", *x.crest, x.crestTincture, 260, 12, 80, false);
        }
        // the shield, as it is drawn on its own
        RenderOptions shieldOptions = a_options;
        shieldOptions.id = id + "sh";
        shieldOptions.width = 0;
        shieldOptions.view = View::Whole;
        shieldOptions.spots = false;
        auto shield = RenderSvg(a, shieldOptions);
        if (shield.rfind("<svg", 0) == 0) shield.insert(4, " x=\"180\" y=\"168\" width=\"240\" height=\"288\"");
        body += shield;
        // the supporters, rampant either side, their forepaws on the shield; the dexter one turned to face it
        if (x.supporters != Supporters::None) {
            const auto [dexter, sinister] = [&]() -> std::pair<Charge, Charge> {
                switch (x.supporters) {
                case Supporters::SabreCats: return { Charge::SabreCatRampant, Charge::SabreCatRampant };
                case Supporters::Wolves: return { Charge::WolfRampant, Charge::WolfRampant };
                case Supporters::Bears: return { Charge::BearRampant, Charge::BearRampant };
                case Supporters::Horses: return { Charge::HorseRampant, Charge::HorseRampant };
                default: return { Charge::HorseRampant, Charge::WolfRampant };
                }
            }();
            const Tincture t = a.tinctures[0] == Tincture::Or ? Tincture::Argent : Tincture::Or;
            place(id + "sd" + std::string(Name(dexter)), dexter, t, 20, 200, 230, true);
            place(id + "ss" + std::string(Name(sinister)), sinister, t, 350, 200, 230, false);
        }
        // the scroll for the motto, under the shield: its words are the page's (DESIGN.md: no text in the drawing)
        if (!x.motto.empty()) {
            body += "<path d=\"" + std::string(kAchEnds) + "\" fill=\"" + hex(Tincture::Argent) + "\" stroke=\"" + ink + "\" stroke-width=\"1.4\" stroke-linejoin=\"round\" opacity=\"0.85\"/>";
            body += "<path d=\"" + std::string(kAchBand) + "\" fill=\"" + hex(Tincture::Argent) + "\" stroke=\"" + ink + "\" stroke-width=\"1.4\" stroke-linejoin=\"round\" data-motto=\"300 500\"/>";
            body += "<path d=\"" + std::string(kAchFolds) + "\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"1.2\"/>";
        }
        const auto size = a_options.width > 0 ? " width=\"" + std::to_string(a_options.width) + "\" height=\"" + std::to_string(a_options.width * 560 / 600) + "\"" : std::string();
        return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 600 560\"" + size + "><defs>" + defs + "</defs>" + body + "</svg>";
    }

    namespace
    {
        template <class T, class Draw>
        Batch BatchOf(std::span<const T> a_list, std::size_t a_first, std::size_t a_budget, Draw a_draw)
        {
            Batch b;
            b.next = a_first;
            for (std::size_t i = a_first; i < a_list.size(); ++i) {
                auto svg = a_draw(a_list[i], i);
                // in the reply each SVG is a JSON string: its quotes and backslashes are escaped, plus its own quotes and a comma
                const std::size_t escaped = svg.size() + static_cast<std::size_t>(std::ranges::count(svg, '"') + std::ranges::count(svg, '\\')) + 3;
                if (!b.svgs.empty() && b.escapedBytes + escaped > a_budget) {
                    b.more = true;
                    break;
                }
                b.escapedBytes += escaped;
                b.svgs.push_back(std::move(svg));
                b.next = i + 1;
            }
            return b;
        }
    }

    Batch RenderBatch(std::span<const Arms> a_list, std::size_t a_first, std::string_view a_idPrefix, Finish a_finish, std::size_t a_budget, View a_view)
    {
        return BatchOf(a_list, a_first, a_budget, [&](const Arms& a, std::size_t i) {
            RenderOptions options{ std::string(a_idPrefix) + std::to_string(i) + "-", 0, a_finish, false };
            options.view = a_view;
            return a_view == View::Achievement ? RenderAchievement(a, options) : RenderSvg(a, options);
        });
    }

    Batch RenderBannerBatch(std::span<const Banner> a_list, std::size_t a_first, std::string_view a_idPrefix, Finish a_finish, std::size_t a_budget)
    {
        return BatchOf(a_list, a_first, a_budget, [&](const Banner& b, std::size_t i) { return RenderBanner(b, { std::string(a_idPrefix) + std::to_string(i) + "-", 0, a_finish, false }); });
    }

    // ---- banners ------------------------------------------------------------------------------------------------------
    namespace
    {
        std::string RgbHex(std::uint32_t a_rgb)
        {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "#%06x", static_cast<unsigned>(a_rgb & 0xffffff));
            return buf;
        }

        // an ellipse round (0, 0); the inner one of a ring runs the other way
        std::string Ellipse(double rx, double ry, bool a_reverse)
        {
            const std::string sweep = a_reverse ? "1" : "0";
            return "M" + N(-rx) + " 0A" + N(rx) + " " + N(ry) + " 0 1 " + sweep + " " + N(rx) + " 0A" + N(rx) + " " + N(ry) + " 0 1 " + sweep + " " + N(-rx) + " 0Z";
        }

        // a plain shape at its real size round (0, 0): w wide, h high; a stripe or chevron with a line has it on its edges
        std::string ShapePath(ShapeArt a_shape, double w, double h, Line a_line = Line::Straight)
        {
            if (a_line != Line::Straight && (a_shape == ShapeArt::Stripe || a_shape == ShapeArt::Chevron)) {
                if (a_shape == ShapeArt::Stripe) return Lined(Pts({ { -w / 2, -h / 2 }, { w / 2, -h / 2 }, { w / 2, h / 2 }, { -w / 2, h / 2 } }), a_line, false);
                const double t = std::min(h * 0.45, w * 0.3);
                return Lined(Pts({ { -w / 2, h / 2 }, { 0, -h / 2 }, { w / 2, h / 2 }, { w / 2 - t, h / 2 }, { 0, -h / 2 + t * 1.38 }, { -w / 2 + t, h / 2 } }), a_line, false);
            }
            switch (a_shape) {
            case ShapeArt::Stripe: return "M" + N(-w / 2) + " " + N(-h / 2) + "H" + N(w / 2) + "V" + N(h / 2) + "H" + N(-w / 2) + "Z";
            case ShapeArt::Roundel: return Ellipse(w / 2, h / 2, false);
            case ShapeArt::Ring: return Ellipse(w / 2, h / 2, false) + Ellipse(w / 2 * 0.78, h / 2 * 0.78, true);
            case ShapeArt::Star: {
                std::string d;
                for (int i = 0; i < 10; ++i) {
                    const double a = -std::numbers::pi / 2 + i * std::numbers::pi / 5, k = (i % 2 ? 0.42 : 1.0) * w / 2;
                    d += (i ? "L" : "M") + N(std::cos(a) * k) + " " + N(std::sin(a) * k);
                }
                return d + "Z";
            }
            case ShapeArt::Chevron: {
                const double t = std::min(h * 0.45, w * 0.3);
                return "M" + N(-w / 2) + " " + N(h / 2) + "L0 " + N(-h / 2) + "L" + N(w / 2) + " " + N(h / 2) + "L" + N(w / 2 - t) + " " + N(h / 2) + "L0 " +
                       N(-h / 2 + t * 1.38) + "L" + N(-w / 2 + t) + " " + N(h / 2) + "Z";
            }
            // DHR-45: the library. Each is drawn in its w x h box round (0, 0), as one outline (holes run the other way)
            case ShapeArt::Lozenge: return Poly({ { 0, -h / 2 }, { w / 2, 0 }, { 0, h / 2 }, { -w / 2, 0 } });
            case ShapeArt::Mascle:
                return Poly({ { 0, -h / 2 }, { w / 2, 0 }, { 0, h / 2 }, { -w / 2, 0 } }) + Poly({ { 0, -h / 4 }, { -w / 4, 0 }, { 0, h / 4 }, { w / 4, 0 } });
            case ShapeArt::Triangle: return Poly({ { 0, -h / 2 }, { w / 2, h / 2 }, { -w / 2, h / 2 } });
            case ShapeArt::Cross: {
                const double a = std::min(w, h) * 0.14;  // half an arm's width
                return Poly({ { -a, -h / 2 }, { a, -h / 2 }, { a, -a }, { w / 2, -a }, { w / 2, a }, { a, a }, { a, h / 2 }, { -a, h / 2 }, { -a, a }, { -w / 2, a },
                              { -w / 2, -a }, { -a, -a } });
            }
            case ShapeArt::Saltire: {
                // two bands from corner to corner: the outline of their union, its arms a fifth of the shorter side wide
                const double t = std::min(w, h) * 0.1, k = t * std::numbers::sqrt2;  // half a band, measured along x and y
                return Poly({ { -w / 2, -h / 2 }, { -w / 2 + k, -h / 2 }, { 0, -k * h / w }, { w / 2 - k, -h / 2 }, { w / 2, -h / 2 }, { w / 2, -h / 2 + k },
                              { k * w / h, 0 }, { w / 2, h / 2 - k }, { w / 2, h / 2 }, { w / 2 - k, h / 2 }, { 0, k * h / w }, { -w / 2 + k, h / 2 },
                              { -w / 2, h / 2 }, { -w / 2, h / 2 - k }, { -k * w / h, 0 }, { -w / 2, -h / 2 + k } });
            }
            case ShapeArt::Crescent: {
                // the moon charge's crescent, horns up: its outer circle less an inner one above its centre
                const double sx = w / 100, sy = h / 100;
                return "M" + N(-28.6 * sx) + " " + N(-19 * sy) + "A" + N(38 * sx) + " " + N(38 * sy) + " 0 1 0 " + N(28.6 * sx) + " " + N(-19 * sy) + "A" + N(30 * sx) +
                       " " + N(30 * sy) + " 0 1 1 " + N(-28.6 * sx) + " " + N(-19 * sy) + "Z";
            }
            case ShapeArt::Heart: {
                const double sx = w / 100, sy = h / 100;
                const auto P2 = [&](double x, double y) { return N(x * sx) + " " + N(y * sy); };
                return "M" + P2(0, 42) + "C" + P2(-40, 14) + " " + P2(-50, -14) + " " + P2(-28, -32) + "C" + P2(-14, -44) + " " + P2(0, -36) + " " + P2(0, -22) +
                       "C" + P2(0, -36) + " " + P2(14, -44) + " " + P2(28, -32) + "C" + P2(50, -14) + " " + P2(40, 14) + " " + P2(0, 42) + "Z";
            }
            case ShapeArt::CrossFormee: {
                // the arms narrow at the centre and broad at their ends
                const double c = 0.09, e = 0.24;
                std::vector<Pt> p = { { -c, -c }, { -e, -0.5 }, { e, -0.5 }, { c, -c }, { 0.5, -e }, { 0.5, e }, { c, c }, { e, 0.5 }, { -e, 0.5 }, { -c, c }, { -0.5, e }, { -0.5, -e } };
                for (auto& q : p) q = { q.x * w, q.y * h };
                return Poly(p);
            }
            case ShapeArt::StarSix: {
                std::string d;
                for (int i = 0; i < 12; ++i) {
                    const double a = -std::numbers::pi / 2 + i * std::numbers::pi / 6, k = (i % 2 ? 0.58 : 1.0) * w / 2;
                    d += (i ? "L" : "M") + N(std::cos(a) * k) + " " + N(std::sin(a) * k);
                }
                return d + "Z";
            }
            case ShapeArt::Hexagon: {
                std::vector<Pt> p;
                for (int i = 0; i < 6; ++i) p.push_back({ std::cos(-std::numbers::pi / 2 + i * std::numbers::pi / 3) * w / 2, std::sin(-std::numbers::pi / 2 + i * std::numbers::pi / 3) * h / 2 });
                return Poly(p);
            }
            default: return {};
            }
        }

        // detail lines on a dark colour stay visible
        bool IsDark(std::uint32_t a_rgb)
        {
            const double r = (a_rgb >> 16) & 255, g = (a_rgb >> 8) & 255, b = a_rgb & 255;
            return 0.2126 * r + 0.7152 * g + 0.0722 * b < 48;
        }
    }

    std::string_view BannerShapePath(BannerShape a_shape) { return BannerShapeDef(a_shape).d; }

    std::string RenderBanner(const Banner& b, const RenderOptions& a_options)
    {
        std::string id;
        for (const char c : a_options.id)
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') id += c;
        if (id.empty()) id = "dh";
        const auto&       s = BannerShapeDef(b.shape);
        const auto        finish = a_options.finish;
        const bool        flat = finish == Finish::Flat;
        const std::string ink(flat ? kInk : kWarmInk);
        const auto        colour = [&](int a_c) {
            if (a_c < Layer::kCustom) return std::string(Hex(static_cast<Tincture>(a_c), finish));
            const auto i = static_cast<std::size_t>(a_c - Layer::kCustom);
            return RgbHex(i < b.colours.size() ? b.colours[i] : 0x808080);
        };
        const auto dark = [&](int a_c) {
            if (a_c < Layer::kCustom) return a_c == static_cast<int>(Tincture::Sable);
            const auto i = static_cast<std::size_t>(a_c - Layer::kCustom);
            return i < b.colours.size() && IsDark(b.colours[i]);
        };
        std::string defs = "<clipPath id=\"" + id + "s\"><path d=\"" + std::string(s.d) + "\"/></clipPath>", body;
        // the field can be a fur and have a line (DHR-33), and so can a layer (DHR-39)
        const auto field = [&](Tincture a_t) { return IsFur(a_t) ? FurFill(defs, id, a_t, finish) : std::string(Hex(a_t, finish)); };

        body += "<rect x=\"0\" y=\"0\" width=\"200\" height=\"240\" fill=\"" + field(b.tinctures[0]) + "\"/>";
        if (b.division != Division::Plain)
            body += "<path d=\"" + Lined(FieldRegion(b.division, s), b.line) + "\" fill=\"" + field(b.tinctures[1]) + "\" stroke=\"" + ink + "\" stroke-width=\"1\"/>";
        body += RenderPaint(b.paint, Whole(s), finish);

        for (std::size_t i = 0; i < b.layers.size(); ++i) {
            const auto& l = b.layers[i];
            const auto  fill = l.HasFur() ? field(l.fur) : colour(l.colour);
            const auto  gid = id + "l" + std::to_string(i);
            if (l.isShape && l.shape == ShapeArt::Border) {
                // a band inside the edge, as wide as the size; it follows the background, so it has no place or turn
                const std::string d(s.d);
                body += "<g id=\"" + gid + "\">";
                if (l.outline) body += "<path d=\"" + d + "\" fill=\"none\" stroke=\"" + ink + "\" stroke-width=\"" + N(l.size * 2 + 3.2) + "\"/>";
                body += "<path d=\"" + d + "\" fill=\"none\" stroke=\"" + fill + "\" stroke-width=\"" + N(l.size * 2) + "\"/></g>";
                continue;
            }
            body += "<g id=\"" + gid + "\" transform=\"translate(" + N(l.x2 / 2.0) + " " + N(l.y2 / 2.0) + ")" + (l.turn ? " rotate(" + std::to_string(l.turn) + ")" : std::string()) + "\">";
            if (l.isShape) {
                const double w = l.size, h = l.height ? l.height : l.size;
                body += "<path d=\"" + ShapePath(l.shape, w, h, l.line) + "\"" + (l.mirror ? " transform=\"scale(-1 1)\"" : "") + " fill=\"" + fill + "\" fill-rule=\"evenodd\"";
                if (l.outline) body += " stroke=\"" + ink + "\" stroke-width=\"1.4\" stroke-linejoin=\"round\"";
                body += "/>";
            } else {
                const auto key = id + "c" + std::string(Name(l.charge));
                ChargeDefs(defs, key, l.charge);
                const double k = l.size / 100.0;
                const auto   t = "scale(" + std::string(l.mirror ? "-" : "") + K3(k) + " " + K3(k) + ") translate(-50 -50)";
                body += "<use href=\"#" + key + "f\" transform=\"" + t + "\" fill=\"" + fill + "\" color=\"" + (!l.HasFur() && dark(l.colour) ? std::string(kInkOnSable) : ink) + "\"/>";
                if (l.outline) body += "<use href=\"#" + key + "o\" transform=\"" + t + "\" stroke=\"" + ink + "\" stroke-width=\"" + N(1.5 / k) + "\" stroke-linejoin=\"round\"/>";
            }
            body += "</g>";
        }
        return Finished(std::move(defs), std::move(body), id, s.d, ink, a_options, true);
    }

    Banner BannerFromArms(const Arms& a_arms)
    {
        Arms a = a_arms;
        Normalise(a);
        Banner b;
        b.shape = static_cast<BannerShape>(a.shape);
        b.division = a.division;
        b.tinctures = a.tinctures;
        b.line = a.line;
        b.paint = a.paint;
        // a fur stays a fur on its layer (DHR-39); the layer's colour is then the fur's ground, unused
        const auto base = [](Tincture a_t) { return a_t == Tincture::Ermine ? Tincture::Argent : a_t == Tincture::Vair || a_t == Tincture::Potent ? Tincture::Azure : a_t; };
        const auto&  s = kShapes[static_cast<int>(a.shape)];
        const Frame  whole = Whole(s), field = FieldFrame(a);
        const auto   at = [](double v) { return static_cast<int>(std::lround(v * 2)); };
        const auto   size = [](double v) { return std::clamp(static_cast<int>(std::lround(v)), Layer::kMinSize, Layer::kMaxSize); };
        const auto   tall = [](double v) { return std::clamp(static_cast<int>(std::lround(v / 2)) * 2, 2, Layer::kMaxHeight); };
        const auto   shape = [&](ShapeArt a_art, double x, double y, double w, double h, int a_turn, Tincture a_t, Line a_line = Line::Straight) {
            Layer l;
            l.isShape = true;
            l.shape = a_art;
            l.x2 = std::clamp(at(x), 0, Layer::kMaxX);
            l.y2 = std::clamp(at(y), 0, Layer::kMaxY);
            l.size = size(w);
            l.height = Stretches(a_art) ? tall(h) : 0;
            l.turn = a_turn;
            l.colour = static_cast<int>(base(a_t));
            if (IsFur(a_t)) l.fur = a_t;
            l.line = a_line;
            b.layers.push_back(l);
        };
        const double band = field.W * 0.26, cx = (whole.x0 + whole.x1) / 2;
        if (const auto* m = a.Main()) {
            const double fx = field.fx, fy = field.fy;
            const Line   ln = m->line;
            switch (m->type) {
            case OrdinaryType::Fess: shape(ShapeArt::Stripe, cx, fy, whole.W + 40, band, 0, m->tincture, ln); break;
            case OrdinaryType::Pale: shape(ShapeArt::Stripe, fx, (field.y0 + whole.y1) / 2, band, field.Ht + 40, 0, m->tincture, ln); break;
            case OrdinaryType::Bend: shape(ShapeArt::Stripe, fx, fy, band, 400, 315, m->tincture, ln); break;
            case OrdinaryType::Chevron: {
                const auto c = ChevronIn(field, a.Find(OrdinaryType::Chief) != nullptr);
                shape(ShapeArt::Chevron, cx, c.apex + field.Ht * 0.25, whole.W + 30, field.Ht * 0.5, 0, m->tincture, ln);
                break;
            }
            case OrdinaryType::Cross:
                shape(ShapeArt::Stripe, fx, (field.y0 + whole.y1) / 2, band * 0.8, field.Ht + 40, 0, m->tincture, ln);
                shape(ShapeArt::Stripe, cx, fy, whole.W + 40, band * 0.8, 0, m->tincture, ln);
                break;
            case OrdinaryType::Saltire:
                shape(ShapeArt::Stripe, fx, fy, band * 0.8, 400, 45, m->tincture, ln);
                shape(ShapeArt::Stripe, fx, fy, band * 0.8, 400, 315, m->tincture, ln);
                break;
            // DHR-17: pairs of narrow stripes and chevrons for the diminutives
            case OrdinaryType::Bars:
                shape(ShapeArt::Stripe, cx, fy - field.W * 0.14, whole.W + 40, field.W * 0.12, 0, m->tincture, ln);
                shape(ShapeArt::Stripe, cx, fy + field.W * 0.14, whole.W + 40, field.W * 0.12, 0, m->tincture, ln);
                break;
            case OrdinaryType::Bendlets:
                shape(ShapeArt::Stripe, fx + field.W * 0.07, fy - field.W * 0.07, field.W * 0.12, 400, 315, m->tincture, ln);
                shape(ShapeArt::Stripe, fx - field.W * 0.07, fy + field.W * 0.07, field.W * 0.12, 400, 315, m->tincture, ln);
                break;
            case OrdinaryType::Chevronels: {
                const auto c = ChevronIn(field, a.Find(OrdinaryType::Chief) != nullptr);
                shape(ShapeArt::Chevron, cx, c.apex + field.Ht * 0.25, whole.W + 30, field.Ht * 0.5, 0, m->tincture, ln);
                shape(ShapeArt::Chevron, cx, c.apex + field.Ht * 0.25 + c.thick, whole.W + 30, field.Ht * 0.5, 0, m->tincture, ln);
                break;
            }
            // DHR-17: the pile a triangle pointing down; the pall a V over a stripe down to the base
            case OrdinaryType::Pile: {
                const double top = field.y0 - 10, apex = field.y1 - field.Ht * 0.16;
                shape(ShapeArt::Triangle, fx, (top + apex) / 2, field.W * 0.44, apex - top, 180, m->tincture, Line::Straight);
                break;
            }
            case OrdinaryType::Pall:
                shape(ShapeArt::Chevron, fx, (field.y0 + fy) / 2 - 6, whole.W + 30, fy - field.y0 + 24, 180, m->tincture, Line::Straight);
                shape(ShapeArt::Stripe, fx, (fy + whole.y1) / 2 + 10, field.W * 0.18, whole.y1 - fy + 20, 0, m->tincture, Line::Straight);
                break;
            default: break;
            }
        }
        // the bordure, then the chief in front of it, as the arms are drawn (DHR-44)
        if (const auto* bordure = a.Find(OrdinaryType::Bordure)) shape(ShapeArt::Border, cx, whole.fy, whole.W * 0.1, 0, 0, bordure->tincture);
        if (const auto* canton = a.Find(OrdinaryType::Canton)) shape(ShapeArt::Stripe, field.x0 + field.W / 6 - 10, field.y0 + field.W / 6 - 10, field.W / 3 + 20, field.W / 3 + 20, 0, canton->tincture);
        // DHR-20: a canton of honour on a banner: gules, with a lozenge Or for the dragon
        if (a.augmentation) {
            shape(ShapeArt::Stripe, field.x0 + field.W / 6 - 10, field.y0 + field.W / 6 - 10, field.W / 3 + 20, field.W / 3 + 20, 0, Tincture::Gules);
            shape(ShapeArt::Stripe, field.x0 + field.W / 6, field.y0 + field.W / 6, field.W / 7, field.W / 7, 45, Tincture::Or);
        }
        // DHR-20: a banner's layers are plain, so a Thane's canton is its first tincture there, with its second as a square in the middle
        if (a.thane) {
            const auto design = CantonOf(*a.thane);
            shape(ShapeArt::Stripe, field.x0 + field.W / 6 - 10, field.y0 + field.W / 6 - 10, field.W / 3 + 20, field.W / 3 + 20, 0, design.tinctures[0]);
            shape(ShapeArt::Stripe, field.x0 + field.W / 6, field.y0 + field.W / 6, field.W / 7, field.W / 7, 45, design.tinctures[1]);
        }
        if (const auto* chief = a.Find(OrdinaryType::Chief)) {
            const double top = whole.y0 - 10, bottom = ChiefBottom(s);
            shape(ShapeArt::Stripe, cx, (top + bottom) / 2, whole.W + 40, bottom - top, 0, chief->tincture, chief->line);
        }
        for (const auto place : { Place::Field, Place::OnChief }) {
            const auto* g = a.Group(place);
            if (!g) continue;
            for (const auto& sp : ChargeSpots(a, place)) {
                if (b.layers.size() >= Banner::kMaxLayers) break;  // a semé on a banner: as many as the layers allow (DHR-18)
                Layer l;
                l.charge = g->charge;
                l.x2 = std::clamp(at(sp.x), 0, Layer::kMaxX);
                l.y2 = std::clamp(at(sp.y), 0, Layer::kMaxY);
                l.size = size(sp.size);
                const Tincture t = g->counterchanged ? a.tinctures[1] : g->tincture;
                l.colour = static_cast<int>(base(t));
                if (IsFur(t)) l.fur = t;
                b.layers.push_back(l);
            }
        }
        Normalise(b);
        return b;
    }
}
