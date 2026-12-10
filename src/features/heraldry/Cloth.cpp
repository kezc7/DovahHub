#include "pch.h"
#include "Plugin.h"

#include "Cloth.h"

#include <bit>

namespace dovah::Cloth
{
    namespace
    {
        using Slot = RE::BSTextureSet::Texture;
        constexpr std::string_view kOwnProperty = "DovahHeraldryOwn";  // a shader property this shape no longer shares

        // the shape we're after: named so, or the root itself when the root is a shape (DHR-55: a worn mesh of one shape,
        // attached under the armor addon's name). An actor's or a reference's 3D is a node, so that never widens a search
        // there.
        bool Named(RE::BSGeometry* a_geometry, RE::NiAVObject* a_root, std::string_view a_shape)
        {
            return a_geometry && (std::string_view(a_geometry->name.c_str()) == a_shape || a_geometry == a_root);
        }

        // what a slot holds, for the log when a worn shape isn't found: the attached object's name and its shapes'
        std::string Holds(RE::NiAVObject* a_part)
        {
            if (!a_part) return "nothing attached in its slot";
            std::string shapes;
            int         n = 0;
            RE::BSVisit::TraverseScenegraphGeometries(a_part, [&](RE::BSGeometry* a_geometry) {
                if (++n <= 4) shapes += std::format("{}\"{}\"", shapes.empty() ? "" : ", ", a_geometry->name.c_str());
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return std::format("its slot holds \"{}\" with {} shape{}{}{}", a_part->name.c_str(), n, n == 1 ? "" : "s", shapes.empty() ? "" : ": ",
                shapes);
        }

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

    std::string_view Dress(RE::NiAVObject* a_root, std::string_view a_shape, const std::string& a_path, std::string* a_matched)
    {
        if (!a_root) return "its 3D isn't loaded yet";
        std::string_view result = "no such shape in its mesh";
        bool             any = false;
        bool             changed = false;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
            if (!Named(a_geometry, a_root, a_shape)) return RE::BSVisit::BSVisitControl::kContinue;
            if (a_matched && a_matched->empty()) *a_matched = a_geometry->name.c_str();
            // DHUB-215: CommonLibSSE-NG 8b032fa names the effect property slot (0x08) shaderProperty; b93280e had properties[kEffect]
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

    RE::NiAVObject* Worn(RE::Actor* a_actor, bool a_firstPerson, RE::BGSBipedObjectForm::BipedObjectSlot a_slot)
    {
        if (!a_actor) return nullptr;
        const auto bits = static_cast<std::uint32_t>(std::to_underlying(a_slot));
        if (bits == 0) return nullptr;
        const auto index = static_cast<std::uint32_t>(std::countr_zero(bits));
        if (index >= RE::BIPED_OBJECTS::kTotal) return nullptr;
        const auto& biped = a_actor->GetBiped(a_firstPerson);
        return biped ? biped->objects[index].partClone.get() : nullptr;
    }

    std::string DressWorn(RE::Actor* a_actor, bool a_firstPerson, RE::BGSBipedObjectForm::BipedObjectSlot a_slot, std::string_view a_shape,
        const std::string& a_path, std::string* a_found)
    {
        if (!a_actor) return "no actor";
        std::string name;
        const auto  byName = Dress(a_actor->Get3D(a_firstPerson), a_shape, a_path, &name);
        if (byName != "no such shape in its mesh") {
            if (a_found && !name.empty()) *a_found = std::format("\"{}\" by name", name);
            return std::string(byName);
        }
        auto* part = Worn(a_actor, a_firstPerson, a_slot);
        const auto inSlot = part ? Dress(part, a_shape, a_path, &name) : std::string_view("no such shape in its mesh");
        if (inSlot != "no such shape in its mesh") {
            if (a_found && !name.empty()) *a_found = std::format("\"{}\" in its slot", name);
            return std::string(inSlot);
        }
        return std::format("no such shape in its mesh; {}", Holds(part));
    }

    std::string DiffuseWorn(RE::Actor* a_actor, bool a_firstPerson, RE::BGSBipedObjectForm::BipedObjectSlot a_slot, std::string_view a_shape,
        std::string* a_found)
    {
        if (!a_actor) return {};
        std::string name;
        auto        byName = Diffuse(a_actor->Get3D(a_firstPerson), a_shape, &name);
        if (!byName.empty()) {
            if (a_found) *a_found = std::format("\"{}\" by name", name);
            return byName;
        }
        name.clear();
        auto inSlot = Diffuse(Worn(a_actor, a_firstPerson, a_slot), a_shape, &name);
        if (a_found && !inSlot.empty()) *a_found = std::format("\"{}\" in its slot", name);
        return inSlot;
    }

    std::string Sway(RE::TESObjectREFR* a_ref)
    {
        auto* root = a_ref ? a_ref->Get3D() : nullptr;
        if (!root) return "its 3D isn't loaded yet";
        auto* controllers = root->GetControllers();
        auto* manager = controllers ? controllers->AsNiControllerManager() : nullptr;
        if (!manager) return "its mesh has no sway (an older or replaced mesh)";
        const auto* cell = a_ref->GetParentCell();
        const bool  inside = cell && cell->IsInteriorCell();
        auto*       wanted = manager->GetSequenceByName(inside ? "IndoorIdle" : "SpecialIdle");
        auto*       other = manager->GetSequenceByName(inside ? "SpecialIdle" : "IndoorIdle");
        if (!wanted) return "its mesh has no sway sequence for here";
        if (wanted->Animating()) return "already";
        // from whichever is playing (it moved between indoors and out, or a load left the other running), else from itself
        a_ref->PlayAnimation(manager, wanted, other && other->Animating() ? other : wanted);
        return inside ? "sways a little, as cloth does indoors" : "sways in the breeze";
    }

    std::string Diffuse(RE::NiAVObject* a_root, std::string_view a_shape, std::string* a_matched)
    {
        std::string out;
        if (!a_root) return out;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
            if (!Named(a_geometry, a_root, a_shape)) return RE::BSVisit::BSVisitControl::kContinue;
            auto* shader = netimmerse_cast<RE::BSLightingShaderProperty*>(a_geometry->GetGeometryRuntimeData().shaderProperty.get());
            auto* material = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            const char* path = material && material->textureSet ? material->textureSet->GetTexturePath(Slot::kDiffuse) : nullptr;
            if (path) out = path;
            if (a_matched) *a_matched = a_geometry->name.c_str();
            return RE::BSVisit::BSVisitControl::kStop;
        });
        return out;
    }
}
