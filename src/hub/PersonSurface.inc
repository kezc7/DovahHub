    // --- Every 3D view drawn by the game. PrismaUI draws its page over the finished frame, so
    // whatever the game draws shows through the page's see-through box. Items come from the game's
    // item renderer; people go into the same scene: a head from its FaceGen file, a body as a copy
    // of the live actor. Rules: the game reads pose fields only when a model attaches, so fit and
    // zoom go on the model's own transform; a body copy is never freed; a FaceGeom head has a neck
    // bone to move into its rest pose. ---

    // Items: measured once after loading, then held at the box's centre at
    // the right size, turning about their middle.
    struct ItemFit
    {
        RE::NiPointer<RE::NiAVObject> model;  // held, so it's never touched after the game drops it
        float baseScale = 1.0f;
        float fit = 1.0f;
        RE::NiPoint3 centreOffset{};
        bool pending = false;
        bool valid = false;
        int frames = 0;
    };
    ItemFit g_itemFit;  // game thread

    void ResetItemFit()
    {
        g_itemFit = ItemFit{};
        g_itemFit.pending = true;
    }

    float TargetRadiusUnits(bool a_fullBody)
    {
        if (!g_item3DTarget.valid || !(g_item3DTarget.pxPerUnit > 0.0f)) {
            return 0.0f;
        }
        // A standing body is about three times as tall as it is wide, so it
        // fills the box's height when the box is narrow enough.
        const double diameter = a_fullBody ? 0.95 * (std::min)(g_item3DBox.h, g_item3DBox.w * 2.4)
                                           : 0.9 * (std::min)(g_item3DBox.w, g_item3DBox.h);
        return static_cast<float>(diameter / 2.0 / g_item3DTarget.pxPerUnit);
    }

    void MeasureItemFit(RE::Inventory3DManager& a_manager)
    {
        if (!g_itemFit.pending || PersonShown()) {
            return;
        }
        auto& runtime = a_manager.GetRuntimeData();
        if (runtime.loadTask) {
            g_itemFit.frames = 0;  // still loading in the background
            return;
        }
        if (++g_itemFit.frames < 3) {
            return;
        }
        if (!(TargetRadiusUnits(false) > 0.0f)) {
            return;  // no box from the page yet; measured once it comes
        }
        g_itemFit.pending = false;
        if (runtime.loadedModels.empty() || !runtime.loadedModels.back().spModel) {
            return;
        }
        auto* model = runtime.loadedModels.back().spModel.get();
        const float radius = model->worldBound.radius;
        const float wanted = TargetRadiusUnits(false);
        if (!(radius > 0.01f) || !std::isfinite(radius) || !(wanted > 0.0f) || !(model->local.scale > 0.0001f)) {
            return;
        }
        g_itemFit.model = RE::NiPointer<RE::NiAVObject>(model);
        g_itemFit.baseScale = model->local.scale;
        g_itemFit.fit = std::clamp(wanted / radius, 0.1f, 10.0f);
        g_itemFit.centreOffset = model->local.rotate.Transpose() * (model->worldBound.center - model->local.translate) *
                                 (1.0f / model->local.scale);
        g_itemFit.valid = true;
        logger::info("DovahHub: item 3D fit: bound radius {:.2f}, wanted {:.2f} -> {:.2f}x, centre ({:.1f}, {:.1f}, {:.1f})", radius, wanted,
                     g_itemFit.fit, g_item3DTarget.centre.x, g_item3DTarget.centre.y, g_item3DTarget.centre.z);
    }

    void ApplyItemFit(RE::Inventory3DManager& a_manager)
    {
        if (!g_itemFit.valid || PersonShown() || !g_item3DTarget.valid) {
            return;
        }
        auto& models = a_manager.GetRuntimeData().loadedModels;
        if (models.empty() || models.back().spModel.get() != g_itemFit.model.get()) {
            g_itemFit.valid = false;
            g_itemFit.model.reset();
            return;
        }
        auto& model = *g_itemFit.model;
        const float scale = g_itemFit.baseScale * g_itemFit.fit;
        model.local.scale = scale;
        model.local.translate = g_item3DTarget.centre - model.local.rotate * (g_itemFit.centreOffset * scale);
    }

    // People: a head (FaceGen file + worn wigs) or a body (live copy).
    enum class PersonStatus : int { Empty, Loading, Ready, Failed };
    std::atomic<int> g_personStatus{ static_cast<int>(PersonStatus::Empty) };
    struct PersonState
    {
        RE::NiPointer<RE::NiNode> node;
        std::vector<RE::NiPointer<RE::NiNode>> wigs;
        bool headgear = false;  // wigs are hoods: the head's own hair goes once one is on the head
        // The game's carrier model (Inventory3DManager's loaded coin) and its parent, held so neither is
        // used after the game unloads them; checked against the manager every frame before use.
        RE::NiPointer<RE::NiNode> parent;
        RE::NiPointer<RE::NiAVObject> carrier;
        RE::NiMatrix3 baseRotate{};
        RE::NiPoint3 centreOffset{};
        float fit = 1.0f;
        bool wanted = false;
        bool body = false;
        bool creature = false;  // a whole base skin from files, not a live body copy
        bool liveHead = false;  // retained skeleton, only its real face geometry visible
        bool attached = false;
        bool measured = false;
        int frames = 0;
        int placedFrames = 0;
        std::uint32_t formId = 0;
        std::vector<RE::BSFadeNode*> fades;  // a body's fade nodes (owned by node)
        bool fadesFound = false;
    };
    PersonState g_person;  // game thread
    std::uint32_t g_modulePreviewShown = 0;  // DHUB-51: the module preview on the person surface, 0 for none (game thread)
    Item3DBox g_personBox;  // game thread
    std::atomic<float> g_personYaw{ 90.0f };
    std::atomic<float> g_personPitch{ 0.0f };
    std::atomic<float> g_personZoom{ 1.0f };
    constexpr std::uint32_t kPersonCarrierForm = 0x0000000F;  // Gold001, hidden: it opens the scene
    // DHUB-225 to DHUB-228: DovahHub's own person views (hub/PersonViews.inc).
    bool g_personViewDrawing = false;  // a view's draw is running: the person shows whatever the page box says
    // DHUB-229: several people at once. g_person and its game-thread globals hold one slot at a time: slot 0 (the page's
    // person surface) except inside a PersonSlotScope, which swaps a face slot in for a load or a draw (hub/PersonViews.inc).
    std::size_t g_personSlot = 0;
    bool OtherPeopleShown();
    void ClearFacesShowing(std::uint32_t a_formId);
    void SurfaceMeetsBefore(const RE::NiNode* a_node, std::uint32_t a_formId);
    bool IsBeforeCopy(const RE::NiNode* a_node);
    // The person's camera: the page's for slot 0 and for the Wardrobe's before copy (DHUB-230: the two turn as one),
    // straight on for a face.
    float PersonCameraYaw() { return DovahHub::PreviewViews::UsesPageCamera(g_personSlot) ? g_personYaw.load() : 90.0f; }
    float PersonCameraPitch() { return DovahHub::PreviewViews::UsesPageCamera(g_personSlot) ? g_personPitch.load() : 0.0f; }
    float PersonCameraZoom() { return DovahHub::PreviewViews::UsesPageCamera(g_personSlot) ? g_personZoom.load() : 1.0f; }
    // A face's status and whether its box is on screen are its own; slot 0's stay in the atomics the page polls.
    constexpr std::size_t kPersonSlots = DovahHub::PreviewViews::kMaxViews;
    std::array<int, kPersonSlots> g_faceStatus{};
    std::array<bool, kPersonSlots> g_faceShown{};
    void SetPersonStatus(PersonStatus a_status)
    {
        if (g_personSlot == 0) {
            g_personStatus.store(static_cast<int>(a_status));
        } else {
            g_faceStatus[g_personSlot] = static_cast<int>(a_status);
        }
    }
    PersonStatus PersonStatusNow()
    {
        return static_cast<PersonStatus>(g_personSlot == 0 ? g_personStatus.load() : g_faceStatus[g_personSlot]);
    }
    bool PersonBoxShown()
    {
        return g_personSlot == 0 ? g_personBoxVisible.load() : g_faceShown[g_personSlot];
    }
    struct PortraitRequest;
    void PersonViewBegin(std::uint32_t a_formId);
    void PersonViewEnd();
    bool PersonViewOpen();
    bool PersonViewPortraitReady();
    bool PersonViewReadPortrait(const PortraitRequest& a_request);
    void QueueCopyRelease(RE::NiPointer<RE::NiNode> a_node, DovahHub::SharedStorage a_shared, std::uint32_t a_formId, std::string_view a_why);

    // A copy is reused for the same look (PreviewAppearance.h) only when it shares nothing with the live actor it was
    // made from; one that does is made again. DHUB-228: freeing one crashed in the game's allocator (PreviewLifetime.h);
    // now an old copy is let go through QueueCopyRelease (hub/PersonViews.inc), which first clears in it the storage it
    // shares with the live actor (recorded here when it is made). With [Preview] FreeBodyCopies=0 it is kept aside.
    struct BodyCopy
    {
        RE::NiPointer<RE::NiNode> node;
        bool reusable = false;
        DovahHub::SharedStorage shared;
        std::uint64_t used = 0;
    };
    constexpr std::size_t kKeptBodyCopies = 8;  // DHUB-228: looks kept for reuse; older ones that nothing shows are let go
    std::uint64_t g_bodyCopyClock = 0;
    std::map<DovahHub::PreviewAppearance, BodyCopy>* g_bodyCopies =
        new std::map<DovahHub::PreviewAppearance, BodyCopy>();
    std::vector<RE::NiPointer<RE::NiNode>>* g_setAsideCopies = new std::vector<RE::NiPointer<RE::NiNode>>();
    DovahHub::PreviewCopyBudget g_previewCopies;  // game thread
    // Keep file-built skeleton copies for the session too. API review L6: keyed by who, their race and their skin, so a
    // player who was a werewolf earlier (or in another save this session) and is a Vampire Lord now sees the Vampire
    // Lord. Copies stay for the session as before (never freed while a skin link may share them); one per race and skin
    // an actor has had.
    using CreatureKey = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;  // FormID, race, skin
    std::map<CreatureKey, RE::NiPointer<RE::NiNode>>* g_creatureCopies =
        new std::map<CreatureKey, RE::NiPointer<RE::NiNode>>();
    struct LiveHeadCopy
    {
        RE::NiPointer<RE::NiNode> node;
        bool usable = false;
    };
    // Like body copies, retained for the session, including rejected copies.
    std::map<DovahHub::PreviewAppearance, LiveHeadCopy>* g_liveHeadCopies =
        new std::map<DovahHub::PreviewAppearance, LiveHeadCopy>();

    bool PersonShown()
    {
        return g_person.wanted;
    }

    // The carrier the person hangs from is still the model the game shows.
    bool PersonCarrierCurrent()
    {
        auto* manager = RE::Inventory3DManager::GetSingleton();
        if (!manager || !g_person.carrier) {
            return false;
        }
        const auto& models = manager->GetRuntimeData().loadedModels;
        return !models.empty() && models.back().spModel.get() == g_person.carrier.get();
    }

    void RemovePerson(bool a_reloadItem)
    {
        // DHUB-230: the surface given up for good (not a load again) takes the before copy with it, so the carrier and
        // the page's item come back as they did before there was one.
        if (g_personSlot == 0 && a_reloadItem) LetPersonBeforeGo("the preview was closed");
        PersonViewEnd();  // DHUB-228: the view stops before its person goes
        if (g_person.attached && g_person.parent && g_person.node) {
            g_person.parent->DetachChild(g_person.node.get());
        }
        // DHUB-177: the wigs come off the head too. A loaded actor's head is a cached copy used again on the next open,
        // so wigs left on it stacked another set each time; they're built from model files and go with the person.
        for (auto& wig : g_person.wigs) {
            if (wig && wig->parent) wig->parent->DetachChild(wig.get());
        }
        const bool wasShown = g_person.wanted;
        // Shown again only if the game still shows it; a carrier it swapped out is just let go. DHUB-229: hidden, and
        // the coin kept, while another slot still shows someone.
        const bool othersShown = OtherPeopleShown();
        if (g_person.carrier && PersonCarrierCurrent() && !othersShown) {
            g_person.carrier->SetAppCulled(false);
        }
        g_person = PersonState{};
        if (g_personSlot == 0) g_modulePreviewShown = 0;
        SetPersonStatus(PersonStatus::Empty);
        if (!wasShown || othersShown) {
            return;
        }
        // The coin goes; the page's item comes back if it asked for one.
        if (auto* manager = RE::Inventory3DManager::GetSingleton(); manager && g_item3DLoadedForm == kPersonCarrierForm) {
            manager->UnloadInventoryItem();
            g_item3DLoadedForm = 0;
        }
        if (a_reloadItem && g_lastItemRequest != 0) {
            LoadNativeItem3D(g_lastItemRequest);
        }
    }

    bool EnsurePersonCarrier(RE::Inventory3DManager& a_manager)
    {
        if (g_item3DLoadedForm == kPersonCarrierForm && !a_manager.GetRuntimeData().loadedModels.empty()) {
            return true;
        }
        auto* coin = RE::TESForm::LookupByID<RE::TESBoundObject>(kPersonCarrierForm);
        if (!coin) {
            return false;
        }
        a_manager.UnloadInventoryItem();
        a_manager.LoadInventoryItem(coin, nullptr);
        g_item3DLoadedForm = kPersonCarrierForm;
        g_itemFit = ItemFit{};
        PlaceNativeItem3D();
        return true;
    }

    // A FaceGeom head is in its rest pose, where each bone's world times its skin-to-bone transform
    // matches. In some heads a neck or spine bone disagrees and drags neck vertices up through the
    // skull, so those bones are moved to agree with the head bone.
    bool TransformsDiffer(const RE::NiTransform& a_a, const RE::NiTransform& a_b)
    {
        const auto d = a_a.translate - a_b.translate;
        if (d.x * d.x + d.y * d.y + d.z * d.z > 0.25f || std::abs(a_a.scale - a_b.scale) > 0.01f) {
            return true;
        }
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                if (std::abs(a_a.rotate.entry[r][c] - a_b.rotate.entry[r][c]) > 0.01f) {
                    return true;
                }
            }
        }
        return false;
    }

    int FixRestPose(RE::NiNode* a_root)
    {
        int moved = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
            if (a_geometry->GetAppCulled()) return RE::BSVisit::BSVisitControl::kContinue;
            auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
            auto* data = skin ? skin->skinData.get() : nullptr;
            if (!skin || !data || !skin->bones || !data->boneData) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const std::uint32_t count = data->GetBoneCount();
            if (count < 2) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            std::uint32_t reference = 0;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto* bone = skin->bones[i];
                const char* name = bone ? bone->name.c_str() : nullptr;
                if (name && std::strstr(name, "[Head]")) {
                    reference = i;
                    break;
                }
            }
            auto* referenceBone = skin->bones[reference];
            if (!referenceBone) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const RE::NiTransform rest = referenceBone->world * data->boneData[reference].skinToBone;
            for (std::uint32_t i = 0; i < count; ++i) {
                auto* bone = skin->bones[i];
                if (i == reference || !bone || bone == a_root || !bone->parent ||
                    !TransformsDiffer(bone->world * data->boneData[i].skinToBone, rest)) {
                    continue;
                }
                const RE::NiTransform wanted = rest * data->boneData[i].skinToBone.Invert();
                bone->local = bone->parent->world.Invert() * wanted;
                bone->world = wanted;
                ++moved;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return moved;
    }

    bool HeadAttachmentBoneHasWeight(RE::NiSkinInstance* a_skin, std::uint32_t a_index)
    {
        auto* data = a_skin->skinData.get();
        if (data->boneData) {
            const auto& bone = data->boneData[a_index];
            for (std::uint16_t v = 0; bone.boneVertData && v < bone.verts; ++v) {
                if (std::isfinite(bone.boneVertData[v].weight) && bone.boneVertData[v].weight > 0.0f) return true;
            }
        }
        // Some files keep weights only in their hardware partitions. A
        // palette entry alone is not evidence that a bone moves vertices.
        auto* partition = a_skin->skinPartition ? a_skin->skinPartition.get() : data->skinPartition.get();
        if (partition) for (std::size_t i = 0; i < partition->partitions.size(); ++i) {
            const auto& part = partition->partitions[i];
            if (!part.bones || !part.weights || !part.bonePalette) continue;
            for (std::size_t v = 0; v < static_cast<std::size_t>(part.vertices) * part.bonesPerVertex; ++v) {
                const auto local = part.bonePalette[v];
                if (local < part.numBones && part.bones[local] == a_index &&
                    std::isfinite(part.weights[v]) && part.weights[v] > 0.0f) return true;
            }
        }
        return false;
    }

    // Cull body/collision shapes inside a compound wig, not the entire wig.
    // Cloth hoods may genuinely reach the pelvis, but still cover the head.
    int CullHeadAttachmentBodies(RE::NiAVObject* a_root)
    {
        int culled = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
            auto* shader = a_geometry->lightingShaderProp_cast();
            if (!shader || !shader->material || shader->material->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            auto* skin = a_geometry->GetGeometryRuntimeData().skinInstance.get();
            auto* data = skin ? skin->skinData.get() : nullptr;
            if (!skin || !data || !skin->bones) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            bool lower = false, head = false;
            for (std::uint32_t i = 0; i < data->GetBoneCount(); ++i) {
                const char* name = skin->bones[i] ? skin->bones[i]->name.c_str() : nullptr;
                if (!name) continue;
                const bool lowerName = std::strstr(name, "Pelvis") || std::strstr(name, "Thigh") || std::strstr(name, "Calf");
                const bool headName = std::strstr(name, "Head") != nullptr;
                if ((lowerName || headName) && HeadAttachmentBoneHasWeight(skin, i)) {
                    lower = lower || lowerName; head = head || headName;
                }
            }
            if (lower && (!head || shader->material->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint)) {
                a_geometry->SetAppCulled(true); ++culled;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return culled;
    }

    bool HasHeadAttachmentGeometry(RE::NiAVObject* a_root)
    {
        bool found = false;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* geometry) {
            auto* shader = geometry->lightingShaderProp_cast();
            const auto* material = shader && shader->material ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            if (!geometry->GetAppCulled() && material && material->materialAlpha > 0.0f && shader->alpha > 0.0f) {
                found = true; return RE::BSVisit::BSVisitControl::kStop;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return found;
    }

    RE::NiAVObject* FindHeadBone(RE::NiAVObject* a_root)
    {
        RE::NiAVObject* found = nullptr;
        RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_object) {
            const char* name = a_object->name.c_str();
            if (name && std::strcmp(name, "NPC Head [Head]") == 0) {
                found = a_object;
                return RE::BSVisit::BSVisitControl::kStop;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return found;
    }

    // Full bodies must use their race's head node, not the humanoid-only
    // FaceGen name (a riekling's is "NPC Head", without " [Head]").
    std::optional<RE::NiPoint3> FindBodyHeadPosition(RE::NiAVObject* a_root, std::uint32_t a_formId)
    {
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_formId);
        auto* race = actor ? actor->GetRace() : nullptr;
        auto* parts = race ? race->bodyPartData : nullptr;
        auto* head = parts ? parts->parts[RE::BGSBodyPartDefs::LIMB_ENUM::kHead] : nullptr;
        const std::array<RE::BSFixedString, 3> names{
            head ? head->nodeName : RE::BSFixedString{},
            head ? head->targetName : RE::BSFixedString{},
            RE::BSFixedString("NPC Head [Head]")
        };
        for (const auto& name : names) {
            if (!name.empty()) {
                if (auto* bone = a_root->GetObjectByName(name)) {
                    return bone->world.translate;
                }
            }
        }
        // Flattened skeletons can retain a bone's transform without a
        // populated NiAVObject. Read the matching entry in the copy only.
        std::optional<RE::NiPoint3> position;
        RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_object) {
            if (auto* tree = netimmerse_cast<RE::BSFlattenedBoneTree*>(a_object)) {
                const auto& data = tree->GetRuntimeData();
                for (std::uint32_t i = 0; data.boneEntries && i < data.numBones; ++i) {
                    const auto& bone = data.boneEntries[i];
                    if (!bone.nodeName.empty() && std::find(names.begin(), names.end(), bone.nodeName) != names.end()) {
                        position = bone.world.translate;
                        return RE::BSVisit::BSVisitControl::kStop;
                    }
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return position;
    }

    // A model file from the game's model database, copied so the database's
    // own stays untouched. a_path may start with meshes\.
    RE::NiPointer<RE::NiNode> LoadModelCopy(const std::string& a_path)
    {
        std::string path = a_path;
        if (_strnicmp(path.c_str(), "meshes\\", 7) == 0 || _strnicmp(path.c_str(), "meshes/", 7) == 0) {
            path = path.substr(7);
        }
        RE::NiPointer<RE::NiNode> loaded;
        RE::BSModelDB::DBTraits::ArgsType args{};
        RE::BSModelDB::Demand(path.c_str(), loaded, args);
        if (!loaded) {
            return {};
        }
        auto* copy = loaded->Clone();
        auto* node = copy ? copy->AsNode() : nullptr;
        return node ? RE::NiPointer<RE::NiNode>(node) : RE::NiPointer<RE::NiNode>{};
    }

    // Hair-tint shaders also occur on custom hairstyles with names such as
    // "Soc_Hepburn". Do not require "hair" in the shape name. Named brows,
    // lashes and facial hair remain visible; other material types stay put.
    // a_keep: the headgear's own shapes, attached under the head by then.
    int HideFaceGenHairUnderHeadgear(RE::NiNode* a_head, const std::vector<RE::BSGeometry*>& a_keep = {})
    {
        int hidden = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_head, [&](RE::BSGeometry* a_geometry) {
            if (std::find(a_keep.begin(), a_keep.end(), a_geometry) != a_keep.end()) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const char* name = a_geometry ? a_geometry->name.c_str() : nullptr;
            auto* shader = a_geometry ? a_geometry->lightingShaderProp_cast() : nullptr;
            if (!name || !shader || !shader->material || shader->material->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            std::string lower(name);
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char a_character) {
                return static_cast<char>(std::tolower(a_character));
            });
            if (lower.find("brow") != std::string::npos || lower.find("lash") != std::string::npos ||
                lower.find("beard") != std::string::npos || lower.find("mustache") != std::string::npos ||
                lower.find("moustache") != std::string::npos) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            a_geometry->SetAppCulled(true);
            ++hidden;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return hidden;
    }

    // FaceGen uses texture slot 6 for its tint whatever the path. Some heads keep a creator's
    // missing CharGen export or drop the plugin extension in the FaceTint folder. Replace only a
    // missing, non-empty tint slot with this NPC's packaged FaceTint, on the private head copy.
    int RepairMissingFaceTint(RE::NiNode* a_head, const FaceGenKey& a_key)
    {
        const auto replacementPath = FaceTintPath(a_key);
        if (!a_head || !GameFileExists(replacementPath)) {
            return 0;
        }

        int repaired = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_head, [&](RE::BSGeometry* a_geometry) {
            auto* shader = a_geometry ? a_geometry->lightingShaderProp_cast() : nullptr;
            auto* material = shader && shader->material ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            if (!material) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            if (material->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const auto textureSet = material->GetTextureSet();
            if (!textureSet) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }

            constexpr auto tintSlot = RE::BSTextureSet::Texture::kMultilayer;
            const auto* tintPath = textureSet->GetTexturePath(tintSlot);
            if (!tintPath || !*tintPath || GameFileExists(tintPath)) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const auto* oldFace = static_cast<RE::BSLightingShaderMaterialFacegen*>(material);
            const std::string oldTintName = oldFace->tintTexture ? oldFace->tintTexture->name.c_str() : "<none>";

            // Load only the tint. Reloading the whole material can drop the engine's default
            // detail/subsurface textures when their NIF slots are empty, and FaceGen's renderer
            // dereferences those without null checks.
            RE::NiPointer<RE::NiTexture> loadedTint;
            RE::BSShaderManager::GetTexture(replacementPath.c_str(), true, loadedTint, false);
            auto* replacementTint = loadedTint ? netimmerse_cast<RE::NiSourceTexture*>(loadedTint.get()) : nullptr;
            const auto textureName = [](const char* value) {
                std::string name = value ? value : "";
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
                    return c == '/' ? '\\' : static_cast<char>(std::tolower(c));
                });
                if (name.starts_with("textures\\")) name.erase(0, 9);
                return name;
            };
            if (!replacementTint || !replacementTint->rendererTexture || !replacementTint->rendererTexture->resourceView ||
                textureName(replacementTint->name.c_str()) != textureName(replacementPath.c_str())) {
                logger::warn("DovahHub: head {} {:08X}: replacement FaceTint unavailable; keeping original material",
                             a_key.plugin, a_key.id);
                return RE::BSVisit::BSVisitControl::kContinue;
            }

            auto* replacementMaterial = static_cast<RE::BSLightingShaderMaterialBase*>(material->Create());
            auto* replacementTextureSet = RE::BSShaderTextureSet::Create();
            if (!replacementMaterial || !replacementTextureSet) {
                delete replacementMaterial;
                delete replacementTextureSet;
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            replacementMaterial->CopyMembers(material);
            RE::NiPointer<RE::BSTextureSet> replacementTextureSetPointer(replacementTextureSet);
            for (std::uint32_t slot = 0; slot < RE::BSTextureSet::Texture::kTotal; ++slot) {
                const auto texture = static_cast<RE::BSTextureSet::Texture>(slot);
                const auto* path = textureSet->GetTexturePath(texture);
                if (path) {
                    replacementTextureSet->SetTexturePath(texture, texture == tintSlot ? replacementPath.c_str() : path);
                }
            }
            // Preserve every copied resource except the tint, including the
            // defaults supplied by the engine rather than named in the NIF.
            replacementMaterial->SetTextureSet(replacementTextureSetPointer);
            static_cast<RE::BSLightingShaderMaterialFacegen*>(replacementMaterial)->tintTexture.reset(replacementTint);
            replacementMaterial->hashKey = (std::numeric_limits<std::uint32_t>::max)();
            shader->SetMaterial(replacementMaterial, false);
            if (shader->material != replacementMaterial) {
                // SetMaterial may reuse an equivalent cached material.
                delete replacementMaterial;
            }
            const auto* bound = shader->material && shader->material->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGen ?
                static_cast<RE::BSLightingShaderMaterialFacegen*>(shader->material) : nullptr;
            const auto* tint = bound ? bound->tintTexture.get() : nullptr;
            const bool ready = tint && tint->rendererTexture && tint->rendererTexture->resourceView &&
                textureName(tint->name.c_str()) == textureName(replacementPath.c_str());
            logger::info("DovahHub: head {} {:08X}: tint reload {} -> {}; bound {} -> {}, GPU resource {}",
                a_key.plugin, a_key.id, tintPath, replacementPath, oldTintName, tint ? tint->name.c_str() : "<none>", ready);
            if (ready) ++repaired;
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return repaired;
    }

    void RefreshFamily(Host::View::ViewHandle view)
    {
        if (!g_viewApi || !g_viewApi->IsValid(view)) return;
        auto data=DovahHub::Family::Snapshot();
        if (DovahHub::JsonRead::Value(data, "available",false)) data["player"]["name"]=ResolvePlayerName();
        const auto addPortrait=[&](nlohmann::json& row, std::uint32_t id, const char* imageField, const char* keyField) {
            row[imageField]=nullptr;
            row[keyField]=nullptr;
            auto* actor=id ? RE::TESForm::LookupByID<RE::Actor>(id) : nullptr;
            if (!actor) return;
            const auto key=FormKey(actor);
            row[keyField]=key;
            if (const auto it=g_portraitMap.find(key);it!=g_portraitMap.end()) row[imageField]="portraits/"+it->second;
            else if (const auto portrait=AutoPortraitFor(actor);!portrait.empty()) row[imageField]=portrait;
        };
        for (auto& member:data["members"]) {
            addPortrait(member,DovahHub::JsonRead::Value(member, "actor",0u),"portrait","portraitKey");
            addPortrait(member,DovahHub::JsonRead::Value(member, "otherParent",0u),"otherParentPortrait","otherParentPortraitKey");
        }
        const std::string script="window.dovahhubSetFamily("+data.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
        if (!g_viewApi->ExecuteJavaScript(view,script.c_str())) logger::error("DovahHub: family snapshot dispatch failed");
    }

    void OnWebFamilyGet(const char*)
    {
        DovahHub::GameThread::Defer([](){ RefreshFamily(g_view); });
    }
    void OnWebFamilySearch(const char* payload)
    {
        const auto query=ExtractJsonStringField(payload,"query");
        DovahHub::GameThread::Defer([query](){
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) return;
            const auto result=DovahHub::Family::Search(query);
            const std::string script="window.dovahhubFamilyCandidates("+result.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
            g_viewApi->ExecuteJavaScript(g_view,script.c_str());
        });
    }
    void OnWebFamilyChange(const char* payload)
    {
        const std::string request=payload ? payload : "";
        DovahHub::GameThread::Defer([request](){
            if (!g_viewApi || !g_viewApi->IsValid(g_view)) return;
            const auto error=DovahHub::Family::Change(request);
            const auto submitted=nlohmann::json::parse(request,nullptr,false);
            nlohmann::json result={{"ok",error.empty()},{"message",error.empty() ? "Family tree saved for this character. Save your game to keep it." : error}};
            if (submitted.is_object() && submitted.contains("epoch")) result["epoch"]=submitted["epoch"];
            const std::string script="window.dovahhubFamilyResult("+result.dump(-1,' ',false,nlohmann::json::error_handler_t::replace)+");";
            g_viewApi->ExecuteJavaScript(g_view,script.c_str());
            if (error.empty()) RefreshFamily(g_view);
        });
    }

    void BeginPerson(RE::NiPointer<RE::NiNode> a_node, bool a_body, std::uint32_t a_formId)
    {
        // DHUB-229: a copy hangs from one parent, so a face showing this person lets go of it first.
        ClearFacesShowing(a_formId);
        if (g_personSlot == 0) SurfaceMeetsBefore(a_node.get(), a_formId);  // DHUB-230: and the before copy, if it's this one
        auto* manager = RE::Inventory3DManager::GetSingleton();
        if (!manager || !EnsurePersonCarrier(*manager)) {
            SetPersonStatus(PersonStatus::Failed);
            return;
        }
        g_person.node = std::move(a_node);
        g_person.body = a_body;
        g_person.formId = a_formId;
        g_person.wanted = true;
        g_person.baseRotate = a_body ? RE::NiMatrix3() : g_person.node->local.rotate;
        if (PersonBoxShown() && g_personBox.valid) {
            g_item3DBox = g_personBox;
            PlaceNativeItem3D();
        }
        PersonViewBegin(a_formId);  // DHUB-224: GPU images or the hole, decided now
    }

    // The worn items, as a number, so a body copy is made again only when
    // the outfit changes (Wardrobe try-on).
    std::uint64_t OutfitSignature(RE::Actor* a_actor)
    {
        std::uint64_t signature = 1469598103934665603ull;
        for (const auto& [object, entry] : a_actor->GetInventory()) {
            if (object && entry.first > 0 && entry.second && entry.second->IsWorn()) {
                signature = (signature ^ object->GetFormID()) * 1099511628211ull;
            }
        }
        if (a_actor->IsPlayerRef()) signature = (signature ^ DovahHub::PlayerOutfits::Revision()) * 1099511628211ull;
        return signature;
    }

    DovahHub::PreviewAppearance PreviewAppearanceFor(RE::Actor* actor, RE::NiAVObject* live)
    {
        DovahHub::PreviewAppearance key;
        key.actor = actor->GetFormID();
        key.outfit = OutfitSignature(actor);
        key.race = actor->GetRace() ? actor->GetRace()->GetFormID() : 0;
        if (auto* npc = actor->GetActorBase()) {
            key.female = npc->IsFemale();
            key.weight = static_cast<std::int32_t>(npc->weight * 100.0f);
            key.height = static_cast<std::int32_t>(npc->height * 1000.0f);
            key.skinTone = (npc->bodyTintColor.red << 16) | (npc->bodyTintColor.green << 8) | npc->bodyTintColor.blue;
            for (std::uint8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i)
                key.headParts.push_back(npc->headParts[i] ? npc->headParts[i]->GetFormID() : 0);
            if (npc->headRelatedData && npc->headRelatedData->hairColor) {
                const auto& colour = npc->headRelatedData->hairColor->color;
                key.hairColour = (colour.red << 16) | (colour.green << 8) | colour.blue;
            }
            if (npc->faceData) {
                for (const float morph : npc->faceData->morphs) key.face.push_back(static_cast<std::int32_t>(morph * 1000.0f));
                for (const std::int32_t part : npc->faceData->parts) key.face.push_back(part);
            }
        }
        key.models = DovahHub::kAppearanceHashSeed;
        RE::BSVisit::TraverseScenegraphGeometries(live, [&](RE::BSGeometry* geometry) {
            const char* name = geometry->name.c_str();
            key.models = DovahHub::HashAppearanceText(key.models, name ? name : "");
            auto* shader = geometry->lightingShaderProp_cast();
            auto* material = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
            const char* diffuse = material && material->textureSet ? material->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse) : nullptr;
            key.models = DovahHub::HashAppearanceText(key.models, diffuse ? diffuse : "");
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return key;
    }


    // Each material (BSShaderProperty) points at the fade node that fades it. A copy's materials
    // can still point at the live actor's, which the world sets to 0 while paused, so those parts
    // drew fully faded. Materials the copy doesn't share are pointed at the copy's own root fade
    // node (held at 1 by UpdatePerson); shared ones are only counted, never changed.
    // Returns how many materials the copy shares with the live actor while faded by a node outside the
    // copy: such a copy still follows the live actor, so it isn't reused.
    int RepointBodyFades(RE::NiAVObject* a_live, RE::NiNode* a_copy, std::uint32_t a_formId)
    {
        std::unordered_set<const RE::BSShaderProperty*> liveShaders;
        RE::BSVisit::TraverseScenegraphGeometries(a_live, [&](RE::BSGeometry* a_geometry) {
            if (const auto* shader = a_geometry->GetGeometryRuntimeData().shaderProperty.get()) {
                liveShaders.insert(shader);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        std::unordered_set<const RE::BSFadeNode*> copyFades;
        RE::BSFadeNode* rootFade = nullptr;
        int cachedCull = 0, cachedInvisible = 0;
        RE::BSVisit::TraverseScenegraphObjects(a_copy, [&](RE::NiAVObject* a_object) {
            if (a_object->GetFlags().all(RE::NiAVObject::Flag::kPreProcessedNode)) {
                ++cachedCull;
                cachedInvisible += a_object->GetFlags().all(RE::NiAVObject::Flag::kNotVisible) ? 1 : 0;
            }
            if (auto* fade = a_object->AsFadeNode()) {
                copyFades.insert(fade);
                if (!rootFade) {
                    rootFade = fade;
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        int total = 0, shared = 0, outside = 0, repointed = 0, clear = 0, sharedOutside = 0;
        RE::BSVisit::TraverseScenegraphGeometries(a_copy, [&](RE::BSGeometry* a_geometry) {
            auto* shader = a_geometry->GetGeometryRuntimeData().shaderProperty.get();
            if (!shader) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            ++total;
            const bool isShared = liveShaders.contains(shader);
            shared += isShared ? 1 : 0;
            clear += shader->alpha < 0.01f ? 1 : 0;
            if (shader->fadeNode && !copyFades.contains(shader->fadeNode)) {
                ++outside;
                sharedOutside += isShared ? 1 : 0;
                if (!isShared && rootFade) {
                    shader->fadeNode = rootFade;
                    ++repointed;
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        logger::info("DovahHub: person {:08X} body copy: {} material(s), {} shared with the live actor, {} faded by a node outside "
                     "the copy ({} pointed at the copy's own, {} shared and left), {} at alpha 0",
                     a_formId, total, shared, outside, repointed, sharedOutside, clear);
        logger::info("DovahHub: person {:08X} body copy: {} preprocessed world-cull cache(s), {} cached not visible; preview will cull afresh",
                     a_formId, cachedCull, cachedInvisible);
        return sharedOutside;
    }

    // Which hair the full body carries: the actor's hair head parts, then every hair-like shape in the
    // live 3D and in the copy, hidden or not. The player's full body showed other hair than the head
    // view does, and both come from the same live 3D.
    // What could make a copied hair draw differently from the live one, per hair shape: alpha,
    // shader flags, textures, tint, and where its skin bones are. A bone outside the shape's own
    // tree (a physics bone the copy never cloned) keeps the copy's vertices on the live actor.
    struct HairDetail
    {
        std::string alpha, flags, diffuse, normal, tint, skin;
        bool sharedRenderer = false;
    };
    std::map<std::string, HairDetail> HairDetails(RE::NiAVObject* a_root, const std::map<std::string, const RE::BSGraphics::TriShape*>* a_other,
                                                  std::map<std::string, const RE::BSGraphics::TriShape*>* a_renderers)
    {
        std::unordered_set<const RE::NiAVObject*> tree;
        RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_object) {
            tree.insert(a_object);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        const auto at = [](const RE::NiAVObject* a_object) {
            return a_object ? std::format("({:.0f}, {:.0f}, {:.0f})", a_object->world.translate.x, a_object->world.translate.y, a_object->world.translate.z) : std::string("?");
        };
        std::map<std::string, HairDetail> out;
        RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
            auto* lighting = a_geometry->lightingShaderProp_cast();
            auto* material = lighting ? static_cast<RE::BSLightingShaderMaterialBase*>(lighting->material) : nullptr;
            if (!material || material->GetFeature() != RE::BSShaderMaterial::Feature::kHairTint) {
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            const std::string name = a_geometry->name.c_str() ? a_geometry->name.c_str() : "?";
            auto& data = a_geometry->GetGeometryRuntimeData();
            HairDetail detail;
            const auto* alpha = data.alphaProperty.get();
            detail.alpha = alpha ? std::format("flags {:04X} threshold {}", alpha->alphaFlags, alpha->alphaThreshold) : std::string("none");
            detail.flags = std::format("{:016X}", lighting->flags.underlying());
            const auto path = [&](RE::BSTextureSet::Texture a_slot) {
                const char* text = material->textureSet ? material->textureSet->GetTexturePath(a_slot) : nullptr;
                return std::string(text && *text ? text : "-");
            };
            detail.diffuse = path(RE::BSTextureSet::Texture::kDiffuse);
            detail.normal = path(RE::BSTextureSet::Texture::kNormal);
            const auto& colour = static_cast<RE::BSLightingShaderMaterialHairTint*>(material)->tintColor;
            detail.tint = std::format("{:.2f},{:.2f},{:.2f}", colour.red, colour.green, colour.blue);
            const auto* skin = data.skinInstance.get();
            if (!skin || !skin->skinData || !skin->bones) {
                detail.skin = "not skinned";
            } else {
                const auto count = skin->skinData->GetBoneCount();
                std::uint32_t inside = 0;
                const RE::NiAVObject* firstOutside = nullptr;
                for (std::uint32_t i = 0; i < count; ++i) {
                    if (tree.contains(skin->bones[i])) ++inside;
                    else if (!firstOutside) firstOutside = skin->bones[i];
                }
                detail.skin = std::format("{} bone(s), {} in this tree, {} outside", count, inside, count - inside);
                if (firstOutside) {
                    detail.skin += std::format(" (first outside {} at {}; root at {})", firstOutside->name.c_str() ? firstOutside->name.c_str() : "?", at(firstOutside), at(a_root));
                }
            }
            if (a_renderers) (*a_renderers)[name] = data.rendererData;
            if (a_other) {
                const auto it = a_other->find(name);
                detail.sharedRenderer = it != a_other->end() && it->second == data.rendererData;
            }
            out[name] = std::move(detail);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return out;
    }

    void LogHairDetails(std::uint32_t a_formId, RE::NiAVObject* a_live, RE::NiAVObject* a_copy)
    {
        std::map<std::string, const RE::BSGraphics::TriShape*> renderers;
        const auto live = HairDetails(a_live, nullptr, &renderers);
        const auto copy = HairDetails(a_copy, &renderers, nullptr);
        for (const auto& [name, mine] : live) {
            logger::info("DovahHub: person {:08X} hair detail live {}: alpha {}; shader flags {}; diffuse {}; normal {}; tint {}; skin {}", a_formId, name, mine.alpha,
                         mine.flags, mine.diffuse, mine.normal, mine.tint, mine.skin);
            const auto it = copy.find(name);
            if (it == copy.end()) {
                logger::info("DovahHub: person {:08X} hair differences {}: missing from the copy", a_formId, name);
                continue;
            }
            const auto& other = it->second;
            logger::info("DovahHub: person {:08X} hair detail copy {}: alpha {}; shader flags {}; diffuse {}; normal {}; tint {}; skin {}; renderer data {}", a_formId, name,
                         other.alpha, other.flags, other.diffuse, other.normal, other.tint, other.skin, other.sharedRenderer ? "shared with the live shape" : "its own");
            std::string differences;
            const auto differ = [&](const char* a_field, const std::string& a, const std::string& b) {
                if (a != b) differences += std::format("{}{}", differences.empty() ? "" : ", ", a_field);
            };
            differ("alpha", mine.alpha, other.alpha);
            differ("shader flags", mine.flags, other.flags);
            differ("diffuse", mine.diffuse, other.diffuse);
            differ("normal", mine.normal, other.normal);
            differ("tint", mine.tint, other.tint);
            differ("skin", mine.skin.substr(0, mine.skin.find(" (")), other.skin.substr(0, other.skin.find(" (")));
            logger::info("DovahHub: person {:08X} hair differences {}: {}", a_formId, name, differences.empty() ? std::string("none") : differences);
        }
    }

    void LogBodyHair(RE::Actor* a_actor, RE::NiAVObject* a_live, RE::NiAVObject* a_copy)
    {
        std::string parts;
        if (auto* npc = a_actor ? a_actor->GetActorBase() : nullptr) {
            for (std::uint8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) {
                const auto* part = npc->headParts[i];
                if (part && part->type == RE::BGSHeadPart::HeadPartType::kHair) {
                    parts += std::format("{}{} [{}] model {}", parts.empty() ? "" : ", ", part->GetFormEditorID() ? part->GetFormEditorID() : "?", FormKey(part),
                                         part->GetModel() ? part->GetModel() : "?");
                }
            }
        }
        const auto hairShapes = [](RE::NiAVObject* a_root) {
            std::string out;
            RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
                std::string path;
                for (RE::NiAVObject* at = a_geometry; at && path.size() < 200; at = at->parent) {
                    path += std::string(at->name.c_str() ? at->name.c_str() : "") + "/";
                }
                auto lower = path;
                std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                const auto* lighting = a_geometry->lightingShaderProp_cast();
                const bool hairMaterial = lighting && lighting->material && lighting->material->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint;
                if (!hairMaterial && lower.find("hair") == std::string::npos && lower.find("wig") == std::string::npos) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto* shader = a_geometry->GetGeometryRuntimeData().shaderProperty.get();
                out += std::format("{}{} (hair material {}, hidden {}, alpha {:.2f})", out.empty() ? "" : "; ", a_geometry->name.c_str() ? a_geometry->name.c_str() : "?",
                                   hairMaterial, a_geometry->GetAppCulled(), shader ? shader->alpha : -1.0f);
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return out.empty() ? std::string("none") : out;
        };
        logger::info("DovahHub: person {:08X} hair head part(s): {}", a_actor ? a_actor->GetFormID() : 0, parts.empty() ? std::string("none") : parts);
        logger::info("DovahHub: person {:08X} hair shapes live: {}", a_actor ? a_actor->GetFormID() : 0, hairShapes(a_live));
        logger::info("DovahHub: person {:08X} hair shapes copy: {}", a_actor ? a_actor->GetFormID() : 0, hairShapes(a_copy));
        LogHairDetails(a_actor ? a_actor->GetFormID() : 0, a_live, a_copy);
    }

    // False when this person's copies are used up: the caller shows the head instead.
    bool LoadPersonBody(std::uint32_t a_formId)
    {
        RemovePerson(false);
        SetPersonStatus(PersonStatus::Loading);
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_formId);
        auto* live = actor && actor->Is3DLoaded() ? actor->Get3D(false) : nullptr;
        logger::info("DovahHub: person {:08X} body request: actor {}, Is3DLoaded {}, third-person 3D {}, preview source {}",
                     a_formId, actor != nullptr, actor && actor->Is3DLoaded(), actor && actor->Get3D(false), live != nullptr);
        if (!live) {
            logger::info("DovahHub: person {:08X} isn't loaded nearby; no full body", a_formId);
            SetPersonStatus(PersonStatus::Failed);
            return true;
        }
        const auto key = PreviewAppearanceFor(actor, live);
        // Reuse retained skeleton copies. Evicting one here can free flattened-bone
        // storage still shared by engine clones while switching preview surfaces.
        RE::NiPointer<RE::NiNode> body;
        const auto it = g_bodyCopies->find(key);
        if (it != g_bodyCopies->end() && it->second.reusable) {
            body = it->second.node;
            it->second.used = ++g_bodyCopyClock;
            logger::info("DovahHub: person {:08X}: reusing the full-body copy for the same look ({} of {} copies made for this person)",
                         a_formId, g_previewCopies.Made(a_formId), DovahHub::kPreviewCopiesPerPerson);
        } else if (g_previewCopies.Full(a_formId)) {
            logger::warn("DovahHub: person {:08X}: {} preview copies already made this session (the most kept per person); showing the head",
                         a_formId, DovahHub::kPreviewCopiesPerPerson);
            return false;
        } else {
            // Logged first, so a crash in the copy names the person.
            logger::info("DovahHub: person {:08X}: copying the live 3D for the full body", a_formId);
            auto* copy = live->Clone();
            auto* node = copy ? copy->AsNode() : nullptr;
            if (!node) {
                logger::warn("DovahHub: person {:08X} body failed: cloned 3D has no root node", a_formId);
                SetPersonStatus(PersonStatus::Failed);
                return true;
            }
            body = RE::NiPointer<RE::NiNode>(node);
            g_previewCopies.Add(a_formId);
            const int skinShared = DovahHub::RebindBodySkin(live, node, a_formId);
            const int fadeShared = RepointBodyFades(live, node, a_formId);
            const bool reusable = skinShared == 0 && fadeShared == 0;
            auto shared = DovahHub::RecordSharedStorage(live, node);  // DHUB-228: cleared in the copy before it is let go
            LogBodyHair(actor, live, node);
            if (it != g_bodyCopies->end()) {
                QueueCopyRelease(std::move(it->second.node), std::move(it->second.shared), a_formId, "a new copy of the same look");
                it->second = { body, reusable, std::move(shared), ++g_bodyCopyClock };
            } else {
                g_bodyCopies->emplace(key, BodyCopy{ body, reusable, std::move(shared), ++g_bodyCopyClock });
            }
            // DHUB-228: beyond kKeptBodyCopies looks, the least recently used ones go (the queue keeps any still shown).
            // DHUB-230: never the Wardrobe's before copy while it's kept: it goes back to this list's care when let go.
            while (g_bodyCopies->size() > kKeptBodyCopies) {
                auto oldest = g_bodyCopies->end();
                for (auto at = g_bodyCopies->begin(); at != g_bodyCopies->end(); ++at) {
                    if (at->second.node == body || IsBeforeCopy(at->second.node.get())) continue;
                    if (oldest == g_bodyCopies->end() || at->second.used < oldest->second.used) oldest = at;
                }
                if (oldest == g_bodyCopies->end()) break;
                QueueCopyRelease(std::move(oldest->second.node), std::move(oldest->second.shared), oldest->first.actor, "more looks kept than needed");
                g_bodyCopies->erase(oldest);
            }
            logger::info("DovahHub: person {:08X}: new full-body copy {} of {} for this person; {}", a_formId, g_previewCopies.Made(a_formId),
                         DovahHub::kPreviewCopiesPerPerson, reusable ? "reused for the same look" : "shares the live actor's skin, so made again next time");
        }
        BeginPerson(std::move(body), true, a_formId);
        return true;
    }

    // Keep the copied skeleton so FaceGen's skin links stay valid, but show only the face
    // subtree. Reject shared scene objects/properties before touching any cull flags.
    RE::NiNode* PrivateFaceInCopy(RE::NiNode* a_live, RE::NiNode* a_copy, RE::NiNode* a_face)
    {
        std::unordered_set<const RE::NiAVObject*> sourceObjects;
        std::unordered_set<const RE::BSShaderProperty*> sourceShaders;
        RE::BSVisit::TraverseScenegraphObjects(a_live, [&](RE::NiAVObject* object) {
            sourceObjects.insert(object);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        RE::BSVisit::TraverseScenegraphGeometries(a_live, [&](RE::BSGeometry* geometry) {
            if (auto* shader = geometry->GetGeometryRuntimeData().shaderProperty.get()) sourceShaders.insert(shader);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        bool shared = false;
        RE::BSVisit::TraverseScenegraphObjects(a_copy, [&](RE::NiAVObject* object) {
            shared |= sourceObjects.contains(object);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        RE::BSVisit::TraverseScenegraphGeometries(a_copy, [&](RE::BSGeometry* geometry) {
            shared |= sourceShaders.contains(geometry->GetGeometryRuntimeData().shaderProperty.get());
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (shared) return nullptr;
        RE::NiNode* face = nullptr;
        std::vector<std::pair<RE::NiNode*, RE::NiNode*>> pending{ { a_live, a_copy } };
        while (!pending.empty()) {
            const auto [from, to] = pending.back();
            pending.pop_back();
            if (!from || !to || from->name != to->name || from->GetRTTI() != to->GetRTTI()) continue;
            if (from == a_face) face = to;
            if (from->GetChildren().size() != to->GetChildren().size()) continue;
            for (decltype(from->GetChildren().size()) i = 0; i < from->GetChildren().size(); ++i) {
                auto* child = from->GetChildren()[i].get();
                auto* copy = to->GetChildren()[i].get();
                if (child && copy) pending.emplace_back(child->AsNode(), copy->AsNode());
            }
        }
        return face;
    }

    bool KeepOnlyFaceGeometry(RE::NiNode* a_copy, RE::NiNode* a_face)
    {
        std::unordered_set<RE::BSGeometry*> faceShapes;
        RE::BSVisit::TraverseScenegraphGeometries(a_face, [&](RE::BSGeometry* geometry) {
            faceShapes.insert(geometry);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (faceShapes.empty()) return false;
        RE::BSVisit::TraverseScenegraphObjects(a_copy, [](RE::NiAVObject* object) {
            object->SetAppCulled(false);
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        RE::BSVisit::TraverseScenegraphGeometries(a_copy, [&](RE::BSGeometry* geometry) {
            geometry->SetAppCulled(!faceShapes.contains(geometry));
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return true;
    }

    bool FaceSkinIsPrivate(RE::NiNode* a_live, RE::NiNode* a_copy, RE::NiNode* a_face)
    {
        std::unordered_set<const RE::NiSkinInstance*> liveSkins;
        std::unordered_set<const void*> liveArrays;
        std::unordered_set<const RE::NiTransform*> liveTransforms;
        RE::BSVisit::TraverseScenegraphObjects(a_live, [&](RE::NiAVObject* object) {
            liveTransforms.insert(&object->world);
            if (auto* tree = netimmerse_cast<RE::BSFlattenedBoneTree*>(object)) {
                const auto& data = tree->GetRuntimeData();
                if (data.boneEntries) liveArrays.insert(data.boneEntries);
                for (std::uint32_t i = 0; data.boneEntries && i < data.numBones; ++i) liveTransforms.insert(&data.boneEntries[i].world);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        RE::BSVisit::TraverseScenegraphGeometries(a_live, [&](RE::BSGeometry* geometry) {
            if (auto* skin = geometry->GetGeometryRuntimeData().skinInstance.get()) {
                liveSkins.insert(skin);
                if (skin->bones) liveArrays.insert(skin->bones);
                if (skin->boneWorldTransforms) liveArrays.insert(skin->boneWorldTransforms);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        std::unordered_set<const RE::NiAVObject*> nodes;
        std::unordered_set<const RE::NiTransform*> transforms;
        bool safe = true;
        RE::BSVisit::TraverseScenegraphObjects(a_copy, [&](RE::NiAVObject* object) {
            nodes.insert(object);
            transforms.insert(&object->world);
            if (auto* tree = netimmerse_cast<RE::BSFlattenedBoneTree*>(object)) {
                const auto& data = tree->GetRuntimeData();
                if (liveArrays.contains(data.boneEntries)) safe = false;
                for (std::uint32_t i = 0; data.boneEntries && i < data.numBones; ++i) transforms.insert(&data.boneEntries[i].world);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        RE::BSVisit::TraverseScenegraphGeometries(a_face, [&](RE::BSGeometry* geometry) {
            if (auto* shader = geometry->GetGeometryRuntimeData().shaderProperty.get(); shader && shader->fadeNode) {
                safe &= nodes.contains(shader->fadeNode);
            }
            auto* skin = geometry->GetGeometryRuntimeData().skinInstance.get();
            if (!skin) return RE::BSVisit::BSVisitControl::kContinue;
            if (liveSkins.contains(skin) || liveArrays.contains(skin->bones) || liveArrays.contains(skin->boneWorldTransforms) ||
                (skin->rootParent && !nodes.contains(skin->rootParent))) {
                safe = false;
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            for (std::uint32_t i = 0; skin->skinData && i < skin->skinData->GetBoneCount(); ++i) {
                if (skin->bones && skin->bones[i] && !nodes.contains(skin->bones[i])) safe = false;
                if (skin->boneWorldTransforms && skin->boneWorldTransforms[i] &&
                    (!transforms.contains(skin->boneWorldTransforms[i]) || liveTransforms.contains(skin->boneWorldTransforms[i]))) safe = false;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return safe;
    }

    RE::NiPointer<RE::NiNode> LoadLivePersonHead(RE::Actor* a_actor)
    {
        if (!g_liveBodyPreviews.load()) {
            logger::info("DovahHub: person {:08X}: no loaded-head copy (LiveBodyPreviews=0)", a_actor ? a_actor->GetFormID() : 0u);
            return {};
        }
        // The player's RaceMenu face has no exported FaceGeom. The same
        // private-copy checks apply to its real third-person face subtree.
        if (!a_actor) return {};
        auto* liveObject = a_actor->Is3DLoaded() ? a_actor->Get3D(false) : nullptr;
        auto* live = liveObject ? liveObject->AsNode() : nullptr;
        auto* face = live ? a_actor->GetFaceNodeSkinned() : nullptr;
        if (!live || !face) return {};
        const auto key = PreviewAppearanceFor(a_actor, live);
        if (const auto it = g_liveHeadCopies->find(key); it != g_liveHeadCopies->end()) {
            logger::info("DovahHub: person {:08X}: reusing the loaded-head copy for the same look ({})", a_actor->GetFormID(),
                         it->second.usable ? "ready" : "rejected before");
            return it->second.usable ? it->second.node : RE::NiPointer<RE::NiNode>{};
        }
        if (g_previewCopies.Full(a_actor->GetFormID())) {
            logger::warn("DovahHub: person {:08X}: {} preview copies already made this session (the most kept per person); no new head",
                         a_actor->GetFormID(), DovahHub::kPreviewCopiesPerPerson);
            return {};
        }
        g_previewCopies.Add(a_actor->GetFormID());
        logger::info("DovahHub: person {:08X}: copying the real loaded head (missing FaceGeom)", a_actor->GetFormID());
        auto* clone = live->Clone();
        auto* node = clone ? clone->AsNode() : nullptr;
        if (!node) return {};
        auto& retained = (*g_liveHeadCopies)[key];
        retained.node = RE::NiPointer<RE::NiNode>(node);
        auto* copiedFace = PrivateFaceInCopy(live, node, face);
        if (!copiedFace) {
            logger::warn("DovahHub: person {:08X}: missing-head copy is shared or has no matching face; skipped", a_actor->GetFormID());
            return {};
        }
        const int skinShared = DovahHub::RebindBodySkin(live, node, a_actor->GetFormID());
        const int fadeShared = RepointBodyFades(live, node, a_actor->GetFormID());
        const bool sharesSkin = skinShared != 0 || fadeShared != 0;
        retained.usable = !sharesSkin && FaceSkinIsPrivate(live, node, copiedFace) && KeepOnlyFaceGeometry(node, copiedFace);
        logger::info("DovahHub: person {:08X}: private loaded head {}", a_actor->GetFormID(), retained.usable ? "ready" : "rejected (skin links or empty face)");
        return retained.usable ? retained.node : RE::NiPointer<RE::NiNode>{};
    }

    bool PlayerOutfitInventoryBusy(); // existing player extra-data lock guard
    void SendPlayerOutfitState();
    void PlayerAutoOutfitTick(bool sleepMenu);  // below

    RE::NiMatrix3 PlayerHeadPortraitRotation(RE::NiNode* copy)
    {
        // Cancel the loaded head's world heading and animated turn using its mesh bind transform.
        // Rotate only the private preview root, never the live actor or skin/bone transforms.
        RE::NiMatrix3 rotation{};
        auto* head = FindHeadBone(copy);
        if (!head) return rotation;
        RE::BSVisit::TraverseScenegraphGeometries(copy, [&](RE::BSGeometry* geometry) {
            if (geometry->GetAppCulled()) return RE::BSVisit::BSVisitControl::kContinue;
            auto* skin = geometry->GetGeometryRuntimeData().skinInstance.get();
            auto* data = skin ? skin->skinData.get() : nullptr;
            if (!skin || !data || !skin->bones || !data->boneData) return RE::BSVisit::BSVisitControl::kContinue;
            for (std::uint32_t i = 0; i < data->GetBoneCount(); ++i) {
                if (skin->bones[i] != head) continue;
                const auto posed = head->world * data->boneData[i].skinToBone;
                const auto candidate = posed.rotate.Transpose() * copy->world.rotate;
                for (int row = 0; row < 3; ++row) for (int col = 0; col < 3; ++col) {
                    if (!std::isfinite(candidate.entry[row][col])) return RE::BSVisit::BSVisitControl::kContinue;
                }
                rotation = candidate;
                return RE::BSVisit::BSVisitControl::kStop;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return rotation;
    }

    bool RetintHairGeometry(RE::BSGeometry* a_geometry, const RE::NiColor& a_colour);
    bool WardrobeHairTint(RE::Actor* a_actor, RE::NiColor& a_out);

    void LoadPersonHead(std::uint32_t a_formId)
    {
        RemovePerson(false);
        SetPersonStatus(PersonStatus::Loading);
        if (g_personSlot == 0) g_peopleNoHead = false;
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_formId);
        if (actor && actor->IsPlayerRef() && PlayerOutfitInventoryBusy()) {
            logger::warn("DovahHub: player head skipped while inventory extra-data is busy");
            SetPersonStatus(PersonStatus::Failed);
            return;
        }
        if (auto* race = actor ? actor->GetRace() : nullptr; race && !race->data.flags.any(RE::RACE_DATA::Flag::kFaceGenHead)) {
            RE::NiPointer<RE::NiNode> creature;
            const auto* skin = actor->GetSkin();
            const CreatureKey creatureKey{ a_formId, race->GetFormID(), skin ? skin->GetFormID() : 0u };
            if (const auto it = g_creatureCopies->find(creatureKey); it != g_creatureCopies->end()) {
                creature = it->second;
            } else {
                creature = DovahHub::LoadCreaturePreview(actor);
                if (creature) {
                    g_creatureCopies->emplace(creatureKey, creature);
                }
            }
            if (creature) {
                BeginPerson(std::move(creature), true, a_formId);
                g_person.creature = true;
                return;
            }
            logger::info("DovahHub: person {:08X}: creature unavailable; trying original FaceGeom", a_formId);
        }
        const auto key = FaceGenKeyFor(actor);
        const std::string path = key ? FaceGeomPath(*key) : std::string{};
        RE::NiPointer<RE::NiNode> head;
        bool liveHead = false;
        if (path.empty() || !GameFileExists(path)) {
            head = LoadLivePersonHead(actor);
            liveHead = static_cast<bool>(head);
            logger::info("DovahHub: person {:08X} has no exported FaceGen head{}{}; loaded-head fallback {}", a_formId,
                         path.empty() ? "" : " at ", path, liveHead ? "available" : "unavailable (visit NPC or assign a picture)");
        } else {
            logger::info("DovahHub: person {:08X} head: loading {}", a_formId, path);
            head = LoadModelCopy(path);
            if (!head) {
                head = LoadLivePersonHead(actor);
                liveHead = static_cast<bool>(head);
            }
        }
        if (!head) {
            if (g_personSlot == 0) g_peopleNoHead = true;
            SetPersonStatus(PersonStatus::Empty);
            return;
        }
        if (const auto repaired = !liveHead && key ? RepairMissingFaceTint(head.get(), *key) : 0; repaired > 0) {
            logger::info("DovahHub: person {:08X} head: repaired {} missing FaceTint path(s) with {}", a_formId, repaired, FaceTintPath(*key));
        }
        const auto headgear = HeadgearModelsFor(actor);
        std::vector<RE::NiPointer<RE::NiNode>> attachments;
        const auto loadAttachments = [&](const std::vector<std::string>& models) {
            for (const auto& attachment : models) {
                auto model = LoadModelCopy(attachment);
                if (!model) continue;
                const auto culled = CullHeadAttachmentBodies(model.get());
                const bool drawable = HasHeadAttachmentGeometry(model.get());
                logger::info("DovahHub: person {:08X}: head attachment {}: {} body shape(s) culled, drawable {}",
                    a_formId, attachment, culled, drawable);
                if (drawable) attachments.push_back(std::move(model));
            }
        };
        loadAttachments(headgear);
        const bool underHeadgear = !attachments.empty();
        if (!underHeadgear) {
            // Failed/rejected headgear must not leave a bald FaceGen head.
            loadAttachments(HairModelsFor(actor));
        }
        // A wig loaded from its file has the model's own hair colour; the game tints it with the
        // wearer's when they put it on, so do the same here (and on a head from its file).
        if (RE::NiColor tint; actor && WardrobeHairTint(actor, tint)) {
            int tinted = 0;
            const auto retint = [&](RE::NiNode* a_root) {
                RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
                    tinted += RetintHairGeometry(a_geometry, tint) ? 1 : 0;
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            };
            for (auto& attachment : attachments) retint(attachment.get());
            if (!liveHead) retint(head.get());
            if (tinted > 0) logger::info("DovahHub: person {:08X} head: {} hair material(s) tinted", a_formId, tinted);
        }
        BeginPerson(std::move(head), false, a_formId);
        g_person.liveHead = liveHead;
        if (liveHead && actor && actor->IsPlayerRef() && g_person.node) {
            g_person.baseRotate = PlayerHeadPortraitRotation(g_person.node.get());
        }
        // Private attachment copies have had body shapes culled already. UpdatePerson attaches them
        // after placing the head, then aligns their head bones, so a collision body no longer drops
        // the whole wig.
        g_person.wigs = std::move(attachments);
        g_person.headgear = underHeadgear;
    }

    void ClearPreviewCullCache(RE::NiAVObject& object)
    {
        // BSCullingProcess::Process1 trusts kNotVisible without a frustum test when kPreProcessedNode
        // is set, and the live actor's cached result is wrong for its moved/scaled copy. Opt the copy
        // out of the cache only, so the menu culler runs a fresh test.
        object.GetFlags().reset(RE::NiAVObject::Flag::kPreProcessedNode);
    }

    void HoldPreviewFades(const std::vector<RE::BSFadeNode*>& fades)
    {
        for (auto* fade : fades) {
            if (!fade) continue;
            // BSFadeNode::OnVisible can apply distance fading after our scene update; the engine skips it
            // when IgnoreFade is set and both fade values are 1. Only on retained preview copies, never
            // the live actor.
            fade->GetFlags().set(RE::NiAVObject::Flag::kIgnoreFade);
            fade->fadeAmount = 1.0f;
            fade->GetRuntimeData().currentFade = 1.0f;
        }
    }

    void UpdatePerson(RE::Inventory3DManager& a_manager)
    {
        if (!g_person.wanted || !g_person.node) {
            return;
        }
        auto& runtime = a_manager.GetRuntimeData();
        // The game swapped or unloaded the carrier under the preview: leave the parent held from before,
        // and join the new carrier next frame.
        if (g_person.attached && !PersonCarrierCurrent()) {
            if (g_person.parent) {
                g_person.parent->DetachChild(g_person.node.get());
            }
            logger::info("DovahHub: person {:08X}: the game changed the preview's carrier model; attaching to the new one", g_person.formId);
            g_person.attached = false;
            g_person.carrier.reset();
            g_person.parent.reset();
            return;
        }
        if (!g_person.attached) {
            if (runtime.loadTask || runtime.loadedModels.empty() || !runtime.loadedModels.back().spModel) {
                return;
            }
            auto* carrier = runtime.loadedModels.back().spModel.get();
            if (!carrier->parent) {
                return;
            }
            g_person.carrier = RE::NiPointer<RE::NiAVObject>(carrier);
            g_person.parent = RE::NiPointer<RE::NiNode>(carrier->parent);
            g_person.node->local.translate = g_item3DTarget.centre;
            g_person.node->local.scale = 1.0f;
            g_person.node->local.rotate = g_person.baseRotate;
            g_person.parent->AttachChild(g_person.node.get(), true);
            g_person.attached = true;
        }
        if (g_person.carrier) {
            g_person.carrier->SetAppCulled(true);
        }
        auto& node = *g_person.node;
        // A body copy carries the live actor's fade nodes, normally set by the world's culler each
        // frame. That doesn't run for the copy (and the game is paused), so a copy made at fade 0 drew
        // invisible. Held at 1.
        if (g_person.body || g_person.liveHead) {
            if (!g_person.fadesFound) {
                g_person.fadesFound = true;
                RE::BSVisit::TraverseScenegraphObjects(g_person.node.get(), [](RE::NiAVObject* a_object) {
                    if (auto* fade = a_object->AsFadeNode()) {
                        g_person.fades.push_back(fade);
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
                logger::info("DovahHub: person {:08X} body: {} fade node(s), first at fade {:.2f}", g_person.formId, g_person.fades.size(),
                             g_person.fades.empty() ? -1.0f : g_person.fades.front()->GetRuntimeData().currentFade);
            }
            HoldPreviewFades(g_person.fades);
        }
        // Drawn only while the page shows its box.
        node.SetAppCulled(!((PersonBoxShown() || g_personViewDrawing) && g_item3DBox.valid));
        if (!g_person.measured) {
            ++g_person.frames;
            if (g_person.frames == 2 && !g_person.body) {
                const int moved = g_person.liveHead ? 0 : FixRestPose(g_person.node.get());
                RE::NiUpdateData headData{};
                g_person.parent->Update(headData);
                auto* headBone = FindHeadBone(g_person.node.get());
                std::vector<RE::NiPointer<RE::NiNode>> kept;
                for (auto& wig : g_person.wigs) {
                    node.AttachChild(wig.get(), true);
                    RE::NiUpdateData wigData{};
                    g_person.parent->Update(wigData);
                    FixRestPose(wig.get());
                    // The wig's head bone onto the head's.
                    auto* wigBone = FindHeadBone(wig.get());
                    if (headBone && wigBone && wigBone != headBone && node.local.scale > 0.0001f) {
                        const auto delta = headBone->world.translate - wigBone->world.translate;
                        wig->local.translate += node.local.rotate.Transpose() * delta * (1.0f / node.local.scale);
                    }
                    g_person.parent->Update(wigData);
                    // A hood that didn't land on the head, or has nothing to draw, would leave the head
                    // bald once its hair is hidden: it is dropped, and the head keeps its own hair.
                    if (g_person.headgear && headBone) {
                        const float reach = 35.0f * node.local.scale;
                        float nearest = -1.0f;
                        RE::BSVisit::TraverseScenegraphGeometries(wig.get(), [&](RE::BSGeometry* a_geometry) {
                            const auto& bound = a_geometry->worldBound;
                            auto* shape = a_geometry->AsTriShape();
                            if (a_geometry->GetAppCulled() || !(bound.radius > 0.0f) || bound.radius > reach ||
                                (shape && shape->GetTrishapeRuntimeData().triangleCount == 0)) {
                                return RE::BSVisit::BSVisitControl::kContinue;
                            }
                            const RE::NiPoint3 d = bound.center - headBone->world.translate;
                            const float distance = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                            if (nearest < 0.0f || distance < nearest) nearest = distance;
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                        if (nearest < 0.0f || nearest > reach) {
                            logger::info("DovahHub: person {:08X} head: headgear left off, it isn't on the head (nearest piece {:.1f}, reach {:.1f})",
                                         g_person.formId, nearest, reach);
                            node.DetachChild(wig.get());
                            continue;
                        }
                    }
                    kept.push_back(wig);
                }
                g_person.wigs = std::move(kept);
                if (g_person.headgear && !g_person.wigs.empty()) {
                    std::vector<RE::BSGeometry*> hood;
                    for (auto& wig : g_person.wigs) {
                        RE::BSVisit::TraverseScenegraphGeometries(wig.get(), [&](RE::BSGeometry* a_geometry) {
                            hood.push_back(a_geometry);
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                    }
                    logger::info("DovahHub: person {:08X} head: {} FaceGen hair shape(s) hidden beneath {} headgear model(s)", g_person.formId,
                                 HideFaceGenHairUnderHeadgear(g_person.node.get(), hood), g_person.wigs.size());
                }
                logger::info("DovahHub: person {:08X} head: rest pose moved {} bone(s), {} worn hair piece(s) kept", g_person.formId,
                             moved, g_person.wigs.size());
            }
            if (g_person.frames >= 3 && !(TargetRadiusUnits(g_person.body) > 0.0f)) {
                g_person.frames = 3;  // no box from the page yet
            } else if (g_person.frames >= 3) {
                float radius = node.worldBound.radius;
                RE::NiPoint3 centre = node.worldBound.center;
                const float wanted = TargetRadiusUnits(g_person.body);
                // A body's bound can take in far-off pieces and centre it off the box, so measure from the
                // feet (skeleton root) to the head bone plus a little for the hair. A head's bound can also
                // take in a stray piece far from the face; only parts near the head bone count.
                if (!g_person.body) {
                    if (auto* headBone = FindHeadBone(g_person.node.get())) {
                        const RE::NiPoint3 bone = headBone->world.translate;
                        const float reach = 35.0f * node.local.scale;
                        bool any = false;
                        RE::NiPoint3 low{}, high{};
                        int kept = 0, dropped = 0;
                        RE::BSVisit::TraverseScenegraphGeometries(g_person.node.get(), [&](RE::BSGeometry* a_geometry) {
                            if (a_geometry->GetAppCulled()) return RE::BSVisit::BSVisitControl::kContinue;
                            const auto& bound = a_geometry->worldBound;
                            const RE::NiPoint3 d = bound.center - bone;
                            if (!(bound.radius > 0.0f) || std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) > reach || bound.radius > reach) {
                                ++dropped;
                                return RE::BSVisit::BSVisitControl::kContinue;
                            }
                            const RE::NiPoint3 r{ bound.radius, bound.radius, bound.radius };
                            const RE::NiPoint3 a = bound.center - r, b = bound.center + r;
                            if (!any) {
                                low = a, high = b, any = true;
                            } else {
                                low = { (std::min)(low.x, a.x), (std::min)(low.y, a.y), (std::min)(low.z, a.z) };
                                high = { (std::max)(high.x, b.x), (std::max)(high.y, b.y), (std::max)(high.z, b.z) };
                            }
                            ++kept;
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                        if (any && dropped > 0) {
                            const RE::NiPoint3 size = high - low;
                            const float nearRadius = 0.5f * (std::max)({ size.x, size.y, size.z });
                            logger::info("DovahHub: person {:08X} head: {} piece(s) far from the head left out of the fit (bound {:.1f} -> {:.1f})",
                                         g_person.formId, dropped, radius, nearRadius);
                            centre = (low + high) * 0.5f;
                            radius = nearRadius;
                        }
                        // Frame heads on the head mesh itself (the FaceGen piece named "...Head...", else the largest
                        // head-sized piece by the head bone), not the hair, so every face comes out the same size.
                        const float s0 = node.local.scale;
                        RE::NiPoint3 faceCentre{};
                        float faceRadius = 0.0f;
                        bool named = false;
                        std::string faceName;
                        RE::BSVisit::TraverseScenegraphGeometries(g_person.node.get(), [&](RE::BSGeometry* a_geometry) {
                            if (a_geometry->GetAppCulled()) return RE::BSVisit::BSVisitControl::kContinue;
                            const auto& bound = a_geometry->worldBound;
                            const RE::NiPoint3 d = bound.center - bone;
                            const float distance = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                            if (bound.radius < 7.0f * s0 || bound.radius > 18.0f * s0 || distance > 16.0f * s0) {
                                return RE::BSVisit::BSVisitControl::kContinue;
                            }
                            std::string name = a_geometry->name.c_str() ? a_geometry->name.c_str() : "";
                            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                            const bool isHead = name.find("head") != std::string::npos && name.find("hair") == std::string::npos;
                            if ((isHead && !named) || (isHead == named && bound.radius > faceRadius)) {
                                named = isHead;
                                faceCentre = bound.center;
                                faceRadius = bound.radius;
                                faceName = a_geometry->name.c_str() ? a_geometry->name.c_str() : "";
                            }
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                        if (faceRadius > 0.0f) {
                            logger::info("DovahHub: person {:08X} head: framed on '{}' (radius {:.1f}{}; whole head {:.1f})", g_person.formId,
                                         faceName, faceRadius, named ? "" : ", by size", radius);
                            centre = faceCentre;
                            radius = faceRadius * 1.3f;
                        }
                    }
                }
                if (g_person.body && !g_person.creature) {
                    if (const auto headPosition = FindBodyHeadPosition(g_person.node.get(), g_person.formId)) {
                        const RE::NiPoint3 feet = node.world.translate;
                        const RE::NiPoint3 up = *headPosition - feet;
                        const float height = std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
                        if (height > 1.0f && std::isfinite(height)) {
                            const RE::NiPoint3 top = feet + up * ((height + 14.0f * node.local.scale) / height);
                            logger::info("DovahHub: person {:08X} body: bound radius {:.1f} at ({:.1f}, {:.1f}, {:.1f}); feet ({:.1f}, {:.1f}, {:.1f}), head ({:.1f}, {:.1f}, {:.1f})",
                                         g_person.formId, radius, centre.x, centre.y, centre.z, feet.x, feet.y, feet.z,
                                         headPosition->x, headPosition->y, headPosition->z);
                            centre = (feet + top) * 0.5f;
                            radius = (height + 14.0f * node.local.scale) * 0.5f;
                        }
                    } else {
                        logger::info("DovahHub: person {:08X} body: no head bone; fitted by its bound", g_person.formId);
                    }
                }
                if (radius > 0.01f && std::isfinite(radius) && wanted > 0.0f && node.local.scale > 0.0001f) {
                    g_person.fit = std::clamp(wanted / radius * node.local.scale, 0.01f, 100.0f);
                    g_person.centreOffset = node.local.rotate.Transpose() * (centre - node.local.translate) *
                                            (1.0f / node.local.scale);
                    g_person.measured = true;
                    SetPersonStatus(PersonStatus::Ready);
                    logger::info("DovahHub: person {:08X} {}: bound radius {:.1f}, wanted {:.1f} -> fit {:.2f}; box ({:.0f}, {:.0f}, {:.0f} x {:.0f}) {}",
                                 g_person.formId, g_person.body ? "body" : "head", radius, wanted, g_person.fit, g_item3DBox.x,
                                 g_item3DBox.y, g_item3DBox.w, g_item3DBox.h, PersonBoxShown() ? "shown" : "hidden");
                } else if (g_person.frames > 120) {
                    SetPersonStatus(PersonStatus::Failed);
                    g_person.measured = true;
                }
            }
        }
        if (g_person.measured && g_person.body && ++g_person.placedFrames == 6) {
            const auto headPosition = FindBodyHeadPosition(g_person.node.get(), g_person.formId);
            logger::info("DovahHub: person {:08X} body placed: root ({:.1f}, {:.1f}, {:.1f}) scale {:.3f}, head bone {}, target ({:.1f}, {:.1f}, {:.1f}), culled {}",
                         g_person.formId, node.world.translate.x, node.world.translate.y, node.world.translate.z, node.world.scale,
                         headPosition ? std::format("({:.1f}, {:.1f}, {:.1f})", headPosition->x, headPosition->y,
                                                    headPosition->z) :
                                    std::string("none"),
                         g_item3DTarget.centre.x, g_item3DTarget.centre.y, g_item3DTarget.centre.z, node.GetAppCulled());
        }
        const bool coverBounds = g_person.measured;
        if (g_person.measured) {
            // The page's camera: yaw 90 faces them (Meridian's convention).
            constexpr float toRadians = 3.14159265f / 180.0f;
            const RE::NiMatrix3 turn(-PersonCameraPitch() * toRadians, 0.0f, (PersonCameraYaw() - 90.0f) * toRadians);
            const float scale = g_person.fit * std::clamp(PersonCameraZoom(), 0.3f, 3.0f);
            node.local.rotate = turn * g_person.baseRotate;
            node.local.scale = scale;
            node.local.translate = g_item3DTarget.centre - node.local.rotate * (g_person.centreOffset * scale);
        }
        RE::NiUpdateData data{};
        if (g_person.body || g_person.liveHead) {
            // Moving the preview must update the entire copied skeleton,
            // including branches marked for selective updates in the world.
            data.flags.set(RE::NiUpdateData::Flag::kDirty, RE::NiUpdateData::Flag::kDisableCollision);
        }
        g_person.parent->Update(data);
        if (g_person.body || g_person.liveHead) {
            // Reassert after copied controllers, including the OnVisible
            // opt-out: the renderer's culling pass follows this update.
            HoldPreviewFades(g_person.fades);
        }
        // A skinned piece's bound stays where the mesh was authored, not where its bones put it. Once
        // the person is scaled up to fill the box, that bound can fall outside the camera and the
        // piece is skipped, so every bound in the copy is set to the box's sphere after the update.
        if (coverBounds) {
            const float cover = (std::max)(TargetRadiusUnits(g_person.body) * 2.0f, 1.0f);
            const bool copied = (g_person.body && !g_person.creature) || g_person.liveHead;
            RE::BSVisit::TraverseScenegraphObjects(g_person.node.get(), [cover, copied](RE::NiAVObject* a_object) {
                if (copied) ClearPreviewCullCache(*a_object);
                a_object->worldBound.center = g_item3DTarget.centre;
                a_object->worldBound.radius = cover;
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }
    }

    // Portraits: the box copied out of the frame right after the game draws
    // it (before PrismaUI's page), saved as a PNG by miniz on a worker.
    struct PortraitRequest
    {
        bool pending = false;
        std::uint32_t formId = 0;
        std::string name;
        int frames = 0;
        bool card = false;  // the Character card's picture, not a portrait
        std::uint64_t generation = 0;
        // DHUB-51: a module's capture of its preview, cropped and scaled to outW x outH (0: as shown).
        std::uint64_t moduleTicket = 0;
        std::uint32_t moduleHandle = 0;
        std::uint32_t outW = 0;
        std::uint32_t outH = 0;
        std::string module;
        std::string moduleToken;  // the page's capture call to answer, when it came from the page
        // DHUB-274: frames ready in a row; the picture waits 4 of them, whatever came before. Last, so the requests
        // made by position ({ true, formId, name, 0, card, generation }) still fill the fields they did.
        int readyFrames = 0;
    };
    PortraitRequest g_portraitRequest;  // game thread
    // Any thread: GetCaptureStatus and GetCapturePath read it.
    DovahHub::ModulePreviews::Captures g_moduleCaptures{ static_cast<std::uint64_t>(std::time(nullptr)) };

    // The page's capture call gets {status, path, reason}; the ticket's state is what the module's DLL reads.
    void FinishModuleCapture(const PortraitRequest& a_request, bool a_ok, std::string_view a_reason)
    {
        g_moduleCaptures.Finish(a_request.moduleTicket, a_ok, a_reason);
        const auto path = g_moduleCaptures.PathOf(a_request.moduleTicket);
        logger::info("DovahHub: module {}: preview {} capture {} {}{}", a_request.module, a_request.moduleHandle, a_request.moduleTicket,
                     a_ok ? "saved as " : "failed: ", a_ok ? path : std::string(a_reason));
        if (!a_request.moduleToken.empty()) {
            nlohmann::json reply = { { "status", a_ok ? "saved" : "failed" }, { "ticket", std::to_string(a_request.moduleTicket) } };
            if (a_ok) reply["path"] = path;
            else reply["reason"] = std::string(a_reason);
            DovahHub::Core::RunScript("window.dovahhubModuleCaptureReply && window.dovahhubModuleCaptureReply(" +
                                      EscapeJavaScriptString(a_request.moduleToken) + "," + reply.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");");
        }
    }

    bool PortraitCapturePending() { return g_portraitRequest.pending; }

    void SendPortraitSaved(std::uint32_t a_formId, std::string_view a_name, std::string_view a_reason);

    // The player's card picture, one per playthrough: a new character never shows another's face.
    std::string CardPictureName()
    {
        return "card-" + DovahHub::Scrapbook::PlaythroughToken() + ".png";
    }

    // A card picture goes back to the card, never into a portrait.
    void SendCardPicture(std::string_view a_name, std::string_view a_reason)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        const std::string picture = a_name.empty() ? std::string("null") : EscapeJavaScriptString("portraits/" + std::string(a_name));
        const std::string script = std::format("window.dovahhubCardPictureSaved && window.dovahhubCardPictureSaved({{\"picture\":{},\"reason\":{}}});",
            picture, EscapeJavaScriptString(std::string(a_reason)));
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    void ReplyPortrait(const PortraitRequest& a_request, std::string_view a_name, std::string_view a_reason)
    {
        if (a_request.moduleTicket) {
            FinishModuleCapture(a_request, false, a_reason);
            return;
        }
        if (a_request.card) {
            SendCardPicture(a_name, a_reason);
        } else {
            SendPortraitSaved(a_request.formId, a_name, a_reason);
        }
    }

    void FailCapture(const PortraitRequest& a_request, std::string_view a_why)
    {
        if (a_request.moduleTicket) {
            FinishModuleCapture(a_request, false, a_why);
            return;
        }
        logger::info("DovahHub: {} of {:08X} not saved: {}", a_request.card ? "card picture" : "portrait", a_request.formId, a_why);
        ReplyPortrait(a_request, {}, "failed");
    }

    // Why a capture still waiting can't be taken yet: the reason it gives if it never can (DHUB-112).
    std::string CaptureNotReadyReason()
    {
        if (!g_personBoxVisible.load()) return "its box isn't on screen (scrolled out of view, or its tab is hidden)";
        if (!g_item3DBox.valid || g_item3DBox.w < 64 || g_item3DBox.h < 64)
            return std::format("its box is {:.0f} x {:.0f} on screen; it needs 64 x 64", g_item3DBox.w, g_item3DBox.h);
        if (g_personStatus.load() != static_cast<int>(PersonStatus::Ready)) return "the preview wasn't drawn";
        return "the preview wasn't placed in its box";
    }

    void SavePortraitPixels(const PortraitRequest& request, std::vector<std::uint8_t> rgba, UINT width, UINT height);

    void CapturePortraitIfAsked()
    {
        if (!g_portraitRequest.pending) {
            return;
        }
        if (g_portraitRequest.generation != g_characterGeneration.load()) {
            if (g_portraitRequest.moduleTicket) FinishModuleCapture(g_portraitRequest, false, "a save was loaded");
            g_portraitRequest = PortraitRequest{};
            return;
        }
        // A module's preview that left the surface (its tab was left, or another preview took it).
        if (g_portraitRequest.moduleTicket && g_modulePreviewShown != g_portraitRequest.moduleHandle) {
            const auto gone = g_portraitRequest;
            g_portraitRequest = PortraitRequest{};
            ReplyPortrait(gone, {}, "the preview is no longer shown");
            return;
        }
        // DHUB-226: with an own view the picture comes from its texture once it has drawn the person, on screen or not.
        const bool viewed = PersonViewOpen();
        const bool ready = g_person.measured && g_personStatus.load() == static_cast<int>(PersonStatus::Ready) &&
                           (viewed ? PersonViewPortraitReady() && g_personBox.w >= 64 && g_personBox.h >= 64 :
                                     g_personBoxVisible.load() && g_item3DBox.valid && g_item3DBox.w >= 64 && g_item3DBox.h >= 64);
        if (!ready) {
            g_portraitRequest.readyFrames = 0;
            if (++g_portraitRequest.frames > 600) {
                const auto failed = g_portraitRequest;
                g_portraitRequest = PortraitRequest{};
                FailCapture(failed, "not taken in 600 frames: " + CaptureNotReadyReason());
            }
            return;
        }
        // DHUB-274: 4 frames ready in a row before the picture. The frames it waited to be ready used to count
        // towards these, so a person who had only just drawn was taken at once.
        if (++g_portraitRequest.readyFrames < 4) {
            return;
        }
        const auto request = g_portraitRequest;
        g_portraitRequest = PortraitRequest{};
        if (viewed) {
            if (!PersonViewReadPortrait(request)) FailCapture(request, "the view's texture couldn't be copied");
            return;
        }
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        auto* context = renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context) : nullptr;
        ID3D11RenderTargetView* target = nullptr;
        if (context) {
            context->OMGetRenderTargets(1, &target, nullptr);
        }
        ID3D11Resource* resource = nullptr;
        if (target) {
            target->GetResource(&resource);
            target->Release();
        }
        ID3D11Texture2D* texture = nullptr;
        if (!resource || FAILED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) || !texture) {
            if (resource) resource->Release();
            FailCapture(request, context ? "the frame couldn't be read (no render target)" : "the frame couldn't be read (no renderer)");
            return;
        }
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        const int format = static_cast<int>(desc.Format);
        const bool rgba8 = format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        const bool bgra8 = format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        const bool rgb10 = format == DXGI_FORMAT_R10G10B10A2_UNORM;
        const double sx = desc.Width / g_item3DBox.viewW, sy = desc.Height / g_item3DBox.viewH;
        const UINT left = static_cast<UINT>(std::clamp(std::floor(g_item3DBox.x * sx), 0.0, desc.Width - 1.0));
        const UINT top = static_cast<UINT>(std::clamp(std::floor(g_item3DBox.y * sy), 0.0, desc.Height - 1.0));
        const UINT right = static_cast<UINT>(std::clamp(std::ceil((g_item3DBox.x + g_item3DBox.w) * sx), left + 1.0, static_cast<double>(desc.Width)));
        const UINT bottom = static_cast<UINT>(std::clamp(std::ceil((g_item3DBox.y + g_item3DBox.h) * sy), top + 1.0, static_cast<double>(desc.Height)));
        UINT width = right - left, height = bottom - top;
        ID3D11Device* device = nullptr;
        ID3D11Texture2D* staging = nullptr;
        if (desc.SampleDesc.Count == 1 && (rgba8 || bgra8 || rgb10)) {
            context->GetDevice(&device);
            D3D11_TEXTURE2D_DESC copyDesc{};
            copyDesc.Width = width;
            copyDesc.Height = height;
            copyDesc.MipLevels = 1;
            copyDesc.ArraySize = 1;
            copyDesc.Format = desc.Format;
            copyDesc.SampleDesc.Count = 1;
            copyDesc.Usage = D3D11_USAGE_STAGING;
            copyDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (device) {
                device->CreateTexture2D(&copyDesc, nullptr, &staging);
            }
        }
        std::vector<std::uint8_t> rgba;
        if (staging) {
            const D3D11_BOX region{ left, top, 0, right, bottom, 1 };
            context->CopySubresourceRegion(staging, 0, 0, 0, 0, resource, 0, &region);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
                rgba.resize(static_cast<std::size_t>(width) * height * 4);
                for (UINT y = 0; y < height; ++y) {
                    const auto* row = static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch;
                    auto* out = rgba.data() + static_cast<std::size_t>(y) * width * 4;
                    for (UINT x = 0; x < width; ++x) {
                        const auto* p = row + x * 4;
                        if (rgb10) {
                            const std::uint32_t v = p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
                            out[x * 4 + 0] = static_cast<std::uint8_t>((v & 0x3FF) >> 2);
                            out[x * 4 + 1] = static_cast<std::uint8_t>(((v >> 10) & 0x3FF) >> 2);
                            out[x * 4 + 2] = static_cast<std::uint8_t>(((v >> 20) & 0x3FF) >> 2);
                        } else if (rgba8) {
                            out[x * 4 + 0] = p[0], out[x * 4 + 1] = p[1], out[x * 4 + 2] = p[2];
                        } else {
                            out[x * 4 + 0] = p[2], out[x * 4 + 1] = p[1], out[x * 4 + 2] = p[0];
                        }
                        out[x * 4 + 3] = 255;
                    }
                }
                context->Unmap(staging, 0);
            }
            staging->Release();
        }
        if (device) device->Release();
        texture->Release();
        resource->Release();
        if (rgba.empty()) {
            FailCapture(request, desc.SampleDesc.Count != 1 ? std::format("the frame is multisampled ({} samples)", desc.SampleDesc.Count)
                                 : std::format("frame format {} can't be read", format));
            return;
        }
        logger::info("DovahHub: portrait of {:08X}: {} x {} from the frame", request.formId, width, height);
        SavePortraitPixels(request, std::move(rgba), width, height);
    }

    // DHUB-226: a picture's pixels, from the frame or from an own view's texture, to its PNG (portrait, card picture or a
    // module's capture), written on the disk workers; the names, folders, known.txt and head stamps as they always were.
    void SavePortraitPixels(const PortraitRequest& request, std::vector<std::uint8_t> rgba, UINT width, UINT height)
    {
        auto path = GetPortraitDirectory() / request.name;
        if (request.moduleTicket) {
            const auto outW = request.outW ? request.outW : width, outH = request.outH ? request.outH : height;
            const auto crop = DovahHub::ModulePreviews::CropToAspect(width, height, outW, outH);
            auto scaled = DovahHub::ModulePreviews::CropAndScale(rgba, width, height, crop, outW, outH);
            if (scaled.empty()) {
                logger::warn("DovahHub: module {}: capture {} x {} refused: the preview shows at {} x {} (never scaled up)", request.module,
                             outW, outH, crop.w, crop.h);
                ReplyPortrait(request, {}, "bigger than the preview on screen");
                return;
            }
            rgba = std::move(scaled);
            width = outW;
            height = outH;
            path = DovahHub::Core::CaptureFile(request.moduleTicket);  // DHUB-240: the pictures folder, or the page folder for API 1.0
        }
        logger::info("DovahHub: portrait of {:08X}: {} x {}, writing {}", request.formId, width, height,
                     request.moduleTicket ? path.filename().string() : request.name);
        // DHUB-193: on the shared disk workers; with too many waiting it fails as a write that didn't happen.
        DovahHub::PostDiskWork([path, pixels = std::move(rgba), width, height, formId = request.formId, name = request.name, request]() {
            std::size_t length = 0;
            void* png = tdefl_write_image_to_png_file_in_memory_ex(pixels.data(), static_cast<int>(width), static_cast<int>(height), 4,
                                                                   &length, MZ_DEFAULT_LEVEL, MZ_FALSE);
            bool ok = false;
            if (png) {
                std::error_code error;
                std::filesystem::create_directories(path.parent_path(), error);
                std::ofstream file(path, std::ios::binary | std::ios::trunc);
                file.write(static_cast<const char*>(png), static_cast<std::streamsize>(length));
                ok = file.good();
                mz_free(png);
            }
            DovahHub::GameThread::Defer([ok, formId, name, request]() {
                if (request.moduleTicket) {
                    FinishModuleCapture(request, ok, ok ? "saved" : "not written");
                    return;
                }
                if (request.generation != g_characterGeneration.load()) return;
                if (!ok) {
                    logger::warn("DovahHub: portrait of {:08X} not written", formId);
                    ReplyPortrait(request, {}, "failed");
                    return;
                }
                if (request.card) {
                    logger::info("DovahHub: character card picture saved as {}", name);
                    SendCardPicture(name, "saved");
                    return;
                }
                g_autoPortraits.insert(name);
                StampHeadRules(name);
                BackUpPortraitFile(name);
                logger::info("DovahHub: portrait of {:08X} saved as {}", formId, name);
                SendPortraitSaved(formId, name, "saved");
            });
        }, [request]() {
            DovahHub::GameThread::Defer([request]() {
                if (request.moduleTicket) {
                    FinishModuleCapture(request, false, "not written");
                    return;
                }
                if (request.generation != g_characterGeneration.load()) return;
                logger::warn("DovahHub: portrait of {:08X} not written: too many pictures waiting", request.formId);
                ReplyPortrait(request, {}, "failed");
            });
        });
    }

    // ---- DHUB-19: the light a person is drawn in (src/PreviewLight.h) ----
    // The game's inventory scene lights the person with its menu lights (UI3DSceneManager), which are the vanilla
    // inventory's and tinted. Right before DovahHub's own Render of a person, each light becomes neutral daylight of the
    // same strength (times PersonLightBrightness); right after, the exact values go back, so the game's own item menus
    // never see the change. The hair and skin copies are untouched: only the lights change.
    std::atomic<int> g_personLightMode{ static_cast<int>(DovahHub::PreviewLight::Mode::Daylight) };  // [Preview] PersonLight
    std::atomic<float> g_personLightBrightness{ DovahHub::PreviewLight::kDefaultBrightness };       // [Preview] PersonLightBrightness
    struct SavedMenuLight
    {
        RE::NiPointer<RE::NiLight> light;
        RE::NiColor diffuse, ambient;
    };
    std::vector<SavedMenuLight> g_savedMenuLights;  // between one Render's before and after, on that thread
    std::mutex g_personLightMutex;
    std::string g_personLightInUse;  // the last rig logged, for the self-test (under g_personLightMutex)

    const char* LightSchemeName(RE::INTERFACE_LIGHT_SCHEME a_scheme)
    {
        switch (a_scheme) {
        case RE::INTERFACE_LIGHT_SCHEME::kJournal: return "Journal";
        case RE::INTERFACE_LIGHT_SCHEME::kInventory: return "Inventory";
        case RE::INTERFACE_LIGHT_SCHEME::kInventoryMagic: return "InventoryMagic";
        case RE::INTERFACE_LIGHT_SCHEME::kBook: return "Book";
        case RE::INTERFACE_LIGHT_SCHEME::kLoading: return "Loading";
        case RE::INTERFACE_LIGHT_SCHEME::kStats: return "Stats";
        case RE::INTERFACE_LIGHT_SCHEME::kLockpicking: return "Lockpicking";
        default: return "other";
        }
    }

    void ApplyPersonLight()
    {
        using namespace DovahHub::PreviewLight;
        g_savedMenuLights.clear();
        if (!g_person.wanted || !g_person.attached) return;
        auto* scene = RE::UI3DSceneManager::GetSingleton();
        if (!scene) return;
        const auto mode = static_cast<Mode>(g_personLightMode.load());
        const float brightness = ClampBrightness(g_personLightBrightness.load());
        std::string rig = std::format("scheme {}, {} light(s)", LightSchemeName(scene->currentlightScheme), scene->menuLights.size());
        for (auto* menuLight : scene->menuLights) {
            auto* bsLight = menuLight ? menuLight->light.get() : nullptr;
            auto* niLight = bsLight ? bsLight->light.get() : nullptr;
            if (!niLight) continue;
            auto& data = niLight->GetLightRuntimeData();
            const Rgb diffuse{ data.diffuse.red, data.diffuse.green, data.diffuse.blue }, ambient{ data.ambient.red, data.ambient.green, data.ambient.blue };
            rig += std::format("; {} diffuse {} ambient {} fade {:.2f} radius {:.0f}{}", bsLight->ambientLight ? "ambient" : bsLight->pointLight ? "point" : "light",
                               Describe(diffuse), Describe(ambient), data.fade, data.radius.x, menuLight->castsShadows ? " shadows" : "");
            if (mode != Mode::Daylight) continue;
            g_savedMenuLights.push_back({ RE::NiPointer<RE::NiLight>(niLight), data.diffuse, data.ambient });
            const auto day = Daylight(diffuse, brightness), dayAmbient = Daylight(ambient, brightness);
            data.diffuse = { day.r, day.g, day.b };
            data.ambient = { dayAmbient.r, dayAmbient.g, dayAmbient.b };
        }
        rig += mode == Mode::Daylight ? std::format(" -> neutral daylight, brightness {:.2f}", brightness) : std::string(" -> as the game lights it");
        const std::lock_guard lock{ g_personLightMutex };
        if (rig != g_personLightInUse) {
            g_personLightInUse = rig;
            logger::info("DovahHub: person preview light: {} (DovahHub.ini [Preview] PersonLight={}, PersonLightBrightness={:.2f})", rig, ModeName(mode), brightness);
        }
    }

    void RestorePersonLight()
    {
        for (auto& saved : g_savedMenuLights) {
            if (!saved.light) continue;
            auto& data = saved.light->GetLightRuntimeData();
            data.diffuse = saved.diffuse;
            data.ambient = saved.ambient;
        }
        g_savedMenuLights.clear();
    }

    void Game3DBeforeRender(RE::Inventory3DManager& a_manager)
    {
        ApplyItemFit(a_manager);
        UpdatePerson(a_manager);
        ApplyPersonLight();  // DHUB-19, after UpdatePerson has placed the person
    }

    void Game3DAfterRender(RE::Inventory3DManager& a_manager)
    {
        RestorePersonLight();  // DHUB-19: the game's lights back before anything else draws
        MeasureItemFit(a_manager);
        CapturePortraitIfAsked();
    }

    // An optional design for one actor, read on the game thread and discarded if the save changes.
    void OnWebGetArms(const char* a_payload)
    {
        const auto token = ExtractJsonStringField(a_payload, "token");
        if (token.empty() || token.size() > 80) return;
        const bool player = ExtractJsonBoolField(a_payload, "player", false);
        // The Family page's player card: the married couple's arms (DovahHeraldry's "impaled"), else the player's own.
        const bool impaled = player && ExtractJsonStringField(a_payload, "view") == "impaled";
        const double ref = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        const auto refId = ref >= 1.0 && ref <= 4294967295.0 && ref == std::floor(ref) ? static_cast<std::uint32_t>(ref) : 0;
        // DHUB-110: a gallery shield names its actor by key, as the module sent it.
        auto armsKey = ExtractJsonStringField(a_payload, "key");
        if (!DovahHub::Modules::IsArmsKey(armsKey)) armsKey.clear();
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([token, player, impaled, refId, armsKey, generation]() {
            if (generation != g_characterGeneration.load()) return;
            std::string svg;
            if (g_saveReady.load()) {
                const auto key = player ? std::string("player") : !armsKey.empty() ? armsKey : DovahHub::ApiKey(DovahHub::Core::ActorKey(refId));
                if (!key.empty()) {
                    if (const auto* api = DOVAHHERALDRY_API::RequestApi(); api && api->GetArmsSvg) {
                        const char* raw = impaled ? api->GetArmsSvg(key.c_str(), "impaled") : nullptr;
                        if (!raw) raw = api->GetArmsSvg(key.c_str(), "shield");
                        if (raw) {
                            const auto size = strnlen(raw, 256 * 1024 + 1);
                            if (size <= 256 * 1024) svg.assign(raw, size);
                        }
                    }
                }
            }
            DovahHub::Core::RunScript("window.dovahhubArmsReply && window.dovahhubArmsReply(" +
                                      EscapeJavaScriptString(token) + "," + EscapeJavaScriptString(svg) + ");");
        });
    }

    // People, Companions, Wardrobe and module previews draw with the game's copied-actor surface.
    void OnWebLoadPersonPortrait(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        if (!(refId >= 1.0 && refId <= 4294967295.0) || refId != std::floor(refId)) {
            DovahHub::GameThread::Defer([]() { RemovePerson(true); });
            return;
        }
        // "head" (the default): their FaceGen head file, for anyone. "body":
        // a copy of their live 3D, so only for people loaded nearby.
        const bool fullBody = ExtractJsonStringField(a_payload, "mode") == "body";
        const auto formId = static_cast<std::uint32_t>(refId);
        g_peopleNoHead = false;
        g_personStatus.store(static_cast<int>(PersonStatus::Loading));  // at once, for the page's polls
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([formId, fullBody, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            logger::info("DovahHub: person {:08X} {} request: game 3D active {}", formId,
                         fullBody ? "body" : "head", g_item3DActive.load());
            if (!g_item3DActive.load()) {
                g_personStatus.store(static_cast<int>(PersonStatus::Failed));
                return;
            }
            // LiveBodyPreviews=0: no live 3D is copied this session; the head shows instead, as it does for a
            // person whose copies are used up.
            if (fullBody && !g_liveBodyPreviews.load()) {
                logger::info("DovahHub: person {:08X}: live body previews are off (LiveBodyPreviews=0); showing the head", formId);
            }
            if (!(fullBody && g_liveBodyPreviews.load() && LoadPersonBody(formId))) {
                LoadPersonHead(formId);
            }
        });
    }

    // Every save request gets an answer, so the page's portrait studio can
    // move on: the saved file, or null with why ("nohead", "failed").
    void SendPortraitSaved(std::uint32_t a_formId, std::string_view a_name, std::string_view a_reason)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        const std::string portrait = a_name.empty() ? std::string("null") : EscapeJavaScriptString("portraits/" + std::string(a_name));
        const std::string script = std::format(
            "window.dovahhubPortraitSaved && window.dovahhubPortraitSaved({{\"refId\":{},\"portrait\":{},\"reason\":{}}});",
            a_formId, portrait, EscapeJavaScriptString(std::string(a_reason)));
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
        // DHUB-221: a picture saved again under the same name shows on the party card at once
        if (!a_name.empty()) ++CompanionHud::faceSaves;
    }

    // Character card picture: what the person box shows now (the Character tab's live player),
    // saved as portraits/card-player.png.
    void OnWebCardPicture(const char*)
    {
        DovahHub::GameThread::Defer([]() {
            if (!PersonShown()) {
                SendCardPicture({}, "nomodel");
                return;
            }
            if (g_portraitRequest.pending) {
                FailCapture(g_portraitRequest, "a newer picture was asked for before it was taken");
            }
            g_portraitRequest = PortraitRequest{ true, 0x14, CardPictureName(), 0, true, g_characterGeneration.load() };
        });
    }

    std::vector<std::uint8_t> DecodeBase64(std::string_view a_text)
    {
        static const auto table = []() {
            std::array<int, 256> t{};
            t.fill(-1);
            const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            for (int i = 0; i < 64; ++i) t[static_cast<unsigned char>(alphabet[i])] = i;
            return t;
        }();
        std::vector<std::uint8_t> out;
        out.reserve(a_text.size() * 3 / 4);
        std::uint32_t buffer = 0;
        int bits = 0;
        for (const char c : a_text) {
            if (c == '=') break;
            const int value = table[static_cast<unsigned char>(c)];
            if (value < 0) return {};  // not base64
            buffer = (buffer << 6) | static_cast<std::uint32_t>(value);
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                out.push_back(static_cast<std::uint8_t>((buffer >> bits) & 0xFF));
            }
        }
        return out;
    }

    // The finished card in base64 pieces (a PNG from the canvas, or raw RGBA when the canvas can't
    // make one). Saved as <SKSE log folder>/DovahHub/Cards/<name>-<date>.png.
    struct CardUpload { std::string id, name, format, data; int width = 0, height = 0, next = 0; std::uint64_t generation = 0; };
    CardUpload g_cardUpload;  // game thread

    void SendCardSaved(bool a_ok, std::string_view a_text)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) return;
        const auto script = std::format("window.dovahhubCardSaved && window.dovahhubCardSaved({{\"ok\":{},\"text\":{}}});",
            a_ok ? "true" : "false", EscapeJavaScriptString(std::string(a_text)));
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    void OnWebSaveCard(const char* a_payload)
    {
        const std::string payload = a_payload ? a_payload : "";
        if (payload.size() > 600 * 1024) return;
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([payload, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            const auto data = nlohmann::json::parse(payload, nullptr, false);
            if (!data.is_object()) return;
            const auto id = DovahHub::JsonRead::Value(data, "id", std::string{});
            const int index = DovahHub::JsonRead::Value(data, "index", -1), total = DovahHub::JsonRead::Value(data, "total", 0);
            if (id.empty() || index < 0 || total < 1 || total > 64 || index >= total) return;
            if (index == 0) {
                g_cardUpload = CardUpload{ id, DovahHub::JsonRead::Value(data, "name", std::string("Dragonborn")), DovahHub::JsonRead::Value(data, "format", std::string{}), {},
                    DovahHub::JsonRead::Value(data, "width", 0), DovahHub::JsonRead::Value(data, "height", 0), 0, generation };
            }
            if (g_cardUpload.id != id || g_cardUpload.next != index || g_cardUpload.generation != generation) return;  // out of order: ignore
            g_cardUpload.data += DovahHub::JsonRead::Value(data, "data", std::string{});
            ++g_cardUpload.next;
            if (g_cardUpload.next < total) return;
            auto upload = std::move(g_cardUpload);
            g_cardUpload = {};
            const auto cards = GetCharacterCardDirectory();
            if (cards.empty()) { SendCardSaved(false, "The SKSE log folder is unavailable."); return; }
            // A plain file name from the character's name.
            std::string stem;
            for (const char c : upload.name) {
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) stem += c;
                else if ((c == ' ' || c == '-' || c == '_') && !stem.empty() && stem.back() != '-') stem += '-';
            }
            if (stem.empty()) stem = "Dragonborn";
            if (stem.size() > 40) stem.resize(40);
            const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
            std::tm local{};
            localtime_s(&local, &now);
            char stamp[32];
            std::strftime(stamp, sizeof(stamp), "%Y-%m-%d-%H%M%S", &local);
            const auto path = cards / (stem + "-" + stamp + ".png");
            DovahHub::PostDiskWork([upload = std::move(upload), path, generation]() {  // DHUB-193
                auto bytes = DecodeBase64(upload.data);
                std::vector<std::uint8_t> png;
                if (upload.format == "png" && bytes.size() > 8 && bytes[0] == 0x89 && bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G') {
                    png = std::move(bytes);
                } else if (upload.format == "rgba" && upload.width > 0 && upload.height > 0 && upload.width <= 4096 && upload.height <= 4096 &&
                           bytes.size() == static_cast<std::size_t>(upload.width) * upload.height * 4) {
                    std::size_t length = 0;
                    if (void* encoded = tdefl_write_image_to_png_file_in_memory_ex(bytes.data(), upload.width, upload.height, 4, &length, MZ_DEFAULT_LEVEL, MZ_FALSE)) {
                        png.assign(static_cast<std::uint8_t*>(encoded), static_cast<std::uint8_t*>(encoded) + length);
                        mz_free(encoded);
                    }
                }
                bool ok = false;
                auto target = path;
                if (!png.empty()) {
                    std::error_code error;
                    std::filesystem::create_directories(path.parent_path(), error);
                    // Never overwrite: a second save in the same second gets -2, -3, ...
                    FILE* file = nullptr;
                    for (int n = 1; n < 100 && !file; ++n) {
                        target = n == 1 ? path : path.parent_path() / (path.stem().wstring() + L"-" + std::to_wstring(n) + path.extension().wstring());
                        if (_wfopen_s(&file, target.c_str(), L"wbx") != 0) file = nullptr;
                    }
                    if (file) {
                        ok = std::fwrite(png.data(), 1, png.size(), file) == png.size();
                        ok = std::fclose(file) == 0 && ok;
                    }
                }
                const auto shown = target.u8string();
                DovahHub::GameThread::Defer([ok, text = std::string(shown.begin(), shown.end()), generation]() {
                    if (generation != g_characterGeneration.load()) return;
                    logger::info("DovahHub: character card {} {}", ok ? "saved to" : "not saved:", text);
                    SendCardSaved(ok, ok ? text : std::string("The card could not be saved."));
                });
            }, [generation]() {
                DovahHub::GameThread::Defer([generation]() {
                    if (generation != g_characterGeneration.load()) return;
                    logger::info("DovahHub: character card not saved: too many pictures waiting");
                    SendCardSaved(false, std::string("The card could not be saved."));
                });
            });
        });
    }

    // Page: {refId} once a person's head is showing and they have no
    // portrait: save what the people box shows as their portrait.
    void OnWebSavePersonPortrait(const char* a_payload)
    {
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        if (!(refId >= 1.0 && refId <= 4294967295.0) || refId != std::floor(refId)) {
            return;
        }
        const auto formId = static_cast<std::uint32_t>(refId);
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([formId, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load()) return;
            const auto key = FaceGenKeyFor(RE::TESForm::LookupByID<RE::Actor>(formId));
            if (!key) {
                SendPortraitSaved(formId, {}, "nohead");
                return;
            }
            ListAutoPortraits();
            const auto name = AutoPortraitName(*key);
            if (g_autoPortraits.contains(name)) {
                SendPortraitSaved(formId, name, "saved");
                return;
            }
            if (g_portraitRequest.pending) {
                // A module's capture waiting here is answered too (its ticket would otherwise stay Pending).
                FailCapture(g_portraitRequest, "a newer picture was asked for before it was taken");
            }
            g_portraitRequest = PortraitRequest{ true, formId, name, 0, false, generation };
        });
    }


