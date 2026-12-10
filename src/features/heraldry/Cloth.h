#pragma once

#include <string>
#include <string_view>

// Putting the player's texture on one of our meshes: the named shape gets its own copy of its material with the new
// diffuse, the way DovahStable dresses its horses (src/plugin/CoatService.cpp there). The material and texture set
// are shared with every copy of the mesh, so they are never edited. The shape first gets a shader property of its own
// (DHR-41), so two wearers or two banners from one model never change together. Used by the home banners (DHR-32), the
// standing banner (DHR-34), the shield (DHR-35) and the cape (DHR-36).
namespace dovah::Cloth
{
    // Game thread. "dressed", "already", or why not: every shape under a_root named a_shape gets a_path as its diffuse.
    // a_root itself counts when it is a shape, whatever its name (DHR-55: see DressWorn). a_matched, when given, gets
    // the name of the first shape it took.
    std::string_view Dress(RE::NiAVObject* a_root, std::string_view a_shape, const std::string& a_path, std::string* a_matched = nullptr);

    // Game thread. DHR-55: the 3D the game attached for what a_actor wears in a_slot, or null.
    RE::NiAVObject* Worn(RE::Actor* a_actor, bool a_firstPerson, RE::BGSBipedObjectForm::BipedObjectSlot a_slot);

    // Game thread. DHR-55: Dress, for what an actor wears in a_slot. The shape is looked for by name in the actor's 3D,
    // then in what the game attached in that slot: a worn mesh of one shape (the tabard) is attached as that shape,
    // under the armor addon's name, so its own name is gone. When neither finds it, the reason names what the slot holds.
    // a_found, when given, gets the shape it took and how, for the log: "TabardCloth" by name, or "..." in its slot.
    std::string DressWorn(RE::Actor* a_actor, bool a_firstPerson, RE::BGSBipedObjectForm::BipedObjectSlot a_slot, std::string_view a_shape,
        const std::string& a_path, std::string* a_found = nullptr);

    // Game thread. DHR-47: the diffuse the first shape under a_root named a_shape shows, as the game names it; "" when
    // there is no such shape or it has none
    std::string Diffuse(RE::NiAVObject* a_root, std::string_view a_shape, std::string* a_matched = nullptr);

    // Game thread. DHR-55: Diffuse, for what an actor wears in a_slot, found as DressWorn finds it
    std::string DiffuseWorn(RE::Actor* a_actor, bool a_firstPerson, RE::BGSBipedObjectForm::BipedObjectSlot a_slot, std::string_view a_shape,
        std::string* a_found = nullptr);

    // a path as the game compares them: lower case, backslashes
    std::string Lower(std::string_view a_text);

    // Game thread. DHR-82: a placed banner's cloth sways, as the game's moving flags do: its mesh carries looping
    // sequences on its own bones (tools/blender/banner_model.py), and this plays the one for where it hangs: a breeze
    // outdoors ("SpecialIdle"), air moving in a room indoors ("IndoorIdle", almost still). "already" when that one is
    // playing; otherwise what it did, or why not, for the log.
    std::string Sway(RE::TESObjectREFR* a_ref);
}
