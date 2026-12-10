#include "core/heraldry/Drawn.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <utility>

namespace dovah::heraldry
{
    bool DrawnCell(std::span<const std::uint8_t> a_bits, int a_x, int a_y)
    {
        if (a_bits.size() != kDrawnBytes || a_x < 0 || a_y < 0 || a_x >= kDrawnSide || a_y >= kDrawnSide) return false;
        const int n = a_y * kDrawnSide + a_x;
        return (a_bits[static_cast<std::size_t>(n / 8)] >> (7 - n % 8)) & 1;
    }

    void SetDrawnCell(std::vector<std::uint8_t>& a_bits, int a_x, int a_y, bool a_on)
    {
        a_bits.resize(kDrawnBytes);
        if (a_x < 0 || a_y < 0 || a_x >= kDrawnSide || a_y >= kDrawnSide) return;
        const int  n = a_y * kDrawnSide + a_x;
        auto&      byte = a_bits[static_cast<std::size_t>(n / 8)];
        const auto bit = static_cast<std::uint8_t>(1u << (7 - n % 8));
        byte = static_cast<std::uint8_t>(a_on ? (byte | bit) : (byte & ~bit));
    }

    bool DrawnValid(std::span<const std::uint8_t> a_bits)
    {
        return a_bits.size() == kDrawnBytes && std::ranges::any_of(a_bits, [](std::uint8_t b) { return b != 0; });
    }

    namespace
    {
        struct Pt
        {
            int  x, y;
            auto operator<=>(const Pt&) const = default;
        };

        std::string F(double a_v)
        {
            const double r = std::round(a_v * 10) / 10;
            auto         s = std::format("{:.1f}", r);
            if (s.ends_with(".0")) s.resize(s.size() - 2);
            return s == "-0" ? "0" : s;
        }
    }

    std::string TraceDrawn(std::span<const std::uint8_t> a_bits)
    {
        if (!DrawnValid(a_bits)) return {};
        // every edge between a drawn cell and an empty one (or the grid's edge), directed so the drawn cell is on its
        // right: clockwise round a shape, the other way round a hole
        std::multimap<Pt, Pt> edges;
        int                   x0 = kDrawnSide, y0 = kDrawnSide, x1 = 0, y1 = 0;
        for (int y = 0; y < kDrawnSide; ++y)
            for (int x = 0; x < kDrawnSide; ++x) {
                if (!DrawnCell(a_bits, x, y)) continue;
                x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x + 1), y1 = std::max(y1, y + 1);
                if (!DrawnCell(a_bits, x, y - 1)) edges.emplace(Pt{ x, y }, Pt{ x + 1, y });
                if (!DrawnCell(a_bits, x + 1, y)) edges.emplace(Pt{ x + 1, y }, Pt{ x + 1, y + 1 });
                if (!DrawnCell(a_bits, x, y + 1)) edges.emplace(Pt{ x + 1, y + 1 }, Pt{ x, y + 1 });
                if (!DrawnCell(a_bits, x - 1, y)) edges.emplace(Pt{ x, y + 1 }, Pt{ x, y });
            }
        // fitted into the box with a little margin, centred, square cells kept square
        const double span = std::max(x1 - x0, y1 - y0), k = 92.0 / span;
        const double ox = 50 - (x0 + x1) / 2.0 * k, oy = 50 - (y0 + y1) / 2.0 * k;

        std::string d;
        while (!edges.empty()) {
            // follow one loop; where two loops touch at a corner (cells meeting only diagonally), always turn right,
            // so the two shapes stay apart
            std::vector<Pt> loop;
            auto            it = edges.begin();
            const Pt        start = it->first;
            Pt              from = it->first, to = it->second;
            edges.erase(it);
            loop.push_back(from);
            while (!(to == start)) {
                loop.push_back(to);
                const Pt dir{ to.x - from.x, to.y - from.y };
                auto [lo, hi] = edges.equal_range(to);
                auto pick = lo;
                for (auto e = lo; e != hi; ++e) {
                    const Pt next{ e->second.x - to.x, e->second.y - to.y };
                    if (dir.x * next.y - dir.y * next.x > 0) pick = e;  // a right turn on screen, y down
                }
                if (pick == hi) break;  // never, for edges built as above
                from = to;
                to = pick->second;
                edges.erase(pick);
            }
            // only the corners: drop the points where the line goes straight on
            std::vector<Pt> corners;
            for (std::size_t i = 0; i < loop.size(); ++i) {
                const auto& a = loop[(i + loop.size() - 1) % loop.size()];
                const auto& b = loop[i];
                const auto& c = loop[(i + 1) % loop.size()];
                if ((b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x) != 0) corners.push_back(b);
            }
            if (corners.size() < 3) continue;
            // each corner rounded by at most half a cell along each of its edges: a long edge stays straight between
            // its corners, and a staircase of one-cell steps (every edge a cell long) smooths into a slope
            const auto X = [&](double a_v) { return F(ox + a_v * k); };
            const auto Y = [&](double a_v) { return F(oy + a_v * k); };
            const auto toward = [](const Pt& a_from, const Pt& a_to) {
                const double dx = a_to.x - a_from.x, dy = a_to.y - a_from.y, len = std::abs(dx) + std::abs(dy);  // edges run along the grid
                const double r = std::min(0.5, len / 2) / len;
                return std::pair{ a_from.x + dx * r, a_from.y + dy * r };
            };
            const auto n = corners.size();
            const auto at = [&](const std::pair<double, double>& a_p) { return X(a_p.first) + " " + Y(a_p.second); };
            std::string here = at(toward(corners[n - 1], corners[0]));
            d += "M" + here;
            for (std::size_t i = 0; i < n; ++i) {
                const auto& c = corners[i];
                const auto  in = at(toward(c, corners[(i + n - 1) % n]));
                const auto  out = at(toward(c, corners[(i + 1) % n]));
                if (in != here) d += "L" + in;
                d += "Q" + X(c.x) + " " + Y(c.y) + " " + out;
                here = out;
            }
            d += "Z";
        }
        return d;
    }

    std::string DrawnHex(std::span<const std::uint8_t> a_bits)
    {
        std::string out;
        for (const auto b : a_bits) out += std::format("{:02x}", b);
        return out;
    }

    namespace
    {
    std::optional<std::vector<std::uint8_t>> GridFromHex(std::string_view a_hex, std::size_t a_bytes)
    {
        if (a_hex.size() != a_bytes * 2) return std::nullopt;
        std::vector<std::uint8_t> out;
        out.reserve(a_bytes);
        const auto                digit = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        for (std::size_t i = 0; i < a_hex.size(); i += 2) {
            const int hi = digit(a_hex[i]), lo = digit(a_hex[i + 1]);
            if (hi < 0 || lo < 0) return std::nullopt;
            out.push_back(static_cast<std::uint8_t>(hi * 16 + lo));
        }
        return out;
    }

    unsigned PaintWord(std::span<const std::uint8_t> a_paint, int a_offset)
    {
        return a_paint[a_offset] | (a_paint[a_offset + 1] << 8) | (a_paint[a_offset + 2] << 16);
    }
    }

    std::optional<std::vector<std::uint8_t>> DrawnFromHex(std::string_view a_hex) { return GridFromHex(a_hex, kDrawnBytes); }
    std::optional<std::vector<std::uint8_t>> PaintFromHex(std::string_view a_hex) { return GridFromHex(a_hex, kPaintBytes); }

    int PaintCell(std::span<const std::uint8_t> a_paint, int a_cell)
    {
        return (PaintWord(a_paint, a_cell / 8 * 3) >> (a_cell % 8 * 3)) & 7;
    }

    void SetPaintCell(std::span<std::uint8_t> a_paint, int a_cell, int a_colour)
    {
        const int offset = a_cell / 8 * 3, shift = a_cell % 8 * 3;
        const unsigned word = (PaintWord(a_paint, offset) & ~(7u << shift)) | (static_cast<unsigned>(a_colour) << shift);
        for (int i = 0; i < 3; ++i) a_paint[offset + i] = static_cast<std::uint8_t>(word >> (i * 8));
    }
}
