#pragma once

#include <cstdint>
#include <vector>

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

    // DHUB-228: why letting a body copy go crashed in 0.95.2 (PreviewLifetime.h): Clone() can leave a copied skin
    // holding the live actor's own arrays (bones, bone transforms, bone matrices) and a copied flattened bone tree its
    // live entries, and the copy's teardown freed them while the actor still owned them. What a copy shares is
    // recorded when it is made; before its last reference goes, those pointers are cleared in the copy, so it frees
    // only what is its own. Skins the copy shares whole with the actor (reference counted) are left alone.
    struct SharedStorage
    {
        std::vector<const void*> skins;   // skin instances the copy shares whole with the live actor
        std::vector<const void*> arrays;  // storage the live actor owns that the copy's own skins or trees point at
        bool recorded = false;
    };
    SharedStorage RecordSharedStorage(RE::NiAVObject* a_live, RE::NiNode* a_copy);
    // Clears every recorded pointer still in the copy; returns how many were cleared.
    int ForgetSharedStorage(RE::NiNode* a_copy, const SharedStorage& a_shared);
}
