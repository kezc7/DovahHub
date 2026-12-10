#include "core/heraldry/Pack.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <format>
#include <numbers>
#include <set>

#include "core/Json.h"
#include "core/Utf8.h"

namespace dovah::heraldry
{
    namespace
    {
        // ---- geometry ------------------------------------------------------------------------------------------------
        struct Pt
        {
            double x = 0, y = 0;
        };

        // an affine transform: x' = a x + c y + e, y' = b x + d y + f
        struct Matrix
        {
            double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
            Pt     operator()(Pt p) const { return { a * p.x + c * p.y + e, b * p.x + d * p.y + f }; }
            Matrix operator*(const Matrix& m) const  // this, then m inside it: (this * m)(p) = this(m(p))
            {
                return { a * m.a + c * m.b, b * m.a + d * m.b, a * m.c + c * m.d, b * m.c + d * m.d, a * m.e + c * m.f + e, b * m.e + d * m.f + f };
            }
        };

        // a path as absolute moves, lines, cubic curves and closes
        struct Seg
        {
            char             op;  // M, L, C, Z
            std::array<Pt, 3> p{};
        };
        using Path = std::vector<Seg>;

        // ---- numbers and lists ---------------------------------------------------------------------------------------
        struct Reader
        {
            std::string_view s;
            std::size_t      i = 0;
            void             Skip()
            {
                while (i < s.size() && (std::isspace(static_cast<unsigned char>(s[i])) || s[i] == ',')) ++i;
            }
            bool Done()
            {
                Skip();
                return i >= s.size();
            }
            // an SVG number: sign, digits, a point, digits, an exponent; "1.5.5" is 1.5 then .5, "1-2" is 1 then -2
            std::optional<double> Number()
            {
                Skip();
                const std::size_t start = i;
                if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
                bool digits = false, point = false;
                while (i < s.size()) {
                    if (std::isdigit(static_cast<unsigned char>(s[i]))) digits = true;
                    else if (s[i] == '.' && !point) point = true;
                    else break;
                    ++i;
                }
                if (digits && i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
                    std::size_t j = i + 1;
                    if (j < s.size() && (s[j] == '+' || s[j] == '-')) ++j;
                    if (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) {
                        i = j;
                        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
                    }
                }
                if (!digits) {
                    i = start;
                    return std::nullopt;
                }
                const std::string text(s.substr(start, i - start));
                const double      v = std::strtod(text.c_str(), nullptr);
                if (!std::isfinite(v) || std::abs(v) > 1e7) return std::nullopt;
                return v;
            }
            // an arc's flag: a single 0 or 1, which may run straight into the next number ("a1 1 0 01 1 1")
            std::optional<bool> Flag()
            {
                Skip();
                if (i < s.size() && (s[i] == '0' || s[i] == '1')) return s[i++] == '1';
                return std::nullopt;
            }
        };

        // ---- transforms ----------------------------------------------------------------------------------------------
        std::optional<Matrix> ParseTransform(std::string_view a_text)
        {
            Matrix out;
            std::size_t i = 0;
            while (true) {
                while (i < a_text.size() && (std::isspace(static_cast<unsigned char>(a_text[i])) || a_text[i] == ',')) ++i;
                if (i >= a_text.size()) return out;
                const auto open = a_text.find('(', i), close = a_text.find(')', i);
                if (open == std::string_view::npos || close == std::string_view::npos || close < open) return std::nullopt;
                std::string name(a_text.substr(i, open - i));
                while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) name.pop_back();
                Reader              r{ a_text.substr(open + 1, close - open - 1) };
                std::vector<double> v;
                while (!r.Done()) {
                    const auto n = r.Number();
                    if (!n || v.size() >= 6) return std::nullopt;
                    v.push_back(*n);
                }
                Matrix     m;
                const auto rad = [](double deg) { return deg * std::numbers::pi / 180; };
                if (name == "matrix" && v.size() == 6) m = { v[0], v[1], v[2], v[3], v[4], v[5] };
                else if (name == "translate" && (v.size() == 1 || v.size() == 2)) m = { 1, 0, 0, 1, v[0], v.size() == 2 ? v[1] : 0 };
                else if (name == "scale" && (v.size() == 1 || v.size() == 2)) m = { v[0], 0, 0, v.size() == 2 ? v[1] : v[0], 0, 0 };
                else if (name == "rotate" && (v.size() == 1 || v.size() == 3)) {
                    const double c = std::cos(rad(v[0])), s = std::sin(rad(v[0]));
                    m = { c, s, -s, c, 0, 0 };
                    if (v.size() == 3) m = Matrix{ 1, 0, 0, 1, v[1], v[2] } * m * Matrix{ 1, 0, 0, 1, -v[1], -v[2] };
                } else if (name == "skewX" && v.size() == 1) m = { 1, 0, std::tan(rad(v[0])), 1, 0, 0 };
                else if (name == "skewY" && v.size() == 1) m = { 1, std::tan(rad(v[0])), 0, 1, 0, 0 };
                else return std::nullopt;
                out = out * m;
                i = close + 1;
            }
        }

        // ---- path data ------------------------------------------------------------------------------------------------
        // an elliptical arc as cubic curves (the SVG implementation notes' endpoint to centre conversion)
        void ArcTo(Path& a_out, Pt a_from, double rx, double ry, double a_turn, bool a_large, bool a_sweep, Pt a_to)
        {
            if ((a_from.x == a_to.x && a_from.y == a_to.y)) return;
            rx = std::abs(rx), ry = std::abs(ry);
            if (rx == 0 || ry == 0) {
                a_out.push_back({ 'L', { a_to } });
                return;
            }
            const double phi = a_turn * std::numbers::pi / 180, cp = std::cos(phi), sp = std::sin(phi);
            const double dx = (a_from.x - a_to.x) / 2, dy = (a_from.y - a_to.y) / 2;
            const double x1 = cp * dx + sp * dy, y1 = -sp * dx + cp * dy;
            const double lambda = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry);
            if (lambda > 1) rx *= std::sqrt(lambda), ry *= std::sqrt(lambda);
            const double num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1, den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
            double       k = den == 0 ? 0 : std::sqrt(std::max(0.0, num / den));
            if (a_large == a_sweep) k = -k;
            const double cx1 = k * rx * y1 / ry, cy1 = -k * ry * x1 / rx;
            const double cx = cp * cx1 - sp * cy1 + (a_from.x + a_to.x) / 2, cy = sp * cx1 + cp * cy1 + (a_from.y + a_to.y) / 2;
            const auto   angle = [](double ux, double uy, double vx, double vy) {
                const double a = std::atan2(ux * vy - uy * vx, ux * vx + uy * vy);
                return a;
            };
            const double t1 = angle(1, 0, (x1 - cx1) / rx, (y1 - cy1) / ry);
            double       dt = angle((x1 - cx1) / rx, (y1 - cy1) / ry, (-x1 - cx1) / rx, (-y1 - cy1) / ry);
            if (!a_sweep && dt > 0) dt -= 2 * std::numbers::pi;
            else if (a_sweep && dt < 0) dt += 2 * std::numbers::pi;
            const int    n = std::max(1, static_cast<int>(std::ceil(std::abs(dt) / (std::numbers::pi / 2) - 1e-9)));
            const double step = dt / n, alpha = 4.0 / 3 * std::tan(step / 4);
            const auto   at = [&](double t) { return Pt{ cx + rx * std::cos(t) * cp - ry * std::sin(t) * sp, cy + rx * std::cos(t) * sp + ry * std::sin(t) * cp }; };
            const auto   d = [&](double t) { return Pt{ -rx * std::sin(t) * cp - ry * std::cos(t) * sp, -rx * std::sin(t) * sp + ry * std::cos(t) * cp }; };
            double       t = t1;
            for (int s = 0; s < n; ++s) {
                const Pt p0 = at(t), p3 = at(t + step), d0 = d(t), d3 = d(t + step);
                a_out.push_back({ 'C', { Pt{ p0.x + alpha * d0.x, p0.y + alpha * d0.y }, Pt{ p3.x - alpha * d3.x, p3.y - alpha * d3.y }, p3 } });
                t += step;
            }
            a_out.back().p[2] = a_to;  // land exactly
        }

        std::optional<Path> ParsePath(std::string_view a_d)
        {
            Path   out;
            Reader r{ a_d };
            char   op = 0;
            Pt     cur, start, lastControl;
            char   lastOp = 0;
            while (!r.Done()) {
                const char c = r.s[r.i];
                if (std::isalpha(static_cast<unsigned char>(c))) {
                    op = c;
                    ++r.i;
                } else if (!op || op == 'Z' || op == 'z') {
                    return std::nullopt;  // numbers with no command before them
                }
                const bool rel = std::islower(static_cast<unsigned char>(op));
                // the next point: x, then y, read in that order (never as two arguments, whose order C++ leaves open)
                const auto P = [&]() -> std::optional<Pt> {
                    const auto x = r.Number();
                    const auto y = r.Number();
                    if (!x || !y) return std::nullopt;
                    return rel ? Pt{ cur.x + *x, cur.y + *y } : Pt{ *x, *y };
                };
                switch (std::toupper(static_cast<unsigned char>(op))) {
                case 'M': {
                    const auto p = P();
                    if (!p) return std::nullopt;
                    out.push_back({ 'M', { *p } });
                    cur = start = *p;
                    op = rel ? 'l' : 'L';  // pairs after a move are lines
                    lastOp = 'M';
                    continue;
                }
                case 'L': {
                    const auto p = P();
                    if (!p) return std::nullopt;
                    out.push_back({ 'L', { *p } });
                    cur = *p;
                    break;
                }
                case 'H': {
                    const auto x = r.Number();
                    if (!x) return std::nullopt;
                    cur.x = rel ? cur.x + *x : *x;
                    out.push_back({ 'L', { cur } });
                    break;
                }
                case 'V': {
                    const auto y = r.Number();
                    if (!y) return std::nullopt;
                    cur.y = rel ? cur.y + *y : *y;
                    out.push_back({ 'L', { cur } });
                    break;
                }
                case 'C': {
                    const auto c1 = P(), c2 = P(), p = P();
                    if (!c1 || !c2 || !p) return std::nullopt;
                    out.push_back({ 'C', { *c1, *c2, *p } });
                    lastControl = *c2, cur = *p;
                    break;
                }
                case 'S': {
                    const auto c2 = P(), p = P();
                    if (!c2 || !p) return std::nullopt;
                    const Pt c1 = lastOp == 'C' ? Pt{ 2 * cur.x - lastControl.x, 2 * cur.y - lastControl.y } : cur;
                    out.push_back({ 'C', { c1, *c2, *p } });
                    lastControl = *c2, cur = *p;
                    lastOp = 'C';
                    continue;
                }
                case 'Q': {
                    const auto q = P(), p = P();
                    if (!q || !p) return std::nullopt;
                    out.push_back({ 'C', { Pt{ cur.x + 2.0 / 3 * (q->x - cur.x), cur.y + 2.0 / 3 * (q->y - cur.y) }, Pt{ p->x + 2.0 / 3 * (q->x - p->x), p->y + 2.0 / 3 * (q->y - p->y) }, *p } });
                    lastControl = *q, cur = *p;
                    lastOp = 'Q';
                    continue;
                }
                case 'T': {
                    const auto p = P();
                    if (!p) return std::nullopt;
                    const Pt q = lastOp == 'Q' ? Pt{ 2 * cur.x - lastControl.x, 2 * cur.y - lastControl.y } : cur;
                    out.push_back({ 'C', { Pt{ cur.x + 2.0 / 3 * (q.x - cur.x), cur.y + 2.0 / 3 * (q.y - cur.y) }, Pt{ p->x + 2.0 / 3 * (q.x - p->x), p->y + 2.0 / 3 * (q.y - p->y) }, *p } });
                    lastControl = q, cur = *p;
                    lastOp = 'Q';
                    continue;
                }
                case 'A': {
                    const auto rx = r.Number(), ry = r.Number(), turn = r.Number();
                    const auto large = r.Flag(), sweep = r.Flag();
                    const auto p = P();
                    if (!rx || !ry || !turn || !large || !sweep || !p) return std::nullopt;
                    ArcTo(out, cur, *rx, *ry, *turn, *large, *sweep, *p);
                    cur = *p;
                    break;
                }
                case 'Z': {
                    out.push_back({ 'Z', {} });
                    cur = start;
                    lastOp = 'Z';
                    continue;
                }
                default: return std::nullopt;
                }
                lastOp = static_cast<char>(std::toupper(static_cast<unsigned char>(op)));
                if (lastOp != 'C' && lastOp != 'Q') lastOp = 'L';
            }
            if (out.empty() || out.front().op != 'M') return std::nullopt;
            return out;
        }

        // ---- shapes as paths --------------------------------------------------------------------------------------------
        Path Ellipse(double cx, double cy, double rx, double ry)
        {
            constexpr double k = 0.5522847498;
            return { { 'M', { Pt{ cx + rx, cy } } },
                     { 'C', { Pt{ cx + rx, cy + k * ry }, Pt{ cx + k * rx, cy + ry }, Pt{ cx, cy + ry } } },
                     { 'C', { Pt{ cx - k * rx, cy + ry }, Pt{ cx - rx, cy + k * ry }, Pt{ cx - rx, cy } } },
                     { 'C', { Pt{ cx - rx, cy - k * ry }, Pt{ cx - k * rx, cy - ry }, Pt{ cx, cy - ry } } },
                     { 'C', { Pt{ cx + k * rx, cy - ry }, Pt{ cx + rx, cy - k * ry }, Pt{ cx + rx, cy } } },
                     { 'Z', {} } };
        }

        Path Rect(double x, double y, double w, double h, double rx, double ry)
        {
            if (rx <= 0 && ry <= 0) return { { 'M', { Pt{ x, y } } }, { 'L', { Pt{ x + w, y } } }, { 'L', { Pt{ x + w, y + h } } }, { 'L', { Pt{ x, y + h } } }, { 'Z', {} } };
            if (rx <= 0) rx = ry;
            if (ry <= 0) ry = rx;
            rx = std::min(rx, w / 2), ry = std::min(ry, h / 2);
            Path p{ { 'M', { Pt{ x + rx, y } } }, { 'L', { Pt{ x + w - rx, y } } } };
            ArcTo(p, { x + w - rx, y }, rx, ry, 0, false, true, { x + w, y + ry });
            p.push_back({ 'L', { Pt{ x + w, y + h - ry } } });
            ArcTo(p, { x + w, y + h - ry }, rx, ry, 0, false, true, { x + w - rx, y + h });
            p.push_back({ 'L', { Pt{ x + rx, y + h } } });
            ArcTo(p, { x + rx, y + h }, rx, ry, 0, false, true, { x, y + h - ry });
            p.push_back({ 'L', { Pt{ x, y + ry } } });
            ArcTo(p, { x, y + ry }, rx, ry, 0, false, true, { x + rx, y });
            p.push_back({ 'Z', {} });
            return p;
        }

        std::optional<Path> Points(std::string_view a_points, bool a_close)
        {
            Reader r{ a_points };
            Path   p;
            while (!r.Done()) {
                const auto x = r.Number(), y = r.Number();
                if (!x || !y) return std::nullopt;
                p.push_back({ p.empty() ? 'M' : 'L', { Pt{ *x, *y } } });
            }
            if (p.size() < 2) return std::nullopt;
            if (a_close) p.push_back({ 'Z', {} });
            return p;
        }

        // ---- colours ---------------------------------------------------------------------------------------------------
        struct Rgb
        {
            int r, g, b;
        };

        // nullopt for "none" (or a colour it can't read, which draws nothing)
        std::optional<Rgb> Colour(std::string a_text)
        {
            std::transform(a_text.begin(), a_text.end(), a_text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.back()))) a_text.pop_back();
            while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.front()))) a_text.erase(a_text.begin());
            if (a_text == "white") return Rgb{ 255, 255, 255 };
            if (a_text == "black") return Rgb{ 0, 0, 0 };
            if (a_text == "red") return Rgb{ 255, 0, 0 };
            if (a_text == "blue") return Rgb{ 0, 0, 255 };
            const auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
            if (a_text.size() == 4 && a_text[0] == '#') {
                const int r = hex(a_text[1]), g = hex(a_text[2]), b = hex(a_text[3]);
                if (r >= 0 && g >= 0 && b >= 0) return Rgb{ r * 17, g * 17, b * 17 };
            }
            if (a_text.size() == 7 && a_text[0] == '#') {
                int v[6];
                for (int i = 0; i < 6; ++i) v[i] = hex(a_text[i + 1]);
                if (std::ranges::all_of(v, [](int x) { return x >= 0; })) return Rgb{ v[0] * 16 + v[1], v[2] * 16 + v[3], v[4] * 16 + v[5] };
            }
            if (a_text.starts_with("rgb(") && a_text.ends_with(")")) {
                Reader r{ std::string_view(a_text).substr(4, a_text.size() - 5) };
                const auto x = r.Number(), y = r.Number(), z = r.Number();
                if (x && y && z) return Rgb{ static_cast<int>(*x), static_cast<int>(*y), static_cast<int>(*z) };
            }
            return std::nullopt;
        }

        PackPartKind KindOfFill(const Rgb& c)
        {
            const auto hi = [](int v) { return v >= 0xC0; };
            const auto lo = [](int v) { return v <= 0x40; };
            if (lo(c.r) && lo(c.g) && lo(c.b)) return PackPartKind::Dark;
            if (hi(c.r) && lo(c.g) && lo(c.b)) return PackPartKind::Armed;
            if (lo(c.r) && lo(c.g) && hi(c.b)) return PackPartKind::Langued;
            return PackPartKind::Body;  // white, and any other colour
        }

        // ---- the XML ----------------------------------------------------------------------------------------------------
        std::string Unescape(std::string_view a_text)
        {
            std::string out;
            for (std::size_t i = 0; i < a_text.size(); ++i) {
                if (a_text[i] != '&') {
                    out += a_text[i];
                    continue;
                }
                const auto end = a_text.find(';', i);
                if (end == std::string_view::npos || end - i > 10) {
                    out += '&';
                    continue;
                }
                const auto name = a_text.substr(i + 1, end - i - 1);
                if (name == "amp") out += '&';
                else if (name == "lt") out += '<';
                else if (name == "gt") out += '>';
                else if (name == "quot") out += '"';
                else if (name == "apos") out += '\'';
                else if (name.starts_with("#")) {
                    const long v = name.size() > 1 && (name[1] == 'x' || name[1] == 'X') ? std::strtol(std::string(name.substr(2)).c_str(), nullptr, 16)
                                                                                        : std::strtol(std::string(name.substr(1)).c_str(), nullptr, 10);
                    if (v > 0 && v < 128) out += static_cast<char>(v);
                }
                i = end;
            }
            return out;
        }

        struct Tag
        {
            std::string                        name;
            std::map<std::string, std::string> attrs;
            bool                               close = false, selfClose = false;
        };

        // the next tag at or after a_at, skipping text, comments, declarations and processing instructions
        std::optional<Tag> NextTag(std::string_view s, std::size_t& a_at, std::string& a_why)
        {
            while (true) {
                const auto lt = s.find('<', a_at);
                if (lt == std::string_view::npos) {
                    a_at = s.size();
                    return std::nullopt;
                }
                if (s.substr(lt, 4) == "<!--") {
                    const auto end = s.find("-->", lt + 4);
                    if (end == std::string_view::npos) return a_why = "a comment never closes", std::nullopt;
                    a_at = end + 3;
                    continue;
                }
                if (s.substr(lt, 2) == "<?") {
                    const auto end = s.find("?>", lt + 2);
                    if (end == std::string_view::npos) return a_why = "a declaration never closes", std::nullopt;
                    a_at = end + 2;
                    continue;
                }
                if (s.substr(lt, 9) == "<![CDATA[") {
                    const auto end = s.find("]]>", lt + 9);
                    if (end == std::string_view::npos) return a_why = "a CDATA section never closes", std::nullopt;
                    a_at = end + 3;
                    continue;
                }
                if (s.substr(lt, 2) == "<!") {
                    // a DOCTYPE, with any internal subset: skipped whole, its entities never used
                    int         depth = 0;
                    std::size_t i = lt + 2;
                    for (; i < s.size(); ++i) {
                        if (s[i] == '[') ++depth;
                        else if (s[i] == ']') --depth;
                        else if (s[i] == '>' && depth <= 0) break;
                    }
                    if (i >= s.size()) return a_why = "a DOCTYPE never closes", std::nullopt;
                    a_at = i + 1;
                    continue;
                }
                Tag         t;
                std::size_t i = lt + 1;
                if (i < s.size() && s[i] == '/') t.close = true, ++i;
                const auto nameStart = i;
                while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i])) && s[i] != '>' && s[i] != '/') ++i;
                t.name = std::string(s.substr(nameStart, i - nameStart));
                if (t.name.empty()) return a_why = "a tag with no name", std::nullopt;
                while (true) {
                    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
                    if (i >= s.size()) return a_why = "a tag never closes", std::nullopt;
                    if (s[i] == '>') {
                        a_at = i + 1;
                        return t;
                    }
                    if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '>') {
                        t.selfClose = true;
                        a_at = i + 2;
                        return t;
                    }
                    const auto keyStart = i;
                    while (i < s.size() && s[i] != '=' && !std::isspace(static_cast<unsigned char>(s[i])) && s[i] != '>' && s[i] != '/') ++i;
                    const std::string key(s.substr(keyStart, i - keyStart));
                    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
                    if (i >= s.size() || s[i] != '=') {
                        if (key.empty()) return a_why = "a broken attribute", std::nullopt;
                        t.attrs[key] = "";  // an attribute with no value
                        continue;
                    }
                    ++i;
                    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
                    if (i >= s.size() || (s[i] != '"' && s[i] != '\'')) return a_why = "an attribute's value has no quotes", std::nullopt;
                    const char quote = s[i++];
                    const auto end = s.find(quote, i);
                    if (end == std::string_view::npos) return a_why = "an attribute's value never closes", std::nullopt;
                    t.attrs[key] = Unescape(s.substr(i, end - i));
                    i = end + 1;
                }
            }
        }

        // what a shape inherits from the groups round it
        struct Inherited
        {
            Matrix                     m;
            std::optional<std::string> fill, stroke, kind;  // as written; nullopt: not set
        };

        // style="fill:#fff;stroke:none" and the attributes: style wins, as in SVG
        void TakeStyle(const Tag& a_tag, Inherited& a_into)
        {
            if (const auto it = a_tag.attrs.find("fill"); it != a_tag.attrs.end()) a_into.fill = it->second;
            if (const auto it = a_tag.attrs.find("stroke"); it != a_tag.attrs.end()) a_into.stroke = it->second;
            if (const auto it = a_tag.attrs.find("style"); it != a_tag.attrs.end()) {
                std::string_view rest = it->second;
                while (!rest.empty()) {
                    const auto semi = rest.find(';');
                    const auto decl = rest.substr(0, semi);
                    rest.remove_prefix(semi == std::string_view::npos ? rest.size() : semi + 1);
                    const auto colon = decl.find(':');
                    if (colon == std::string_view::npos) continue;
                    std::string key(decl.substr(0, colon));
                    std::erase_if(key, [](char c) { return std::isspace(static_cast<unsigned char>(c)); });
                    const std::string value(decl.substr(colon + 1));
                    if (key == "fill") a_into.fill = value;
                    else if (key == "stroke") a_into.stroke = value;
                }
            }
            if (const auto it = a_tag.attrs.find("class"); it != a_tag.attrs.end())
                for (const auto* k : { "body", "dark", "line", "armed", "langued" })
                    if (std::string_view(" " + it->second + " ").find(std::string(" ") + k + " ") != std::string_view::npos) a_into.kind = k;
        }

        double Num(const Tag& t, const char* a_key, double a_default = 0)
        {
            const auto it = t.attrs.find(a_key);
            if (it == t.attrs.end()) return a_default;
            Reader r{ it->second };
            return r.Number().value_or(a_default);
        }

        std::string N(double v)
        {
            // DHR-89: a transform's product can overflow (a chain of scales, a skewX near 90): never a cast of inf, NaN
            // or a number past long long's range
            if (!std::isfinite(v)) return "0";
            const double r = std::round(std::clamp(v, -1e9, 1e9) * 10) / 10;
            if (r == static_cast<long long>(r)) return std::to_string(static_cast<long long>(r));
            auto s = std::format("{:.1f}", r);
            return s == "-0.0" ? "0" : s;
        }
    }

    SvgRead ReadChargeSvg(std::string_view a_text)
    {
        SvgRead out;
        if (a_text.size() > PackLimits::kMaxBytes) return out.why = std::format("over {} KB", PackLimits::kMaxBytes / 1024), out;
        static const std::set<std::string, std::less<>> kShapes{ "path", "rect", "circle", "ellipse", "line", "polyline", "polygon" };
        struct Drawn
        {
            Path         path;
            PackPartKind kind;
        };
        std::vector<Drawn>     drawn;
        std::vector<Inherited> stack;
        std::vector<std::string> open;  // the element names open, to match their ends
        std::size_t            at = 0, commands = 0, skipping = 0;  // skipping: the depth inside an element left out
        bool                   root = false;
        const auto             skipped = [&](const std::string& a_name) {
            if (std::ranges::find(out.skipped, a_name) == out.skipped.end()) out.skipped.push_back(a_name);
        };
        while (true) {
            std::string why;
            const auto  tag = NextTag(a_text, at, why);
            if (!tag) {
                if (!why.empty()) return out.why = why, out;
                break;
            }
            if (tag->close) {
                if (open.empty() || open.back() != tag->name) return out.why = "</" + tag->name + "> closes the wrong element", out;
                open.pop_back();
                if (skipping) --skipping;
                else if (!stack.empty()) stack.pop_back();
                continue;
            }
            if (!tag->selfClose) open.push_back(tag->name);
            if (skipping) {
                if (!tag->selfClose) ++skipping;
                continue;
            }
            const auto& name = tag->name;
            if (!root) {
                if (name != "svg") return out.why = "not an SVG file", out;
                root = true;
            }
            const bool container = name == "svg" || name == "g";
            if (!container && !kShapes.contains(name)) {
                skipped(name);
                if (!tag->selfClose) skipping = 1;
                continue;
            }
            Inherited here = stack.empty() ? Inherited{} : stack.back();
            if (const auto it = tag->attrs.find("transform"); it != tag->attrs.end()) {
                const auto m = ParseTransform(it->second);
                if (!m) return out.why = "a transform it can't read: " + Utf8Prefix(it->second, 40), out;
                here.m = here.m * *m;
            }
            if (name == "svg" && !stack.empty()) here.m = here.m * Matrix{ 1, 0, 0, 1, Num(*tag, "x"), Num(*tag, "y") };  // a nested <svg>
            TakeStyle(*tag, here);
            if (!tag->selfClose) stack.push_back(here);  // a shape written <path ...></path> is closed later too
            if (container) continue;
            // a shape
            std::optional<Path> path;
            if (name == "path") {
                const auto it = tag->attrs.find("d");
                if (it == tag->attrs.end()) continue;
                path = ParsePath(it->second);
                if (!path) return out.why = "path data it can't read: " + Utf8Prefix(it->second, 40), out;
            } else if (name == "rect") path = Rect(Num(*tag, "x"), Num(*tag, "y"), Num(*tag, "width"), Num(*tag, "height"), Num(*tag, "rx"), Num(*tag, "ry"));
            else if (name == "circle") path = Ellipse(Num(*tag, "cx"), Num(*tag, "cy"), Num(*tag, "r"), Num(*tag, "r"));
            else if (name == "ellipse") path = Ellipse(Num(*tag, "cx"), Num(*tag, "cy"), Num(*tag, "rx"), Num(*tag, "ry"));
            else if (name == "line") path = Path{ { 'M', { Pt{ Num(*tag, "x1"), Num(*tag, "y1") } } }, { 'L', { Pt{ Num(*tag, "x2"), Num(*tag, "y2") } } } };
            else {
                const auto it = tag->attrs.find("points");
                if (it == tag->attrs.end()) continue;
                path = Points(it->second, name == "polygon");
                if (!path) return out.why = "points it can't read", out;
            }
            // what it is: its class, else its colours (SVG's own default fill is black, so an unstyled shape is a detail)
            const auto  fill = here.fill ? Colour(*here.fill) : std::optional<Rgb>(Rgb{ 0, 0, 0 });
            const auto  stroke = here.stroke ? Colour(*here.stroke) : std::nullopt;
            PackPartKind kind;
            if (here.kind) {
                const auto& k = *here.kind;
                kind = k == "dark" ? PackPartKind::Dark : k == "line" ? PackPartKind::Line : k == "armed" ? PackPartKind::Armed : k == "langued" ? PackPartKind::Langued : PackPartKind::Body;
            } else if (fill) {
                kind = KindOfFill(*fill);
            } else if (stroke) {
                kind = PackPartKind::Line;
            } else {
                continue;  // neither filled nor stroked: nothing shows
            }
            if (drawn.size() >= PackLimits::kMaxShapes) return out.why = std::format("over {} shapes", PackLimits::kMaxShapes), out;
            commands += path->size();
            if (commands > PackLimits::kMaxCommands) return out.why = std::format("over {} path commands", PackLimits::kMaxCommands), out;
            for (auto& s : *path)
                for (auto& p : s.p) p = here.m(p);
            drawn.push_back({ std::move(*path), kind });
        }
        if (!root) return out.why = "not an SVG file", out;
        if (!open.empty()) return out.why = "<" + open.back() + "> never closes", out;
        if (std::ranges::none_of(drawn, [](const Drawn& d) { return d.kind == PackPartKind::Body; })) return out.why = "no body (nothing filled white)", out;

        // fitted into the 100 x 100 box, centred, as the built-in charges are
        // the box round what is drawn: points along each curve, not its control points, which lie outside it
        double     x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
        const auto grow = [&](Pt p) { x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y); };
        for (const auto& d : drawn) {
            Pt cur;
            for (const auto& s : d.path) {
                if (s.op == 'C') {
                    for (int t8 = 1; t8 <= 16; ++t8) {
                        const double t = t8 / 16.0, u = 1 - t;
                        grow({ u * u * u * cur.x + 3 * u * u * t * s.p[0].x + 3 * u * t * t * s.p[1].x + t * t * t * s.p[2].x,
                               u * u * u * cur.y + 3 * u * u * t * s.p[0].y + 3 * u * t * t * s.p[1].y + t * t * t * s.p[2].y });
                    }
                    cur = s.p[2];
                } else if (s.op != 'Z') {
                    grow(s.p[0]);
                    cur = s.p[0];
                }
            }
        }
        const double size = std::max(x1 - x0, y1 - y0);
        if (!(size > 1e-6)) return out.why = "nothing to draw (no size)", out;
        const double k = 94 / size, ox = 50 - (x0 + x1) / 2 * k, oy = 50 - (y0 + y1) / 2 * k;
        for (const auto& d : drawn) {
            std::string text;
            for (const auto& s : d.path) {
                text += s.op;
                const int n = s.op == 'C' ? 3 : s.op == 'Z' ? 0 : 1;
                for (int j = 0; j < n; ++j) text += (j ? " " : "") + N(ox + s.p[j].x * k) + " " + N(oy + s.p[j].y * k);
            }
            out.parts.push_back({ d.kind, std::move(text) });
        }
        return out;
    }

    std::string PackSlug(std::string_view a_name)
    {
        std::string out;
        bool        gap = false;
        for (const char c : a_name) {
            const auto u = static_cast<unsigned char>(c);
            if (std::isalnum(u) && u < 128) {
                if (gap && !out.empty()) out += '-';
                out += static_cast<char>(std::tolower(u));
                gap = false;
            } else {
                gap = true;
            }
            if (out.size() >= PackLimits::kMaxName) break;
        }
        while (!out.empty() && out.back() == '-') out.pop_back();
        return out;
    }

    std::string PackCharge::Label(std::string_view a_language) const
    {
        if (const auto it = labels.find(std::string(a_language)); it != labels.end() && !it->second.empty()) return it->second;
        if (const auto it = labels.find("en"); it != labels.end() && !it->second.empty()) return it->second;
        return english;
    }

    PackRegistry& PackRegistry::Global()
    {
        static PackRegistry registry;
        return registry;
    }

    void PackRegistry::Add(PackCharge a_charge)
    {
        const auto      id = a_charge.Id();
        std::lock_guard lock(_lock);
        _charges[id] = std::make_shared<const PackCharge>(std::move(a_charge));
    }

    void PackRegistry::Clear()
    {
        std::lock_guard lock(_lock);
        _charges.clear();
    }

    std::shared_ptr<const PackCharge> PackRegistry::Find(std::string_view a_id) const
    {
        std::lock_guard lock(_lock);
        const auto      it = _charges.find(a_id);
        return it == _charges.end() ? nullptr : it->second;
    }

    std::vector<std::shared_ptr<const PackCharge>> PackRegistry::All() const
    {
        std::lock_guard                                lock(_lock);
        std::vector<std::shared_ptr<const PackCharge>> out;
        for (const auto& [id, c] : _charges) out.push_back(c);
        return out;
    }

    void ApplyPackNames(std::vector<PackCharge>& a_charges, std::string_view a_json)
    {
        const auto v = json::Parse(a_json);
        if (!v || !v->IsObject()) return;
        const auto& names = (*v)["names"];
        if (!names.IsObject()) return;
        for (auto& c : a_charges) {
            const auto& one = names[c.name];
            if (!one.IsObject()) continue;
            for (const auto* code : { "en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko" }) {
                const auto& text = one[code];
                if (!text.IsString() || text.AsString().empty()) continue;
                c.labels[code] = Utf8Prefix(text.AsString(), 48);  // DHR-89: whole characters
            }
            // the blazon is English: its words from the English name, as plain lower-case letters and spaces
            if (const auto it = c.labels.find("en"); it != c.labels.end()) {
                std::string words;
                for (const char ch : it->second) {
                    const auto u = static_cast<unsigned char>(ch);
                    if (std::isalpha(u) && u < 128) words += static_cast<char>(std::tolower(u));
                    else if (ch == ' ' && !words.empty() && words.back() != ' ') words += ' ';
                }
                while (!words.empty() && words.back() == ' ') words.pop_back();
                if (!words.empty()) c.english = words;
            }
        }
    }
}
