#pragma once

#include <cstdint>

namespace RE
{
    class NiAVObject;
    class NiNode;
}

namespace DovahHub
{
    // Returns how many skins or bone arrays the copy still shares with the live actor (left as
    // they are): a copy that shares any still reads the live scene and must not outlive it.
    int RebindBodySkin(RE::NiAVObject* a_live, RE::NiNode* a_copy, std::uint32_t a_formId);
}
