#include "pch.h"
#include "CreaturePreview.h"

#include <algorithm>
#include <string>
#include <unordered_set>
#include <vector>

namespace DovahHub
{
    namespace
    {
        RE::NiPointer<RE::NiNode> LoadCopy(const char* a_model)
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
            return result;
        }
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
        auto* race = a_actor->GetRace();
        const auto sex = base->GetSex() == RE::SEXES::kFemale ? RE::SEXES::kFemale : RE::SEXES::kMale;
        const auto otherSex = sex == RE::SEXES::kFemale ? RE::SEXES::kMale : RE::SEXES::kFemale;
        const char* skeletonPath = race->skeletonModels[sex].GetModel();
        if (!skeletonPath || !*skeletonPath) {
            skeletonPath = race->skeletonModels[otherSex].GetModel();
        }
        auto skeleton = LoadCopy(skeletonPath);
        auto* fadeOwner = skeleton ? skeleton->AsFadeNode() : nullptr;
        if (!fadeOwner) {
            logger::info("DovahHub: creature {:08X}: no usable skeleton fade node at {}", a_actor->GetFormID(),
                         skeletonPath ? skeletonPath : "(none)");
            return {};
        }

        std::vector<std::string> paths;
        std::size_t shapes = 0;
        for (auto* addon : a_skin->armorAddons) {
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
            auto model = LoadCopy(modelPath);
            if (!model) {
                logger::warn("DovahHub: creature {:08X}: skin model did not load: {}", a_actor->GetFormID(), modelPath);
                return {};  // do not present a partially assembled creature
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
            logger::info("DovahHub: creature {:08X}: skin model {}", a_actor->GetFormID(), modelPath);
        }
        if (shapes == 0) {
            logger::info("DovahHub: creature {:08X}: skin {:08X} has no drawable models for race {:08X}",
                         a_actor->GetFormID(), a_skin->GetFormID(), race->GetFormID());
            return {};
        }
        logger::info("DovahHub: creature {:08X}: {} model(s), {} shape(s), skeleton {} (base appearance, default pose)",
                     a_actor->GetFormID(), paths.size(), shapes, skeletonPath);
        return skeleton;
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
