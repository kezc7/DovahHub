#include "pch.h"
#include "CreaturePreview.h"
#include "ModulePreviews.h"

#include <algorithm>
#include <limits>
#include <string>
#include <unordered_set>
#include <vector>

namespace DovahHub
{
    namespace
    {
        // a_sharedLinks counts the copy's skin instances, and bones / boneWorldTransforms arrays, that are the database
        // model's own (a shallow clone). Such a copy must never be freed: its skin would free the model's arrays.
        RE::NiPointer<RE::NiNode> LoadCopy(const char* a_model, int* a_sharedLinks = nullptr)
        {
            if (!a_model || !*a_model) {
                return {};
            }
            std::string path(a_model);
            if (_strnicmp(path.c_str(), "meshes\\", 7) == 0 || _strnicmp(path.c_str(), "meshes/", 7) == 0) {
                path.erase(0, 7);
            }
            RE::BSResourceNiBinaryStream file("meshes\\" + path);
            if (!file.good()) {
                return {};
            }
            RE::NiPointer<RE::NiNode> loaded;
            RE::BSModelDB::DBTraits::ArgsType args{};
            RE::BSModelDB::Demand(path.c_str(), loaded, args);
            if (!loaded) {
                return {};
            }
            auto* copy = loaded->Clone();
            auto* node = copy ? copy->AsNode() : nullptr;
            if (!node) {
                return {};
            }
            RE::NiPointer<RE::NiNode> result(node);
            std::unordered_set<const RE::BSShaderProperty*> sourceShaders;
            RE::BSVisit::TraverseScenegraphGeometries(loaded.get(), [&](RE::BSGeometry* a_geometry) {
                sourceShaders.insert(a_geometry->GetGeometryRuntimeData().shaderProperty.get());
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            bool shared = false;
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geometry) {
                if (const auto* shader = a_geometry->GetGeometryRuntimeData().shaderProperty.get(); shader && sourceShaders.contains(shader)) {
                    shared = true;
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            if (shared) {
                logger::warn("DovahHub: creature model {} shares shader properties with the model database; preview skipped", path);
                return {};  // fade owners must only be changed on private properties
            }
            if (a_sharedLinks) {
                std::unordered_set<const void*> sourceSkins;
                RE::BSVisit::TraverseScenegraphGeometries(loaded.get(), [&](RE::BSGeometry* a_geometry) {
                    if (const auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get()) {
                        sourceSkins.insert(skin);
                        if (skin->bones) sourceSkins.insert(skin->bones);
                        if (skin->boneWorldTransforms) sourceSkins.insert(skin->boneWorldTransforms);
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
                int links = 0;
                RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geometry) {
                    if (const auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get()) {
                        links += sourceSkins.contains(skin) ? 1 : 0;
                        links += skin->bones && sourceSkins.contains(skin->bones) ? 1 : 0;
                        links += skin->boneWorldTransforms && sourceSkins.contains(skin->boneWorldTransforms) ? 1 : 0;
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
                if (links) logger::info("DovahHub: creature model {}: the copy shares {} skin link(s) with the model database", path, links);
                *a_sharedLinks += links;
            }
            return result;
        }
    }

    RE::NiPointer<RE::NiNode> LoadCreatureFromRecords(RE::TESRace* a_race, bool a_female, RE::TESObjectARMO* a_skin,
                                                      const std::vector<RE::TESObjectARMO*>& a_armor, std::uint32_t a_logId,
                                                      int* a_sharedLinks)
    {
        auto* race = a_race;
        if (!race || !a_skin) {
            return {};
        }
        const auto sex = a_female ? RE::SEXES::kFemale : RE::SEXES::kMale;
        const auto otherSex = sex == RE::SEXES::kFemale ? RE::SEXES::kMale : RE::SEXES::kFemale;
        const char* skeletonPath = race->skeletonModels[sex].GetModel();
        if (!skeletonPath || !*skeletonPath) {
            skeletonPath = race->skeletonModels[otherSex].GetModel();
        }
        auto skeleton = LoadCopy(skeletonPath, a_sharedLinks);
        auto* fadeOwner = skeleton ? skeleton->AsFadeNode() : nullptr;
        if (!fadeOwner) {
            logger::info("DovahHub: creature {:08X}: no usable skeleton fade node at {}", a_logId, skeletonPath ? skeletonPath : "(none)");
            return {};
        }

        std::vector<std::string> paths;
        std::size_t shapes = 0;
        // The skin first: every one of its models must load. Then each armour (a saddle): a model that won't
        // load is left off, so a missing saddle never hides the horse.
        std::vector<RE::TESObjectARMO*> pieces{ a_skin };
        for (auto* armor : a_armor) {
            if (armor && armor != a_skin) pieces.push_back(armor);
        }
        for (std::size_t piece = 0; piece < pieces.size(); ++piece) {
            const bool skin = piece == 0;
            for (auto* addon : pieces[piece]->armorAddons) {
                if (!addon || !addon->IsValidRace(race)) {
                    continue;
                }
                const char* modelPath = addon->bipedModels[sex].GetModel();
                if (!modelPath || !*modelPath) {
                    modelPath = addon->bipedModels[otherSex].GetModel();
                }
                if (!modelPath || !*modelPath || std::find(paths.begin(), paths.end(), modelPath) != paths.end()) {
                    continue;
                }
                auto model = LoadCopy(modelPath, a_sharedLinks);
                if (!model) {
                    if (skin) {
                        logger::warn("DovahHub: creature {:08X}: skin model did not load: {}", a_logId, modelPath);
                        return {};  // do not present a partially assembled creature
                    }
                    logger::warn("DovahHub: creature {:08X}: armour {:08X} model did not load, left off: {}", a_logId,
                                 pieces[piece]->GetFormID(), modelPath);
                    continue;
                }
                std::size_t modelShapes = 0;
                RE::BSVisit::TraverseScenegraphGeometries(model.get(), [&](RE::BSGeometry* a_geometry) {
                    if (auto* shader = a_geometry->GetGeometryRuntimeData().shaderProperty.get()) {
                        // The raw skin mesh has no live actor to supply its fade
                        // owner. Use the private skeleton's real BSFadeNode.
                        shader->fadeNode = fadeOwner;
                    }
                    ++modelShapes;
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
                if (modelShapes == 0) {
                    continue;
                }
                skeleton->AttachChild(model.get(), true);
                paths.emplace_back(modelPath);
                shapes += modelShapes;
                logger::info("DovahHub: creature {:08X}: {} model {}", a_logId, skin ? "skin" : "armour", modelPath);
            }
            if (skin && shapes == 0) {
                logger::info("DovahHub: creature {:08X}: skin {:08X} has no drawable models for race {:08X}", a_logId, a_skin->GetFormID(),
                             race->GetFormID());
                return {};
            }
        }
        logger::info("DovahHub: creature {:08X}: {} model(s), {} shape(s), skeleton {} (base appearance, default pose)", a_logId,
                     paths.size(), shapes, skeletonPath);
        return skeleton;
    }

    int ApplyDiffuseOverrides(RE::NiNode* a_copy, const std::vector<std::pair<std::string, std::string>>& a_overrides, std::uint32_t a_logId)
    {
        if (!a_copy || a_overrides.empty()) {
            return 0;
        }
        std::vector<int> hits(a_overrides.size(), 0);
        int changed = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_copy, [&](RE::BSGeometry* a_geometry) {
            auto* lighting = a_geometry ? a_geometry->lightingShaderProp_cast() : nullptr;
            auto* material = lighting && lighting->material ? static_cast<RE::BSLightingShaderMaterialBase*>(lighting->material) : nullptr;
            if (!material || material->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const auto textureSet = material->GetTextureSet();
            if (!textureSet) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const char* diffuse = textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse);
            const char* rawName = a_geometry->name.c_str();
            const std::string name = rawName ? rawName : "";
            for (std::size_t i = 0; i < a_overrides.size(); ++i) {
                if (!ModulePreviews::OverrideMatches(a_overrides[i].first, name, diffuse ? diffuse : "")) {
                    continue;
                }
                // As RepairMissingFaceTint does: a new material on the copy's own shader property, from a copy of
                // the old one with a new texture set. The model database's material is never touched.
                auto* replacement = static_cast<RE::BSLightingShaderMaterialBase*>(material->Create());
                auto* replacementSet = RE::BSShaderTextureSet::Create();
                if (!replacement || !replacementSet) {
                    delete replacement;
                    delete replacementSet;
                    break;
                }
                RE::NiPointer<RE::BSTextureSet> replacementSetPointer(replacementSet);
                for (std::uint32_t slot = 0; slot < RE::BSTextureSet::Texture::kTotal; ++slot) {
                    const auto texture = static_cast<RE::BSTextureSet::Texture>(slot);
                    const char* path = textureSet->GetTexturePath(texture);
                    replacementSet->SetTexturePath(texture, texture == RE::BSTextureSet::Texture::kDiffuse ? a_overrides[i].second.c_str() : (path ? path : ""));
                }
                replacement->CopyMembers(material);
                replacement->ClearTextures();
                replacement->OnLoadTextureSet(0, replacementSet);
                replacement->hashKey = (std::numeric_limits<std::uint32_t>::max)();
                lighting->SetMaterial(replacement, false);
                if (lighting->material != replacement) {
                    delete replacement;  // SetMaterial may reuse an equivalent cached material
                }
                lighting->SetupGeometry(a_geometry);
                lighting->FinishSetupGeometry(a_geometry);
                ++hits[i];
                ++changed;
                logger::info("DovahHub: creature {:08X}: shape {} diffuse {} -> {}", a_logId, name, diffuse ? diffuse : "(none)", a_overrides[i].second);
                break;  // the first override that matches a shape wins
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        for (std::size_t i = 0; i < a_overrides.size(); ++i) {
            if (!hits[i]) logger::info("DovahHub: creature {:08X}: override \"{}\" matched no shape", a_logId, a_overrides[i].first);
        }
        return changed;
    }

    // An NPC skin override may belong to its original humanoid race even
    // while the actor is transformed. Do not let that hide the race skin.
    std::vector<RE::TESObjectARMO*> CreatureSkins(RE::TESNPC* a_base, RE::TESRace* a_race)
    {
        std::vector<RE::TESObjectARMO*> result;
        if (a_base->skin) result.push_back(a_base->skin);
        if (a_race->skin && a_race->skin != a_base->skin) result.push_back(a_race->skin);
        return result;
    }

    RE::NiPointer<RE::NiNode> LoadCreatureSkin(RE::Actor* a_actor, RE::TESObjectARMO* a_skin)
    {
        auto* base = a_actor->GetActorBase();
        return LoadCreatureFromRecords(a_actor->GetRace(), base->GetSex() == RE::SEXES::kFemale, a_skin, {}, a_actor->GetFormID());
    }

    RE::NiPointer<RE::NiNode> LoadCreaturePreview(RE::Actor* a_actor)
    {
        auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
        auto* race = a_actor ? a_actor->GetRace() : nullptr;
        if (!base || !race || race->data.flags.any(RE::RACE_DATA::Flag::kFaceGenHead)) return {};
        for (auto* skin : CreatureSkins(base, race)) {
            if (auto model = LoadCreatureSkin(a_actor, skin)) return model;
            logger::info("DovahHub: creature {:08X}: skin {:08X} unavailable; trying next appearance",
                         a_actor->GetFormID(), skin->GetFormID());
        }
        return {};
    }
}
