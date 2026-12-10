// Copied from DovahStable (src/core/coat/Dds.cpp at d0b6ffa): the suite's shared BC3 encoder (docs/DESIGN.md §13).
// Keep the two in step; a fix there belongs here too.
// DHUB-217: one copy for DovahHub's features (Heraldry's arms and Keepsakes' pictures), built as texture-shared.
#include "shared/texture/Dds.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace dovah::texture
{
    namespace
    {
        constexpr std::uint32_t FourCC(char a, char b, char c, char d)
        {
            return static_cast<std::uint32_t>(a) | (static_cast<std::uint32_t>(b) << 8) | (static_cast<std::uint32_t>(c) << 16) | (static_cast<std::uint32_t>(d) << 24);
        }

        std::uint32_t U32(const std::uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24); }
        std::uint16_t U16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }

        void Expand565(std::uint16_t c, int out[3])
        {
            const int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
            out[0] = (r << 3) | (r >> 2);
            out[1] = (g << 2) | (g >> 4);
            out[2] = (b << 3) | (b >> 2);
        }

        std::uint16_t Pack565(const double c[3])
        {
            const int r = std::clamp(static_cast<int>(std::lround(c[0] * 31.0 / 255.0)), 0, 31);
            const int g = std::clamp(static_cast<int>(std::lround(c[1] * 63.0 / 255.0)), 0, 63);
            const int b = std::clamp(static_cast<int>(std::lround(c[2] * 31.0 / 255.0)), 0, 31);
            return static_cast<std::uint16_t>((r << 11) | (g << 5) | b);
        }

        void DecodeBC4Alpha(const std::uint8_t* a_block, std::uint8_t a_out[16][4])
        {
            const int a0 = a_block[0], a1 = a_block[1];
            int       pal[8]{ a0, a1 };
            if (a0 > a1) {
                for (int i = 1; i < 7; ++i) pal[i + 1] = ((7 - i) * a0 + i * a1 + 3) / 7;
            } else {
                for (int i = 1; i < 5; ++i) pal[i + 1] = ((5 - i) * a0 + i * a1 + 2) / 5;
                pal[6] = 0;
                pal[7] = 255;
            }
            std::uint64_t bits = 0;
            for (int i = 0; i < 6; ++i) bits |= static_cast<std::uint64_t>(a_block[2 + i]) << (8 * i);
            for (int i = 0; i < 16; ++i) a_out[i][3] = static_cast<std::uint8_t>(pal[(bits >> (3 * i)) & 7]);
        }

        void EncodeBC4Alpha(const std::uint8_t a_in[16][4], std::uint8_t* a_block)
        {
            int lo = 255, hi = 0;
            for (int i = 0; i < 16; ++i) {
                lo = std::min<int>(lo, a_in[i][3]);
                hi = std::max<int>(hi, a_in[i][3]);
            }
            a_block[0] = static_cast<std::uint8_t>(hi);
            a_block[1] = static_cast<std::uint8_t>(lo);
            int pal[8]{ hi, lo };
            for (int i = 1; i < 7; ++i) pal[i + 1] = ((7 - i) * hi + i * lo + 3) / 7;
            std::uint64_t bits = 0;
            if (hi != lo) {
                for (int i = 0; i < 16; ++i) {
                    int best = 0, bestD = 1 << 30;
                    for (int k = 0; k < 8; ++k) {
                        const int d = std::abs(pal[k] - a_in[i][3]);
                        if (d < bestD) bestD = d, best = k;
                    }
                    bits |= static_cast<std::uint64_t>(best) << (3 * i);
                }
            }
            for (int i = 0; i < 6; ++i) a_block[2 + i] = static_cast<std::uint8_t>(bits >> (8 * i));
        }

        void EncodeBC1Color(const std::uint8_t a_in[16][4], std::uint8_t* a_block)
        {
            // principal axis through the block's colours, endpoints at the extreme projections
            double mean[3]{};
            for (int i = 0; i < 16; ++i)
                for (int c = 0; c < 3; ++c) mean[c] += a_in[i][c] / 16.0;
            double cov[6]{};
            for (int i = 0; i < 16; ++i) {
                const double d[3]{ a_in[i][0] - mean[0], a_in[i][1] - mean[1], a_in[i][2] - mean[2] };
                cov[0] += d[0] * d[0], cov[1] += d[0] * d[1], cov[2] += d[0] * d[2];
                cov[3] += d[1] * d[1], cov[4] += d[1] * d[2], cov[5] += d[2] * d[2];
            }
            double axis[3]{ 0.577, 0.577, 0.577 };
            for (int it = 0; it < 8; ++it) {
                const double v[3]{ cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2], cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2],
                    cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2] };
                const double len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                if (len < 1e-9) break;
                for (int c = 0; c < 3; ++c) axis[c] = v[c] / len;
            }
            double tMin = 1e30, tMax = -1e30;
            for (int i = 0; i < 16; ++i) {
                const double t = (a_in[i][0] - mean[0]) * axis[0] + (a_in[i][1] - mean[1]) * axis[1] + (a_in[i][2] - mean[2]) * axis[2];
                tMin = std::min(tMin, t);
                tMax = std::max(tMax, t);
            }
            double e0[3], e1[3];
            for (int c = 0; c < 3; ++c) {
                e0[c] = std::clamp(mean[c] + axis[c] * tMax, 0.0, 255.0);
                e1[c] = std::clamp(mean[c] + axis[c] * tMin, 0.0, 255.0);
            }
            std::uint16_t c0 = Pack565(e0), c1 = Pack565(e1);
            if (c0 < c1) std::swap(c0, c1);
            std::uint32_t idx = 0;
            if (c0 != c1) {
                int p0[3], p1[3];
                Expand565(c0, p0);
                Expand565(c1, p1);
                int pal[4][3];
                for (int c = 0; c < 3; ++c) {
                    pal[0][c] = p0[c];
                    pal[1][c] = p1[c];
                    pal[2][c] = (2 * p0[c] + p1[c]) / 3;
                    pal[3][c] = (p0[c] + 2 * p1[c]) / 3;
                }
                for (int i = 0; i < 16; ++i) {
                    int best = 0, bestD = 1 << 30;
                    for (int k = 0; k < 4; ++k) {
                        const int dr = pal[k][0] - a_in[i][0], dg = pal[k][1] - a_in[i][1], db = pal[k][2] - a_in[i][2];
                        const int d = dr * dr + dg * dg + db * db;
                        if (d < bestD) bestD = d, best = k;
                    }
                    idx |= static_cast<std::uint32_t>(best) << (2 * i);
                }
            }
            a_block[0] = static_cast<std::uint8_t>(c0), a_block[1] = static_cast<std::uint8_t>(c0 >> 8);
            a_block[2] = static_cast<std::uint8_t>(c1), a_block[3] = static_cast<std::uint8_t>(c1 >> 8);
            for (int i = 0; i < 4; ++i) a_block[4 + i] = static_cast<std::uint8_t>(idx >> (8 * i));
        }
    }

    void DecodeBC1Block(const std::uint8_t* a_block, std::uint8_t a_out[16][4], bool a_forceFourColor)
    {
        const std::uint16_t c0 = U16(a_block), c1 = U16(a_block + 2);
        int pal[4][4];
        int p0[3], p1[3];
        Expand565(c0, p0);
        Expand565(c1, p1);
        for (int c = 0; c < 3; ++c) {
            pal[0][c] = p0[c];
            pal[1][c] = p1[c];
            if (c0 > c1 || a_forceFourColor) {
                pal[2][c] = (2 * p0[c] + p1[c]) / 3;
                pal[3][c] = (p0[c] + 2 * p1[c]) / 3;
            } else {
                pal[2][c] = (p0[c] + p1[c]) / 2;
                pal[3][c] = 0;
            }
        }
        pal[0][3] = pal[1][3] = pal[2][3] = 255;
        pal[3][3] = (c0 > c1 || a_forceFourColor) ? 255 : 0;
        const std::uint32_t idx = U32(a_block + 4);
        for (int i = 0; i < 16; ++i) {
            const int k = (idx >> (2 * i)) & 3;
            for (int c = 0; c < 4; ++c) a_out[i][c] = static_cast<std::uint8_t>(pal[k][c]);
        }
    }

    void DecodeBC3Block(const std::uint8_t* a_block, std::uint8_t a_out[16][4])
    {
        DecodeBC1Block(a_block + 8, a_out, true);
        DecodeBC4Alpha(a_block, a_out);
    }

    void EncodeBC3Block(const std::uint8_t a_in[16][4], std::uint8_t* a_block)
    {
        EncodeBC4Alpha(a_in, a_block);
        EncodeBC1Color(a_in, a_block + 8);
    }

    std::optional<Image> DecodeDds(std::span<const std::uint8_t> a_bytes, std::string* a_error)
    {
        auto fail = [&](std::string a_msg) -> std::optional<Image> {
            if (a_error) *a_error = std::move(a_msg);
            return std::nullopt;
        };
        if (a_bytes.size() < 128 || U32(a_bytes.data()) != FourCC('D', 'D', 'S', ' ')) return fail("not a DDS file");
        const auto* h = a_bytes.data() + 4;
        const int   height = static_cast<int>(U32(h + 8)), width = static_cast<int>(U32(h + 12));
        if (width <= 0 || height <= 0 || width > 16384 || height > 16384) return fail("bad DDS size");
        const auto* pf = h + 72;
        const std::uint32_t pfFlags = U32(pf + 4), fourcc = U32(pf + 8);
        std::size_t offset = 128;

        enum class Kind { BC1, BC2, BC3, RGBA, BGRA, Unsupported } kind = Kind::Unsupported;
        if (pfFlags & 0x4) {
            if (fourcc == FourCC('D', 'X', 'T', '1')) kind = Kind::BC1;
            else if (fourcc == FourCC('D', 'X', 'T', '3')) kind = Kind::BC2;
            else if (fourcc == FourCC('D', 'X', 'T', '5')) kind = Kind::BC3;
            else if (fourcc == FourCC('D', 'X', '1', '0')) {
                if (a_bytes.size() < 148) return fail("truncated DX10 header");
                const std::uint32_t dxgi = U32(a_bytes.data() + 128);
                offset = 148;
                switch (dxgi) {
                case 71: case 72: kind = Kind::BC1; break;
                case 74: case 75: kind = Kind::BC2; break;
                case 77: case 78: kind = Kind::BC3; break;
                case 28: case 29: kind = Kind::RGBA; break;
                case 87: case 91: kind = Kind::BGRA; break;
                default: return fail(std::format("DXGI format {} is not supported", dxgi));
                }
            } else {
                return fail("unsupported DDS FourCC");
            }
        } else if ((pfFlags & 0x40) && U32(pf + 12) == 32) {
            kind = U32(pf + 16) == 0x000000FF ? Kind::RGBA : Kind::BGRA;
        }
        if (kind == Kind::Unsupported) return fail("unsupported DDS pixel format");

        Image img(width, height);
        const auto* data = a_bytes.data() + offset;
        const auto  avail = a_bytes.size() - offset;
        if (kind == Kind::RGBA || kind == Kind::BGRA) {
            if (avail < img.Pixels() * 4) return fail("truncated DDS data");
            for (std::size_t i = 0; i < img.Pixels(); ++i) {
                const auto* s = data + i * 4;
                auto*       d = img.rgba.data() + i * 4;
                d[0] = kind == Kind::RGBA ? s[0] : s[2];
                d[1] = s[1];
                d[2] = kind == Kind::RGBA ? s[2] : s[0];
                d[3] = s[3];
            }
            return img;
        }
        const int  bw = (width + 3) / 4, bh = (height + 3) / 4;
        const int  blockSize = kind == Kind::BC1 ? 8 : 16;
        if (avail < static_cast<std::size_t>(bw) * bh * blockSize) return fail("truncated DDS data");
        std::uint8_t px[16][4];
        for (int by = 0; by < bh; ++by) {
            for (int bx = 0; bx < bw; ++bx) {
                const auto* blk = data + (static_cast<std::size_t>(by) * bw + bx) * blockSize;
                if (kind == Kind::BC1) {
                    DecodeBC1Block(blk, px, false);
                } else if (kind == Kind::BC3) {
                    DecodeBC3Block(blk, px);
                } else {
                    DecodeBC1Block(blk + 8, px, true);
                    for (int i = 0; i < 16; ++i) {
                        const int a4 = (blk[i / 2] >> ((i % 2) * 4)) & 15;
                        px[i][3] = static_cast<std::uint8_t>(a4 * 17);
                    }
                }
                for (int i = 0; i < 16; ++i) {
                    const int x = bx * 4 + i % 4, y = by * 4 + i / 4;
                    if (x < width && y < height) std::memcpy(img.At(x, y), px[i], 4);
                }
            }
        }
        return img;
    }

    std::vector<std::uint8_t> EncodeDdsBC3(const std::vector<Image>& a_mips)
    {
        std::vector<std::uint8_t> out;
        if (a_mips.empty()) return out;
        const auto& top = a_mips.front();
        auto put32 = [&](std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
        };
        put32(FourCC('D', 'D', 'S', ' '));
        put32(124);
        put32(0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000);  // caps, height, width, pixelformat, mipmapcount, linearsize
        put32(static_cast<std::uint32_t>(top.height));
        put32(static_cast<std::uint32_t>(top.width));
        put32(static_cast<std::uint32_t>(((top.width + 3) / 4) * ((top.height + 3) / 4) * 16));
        put32(0);
        put32(static_cast<std::uint32_t>(a_mips.size()));
        for (int i = 0; i < 11; ++i) put32(0);
        put32(32);
        put32(0x4);
        put32(FourCC('D', 'X', 'T', '5'));
        for (int i = 0; i < 5; ++i) put32(0);
        put32(0x1000 | 0x8 | 0x400000);  // texture, complex, mipmap
        for (int i = 0; i < 4; ++i) put32(0);

        std::uint8_t px[16][4];
        std::uint8_t blk[16];
        for (const auto& mip : a_mips) {
            const int bw = (mip.width + 3) / 4, bh = (mip.height + 3) / 4;
            for (int by = 0; by < bh; ++by) {
                for (int bx = 0; bx < bw; ++bx) {
                    for (int i = 0; i < 16; ++i) {
                        const int x = std::min(bx * 4 + i % 4, mip.width - 1), y = std::min(by * 4 + i / 4, mip.height - 1);
                        std::memcpy(px[i], mip.At(x, y), 4);
                    }
                    EncodeBC3Block(px, blk);
                    out.insert(out.end(), blk, blk + 16);
                }
            }
        }
        return out;
    }
}
