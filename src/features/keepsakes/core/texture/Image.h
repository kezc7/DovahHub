#pragma once
// DHUB-217: the suite's image and its mip chain is one copy for DovahHub's features, in src/features/shared/texture
// (the same code Keepsakes had, in dovah::texture). Keepsakes' code keeps its own names for it.
#include "shared/texture/Image.h"

namespace keepsakes::texture
{
    using dovah::texture::Image;
    using dovah::texture::ToByte;
    using dovah::texture::MipChain;
}
