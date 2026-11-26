#include "pch.h"
#include "BodySkin.h"

#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace DovahHub
{
    // A copied skeleton can be correctly placed while a skin still reads
    // transforms from the live actor (including flattened bones with no
    // ordinary scene node). Remap only links that still name the source.
    // Shared skin instances/arrays are never written through.
    int RebindBodySkin(RE::NiAVObject* a_live, RE::NiNode* a_copy, std::uint32_t a_formId)
    {
        std::unordered_map<RE::NiAVObject*, RE::NiAVObject*> nodes;
        std::unordered_map<const RE::NiTransform*, const RE::NiTransform*> transforms;
        std::unordered_set<const RE::NiSkinInstance*> liveSkins;
        std::unordered_set<const void*> liveArrays;
        RE::BSVisit::TraverseScenegraphGeometries(a_live, [&](RE::BSGeometry* a_geometry) {
            if (const auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get()) {
                liveSkins.insert(skin);
                liveArrays.insert(skin->bones);
                liveArrays.insert(skin->boneWorldTransforms);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });

        std::vector<std::pair<RE::NiAVObject*, RE::NiAVObject*>> pending{ { a_live, a_copy } };
        std::vector<RE::BSFlattenedBoneTree*> trees;
        while (!pending.empty()) {
            const auto [source, copy] = pending.back();
            pending.pop_back();
            if (!source || !copy || source == copy || source->name != copy->name || source->GetRTTI() != copy->GetRTTI()) {
                continue;
            }
            nodes.emplace(source, copy);
            transforms.emplace(&source->world, &copy->world);
            auto* sourceTree = netimmerse_cast<RE::BSFlattenedBoneTree*>(source);
            auto* copyTree = netimmerse_cast<RE::BSFlattenedBoneTree*>(copy);
            if (sourceTree && copyTree) {
                const auto& from = sourceTree->GetRuntimeData();
                auto& to = copyTree->GetRuntimeData();
                if (from.boneEntries && to.boneEntries && from.boneEntries != to.boneEntries && from.numBones == to.numBones) {
                    trees.push_back(copyTree);
                    for (std::uint32_t i = 0; i < from.numBones; ++i) {
                        if (from.boneEntries[i].nodeName == to.boneEntries[i].nodeName) {
                            transforms.emplace(&from.boneEntries[i].world, &to.boneEntries[i].world);
                        }
                    }
                }
            }
            auto* sourceNode = source->AsNode();
            auto* copyNode = copy->AsNode();
            if (sourceNode && copyNode && sourceNode->GetChildren().size() == copyNode->GetChildren().size()) {
                for (decltype(sourceNode->GetChildren().size()) i = 0; i < sourceNode->GetChildren().size(); ++i) {
                    pending.emplace_back(sourceNode->GetChildren()[i].get(), copyNode->GetChildren()[i].get());
                }
            }
        }

        // Where a skin's root points once the copy is made. Clone() already points a copied skin at the copy's
        // own nodes, which is safe; only a root left on the live actor, or on anything outside both, ties the
        // copy to something it doesn't own.
        std::unordered_set<const RE::NiAVObject*> copyObjects, liveObjects;
        RE::BSVisit::TraverseScenegraphObjects(a_copy, [&](RE::NiAVObject* a_object) {
            copyObjects.insert(a_object);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        // API review L7: the live actor's bone transforms too (its nodes' and its flattened trees'), so a bone or transform
        // the remap couldn't match (names, types or child counts differing) is counted when it still points at the actor.
        std::unordered_set<const RE::NiTransform*> liveTransforms;
        RE::BSVisit::TraverseScenegraphObjects(a_live, [&](RE::NiAVObject* a_object) {
            liveObjects.insert(a_object);
            liveTransforms.insert(&a_object->world);
            if (auto* tree = netimmerse_cast<RE::BSFlattenedBoneTree*>(a_object)) {
                const auto& data = tree->GetRuntimeData();
                for (std::uint32_t i = 0; data.boneEntries && i < data.numBones; ++i) liveTransforms.insert(&data.boneEntries[i].world);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        int boneLinks = 0, transformLinks = 0, roots = 0, treeLinks = 0, shared = 0, ownRoots = 0, liveRoots = 0, otherRoots = 0, liveLeft = 0;
        for (auto* tree : trees) {
            auto& data = tree->GetRuntimeData();
            for (std::uint32_t i = 0; i < data.numBones; ++i) {
                if (const auto it = nodes.find(data.boneEntries[i].node); it != nodes.end()) {
                    data.boneEntries[i].node = it->second;
                    ++treeLinks;
                }
            }
        }
        std::unordered_set<RE::NiSkinInstance*> visited;
        RE::BSVisit::TraverseScenegraphGeometries(a_copy, [&](RE::BSGeometry* a_geometry) {
            auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
            if (!skin || !skin->skinData || !visited.insert(skin).second) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            if (liveSkins.contains(skin)) {
                ++shared;
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            if (const auto it = nodes.find(skin->rootParent); it != nodes.end()) {
                skin->rootParent = it->second;
                ++roots;
            } else if (!skin->rootParent || copyObjects.contains(skin->rootParent)) {
                ++ownRoots;
            } else if (liveObjects.contains(skin->rootParent)) {
                ++liveRoots;
            } else {
                ++otherRoots;
            }
            const bool ownBones = skin->bones && !liveArrays.contains(skin->bones);
            const bool ownTransforms = skin->boneWorldTransforms && !liveArrays.contains(skin->boneWorldTransforms);
            if ((skin->bones && !ownBones) || (skin->boneWorldTransforms && !ownTransforms)) {
                ++shared;
            }
            for (std::uint32_t i = 0; i < skin->skinData->GetBoneCount(); ++i) {
                if (ownBones) {
                    if (const auto it = nodes.find(skin->bones[i]); it != nodes.end()) {
                        skin->bones[i] = it->second;
                        ++boneLinks;
                    } else if (skin->bones[i] && liveObjects.contains(skin->bones[i])) {
                        ++liveLeft;  // still the actor's bone: the copy can't outlive its 3D
                    }
                }
                if (ownTransforms) {
                    if (const auto it = transforms.find(skin->boneWorldTransforms[i]); it != transforms.end()) {
                        skin->boneWorldTransforms[i] = it->second;
                        ++transformLinks;
                    } else if (skin->boneWorldTransforms[i] && liveTransforms.contains(skin->boneWorldTransforms[i])) {
                        ++liveLeft;
                    }
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        logger::info("DovahHub: person {:08X} body skin: {} bone, {} transform, {} root and {} flattened-node link(s) rebound; "
                     "{} shared skin/array(s) left untouched; skin roots: {} in the copy, {} on the live actor, {} elsewhere; "
                     "{} bone link(s) still on the live actor",
                     a_formId, boneLinks, transformLinks, roots, treeLinks, shared, ownRoots, liveRoots, otherRoots, liveLeft);
        return shared + liveRoots + otherRoots + liveLeft;
    }
}
