#pragma once

#include <cstdint>

namespace RE
{
    class NiAVObject;
    class NiNode;
}

namespace DovahHub
{
    void RebindBodySkin(RE::NiAVObject* a_live, RE::NiNode* a_copy, std::uint32_t a_formId);
}
