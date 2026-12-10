#pragma once
// DHUB-217: the suite's BC3 encoder is one copy for DovahHub's features, in src/features/shared/texture
// (the same code Keepsakes had, in dovah::texture). Keepsakes' code keeps its own names for it.
#include "shared/texture/Dds.h"

namespace keepsakes::texture
{
    using dovah::texture::DecodeDds;
    using dovah::texture::EncodeDdsBC3;
    using dovah::texture::DecodeBC1Block;
    using dovah::texture::DecodeBC3Block;
    using dovah::texture::EncodeBC3Block;
}
