#pragma once

#include <string>
#include <string_view>

// Putting a texture on one of our placed objects (DKS-4): the named shape (PosterFace, PlaqueFace) gets its own copy
// of its material with the new diffuse. The material and texture set are shared with every copy of the mesh, so they
// are never edited. The shape first gets a shader property of its own (DovahHeraldry's DHR-41 rule), so two posters or
// two plaques from one model never change together. From DovahHeraldry's src/plugin/Cloth.h.
namespace keepsakes::dress
{
    // Game thread. "dressed", "already", or why not: every shape under a_root named a_shape gets a_path as its diffuse.
    std::string_view Dress(RE::NiAVObject* a_root, std::string_view a_shape, const std::string& a_path);

    // a path as the game compares them: lower case, backslashes
    std::string Lower(std::string_view a_text);
}
