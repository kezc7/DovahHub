// Copied from DovahStable (src/core/coat/Image.cpp at d0b6ffa): MipChain, without its alpha-coverage option.
// Keep the two in step; a fix there belongs here too.
// DHUB-217: one copy for DovahHub's features (Heraldry's arms and Keepsakes' pictures), built as texture-shared.
#include "shared/texture/Image.h"

#include <algorithm>

namespace dovah::texture
{
    std::vector<Image> MipChain(const Image& a_top)
    {
        std::vector<Image> mips{ a_top };
        while (mips.back().width > 1 || mips.back().height > 1) {
            const Image& src = mips.back();
            Image        dst(std::max(1, src.width / 2), std::max(1, src.height / 2));
            for (int y = 0; y < dst.height; ++y) {
                for (int x = 0; x < dst.width; ++x) {
                    const int x0 = std::min(x * 2, src.width - 1), x1 = std::min(x * 2 + 1, src.width - 1);
                    const int y0 = std::min(y * 2, src.height - 1), y1 = std::min(y * 2 + 1, src.height - 1);
                    for (int c = 0; c < 4; ++c) {
                        const int sum = src.At(x0, y0)[c] + src.At(x1, y0)[c] + src.At(x0, y1)[c] + src.At(x1, y1)[c];
                        dst.At(x, y)[c] = static_cast<std::uint8_t>((sum + 2) / 4);
                    }
                }
            }
            mips.push_back(std::move(dst));
        }
        return mips;
    }
}
