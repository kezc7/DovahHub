// From DovahHeraldry (src/plugin/Cloth.cpp, DHR-41), same author and licence: a shape gets its own shader property
// and its own material copy before its diffuse changes, so two of our objects from one model never change together.
#include "pch.h"
#include "Plugin.h"

#include "Dress.h"

namespace keepsakes::dress
{
    namespace
    {
        using Slot = RE::BSTextureSet::Texture;
        constexpr std::string_view kOwnProperty = "DovahHubKeepsakesOwn";  // a shader property this shape no longer shares

        // The shape's own copy of its material with the new diffuse. DovahStable's SetDiffuse, the RaceMenu way.
        bool SetDiffuse(RE::BSGeometry* a_geometry, RE::BSLightingShaderProperty* a_shader, RE::BSLightingShaderMaterialBase* a_material, const std::string& a_path)
        {
            auto* copy = static_cast<RE::BSLightingShaderMaterialBase*>(a_material->Create());
            if (!copy) return false;
            copy->CopyMembers(a_material);
            copy->ClearTextures();
            RE::NiPointer<RE::BSShaderTextureSet> textures{ RE::BSShaderTextureSet::Create() };
            for (std::uint32_t i = 0; i < std::to_underlying(Slot::kTotal); ++i) {
                const auto slot = static_cast<Slot>(i);
                if (const char* path = a_material->textureSet ? a_material->textureSet->GetTexturePath(slot) : nullptr) textures->SetTexturePath(slot, path);
            }
            textures->SetTexturePath(Slot::kDiffuse, a_path.c_str());
            copy->OnLoadTextureSet(0, textures.get());
            a_shader->SetMaterial(copy, true);
            a_shader->SetupGeometry(a_geometry);
            a_shader->FinishSetupGeometry(a_geometry);
            copy->~BSLightingShaderMaterialBase();
            RE::free(copy);
            const auto* now = static_cast<RE::BSLightingShaderMaterialBase*>(a_shader->material);
            const char* applied = now && now->textureSet ? now->textureSet->GetTexturePath(Slot::kDiffuse) : nullptr;
            return applied && Lower(applied) == Lower(a_path);
        }
    }

    std::string Lower(std::string_view a_text)
    {
        std::string out(a_text);
        for (auto& c : out) c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    }

    std::string_view Dress(RE::NiAVObject* a_root, std::string_view a_shape, const std::string& a_path)
    {
        if (!a_root) return "its 3D isn't loaded yet";
        std::string_view result = "no such shape in its mesh";
        bool             any = false;
        bool             changed = false;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
            if (!a_geometry || std::string_view(a_geometry->name.c_str()) != a_shape) return RE::BSVisit::BSVisitControl::kContinue;
            // DHUB-217: CommonLibSSE-NG 8b032fa names the effect property slot (0x08) shaderProperty; b93280e had
            // properties[kEffect] (as Heraldry's Cloth.cpp, DHUB-215)
            auto& shaderProperty = a_geometry->GetGeometryRuntimeData().shaderProperty;
            auto* shader = netimmerse_cast<RE::BSLightingShaderProperty*>(shaderProperty.get());
            auto* material = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            if (!material) {
                result = "its shape has no lighting material";
                return RE::BSVisit::BSVisitControl::kStop;
            }
            // DHR-41: this shape gets a shader property of its own before its material is changed. Two people wearing the
            // same shield, or two banners, may come from one model; were their shapes to share a property, dressing one
            // would dress the other. Done once per shape: the copy is named, and kept with the shape's 3D.
            if (std::string_view(shader->name.c_str()) != kOwnProperty) {
                RE::NiPointer<RE::NiObject> copy;
                shader->CreateDeepCopy(copy);
                if (auto* own = netimmerse_cast<RE::BSLightingShaderProperty*>(copy.get())) {
                    own->name = kOwnProperty;
                    shaderProperty = RE::NiPointer<RE::BSShaderProperty>(own);
                    own->SetupGeometry(a_geometry);
                    own->FinishSetupGeometry(a_geometry);
                    shader = own;
                    material = static_cast<RE::BSLightingShaderMaterialBase*>(own->material);
                    if (!material) {
                        result = "its own shader copy has no material";
                        return RE::BSVisit::BSVisitControl::kStop;
                    }
                }
            }
            any = true;
            const char* now = material->textureSet ? material->textureSet->GetTexturePath(Slot::kDiffuse) : nullptr;
            if (now && Lower(now) == Lower(a_path)) return RE::BSVisit::BSVisitControl::kContinue;
            if (!SetDiffuse(a_geometry, shader, material, a_path)) {
                result = "the material copy failed";
                any = false;
                return RE::BSVisit::BSVisitControl::kStop;
            }
            changed = true;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (!any) return result;
        return changed ? "dressed" : "already";
    }
}
