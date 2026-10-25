#pragma once

#include "RE/N/NiSmartPointer.h"

namespace RE
{
    class Actor;
    class NiNode;
}

namespace DovahHub
{
    RE::NiPointer<RE::NiNode> LoadCreaturePreview(RE::Actor* a_actor);
}
