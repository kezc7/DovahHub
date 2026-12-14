    // ---- DHUB-225 to DHUB-228: DovahHub's own person views (docs/OWN-PREVIEWS-DESIGN.md). Where the page host takes
    // GPU images (Magelight on its GPU renderer, asked each time a view starts), the person on the people surface is not
    // drawn under the page any more: inside the game 3D menu's PostDisplay, a scratch rectangle of the bound target is
    // set aside, the person is drawn there by Inventory3DManager::Render() as before (the game's own shaders and
    // lights), the rectangle is copied into the view's own texture and put back, and a small pass turns the backdrop
    // into transparency. Magelight shows that texture in the page's <img>. The clone path with its hole is unchanged
    // and stays the fallback. One view (the people surface) uses it in this cut; the slots, the budget and the stats
    // are built for up to kMaxViews. ----
    namespace PV = DovahHub::PreviewViews;

    std::atomic<bool> g_ownViewsSetting{ true };        // DovahHub.ini [Preview] OwnViews
    std::atomic<bool> g_freeBodyCopiesSetting{ true };  // DovahHub.ini [Preview] FreeBodyCopies
    std::atomic<float> g_viewBudgetSettingMs{ 0.0f };   // DovahHub.ini [Preview] ViewBudgetMs (0: by the game's state)
    std::atomic<bool> g_ownViewsOff{ false };           // a fault, a refused texture or an unreadable frame: off for the session
    std::string g_ownViewsOffReason;                    // game thread

    template <class T>
    void ReleaseCom(T*& a_object)
    {
        if (a_object) {
            a_object->Release();
            a_object = nullptr;
        }
    }

    // ---- DHUB-231: the idle a preview keeps playing while a page pauses the game ----
    namespace PI = DovahHub::PreviewIdle;
    std::atomic<bool> g_pausedIdleSetting{ true };  // DovahHub.ini [Preview] PausedIdle
    std::atomic<bool> g_pausedIdleOff{ false };     // a fault while a clip was read: off for the session

    // A track's bone on the copy: a node, or an entry of one of its flattened bone trees.
    struct IdleTarget
    {
        RE::NiPointer<RE::NiAVObject> node;
        RE::NiPointer<RE::NiAVObject> tree;
        std::uint32_t entry = 0;
    };

    // The clip, baked into DovahHub's own frames: nothing of the engine is kept once it is read.
    struct PersonIdle
    {
        bool picked = false;
        bool refused = false;  // not tried again until the game has run
        bool flipped = false;  // the clip's rotations are the transpose of the bones'
        std::string name;
        PI::Player player;
        int tracks = 0;
        int driven = 0;
        std::vector<IdleTarget> targets;  // one a track; an empty one is a bone the copy doesn't have
        std::vector<PI::Quat> frames;     // plan.frames x tracks
        double lastMs = 0.0;
        double applyMs = 0.0;
        int applied = 0;
    };

    struct PersonView
    {
        bool open = false;
        std::uint32_t formId = 0;
        // GPU objects, made for the view's size and the frame's format
        ID3D11Texture2D* save = nullptr;           // the frame's rectangle, set aside (frame format)
        ID3D11Texture2D* scratch = nullptr;        // the drawn rectangle (frame format, typeless)
        ID3D11ShaderResourceView* scratchSrv = nullptr;
        ID3D11Texture2D* view = nullptr;           // what Magelight shows (RGBA8, premultiplied)
        ID3D11RenderTargetView* viewRtv = nullptr;
        ID3D11ShaderResourceView* viewSrv = nullptr;
        std::uint32_t w = 0, h = 0, frameFormat = 0;
        PV::Pixels pixels = PV::Pixels::Unsupported;
        Host::Textures::ImageId image = 0;
        std::string imageUrl;
        std::string sentUrl;  // what the page was last told
        // turns
        int framesSinceStart = 0;
        int framesSinceDraw = 0;
        int waited = 0;
        int drawsSinceReady = 0;
        bool drawnOnce = false;
        bool newest = true;
        std::uint64_t lastSignature = 0;
        double lastCostMs = 0.0;
        PV::Stats stats;
        // the live actor's bones
        bool bonesBuilt = false;
        bool bonesStopped = false;
        RE::NiPointer<RE::NiAVObject> liveRoot;
        std::vector<std::pair<RE::NiPointer<RE::NiAVObject>, RE::NiPointer<RE::NiAVObject>>> bones;  // live, copy
        struct TreePair
        {
            RE::NiPointer<RE::NiAVObject> live, copy;  // BSFlattenedBoneTree both
        };
        std::vector<TreePair> trees;
        // a portrait read from the scratch texture
        ID3D11Texture2D* staging = nullptr;
        bool reading = false;
        int readFrames = 0;
        PortraitRequest readRequest;
        std::uint32_t readW = 0, readH = 0;
        PV::Pixels readPixels = PV::Pixels::Unsupported;
        // DHUB-231
        PersonIdle idle;

        void ReleaseTargets()
        {
            ReleaseCom(save);
            ReleaseCom(scratchSrv);
            ReleaseCom(scratch);
            ReleaseCom(viewSrv);
            ReleaseCom(viewRtv);
            ReleaseCom(view);
            w = h = frameFormat = 0;
        }
        void ForgetBones()
        {
            bones.clear();
            trees.clear();
            liveRoot.reset();
            bonesBuilt = false;
            bonesStopped = false;
            idle = PersonIdle{};
        }
    };
    std::array<PersonView, PV::kMaxViews> g_personViews;  // game thread; slot 0 is the people surface
    double g_personViewsStatsStart = 0.0;

    // ---- DHUB-229: several people at once. Slot 0 is the page's person surface; slots 1 and up are faces (the
    // Companions list's rows), heads only and only as GPU images. g_person and g_personBox hold the slot named by
    // g_personSlot; the others wait here until a PersonSlotScope swaps them in for a load or a draw. ----
    static_assert(PV::kMaxViews == kPersonSlots);
    struct PersonSlot
    {
        PersonState person;
        Item3DBox box;
    };
    std::array<PersonSlot, PV::kMaxViews> g_personSlots;  // game thread: every slot but the one in the globals now
    std::array<std::uint32_t, PV::kMaxViews> g_faceAsks{};  // the person the page last asked each face for (game thread)
    std::atomic<bool> g_liveFacesSetting{ true };            // DovahHub.ini [Preview] LiveFaces
    void SendBeforeImage(std::uint32_t a_formId, bool a_gpu, std::string_view a_url);
    void LetPersonBeforeGo(std::string_view a_why);

    PersonState& SlotPerson(std::size_t a_slot)
    {
        return a_slot == g_personSlot ? g_person : g_personSlots[a_slot].person;
    }

    class PersonSlotScope
    {
    public:
        explicit PersonSlotScope(std::size_t a_slot) :
            slot_(a_slot), previous_(g_personSlot)
        {
            if (slot_ == previous_) return;
            itemBox_ = g_item3DBox;
            itemTarget_ = g_item3DTarget;
            Swap(previous_, slot_);
        }
        ~PersonSlotScope()
        {
            if (slot_ == previous_) return;
            Swap(slot_, previous_);
            g_item3DBox = itemBox_;
            g_item3DTarget = itemTarget_;
        }
        PersonSlotScope(const PersonSlotScope&) = delete;
        PersonSlotScope& operator=(const PersonSlotScope&) = delete;

    private:
        static void Swap(std::size_t a_out, std::size_t a_in)
        {
            g_personSlots[a_out].person = std::move(g_person);
            g_personSlots[a_out].box = g_personBox;
            g_person = std::move(g_personSlots[a_in].person);
            g_personSlots[a_in].person = PersonState{};
            g_personBox = g_personSlots[a_in].box;
            g_personSlot = a_in;
        }
        std::size_t slot_;
        std::size_t previous_;
        Item3DBox itemBox_;
        Item3DTarget itemTarget_;
    };

    bool OtherPeopleShown()
    {
        for (std::size_t slot = 0; slot < g_personViews.size(); ++slot) {
            if (slot != g_personSlot && SlotPerson(slot).wanted) return true;
        }
        return false;
    }

    bool FacesOpen()
    {
        for (std::size_t slot = PV::kFirstFaceSlot; slot < PV::kFaceSlotEnd; ++slot) {
            if (g_personViews[slot].open) return true;
        }
        return false;
    }

    void SendFaceImage(std::size_t a_slot, std::uint32_t a_formId, bool a_gpu, std::string_view a_url)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        const std::string url = a_gpu && !a_url.empty() ? EscapeJavaScriptString(a_url) : std::string("null");
        const std::string script = std::format("window.dovahhubPersonFaceImage && window.dovahhubPersonFaceImage({{\"slot\":{},\"refId\":{},\"gpu\":{},\"url\":{}}});",
                                               a_slot, a_formId, a_gpu ? "true" : "false", url);
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    double PersonViewsNowMs()
    {
        LARGE_INTEGER frequency{}, now{};
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&now);
        return frequency.QuadPart ? static_cast<double>(now.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart) : 0.0;
    }

    void SendPersonImage(const PersonView& a_view, bool a_gpu)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        if (const auto slot = static_cast<std::size_t>(&a_view - g_personViews.data()); PV::IsFaceSlot(slot)) {
            SendFaceImage(slot, a_view.formId, a_gpu, a_view.imageUrl);  // DHUB-229
            return;
        } else if (slot == PV::kBeforeSlot) {
            SendBeforeImage(a_view.formId, a_gpu, a_view.imageUrl);  // DHUB-230
            return;
        }
        const std::string url = a_gpu && !a_view.imageUrl.empty() ? EscapeJavaScriptString(a_view.imageUrl) : std::string("null");
        const std::string script = std::format("window.dovahhubPersonImage && window.dovahhubPersonImage({{\"gpu\":{},\"url\":{},\"w\":{},\"h\":{}}});",
                                               a_gpu ? "true" : "false", url, a_view.w, a_view.h);
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // A clear 1 x 1 texture a closed view's image points at, so its own textures can go while the page may still name
    // the image (Magelight: unregister only once no page references it).
    ID3D11ShaderResourceView* g_emptyImageSrv = nullptr;
    ID3D11ShaderResourceView* EmptyImageSrv(ID3D11Device* a_device)
    {
        if (g_emptyImageSrv || !a_device) {
            return g_emptyImageSrv;
        }
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = desc.Height = 1;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        const std::uint32_t clear = 0;
        const D3D11_SUBRESOURCE_DATA data{ &clear, 4, 4 };
        ID3D11Texture2D* texture = nullptr;
        if (SUCCEEDED(a_device->CreateTexture2D(&desc, &data, &texture)) && texture) {
            a_device->CreateShaderResourceView(texture, nullptr, &g_emptyImageSrv);
            texture->Release();
        }
        return g_emptyImageSrv;
    }

    ID3D11Device* GameDevice()
    {
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        return renderer ? reinterpret_cast<ID3D11Device*>(renderer->GetRuntimeData().forwarder) : nullptr;
    }

    ID3D11DeviceContext* GameContext()
    {
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        return renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context) : nullptr;
    }

    // A view stops: no more draws, its textures go, its image points at the clear one. The page is told first.
    void ClosePersonView(PersonView& a_view, std::string_view a_why)
    {
        if (!a_view.open && !a_view.view && !a_view.reading) {
            return;
        }
        if (a_view.open) {
            logger::info("DovahHub: own person view of {:08X} closed ({}); {}", a_view.formId, a_why,
                         PV::Describe(a_view.stats, (std::max)(1.0, PersonViewsNowMs() - g_personViewsStatsStart)));
        }
        a_view.open = false;
        SendPersonImage(a_view, false);
        if (a_view.image) {
            if (auto* empty = EmptyImageSrv(GameDevice())) {
                Host::Textures::Update(a_view.image, empty);
                Host::Textures::Invalidate(a_view.image);
            }
        }
        if (a_view.reading) {
            // DHUB-226: a portrait read in flight is answered, never dropped
            const auto request = a_view.readRequest;
            a_view.reading = false;
            ReleaseCom(a_view.staging);
            FailCapture(request, std::string("the preview closed (") + std::string(a_why) + ")");
        }
        ReleaseCom(a_view.staging);
        a_view.ReleaseTargets();
        a_view.ForgetBones();
        a_view.imageUrl.clear();
        a_view.sentUrl.clear();
        a_view.stats = PV::Stats{};
    }

    void TurnOwnViewsOff(std::string_view a_why)
    {
        ClearPersonFaces(a_why);   // DHUB-229: a face is only ever a GPU image
        LetPersonBeforeGo(a_why);  // DHUB-230: so is the before copy
        if (!g_ownViewsOff.exchange(true)) {
            g_ownViewsOffReason = std::string(a_why);
            logger::warn("DovahHub: own person views off for this session ({}); people show through the page's hole again", a_why);
        }
        for (auto& view : g_personViews) {
            ClosePersonView(view, a_why);
        }
    }

    // DHUB-228: every view closes before DovahHub hides its page, and when a load or a fade starts.
    void CloseOwnViews(std::string_view a_why)
    {
        ClearPersonFaces(a_why);   // DHUB-229
        LetPersonBeforeGo(a_why);  // DHUB-230
        for (auto& view : g_personViews) {
            ClosePersonView(view, a_why);
        }
    }

    bool PersonViewOpen()
    {
        return g_personViews[0].open;
    }

    // Called by BeginPerson: whether this person is drawn into the view's own texture (decided now, every time).
    void PersonViewBegin(std::uint32_t a_formId)
    {
        auto& view = g_personViews[g_personSlot];  // DHUB-229
        const bool wanted = g_ownViewsSetting.load() && !g_ownViewsOff.load() && Host::Textures::Available("a person preview starts");
        if (!wanted) {
            if (view.open) ClosePersonView(view, "the host has no GPU images now");
            SendPersonImage(view, false);
            return;
        }
        if (view.open && view.formId != a_formId) {
            view.ForgetBones();
        }
        if (!view.open) {
            g_personViewsStatsStart = PersonViewsNowMs();
            view.stats = PV::Stats{};
        }
        view.open = true;
        view.formId = a_formId;
        view.framesSinceStart = 0;
        view.framesSinceDraw = 0;
        view.drawsSinceReady = 0;
        view.waited = 0;
        view.drawnOnce = false;
        view.ForgetBones();
        logger::info("DovahHub: person {:08X} drawn into DovahHub's own texture (GPU image{})", a_formId,
                     g_personSlot ? std::format(", face {}", g_personSlot) : std::string());
        SendPersonImage(view, true);
    }

    // Called by RemovePerson.
    void PersonViewEnd()
    {
        ClosePersonView(g_personViews[g_personSlot], "the preview was removed");  // DHUB-229
    }

    // ---- DHUB-229: faces ----
    void RemoveFace(std::size_t a_slot)
    {
        PersonSlotScope scope(a_slot);
        if (g_person.wanted || g_person.node || g_personViews[a_slot].open) {
            RemovePerson(false);
        }
    }

    // Every face goes: the page asks again when it shows its rows.
    void ClearPersonFaces(std::string_view a_why)
    {
        int cleared = 0;
        for (std::size_t slot = PV::kFirstFaceSlot; slot < PV::kFaceSlotEnd; ++slot) {
            g_faceAsks[slot] = 0;
            if (SlotPerson(slot).wanted || g_personViews[slot].open) {
                RemoveFace(slot);
                ++cleared;
            }
        }
        if (cleared > 0) {
            logger::info("DovahHub: {} face preview(s) closed ({})", cleared, a_why);
        }
    }

    // Called by BeginPerson: a copy hangs from one parent, and a loaded head or a creature is a cached copy, so a face
    // showing the same person lets go of them first (that row shows its still).
    void ClearFacesShowing(std::uint32_t a_formId)
    {
        for (std::size_t slot = PV::kFirstFaceSlot; slot < PV::kFaceSlotEnd; ++slot) {
            if (slot == g_personSlot || !SlotPerson(slot).wanted || SlotPerson(slot).formId != a_formId) continue;
            logger::info("DovahHub: face {} ({:08X}) lets go: the person is shown in another preview", slot, a_formId);
            RemoveFace(slot);
            SendFaceImage(slot, a_formId, false, {});
        }
    }

    // Game thread, outside any slot scope. Why a face can't be drawn now, or empty when it can.
    std::string FaceRefusal(std::size_t a_slot, std::uint32_t a_formId)
    {
        if (!g_liveFacesSetting.load()) return "live faces are off (DovahHub.ini [Preview] LiveFaces=0)";
        if (!g_item3DActive.load()) return "the game 3D isn't running";
        if (!g_ownViewsSetting.load() || g_ownViewsOff.load()) return "DovahHub's own previews are off";
        if (!Host::Textures::Available("a face preview starts")) return "the page host has no GPU images";
        if (g_item3DLoadedForm != 0 && g_item3DLoadedForm != kPersonCarrierForm && g_item3DBox.valid) return "an item preview is on screen";
        if (PersonShown() && g_person.formId == a_formId) return "they are in the large preview";
        for (std::size_t slot = PV::kFirstFaceSlot; slot < PV::kFaceSlotEnd; ++slot) {
            if (slot != a_slot && SlotPerson(slot).wanted && SlotPerson(slot).formId == a_formId) return "another face shows them";
        }
        return {};
    }

    void ShowPersonFace(std::size_t a_slot, std::uint32_t a_formId)
    {
        if (a_formId == 0) {
            RemoveFace(a_slot);
            return;
        }
        if (const auto why = FaceRefusal(a_slot, a_formId); !why.empty()) {
            logger::info("DovahHub: face {} ({:08X}) stays a still: {}", a_slot, a_formId, why);
            RemoveFace(a_slot);
            SendFaceImage(a_slot, a_formId, false, {});
            return;
        }
        PersonSlotScope scope(a_slot);
        LoadPersonHead(a_formId);  // heads only: a face's own FaceGen file, for anyone
        if (g_person.wanted && !g_personViews[a_slot].open) {
            RemovePerson(false);
        }
        if (!g_person.wanted) {
            SendFaceImage(a_slot, a_formId, false, {});
        }
    }

    // A slot's box and person from the page: {refId (0: none), width, height, viewW, viewH, r, g, b}. Faces and the before
    // copy are drawn on a clear backdrop (the alpha pass keys it out); the page shows what's behind.
    struct SlotAsk
    {
        std::uint32_t formId = 0;
        Item3DBox box;
        bool visible = false;
    };
    SlotAsk ReadSlotAsk(const char* a_payload)
    {
        SlotAsk ask;
        const double refId = ExtractJsonNumberField(a_payload, "refId").value_or(0.0);
        ask.formId = refId >= 1.0 && refId <= 4294967295.0 && refId == std::floor(refId) ? static_cast<std::uint32_t>(refId) : 0u;
        auto& box = ask.box;
        box.w = ExtractJsonNumberField(a_payload, "width").value_or(0.0);
        box.h = ExtractJsonNumberField(a_payload, "height").value_or(0.0);
        box.viewW = ExtractJsonNumberField(a_payload, "viewW").value_or(0.0);
        box.viewH = ExtractJsonNumberField(a_payload, "viewH").value_or(0.0);
        box.valid = box.w > 4 && box.h > 4 && box.viewW > 0 && box.viewH > 0 && IsSaneScreenValue(box.w) && IsSaneScreenValue(box.h) &&
                    IsSaneScreenValue(box.viewW) && IsSaneScreenValue(box.viewH);
        box.paintBackdrop = false;
        ReadBackdropColour(a_payload, box);
        ask.visible = ExtractJsonBoolField(a_payload, "visible", false) && box.valid;
        return ask;
    }

    // The page's face for one Companions row: {slot 1-3, refId (0: none), width, height, viewW, viewH, visible, r, g, b}.
    void OnWebSetPersonFace(const char* a_payload)
    {
        const double slotValue = ExtractJsonNumberField(a_payload, "slot").value_or(0.0);
        if (!(slotValue >= static_cast<double>(PV::kFirstFaceSlot) && slotValue < static_cast<double>(PV::kFaceSlotEnd)) || slotValue != std::floor(slotValue)) {
            return;
        }
        const auto slot = static_cast<std::size_t>(slotValue);
        const auto ask = ReadSlotAsk(a_payload);
        const auto formId = ask.formId;
        const auto box = ask.box;
        const bool visible = ask.visible;
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([slot, formId, box, visible, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load() || g_personSlot != 0) return;
            g_personSlots[slot].box = box;
            g_faceShown[slot] = visible;
            if (g_faceAsks[slot] == formId) {
                // Only its size or whether it's on screen changed; a page loaded again gets the face it already has.
                if (const auto& view = g_personViews[slot]; view.open && !view.sentUrl.empty()) SendFaceImage(slot, formId, true, view.sentUrl);
                return;
            }
            g_faceAsks[slot] = formId;
            ShowPersonFace(slot, formId);
        });
    }

    // ---- DHUB-230: the Wardrobe's before copy. Try on (Your outfits: Equip) keeps the body copy the person surface
    // showed of them (how they looked) before the outfit goes on; the before slot shows that copy beside the surface's
    // new one, a body like it, turned by the same camera (PreviewViews::UsesPageCamera), following the same live bones,
    // and only as a GPU image. When the page is offered it, when it begins and when it goes is NextBeforeStep's
    // (src/PreviewViews.h): only while they try an outfit on, with them on the surface. The page lays the two out. ----
    struct KeptBefore
    {
        std::uint32_t formId = 0;
        RE::NiPointer<RE::NiNode> node;  // still in g_bodyCopies, which never lets it go while it is kept here
        bool offered = false;            // the page was told a before picture can show
        bool refused = false;            // couldn't be shown this try-on
    };
    KeptBefore g_before;              // game thread
    bool g_playerBeforeOpen = false;  // the player's before, kept at Equip, lasts until the page leaves them (game thread)
    std::uint32_t g_beforeAsk = 0;    // whom the page last asked a before picture of (game thread)
    bool g_beforeStepQueued = false;  // game thread
    bool WardrobeTryingOn(std::uint32_t a_formId);  // hub/Wardrobe.inc

    bool IsBeforeCopy(const RE::NiNode* a_node)
    {
        return a_node && g_before.node.get() == a_node;
    }

    void SendBeforeImage(std::uint32_t a_formId, bool a_gpu, std::string_view a_url)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        const std::string url = a_gpu && !a_url.empty() ? EscapeJavaScriptString(a_url) : std::string("null");
        const std::string script = std::format("window.dovahhubPersonBeforeImage && window.dovahhubPersonBeforeImage({{\"refId\":{},\"gpu\":{},\"url\":{}}});",
                                               a_formId, a_gpu ? "true" : "false", url);
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    // The slot and the view go (a slot's person goes the same way for a face or the before); the copy itself stays in
    // g_bodyCopies' care for that look, so taking the outfit off can show it again on the surface.
    void LetPersonBeforeGo(std::string_view a_why)
    {
        const auto formId = g_before.formId;
        if (formId == 0 && !SlotPerson(PV::kBeforeSlot).wanted && !g_personViews[PV::kBeforeSlot].open) {
            return;
        }
        RemoveFace(PV::kBeforeSlot);
        g_before = KeptBefore{};
        g_playerBeforeOpen = false;
        logger::info("DovahHub: before copy of {:08X} let go ({})", formId, a_why);
        SendBeforeImage(formId, false, {});
    }

    // Try on, before the outfit goes on: the copy the surface shows of them now is kept as their before. Only a copy
    // that shares nothing with the live actor: one that shares its skin would follow the outfit's change.
    void KeepPersonBefore(RE::Actor* a_actor)
    {
        const auto formId = a_actor->GetFormID();
        if (g_before.formId != 0) {
            LetPersonBeforeGo(g_before.formId == formId ? "a new try-on" : "another person tries an outfit on");
        }
        const auto& surface = SlotPerson(0);
        std::string why;
        if (!g_ownViewsSetting.load() || g_ownViewsOff.load()) {
            why = "DovahHub's own previews are off";
        } else if (!surface.wanted || surface.formId != formId || !surface.node) {
            why = "the preview doesn't show them";
        } else if (!surface.body || surface.creature || surface.liveHead) {
            why = "the preview shows no body copy of them";
        } else {
            const auto it = std::find_if(g_bodyCopies->begin(), g_bodyCopies->end(), [&](const auto& a_entry) { return a_entry.second.node == surface.node; });
            if (it == g_bodyCopies->end()) {
                why = "their copy isn't one DovahHub keeps";
            } else if (!it->second.reusable) {
                why = "their copy shares the live actor's skin";
            } else {
                it->second.used = ++g_bodyCopyClock;
                g_before = { formId, surface.node, false };
            }
        }
        if (!why.empty()) {
            logger::info("DovahHub: no before picture of {:08X}: {}", formId, why);
            return;
        }
        logger::info("DovahHub: before copy of {:08X} kept: how they look before the try-on", formId);
    }

    // Your outfits, Equip: the player's before is kept at their first Equip and lasts while the page shows them.
    void KeepPlayerBefore()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || (g_playerBeforeOpen && g_before.formId == player->GetFormID())) {
            return;
        }
        KeepPersonBefore(player);
        g_playerBeforeOpen = g_before.formId == player->GetFormID();
    }

    // Called by BeginPerson for the surface: someone else there lets the before go; the kept copy itself coming back
    // (the outfit came off) leaves the before slot first, since a copy hangs from one parent.
    void SurfaceMeetsBefore(const RE::NiNode* a_node, std::uint32_t a_formId)
    {
        if (g_before.formId == 0) {
            return;
        }
        if (a_formId != g_before.formId) {
            LetPersonBeforeGo("another person is in the preview");
        } else if (IsBeforeCopy(a_node) && SlotPerson(PV::kBeforeSlot).wanted) {
            logger::info("DovahHub: before copy of {:08X} leaves its slot: the preview shows that look again", a_formId);
            RemoveFace(PV::kBeforeSlot);  // the page is told on the next frame (NextBeforeStep: Withdraw)
        }
    }

    const Item3DBox& SlotBox(std::size_t a_slot)
    {
        return a_slot == g_personSlot ? g_personBox : g_personSlots[a_slot].box;
    }

    PV::BeforeState BeforeStateNow()
    {
        const auto& surface = SlotPerson(0);
        PV::BeforeState state;
        state.frozen = g_before.formId;
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const bool playerKept = player && g_before.formId == player->GetFormID() && g_playerBeforeOpen;
        state.trying = g_before.formId != 0 && (WardrobeTryingOn(g_before.formId) || playerKept);
        state.surface = surface.wanted ? surface.formId : 0;
        state.surfaceHoldsCopy = IsBeforeCopy(surface.node.get());
        state.offered = g_before.offered;
        state.asked = g_beforeAsk == g_before.formId && g_faceShown[PV::kBeforeSlot] && SlotBox(PV::kBeforeSlot).valid;
        state.shown = SlotPerson(PV::kBeforeSlot).wanted;
        state.refused = g_before.refused;
        return state;
    }

    // Game thread, outside any slot scope.
    void ShowPersonBefore()
    {
        const auto formId = g_before.formId;
        std::string why;
        if (!g_item3DActive.load()) {
            why = "the game 3D isn't running";
        } else if (!g_ownViewsSetting.load() || g_ownViewsOff.load()) {
            why = "DovahHub's own previews are off";
        } else if (!Host::Textures::Available("a before picture starts")) {
            why = "the page host has no GPU images";
        } else if (g_item3DLoadedForm != kPersonCarrierForm) {
            why = "the preview's carrier isn't loaded";  // never loaded here: that would unload the page's item
        } else {
            PersonSlotScope scope(PV::kBeforeSlot);
            BeginPerson(g_before.node, true, formId);
            if (g_person.wanted && !g_personViews[PV::kBeforeSlot].open) {
                RemovePerson(false);
                why = "the page host has no GPU images";
            } else if (!g_person.wanted) {
                why = "it couldn't be placed";
            }
        }
        if (!why.empty()) {
            g_before.refused = true;
            logger::info("DovahHub: before picture of {:08X} not shown: {}", formId, why);
            SendBeforeImage(formId, false, {});
            return;
        }
        logger::info("DovahHub: before copy of {:08X} shown beside the outfit", formId);
    }

    // Every PostDisplay of the game 3D: NextBeforeStep decides; the step runs on the game thread after the frame,
    // outside the render, and is decided again there.
    void TendPersonBefore()
    {
        if (g_before.formId == 0 || g_beforeStepQueued || PV::NextBeforeStep(BeforeStateNow()).step == PV::BeforeStep::Nothing) {
            return;
        }
        g_beforeStepQueued = true;
        DovahHub::GameThread::Defer([]() {
            g_beforeStepQueued = false;
            if (g_personSlot != 0) return;
            const auto action = PV::NextBeforeStep(BeforeStateNow());
            if (action.step == PV::BeforeStep::LetGo) {
                LetPersonBeforeGo(action.why);
            } else if (action.step == PV::BeforeStep::Offer) {
                g_before.offered = true;  // the page lays out the before's box and asks with it
                SendBeforeImage(g_before.formId, true, {});
            } else if (action.step == PV::BeforeStep::Withdraw) {
                g_before.offered = false;
                logger::info("DovahHub: before picture of {:08X} put away: {}", g_before.formId, action.why);
                SendBeforeImage(g_before.formId, false, {});
            } else if (action.step == PV::BeforeStep::Begin) {
                ShowPersonBefore();
            }
        });
    }

    // The page's before picture: {refId (0: none), width, height, viewW, viewH, visible, r, g, b}. DovahHub draws the
    // kept copy in that box and answers dovahhubPersonBeforeImage; with nothing kept of them the answer has no image,
    // and the page keeps its one picture.
    void OnWebSetPersonBefore(const char* a_payload)
    {
        const auto ask = ReadSlotAsk(a_payload);
        const auto formId = ask.formId;
        const auto box = ask.box;
        const bool visible = ask.visible;
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([formId, box, visible, generation]() {
            if (!g_saveReady.load() || generation != g_characterGeneration.load() || g_personSlot != 0) return;
            g_personSlots[PV::kBeforeSlot].box = box;
            g_faceShown[PV::kBeforeSlot] = visible;
            const bool again = g_beforeAsk == formId;
            g_beforeAsk = formId;
            // The page left the player (another tab, mode or person): their before, kept at Equip, goes.
            if (const auto* player = RE::PlayerCharacter::GetSingleton(); g_playerBeforeOpen && player && formId != player->GetFormID()) {
                g_playerBeforeOpen = false;
                TendPersonBefore();
            }
            if (formId == 0) return;
            if (formId != g_before.formId) {
                SendBeforeImage(formId, false, {});
                return;
            }
            // Only its size or whether it's on screen changed; a page loaded again gets the picture it already has.
            if (const auto& view = g_personViews[PV::kBeforeSlot]; again && view.open && !view.sentUrl.empty()) {
                SendBeforeImage(formId, true, view.sentUrl);
                return;
            }
            TendPersonBefore();
        });
    }

    // ---- DHUB-227: the copy follows the live actor's bones ----
    void BuildBonePairs(PersonView& a_view, RE::NiAVObject* a_live, RE::NiNode* a_copy)
    {
        a_view.ForgetBones();
        a_view.bonesBuilt = true;
        if (!a_live || !a_copy) {
            return;
        }
        // Nodes by name; a name found more than once in either tree is left out (it can't be paired for sure).
        const auto collect = [](RE::NiAVObject* a_root, std::unordered_map<std::string, RE::NiAVObject*>& a_out,
                                std::unordered_set<std::string>& a_twice, std::vector<RE::NiAVObject*>& a_trees) {
            RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_object) {
                if (a_object == a_root || !a_object->AsNode()) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                if (netimmerse_cast<RE::BSFlattenedBoneTree*>(a_object)) {
                    a_trees.push_back(a_object);
                }
                const char* name = a_object->name.c_str();
                if (!name || !*name) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                if (!a_out.emplace(name, a_object).second) {
                    a_twice.insert(name);
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        };
        std::unordered_map<std::string, RE::NiAVObject*> live, copy;
        std::unordered_set<std::string> twice;
        std::vector<RE::NiAVObject*> liveTrees, copyTrees;
        collect(a_live, live, twice, liveTrees);
        collect(a_copy, copy, twice, copyTrees);
        for (const auto& [name, node] : copy) {
            if (twice.contains(name)) continue;
            const auto it = live.find(name);
            if (it == live.end() || it->second->GetRTTI() != node->GetRTTI()) continue;
            a_view.bones.emplace_back(RE::NiPointer<RE::NiAVObject>(it->second), RE::NiPointer<RE::NiAVObject>(node));
        }
        for (std::size_t i = 0; i < liveTrees.size() && i < copyTrees.size(); ++i) {
            a_view.trees.push_back({ RE::NiPointer<RE::NiAVObject>(liveTrees[i]), RE::NiPointer<RE::NiAVObject>(copyTrees[i]) });
        }
        a_view.liveRoot = RE::NiPointer<RE::NiAVObject>(a_live);
        logger::info("DovahHub: person {:08X}: the preview follows {} of the live actor's bones ({} skipped as ambiguous, {} flattened tree(s))",
                     a_view.formId, a_view.bones.size(), twice.size(), a_view.trees.size());
    }

    // Copies the live locals onto the copy; returns a hash of them, so an unchanged pose skips its frame.
    std::uint64_t FollowLiveBones(PersonView& a_view)
    {
        std::uint64_t hash = PV::kSignatureSeed;
        if (!g_person.node || !(g_person.body || g_person.liveHead) || g_person.creature) {
            return hash;
        }
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(g_person.formId);
        auto* live = actor && actor->Is3DLoaded() ? actor->Get3D(false) : nullptr;
        if (!a_view.bonesBuilt) {
            BuildBonePairs(a_view, live, g_person.node.get());
        }
        // Only while the actor's 3D is still the one the pairs were made from: a reloaded 3D has new nodes.
        if (!live || live != a_view.liveRoot.get()) {
            if (!a_view.bonesStopped && !a_view.bones.empty()) {
                a_view.bonesStopped = true;
                logger::info("DovahHub: person {:08X}: the live 3D {}; the preview holds its last pose", a_view.formId, live ? "was rebuilt" : "is gone");
            }
            return hash;
        }
        for (auto& [from, to] : a_view.bones) {
            to->local = from->local;
            hash = PV::MixValue(hash, from->local);
        }
        for (auto& pair : a_view.trees) {
            auto* fromTree = netimmerse_cast<RE::BSFlattenedBoneTree*>(pair.live.get());
            auto* toTree = netimmerse_cast<RE::BSFlattenedBoneTree*>(pair.copy.get());
            if (!fromTree || !toTree) continue;
            const auto& from = fromTree->GetRuntimeData();
            auto& to = toTree->GetRuntimeData();
            if (!from.boneEntries || !to.boneEntries || from.boneEntries == to.boneEntries || from.numBones != to.numBones) continue;
            for (std::uint32_t i = 0; i < from.numBones; ++i) {
                if (from.boneEntries[i].nodeName != to.boneEntries[i].nodeName) continue;
                to.boneEntries[i].local = from.boneEntries[i].local;
                hash = PV::MixValue(hash, from.boneEntries[i].local);
            }
        }
        return hash;
    }

    // ---- DHUB-231: the clip the live graph was playing, read once and played on the copy ----
    RE::NiMatrix3* IdleRotation(const IdleTarget& a_target)
    {
        if (a_target.node) {
            return &a_target.node->local.rotate;
        }
        auto* tree = netimmerse_cast<RE::BSFlattenedBoneTree*>(a_target.tree.get());
        if (!tree) {
            return nullptr;
        }
        auto& data = tree->GetRuntimeData();
        return data.boneEntries && a_target.entry < data.numBones ? &data.boneEntries[a_target.entry].local.rotate : nullptr;
    }

    std::string IdleKey(const char* a_name)
    {
        std::string key = a_name ? a_name : "";
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return key;
    }

    PI::Quat IdleQuat(const RE::hkQsTransform& a_transform)
    {
        alignas(16) float q[4];
        _mm_store_ps(q, a_transform.rotation.vec.quad);
        return { q[0], q[1], q[2], q[3] };
    }

    struct IdlePick
    {
        PersonView* view = nullptr;
        RE::Actor* actor = nullptr;
        RE::NiAVObject* live = nullptr;
        std::string why;
        std::string detail;
    };

    // Reads (never writes) the live actor's graph: among the clips it was playing when the game paused, the plain
    // looping ones, and of those the one whose pose at the graph's own time is the pose the game paused on. That clip
    // is sampled into the view's own frames; only the copy's bones are written later.
    void PickPersonIdleUnguarded(IdlePick& a_pick)
    {
        auto& view = *a_pick.view;
        auto& idle = view.idle;
        RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
        if (!a_pick.actor->GetAnimationGraphManager(manager) || !manager) {
            a_pick.why = "no animation graph";
            return;
        }
        RE::BShkbAnimationGraph* graph = nullptr;
        for (auto& candidate : manager->graphs) {
            if (candidate && candidate->rootNode == a_pick.live) {
                graph = candidate.get();
                break;
            }
        }
        if (!graph) {
            a_pick.why = "no graph drives the person's 3D";
            return;
        }
        auto* behavior = graph->behaviorGraph;
        if (!behavior || behavior != graph->characterInstance.behaviorGraph.get() || !behavior->isActive || !behavior->activeNodes) {
            a_pick.why = "the graph is not active";
            return;
        }
        auto* setup = graph->characterInstance.setup.get();
        const RE::hkaSkeleton* skeleton = setup ? setup->animationSkeleton.get() : nullptr;
        if (!skeleton) {
            a_pick.why = "no animation skeleton";
            return;
        }
        // The copy's bones and the live ones, by name.
        std::unordered_map<std::string, IdleTarget> copyByName;
        std::unordered_map<std::string, const RE::NiMatrix3*> liveByName;
        for (auto& [from, to] : view.bones) {
            const auto key = IdleKey(to->name.c_str());
            copyByName[key] = IdleTarget{ to, {}, 0 };
            liveByName[key] = &from->local.rotate;
        }
        for (auto& pair : view.trees) {
            auto* fromTree = netimmerse_cast<RE::BSFlattenedBoneTree*>(pair.live.get());
            auto* toTree = netimmerse_cast<RE::BSFlattenedBoneTree*>(pair.copy.get());
            if (!fromTree || !toTree) continue;
            const auto& from = fromTree->GetRuntimeData();
            const auto& to = toTree->GetRuntimeData();
            if (!from.boneEntries || !to.boneEntries || from.boneEntries == to.boneEntries || from.numBones != to.numBones) continue;
            for (std::uint32_t i = 0; i < to.numBones; ++i) {
                if (from.boneEntries[i].nodeName != to.boneEntries[i].nodeName) continue;
                const auto key = IdleKey(to.boneEntries[i].nodeName.c_str());
                copyByName.emplace(key, IdleTarget{ {}, pair.copy, i });
                liveByName.emplace(key, &from.boneEntries[i].local.rotate);
            }
        }
        static const auto clipVtable = RE::VTABLE_hkbClipGenerator[0].address();
        static const auto splineVtable = RE::VTABLE_hkaSplineCompressedAnimation[0].address();
        static const auto interleavedVtable = RE::VTABLE_hkaInterleavedUncompressedAnimation[0].address();
        const auto vtableOf = [](const void* a_object) { return a_object ? *reinterpret_cast<const std::uintptr_t*>(a_object) : std::uintptr_t{ 0 }; };
        struct Candidate
        {
            RE::hkbClipGenerator* clip;
            RE::hkaAnimationBinding* binding;
            RE::hkaAnimation* animation;
            float speed;
        };
        std::vector<Candidate> candidates;
        int skipped = 0, notLooping = 0;
        const auto& nodes = *behavior->activeNodes;
        const int count = (std::min)(static_cast<int>(nodes.size()), 4096);
        for (int i = 0; i < count; ++i) {
            const auto& info = nodes.data()[i];
            if (!info.unk88 || !info.nodeClone || vtableOf(info.nodeClone) != clipVtable) continue;
            auto* clip = static_cast<RE::hkbClipGenerator*>(info.nodeClone);
            if (clip->cloneState.underlying() != static_cast<std::uint8_t>(RE::hkbNode::CloneState::kClone)) continue;
            if (std::any_of(candidates.begin(), candidates.end(), [&](const Candidate& c) { return c.clip == clip; })) continue;
            auto* control = clip->animationControl.get();
            if (clip->mapperData || (clip->flags & 0x04) || (control && control->mapper)) {  // retargeted or mirrored
                ++skipped;
                continue;
            }
            auto* binding = control && control->binding ? control->binding : clip->binding;
            auto* animation = binding ? binding->animation.get() : nullptr;
            if (!animation) continue;
            const auto animationVtable = vtableOf(animation);
            if (binding->blendHint.underlying() == static_cast<std::uint8_t>(RE::hkaAnimationBinding::BlendHint::kAdditive) ||
                (animationVtable != splineVtable && animationVtable != interleavedVtable)) {
                ++skipped;
                continue;
            }
            const int tracks = animation->numberOfTransformTracks;
            if (tracks <= 0 || tracks > PI::kMaxTracks || animation->numberOfFloatTracks < 0 || animation->numberOfFloatTracks > PI::kMaxTracks ||
                !std::isfinite(animation->duration) || animation->duration < PI::kMinDurationSec ||
                (!binding->transformTrackToBoneIndices.empty() && static_cast<int>(binding->transformTrackToBoneIndices.size()) < tracks)) {
                ++skipped;
                continue;
            }
            if (!PI::Plays(PI::ModeOf(clip->mode.underlying()))) {
                ++notLooping;
                continue;
            }
            const float speed = control && std::isfinite(control->playbackSpeed) ? control->playbackSpeed : clip->playbackSpeed;
            candidates.push_back({ clip, binding, animation, speed });
        }
        if (candidates.empty()) {
            a_pick.why = std::format("no plain looping clip is playing ({} one-shot or held, {} additive, mirrored or of another kind)", notLooping, skipped);
            return;
        }
        // Each candidate sampled where the graph stood, against the pose the game paused on, both ways round.
        std::vector<RE::hkQsTransform> sampled;
        std::vector<float> floats;
        const Candidate* best = nullptr;
        std::vector<IdleTarget> bestTargets;
        int bestClose = -1, bestCompared = 0, bestDriven = 0;
        bool bestFlipped = false;
        for (const auto& candidate : candidates) {
            const int tracks = candidate.animation->numberOfTransformTracks;
            const auto& trackToBone = candidate.binding->transformTrackToBoneIndices;
            std::vector<IdleTarget> targets(static_cast<std::size_t>(tracks));
            std::vector<const RE::NiMatrix3*> lives(static_cast<std::size_t>(tracks), nullptr);
            int driven = 0;
            for (int k = 0; k < tracks; ++k) {
                const int bone = trackToBone.empty() ? k : trackToBone[k];
                if (bone < 0 || bone >= static_cast<int>(skeleton->bones.size())) continue;
                const auto key = IdleKey(skeleton->bones[bone].name.c_str());
                const auto target = copyByName.find(key);
                const auto liveRotation = liveByName.find(key);
                if (target == copyByName.end() || liveRotation == liveByName.end()) continue;
                targets[static_cast<std::size_t>(k)] = target->second;
                lives[static_cast<std::size_t>(k)] = liveRotation->second;
                ++driven;
            }
            sampled.assign(static_cast<std::size_t>(tracks), RE::hkQsTransform{});
            floats.assign(static_cast<std::size_t>((std::max)(1, candidate.animation->numberOfFloatTracks)), 0.0f);
            candidate.animation->SampleTracks(candidate.clip->localTime, sampled.data(), floats.data(), nullptr);
            int compared = 0, close = 0, closeFlipped = 0;
            for (int k = 0; k < tracks; ++k) {
                const auto* liveRotation = lives[static_cast<std::size_t>(k)];
                const auto q = IdleQuat(sampled[static_cast<std::size_t>(k)]);
                if (!liveRotation || !PI::Usable(q)) continue;
                float m[3][3], t[3][3];
                PI::ToMatrix(q, false, m);
                PI::ToMatrix(q, true, t);
                ++compared;
                close += PI::RotationGap(m, liveRotation->entry) < PI::kCloseRotation ? 1 : 0;
                closeFlipped += PI::RotationGap(t, liveRotation->entry) < PI::kCloseRotation ? 1 : 0;
            }
            const int score = (std::max)(close, closeFlipped);
            if (score > bestClose) {
                best = &candidate;
                bestTargets = std::move(targets);
                bestClose = score;
                bestCompared = compared;
                bestDriven = driven;
                bestFlipped = closeFlipped > close;
            }
        }
        const char* name = best ? best->clip->animationName.c_str() : nullptr;
        const std::string clipName = name && *name ? std::string(name) : std::string("(unnamed)");
        if (!best || !PI::PoseMatches(bestClose, bestCompared)) {
            a_pick.why = std::format("no playing clip matches the paused pose (best: '{}', {} of {} bones)", clipName, (std::max)(bestClose, 0), bestCompared);
            return;
        }
        const auto plan = PI::MakePlan(best->animation->duration, best->clip->localTime, best->clip->mode.underlying());
        if (!plan.valid) {
            a_pick.why = std::format("'{}' can't be baked", clipName);
            return;
        }
        // Baked once: the view keeps no pointer into the graph.
        const int tracks = best->animation->numberOfTransformTracks;
        idle.frames.assign(static_cast<std::size_t>(plan.frames) * static_cast<std::size_t>(tracks), PI::Quat{});
        for (int f = 0; f < plan.frames; ++f) {
            best->animation->SampleTracks(plan.SampleTime(f), sampled.data(), floats.data(), nullptr);
            for (int k = 0; k < tracks; ++k) {
                const auto q = IdleQuat(sampled[static_cast<std::size_t>(k)]);
                idle.frames[static_cast<std::size_t>(f) * static_cast<std::size_t>(tracks) + static_cast<std::size_t>(k)] = PI::Usable(q) ? PI::Normalised(q) : PI::Quat{};
            }
        }
        idle.picked = true;
        idle.flipped = bestFlipped;
        idle.name = clipName;
        idle.tracks = tracks;
        idle.driven = bestDriven;
        idle.targets = std::move(bestTargets);
        idle.player.Start(plan, best->speed);
        a_pick.detail = std::format("'{}' ({}, {:.1f} s{}, {} of {} tracks on the copy, pose match {} of {}{}), {} frames", clipName, PI::ModeName(plan.mode),
                                    plan.duration, plan.whole ? "" : std::format(", a {:.0f} s window", plan.window), bestDriven, tracks, bestClose,
                                    bestCompared, bestFlipped ? ", rotations transposed" : "", plan.frames);
    }

    // DHUB-231: SEH around the reads of the live graph; a fault turns the idle off for the session.
    bool GuardedPersonIdlePick(IdlePick* a_pick)
    {
        __try {
            PickPersonIdleUnguarded(*a_pick);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    // Each frame, after the live bones are copied: while a page pauses the game the clip plays on our own clock,
    // faded in over the paused pose; once the game runs it fades out and the live pose takes over. Rotations only.
    std::uint64_t PersonIdleStep(PersonView& a_view)
    {
        auto& idle = a_view.idle;
        const double now = PersonViewsNowMs();
        const float dt = idle.lastMs > 0.0 ? static_cast<float>((now - idle.lastMs) / 1000.0) : 0.0f;
        idle.lastMs = now;
        auto* ui = RE::UI::GetSingleton();
        const bool paused = g_pausedIdleSetting.load() && !g_pausedIdleOff.load() && ui && ui->GameIsPaused();
        if (!idle.picked) {
            if (!paused) {
                idle.refused = false;
                return 0;
            }
            if (idle.refused || !a_view.bonesBuilt || a_view.bonesStopped || (a_view.bones.empty() && a_view.trees.empty())) {
                return 0;
            }
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_view.formId);
            auto* live = actor && actor->Is3DLoaded() ? actor->Get3D(false) : nullptr;
            if (!live || live != a_view.liveRoot.get()) {
                idle.refused = true;
                return 0;
            }
            IdlePick pick;
            pick.view = &a_view;
            pick.actor = actor;
            pick.live = live;
            const double start = PersonViewsNowMs();
            if (!GuardedPersonIdlePick(&pick)) {
                idle = PersonIdle{};
                g_pausedIdleOff = true;
                logger::warn("DovahHub: person {:08X}: reading the live clip faulted; previews hold the paused pose for this session", a_view.formId);
                return 0;
            }
            if (!idle.picked) {
                idle.refused = true;
                logger::info("DovahHub: person {:08X}: the preview holds the paused pose ({})", a_view.formId, pick.why);
                return 0;
            }
            logger::info("DovahHub: person {:08X}: while the game is paused the preview plays {}, read and baked in {:.2f} ms", a_view.formId, pick.detail,
                         PersonViewsNowMs() - start);
            idle.lastMs = PersonViewsNowMs();
        }
        const double start = PersonViewsNowMs();
        const auto sample = idle.player.Advance(dt, paused);
        if (!paused && idle.player.Faded()) {
            idle = PersonIdle{};  // read again at the next pause: the graph has moved on
            return 0;
        }
        const auto tracks = static_cast<std::size_t>(idle.tracks);
        const auto frameOf = [&](int a_frame, std::size_t a_track) { return idle.frames[static_cast<std::size_t>(a_frame) * tracks + a_track]; };
        for (std::size_t k = 0; k < tracks && k < idle.targets.size(); ++k) {
            auto* rotation = IdleRotation(idle.targets[k]);
            if (!rotation) continue;
            auto q = PI::Nlerp(frameOf(sample.a.i0, k), frameOf(sample.a.i1, k), sample.a.f);
            if (sample.s > 0.0f) {
                q = PI::Nlerp(q, PI::Nlerp(frameOf(sample.b.i0, k), frameOf(sample.b.i1, k), sample.b.f), sample.s);
            }
            if (sample.weight < 1.0f) {
                q = PI::Nlerp(PI::FromMatrix(rotation->entry, idle.flipped), q, sample.weight);
            }
            PI::ToMatrix(q, idle.flipped, rotation->entry);
        }
        idle.applyMs += PersonViewsNowMs() - start;
        ++idle.applied;
        return PV::MixValue(PV::MixValue(PV::kSignatureSeed, sample.windowSec), sample.weight);
    }

    // ---- DHUB-225: the GPU work ----
    struct AlphaPass
    {
        bool tried = false;
        ID3D11VertexShader* vs = nullptr;
        ID3D11PixelShader* ps = nullptr;
        ID3D11Buffer* constants = nullptr;
        ID3D11RasterizerState* raster = nullptr;
        ID3D11DepthStencilState* depth = nullptr;
        ID3D11BlendState* blend = nullptr;
        bool Ready() const { return vs && ps && constants && raster && depth && blend; }
    };
    AlphaPass g_alphaPass;

    bool EnsureAlphaPass(ID3D11Device* a_device)
    {
        if (g_alphaPass.tried) {
            return g_alphaPass.Ready();
        }
        g_alphaPass.tried = true;
        using D3DCompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
        const HMODULE compiler = LoadLibraryW(L"d3dcompiler_47.dll");
        const auto compile = compiler ? reinterpret_cast<D3DCompileFn>(GetProcAddress(compiler, "D3DCompile")) : nullptr;
        if (!a_device || !compile) {
            logger::warn("DovahHub: own person views: no shader compiler (d3dcompiler_47.dll)");
            return false;
        }
        // The backdrop (the key colour, as the target stored it) becomes transparent; everything else is opaque,
        // premultiplied, the bytes as the frame held them (sRGB-encoded, as Magelight wants them).
        static constexpr char kSource[] =
            "Texture2D<float4> drawn : register(t0);\n"
            "cbuffer Key : register(b0) { float4 key; };\n"
            "float4 vs_main(uint id : SV_VertexID) : SV_Position {\n"
            "  float2 uv = float2((id << 1) & 2, id & 2);\n"
            "  return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);\n"
            "}\n"
            "float4 ps_main(float4 at : SV_Position) : SV_Target {\n"
            "  float4 c = drawn.Load(int3(int2(at.xy), 0));\n"
            "  float3 d = abs(c.rgb - key.rgb);\n"
            "  float a = max(d.r, max(d.g, d.b)) <= key.w ? 0.0 : 1.0;\n"
            "  return float4(c.rgb * a, a);\n"
            "}\n";
        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        ID3DBlob* vsErrors = nullptr;
        ID3DBlob* psErrors = nullptr;
        const bool compiled =
            SUCCEEDED(compile(kSource, sizeof(kSource) - 1, "dovahhub-own-view", nullptr, nullptr, "vs_main", "vs_4_0", 0, 0, &vsBlob, &vsErrors)) &&
            SUCCEEDED(compile(kSource, sizeof(kSource) - 1, "dovahhub-own-view", nullptr, nullptr, "ps_main", "ps_4_0", 0, 0, &psBlob, &psErrors));
        if (!compiled) {
            auto* errors = psErrors ? psErrors : vsErrors;
            logger::warn("DovahHub: own person views: shaders did not compile ({})",
                         errors ? std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize()) : std::string("no message"));
        } else {
            a_device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_alphaPass.vs);
            a_device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_alphaPass.ps);
            D3D11_BUFFER_DESC buffer{};
            buffer.ByteWidth = 16;
            buffer.Usage = D3D11_USAGE_DYNAMIC;
            buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            a_device->CreateBuffer(&buffer, nullptr, &g_alphaPass.constants);
            D3D11_RASTERIZER_DESC raster{};
            raster.FillMode = D3D11_FILL_SOLID;
            raster.CullMode = D3D11_CULL_NONE;
            raster.DepthClipEnable = TRUE;
            a_device->CreateRasterizerState(&raster, &g_alphaPass.raster);
            D3D11_DEPTH_STENCIL_DESC depth{};
            depth.DepthEnable = FALSE;
            depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
            a_device->CreateDepthStencilState(&depth, &g_alphaPass.depth);
            D3D11_BLEND_DESC blend{};
            blend.RenderTarget[0].BlendEnable = FALSE;
            blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            a_device->CreateBlendState(&blend, &g_alphaPass.blend);
        }
        for (ID3DBlob* blob : { vsBlob, psBlob, vsErrors, psErrors }) {
            if (blob) blob->Release();
        }
        logger::info("DovahHub: own person views: alpha pass {}", g_alphaPass.Ready() ? "ready" : "unavailable");
        return g_alphaPass.Ready();
    }

    // The textures for this size and frame format; the image registered once and re-pointed on a resize.
    bool EnsureViewTargets(PersonView& a_view, std::size_t a_slot, ID3D11Device* a_device, std::uint32_t a_frameFormat, const PV::FrameFormat& a_format,
                           PV::SidePx a_size, std::string& a_why)
    {
        if (a_view.view && a_view.w == a_size.w && a_view.h == a_size.h && a_view.frameFormat == a_frameFormat) {
            return true;
        }
        a_view.ReleaseTargets();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = a_size.w;
        desc.Height = a_size.h;
        desc.MipLevels = desc.ArraySize = 1;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.Format = static_cast<DXGI_FORMAT>(a_frameFormat);
        desc.BindFlags = 0;
        if (FAILED(a_device->CreateTexture2D(&desc, nullptr, &a_view.save))) {
            a_why = "the device refused the set-aside texture";
            return false;
        }
        desc.Format = static_cast<DXGI_FORMAT>(a_format.typeless);
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(a_device->CreateTexture2D(&desc, nullptr, &a_view.scratch))) {
            a_why = "the device refused the scratch texture";
            return false;
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC read{};
        read.Format = static_cast<DXGI_FORMAT>(a_format.read);
        read.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        read.Texture2D.MipLevels = 1;
        if (FAILED(a_device->CreateShaderResourceView(a_view.scratch, &read, &a_view.scratchSrv))) {
            a_why = "the device refused the scratch texture's view";
            return false;
        }
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(a_device->CreateTexture2D(&desc, nullptr, &a_view.view)) ||
            FAILED(a_device->CreateRenderTargetView(a_view.view, nullptr, &a_view.viewRtv)) ||
            FAILED(a_device->CreateShaderResourceView(a_view.view, nullptr, &a_view.viewSrv))) {
            a_why = "the device refused the view's texture";
            return false;
        }
        a_view.w = a_size.w;
        a_view.h = a_size.h;
        a_view.frameFormat = a_frameFormat;
        a_view.pixels = a_format.pixels;
        if (!a_view.image) {
            const auto name = std::format("dovahhub-person-{}", a_slot);
            a_view.image = Host::Textures::Register(name.c_str(), a_view.viewSrv, a_view.w, a_view.h);
            if (!a_view.image) {
                a_why = "Magelight refused the GPU image";
                return false;
            }
        } else {
            Host::Textures::Update(a_view.image, a_view.viewSrv);
        }
        a_view.imageUrl = Host::Textures::Url(a_view.image);
        logger::info("DovahHub: own person view {}: {} x {} ({} frame{}), image {}", a_slot, a_view.w, a_view.h, PV::PixelsName(a_format.pixels),
                     a_format.srgbTarget ? ", sRGB target" : "", a_view.imageUrl);
        return true;
    }

    // The alpha pass into the view's texture; every piece of state it touches is put back.
    void RunAlphaPass(ID3D11DeviceContext* a_context, PersonView& a_view, const float a_key[3])
    {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(a_context->Map(g_alphaPass.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            const float key[4]{ a_key[0], a_key[1], a_key[2], PV::kKeyTolerance };
            std::memcpy(mapped.pData, key, sizeof(key));
            a_context->Unmap(g_alphaPass.constants, 0);
        }
        ID3D11RenderTargetView* oldTargets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
        ID3D11DepthStencilView* oldDepthView = nullptr;
        ID3D11InputLayout* oldLayout = nullptr;
        D3D11_PRIMITIVE_TOPOLOGY oldTopology{};
        ID3D11VertexShader* oldVs = nullptr;
        ID3D11PixelShader* oldPs = nullptr;
        ID3D11GeometryShader* oldGs = nullptr;
        ID3D11HullShader* oldHs = nullptr;
        ID3D11DomainShader* oldDs = nullptr;
        ID3D11RasterizerState* oldRaster = nullptr;
        ID3D11BlendState* oldBlend = nullptr;
        FLOAT oldFactor[4]{};
        UINT oldMask = 0;
        ID3D11DepthStencilState* oldDepth = nullptr;
        UINT oldStencilRef = 0;
        ID3D11ShaderResourceView* oldResource = nullptr;
        ID3D11Buffer* oldConstants = nullptr;
        D3D11_VIEWPORT oldViewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
        UINT viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        D3D11_RECT oldScissors[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
        UINT scissorCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        a_context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, oldTargets, &oldDepthView);
        a_context->IAGetInputLayout(&oldLayout);
        a_context->IAGetPrimitiveTopology(&oldTopology);
        a_context->VSGetShader(&oldVs, nullptr, nullptr);
        a_context->PSGetShader(&oldPs, nullptr, nullptr);
        a_context->GSGetShader(&oldGs, nullptr, nullptr);
        a_context->HSGetShader(&oldHs, nullptr, nullptr);
        a_context->DSGetShader(&oldDs, nullptr, nullptr);
        a_context->RSGetState(&oldRaster);
        a_context->RSGetViewports(&viewportCount, oldViewports);
        a_context->RSGetScissorRects(&scissorCount, oldScissors);
        a_context->OMGetBlendState(&oldBlend, oldFactor, &oldMask);
        a_context->OMGetDepthStencilState(&oldDepth, &oldStencilRef);
        a_context->PSGetShaderResources(0, 1, &oldResource);
        a_context->PSGetConstantBuffers(0, 1, &oldConstants);

        const D3D11_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(a_view.w), static_cast<float>(a_view.h), 0.0f, 1.0f };
        const FLOAT noFactor[4]{ 0, 0, 0, 0 };
        a_context->OMSetRenderTargets(1, &a_view.viewRtv, nullptr);
        a_context->IASetInputLayout(nullptr);
        a_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        a_context->VSSetShader(g_alphaPass.vs, nullptr, 0);
        a_context->PSSetShader(g_alphaPass.ps, nullptr, 0);
        a_context->GSSetShader(nullptr, nullptr, 0);
        a_context->HSSetShader(nullptr, nullptr, 0);
        a_context->DSSetShader(nullptr, nullptr, 0);
        a_context->RSSetState(g_alphaPass.raster);
        a_context->RSSetViewports(1, &viewport);
        a_context->OMSetBlendState(g_alphaPass.blend, noFactor, 0xFFFFFFFF);
        a_context->OMSetDepthStencilState(g_alphaPass.depth, 0);
        a_context->PSSetShaderResources(0, 1, &a_view.scratchSrv);
        a_context->PSSetConstantBuffers(0, 1, &g_alphaPass.constants);
        a_context->Draw(3, 0);

        ID3D11ShaderResourceView* none = nullptr;
        a_context->PSSetShaderResources(0, 1, &none);
        a_context->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, oldTargets, oldDepthView);
        a_context->IASetInputLayout(oldLayout);
        a_context->IASetPrimitiveTopology(oldTopology);
        a_context->VSSetShader(oldVs, nullptr, 0);
        a_context->PSSetShader(oldPs, nullptr, 0);
        a_context->GSSetShader(oldGs, nullptr, 0);
        a_context->HSSetShader(oldHs, nullptr, 0);
        a_context->DSSetShader(oldDs, nullptr, 0);
        a_context->RSSetState(oldRaster);
        a_context->RSSetViewports(viewportCount, oldViewports);
        a_context->RSSetScissorRects(scissorCount, oldScissors);
        a_context->OMSetBlendState(oldBlend, oldFactor, oldMask);
        a_context->OMSetDepthStencilState(oldDepth, oldStencilRef);
        a_context->PSSetShaderResources(0, 1, &oldResource);
        a_context->PSSetConstantBuffers(0, 1, &oldConstants);
        for (auto*& target : oldTargets) {
            if (target) target->Release();
        }
        for (IUnknown* held : std::initializer_list<IUnknown*>{ oldDepthView, oldLayout, oldVs, oldPs, oldGs, oldHs, oldDs, oldRaster, oldBlend, oldDepth,
                                                                oldResource, oldConstants }) {
            if (held) held->Release();
        }
    }

    // One draw of the people surface's view. False with a_why when the view can't be drawn this way at all.
    struct ViewDraw
    {
        RE::Inventory3DManager* manager = nullptr;
        std::size_t slot = 0;
        bool ok = false;
        std::string why;
        bool fatal = false;  // the route can't work on this machine: off for the session
    };

    void DrawPersonViewUnguarded(ViewDraw& a_draw)
    {
        auto& view = g_personViews[a_draw.slot];
        auto* device = GameDevice();
        auto* context = GameContext();
        if (!device || !context) {
            a_draw.why = "no renderer";
            return;
        }
        if (!EnsureAlphaPass(device)) {
            a_draw.why = "the alpha pass is unavailable";
            a_draw.fatal = true;
            return;
        }
        ID3D11RenderTargetView* frameTarget = nullptr;
        context->OMGetRenderTargets(1, &frameTarget, nullptr);
        if (!frameTarget) {
            a_draw.why = "no render target is bound";
            return;
        }
        D3D11_RENDER_TARGET_VIEW_DESC targetDesc{};
        frameTarget->GetDesc(&targetDesc);
        ID3D11Resource* resource = nullptr;
        frameTarget->GetResource(&resource);
        ID3D11Texture2D* frame = nullptr;
        if (!resource || FAILED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&frame))) || !frame) {
            if (resource) resource->Release();
            frameTarget->Release();
            a_draw.why = "the bound target is not a 2D texture";
            a_draw.fatal = true;
            return;
        }
        resource->Release();
        D3D11_TEXTURE2D_DESC frameDesc{};
        frame->GetDesc(&frameDesc);
        const auto format = PV::ClassifyFrame(static_cast<std::uint32_t>(targetDesc.Format), frameDesc.SampleDesc.Count);
        const auto& box = g_personBox;
        const auto size = PV::ViewSize(box.w, box.h, box.viewW, box.viewH, frameDesc.Width, frameDesc.Height);
        const auto finish = [&]() {
            frame->Release();
            frameTarget->Release();
        };
        if (format.pixels == PV::Pixels::Unsupported) {
            a_draw.why = std::format("the frame's format {} ({} samples) can't be copied", static_cast<int>(targetDesc.Format), frameDesc.SampleDesc.Count);
            a_draw.fatal = true;
            finish();
            return;
        }
        if (!size.valid) {
            a_draw.why = "the box is too small";
            finish();
            return;
        }
        if (!EnsureViewTargets(view, a_draw.slot, device, static_cast<std::uint32_t>(frameDesc.Format), format, size, a_draw.why)) {
            a_draw.fatal = true;
            finish();
            return;
        }
        // The person goes in the frame's top-left corner, in a box of the page box's size.
        Item3DBox scratchBox = box;
        scratchBox.x = 0.0;
        scratchBox.y = 0.0;
        scratchBox.valid = true;
        const D3D11_BOX rect{ 0, 0, 0, view.w, view.h, 1 };
        const D3D11_RECT clearRect{ 0, 0, static_cast<LONG>(view.w), static_cast<LONG>(view.h) };
        const float key[3]{ PV::StoredChannel(box.backdrop[0], format.srgbTarget), PV::StoredChannel(box.backdrop[1], format.srgbTarget),
                            PV::StoredChannel(box.backdrop[2], format.srgbTarget) };
        const FLOAT clear[4]{ box.backdrop[0], box.backdrop[1], box.backdrop[2], 1.0f };

        context->CopySubresourceRegion(view.save, 0, 0, 0, 0, frame, 0, &rect);
        ID3D11DeviceContext1* context1 = nullptr;
        if (SUCCEEDED(context->QueryInterface(__uuidof(ID3D11DeviceContext1), reinterpret_cast<void**>(&context1))) && context1) {
            context1->ClearView(frameTarget, clear, &clearRect, 1);
            context1->Release();
        }
        g_item3DBox = scratchBox;
        PlaceNativeItem3D();
        g_personViewDrawing = true;
        FitNativeItem3D(*a_draw.manager);
        Game3DBeforeRender(*a_draw.manager);
        a_draw.manager->Render();
        RestorePersonLight();
        MeasureItemFit(*a_draw.manager);
        g_personViewDrawing = false;
        g_item3DBox = box;
        context->CopySubresourceRegion(view.scratch, 0, 0, 0, 0, frame, 0, &rect);
        context->CopySubresourceRegion(frame, 0, 0, 0, 0, view.save, 0, &rect);  // the frame as it was
        RunAlphaPass(context, view, key);
        Host::Textures::Invalidate(view.image);
        finish();
        a_draw.ok = true;
    }

    // DHUB-228: SEH around the engine and D3D calls of a draw. Nothing here owns C++ objects, so nothing is skipped
    // by the unwind but the draw itself.
    bool GuardedPersonViewDraw(ViewDraw* a_draw)
    {
        __try {
            DrawPersonViewUnguarded(*a_draw);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    // ---- DHUB-226: a portrait from the view's scratch texture ----
    bool PersonViewPortraitReady()
    {
        const auto& view = g_personViews[0];
        return view.open && view.drawnOnce && view.drawsSinceReady >= 4 && !view.reading;
    }

    // Starts the copy to a CPU texture; it is mapped on a later frame, without a stall.
    bool PersonViewReadPortrait(const PortraitRequest& a_request)
    {
        auto& view = g_personViews[0];
        auto* device = GameDevice();
        auto* context = GameContext();
        if (!view.open || !view.scratch || !device || !context) {
            return false;
        }
        D3D11_TEXTURE2D_DESC desc{};
        view.scratch->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ReleaseCom(view.staging);
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &view.staging)) || !view.staging) {
            return false;
        }
        context->CopyResource(view.staging, view.scratch);
        view.reading = true;
        view.readFrames = 0;
        view.readRequest = a_request;
        view.readW = desc.Width;
        view.readH = desc.Height;
        view.readPixels = view.pixels;
        return true;
    }

    void PollPortraitRead(PersonView& a_view)
    {
        if (!a_view.reading || !a_view.staging) {
            return;
        }
        auto* context = GameContext();
        if (!context) {
            return;
        }
        // Without waiting for the GPU for 30 frames; then waited for, as the frame read-back always did.
        const UINT flags = ++a_view.readFrames < 30 ? D3D11_MAP_FLAG_DO_NOT_WAIT : 0;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT result = context->Map(a_view.staging, 0, D3D11_MAP_READ, flags, &mapped);
        if (result == DXGI_ERROR_WAS_STILL_DRAWING) {
            return;
        }
        const auto request = a_view.readRequest;
        a_view.reading = false;
        if (FAILED(result)) {
            ReleaseCom(a_view.staging);
            FailCapture(request, "the view's texture couldn't be read");
            return;
        }
        const UINT width = a_view.readW, height = a_view.readH;
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * height * 4);
        for (UINT y = 0; y < height; ++y) {
            const auto* row = static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch;
            auto* out = rgba.data() + static_cast<std::size_t>(y) * width * 4;
            for (UINT x = 0; x < width; ++x) {
                const auto* p = row + x * 4;
                if (a_view.readPixels == PV::Pixels::Rgb10) {
                    const std::uint32_t v = p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
                    out[x * 4 + 0] = static_cast<std::uint8_t>((v & 0x3FF) >> 2);
                    out[x * 4 + 1] = static_cast<std::uint8_t>(((v >> 10) & 0x3FF) >> 2);
                    out[x * 4 + 2] = static_cast<std::uint8_t>(((v >> 20) & 0x3FF) >> 2);
                } else if (a_view.readPixels == PV::Pixels::Rgba8) {
                    out[x * 4 + 0] = p[0], out[x * 4 + 1] = p[1], out[x * 4 + 2] = p[2];
                } else {
                    out[x * 4 + 0] = p[2], out[x * 4 + 1] = p[1], out[x * 4 + 2] = p[0];
                }
                out[x * 4 + 3] = 255;
            }
        }
        context->Unmap(a_view.staging, 0);
        ReleaseCom(a_view.staging);
        logger::info("DovahHub: portrait of {:08X}: {} x {} from DovahHub's own texture ({} frame(s) after the copy)", request.formId, width, height,
                     a_view.readFrames);
        SavePortraitPixels(request, std::move(rgba), width, height);
    }

    // ---- DHUB-225, DHUB-227: the frame's turns ----
    bool PersonViewsOwnFrame()
    {
        // DHUB-229: faces draw with no one in the large preview too. DHUB-230: the before copy with its own view.
        return (PersonViewOpen() && PersonShown()) || FacesOpen() || g_personViews[PV::kBeforeSlot].open;
    }

    std::uint64_t PersonViewSignature(PersonView& a_view)
    {
        std::uint64_t hash = FollowLiveBones(a_view);
        hash = PV::MixValue(hash, PersonIdleStep(a_view));  // DHUB-231
        const auto& box = g_personBox;
        hash = PV::MixValue(hash, PersonCameraYaw());
        hash = PV::MixValue(hash, PersonCameraPitch());
        hash = PV::MixValue(hash, PersonCameraZoom());
        hash = PV::MixValue(hash, box.w);
        hash = PV::MixValue(hash, box.h);
        hash = PV::MixValue(hash, box.viewW);
        hash = PV::MixValue(hash, box.viewH);
        hash = PV::Mix(hash, box.backdrop, sizeof(box.backdrop));
        hash = PV::MixValue(hash, reinterpret_cast<std::uintptr_t>(g_person.node.get()));
        hash = PV::MixValue(hash, static_cast<int>(PersonStatusNow()));
        hash = PV::MixValue(hash, g_person.wigs.size());
        hash = PV::MixValue(hash, g_personLightMode.load());
        hash = PV::MixValue(hash, g_personLightBrightness.load());
        return hash;
    }

    void LogPersonViewStats(double a_now)
    {
        const double period = a_now - g_personViewsStatsStart;
        if (period < PV::kStatsPeriodMs) {
            return;
        }
        for (std::size_t slot = 0; slot < g_personViews.size(); ++slot) {
            auto& view = g_personViews[slot];
            if (view.open && view.stats.Any()) {
                logger::info("DovahHub: own person view {} ({:08X}, {} x {}): {}", slot, view.formId, view.w, view.h, PV::Describe(view.stats, period));
            }
            if (view.idle.applied > 0) {
                logger::info("DovahHub: own person view {}: the paused idle '{}' posed {} frame(s), {:.3f} ms each", slot, view.idle.name, view.idle.applied,
                             view.idle.applyMs / view.idle.applied);
                view.idle.applied = 0;
                view.idle.applyMs = 0.0;
            }
            view.stats = PV::Stats{};
        }
        g_personViewsStatsStart = a_now;
    }

    // DHUB-229: every person but this slot's is hidden; the slot's own is shown or hidden by UpdatePerson.
    void HideOtherPeople(std::size_t a_slot)
    {
        for (std::size_t slot = 0; slot < g_personViews.size(); ++slot) {
            if (slot == a_slot) continue;
            if (auto& person = SlotPerson(slot); person.node) person.node->SetAppCulled(true);
        }
    }

    // From the game 3D menu's PostDisplay, while the person surface is drawn into its own texture.
    void DrawPersonViews(RE::Inventory3DManager& a_manager)
    {
        auto* ui = RE::UI::GetSingleton();
        const double budget = g_viewBudgetSettingMs.load() > 0.0f ? g_viewBudgetSettingMs.load() :
                              (ui && ui->GameIsPaused() ? PV::kBudgetPausedMs : PV::kBudgetRunningMs);
        std::vector<PV::Turn> turns;
        std::array<std::uint64_t, PV::kMaxViews> signatures{};
        for (std::size_t slot = 0; slot < g_personViews.size(); ++slot) {
            auto& view = g_personViews[slot];
            if (!view.open) continue;
            ++view.framesSinceStart;
            ++view.framesSinceDraw;
            PersonSlotScope scope(slot);  // DHUB-229
            const bool ready = g_person.measured && PersonStatusNow() == PersonStatus::Ready;
            const bool portrait = slot == 0 && g_portraitRequest.pending;
            PV::DrawNeed need;
            need.open = g_personBox.valid && (PersonBoxShown() || portrait);
            need.ready = ready;
            need.forced = portrait;
            need.framesSinceStart = view.framesSinceStart;
            need.framesSinceDraw = view.framesSinceDraw;
            need.drawnOnce = view.drawnOnce;
            signatures[slot] = PersonViewSignature(view);
            need.signature = signatures[slot];
            need.lastSignature = view.lastSignature;
            const bool wants = PV::NeedsDraw(need);
            if (!wants && need.open) ++view.stats.skipped;
            turns.push_back({ slot, wants, view.newest, view.waited, view.lastCostMs });
        }
        const auto order = PV::PlanTurns(turns, budget);
        for (const auto& turn : turns) {
            if (!turn.wants || std::find(order.begin(), order.end(), turn.slot) != order.end()) continue;
            auto& view = g_personViews[turn.slot];
            ++view.waited;
            ++view.stats.waited;
        }
        for (const auto slot : order) {
            auto& view = g_personViews[slot];
            ViewDraw draw;
            draw.manager = &a_manager;
            draw.slot = slot;
            const double start = PersonViewsNowMs();
            bool faulted = false;
            bool ready = false;
            {
                PersonSlotScope scope(slot);  // DHUB-229: this slot's person, the others hidden for its draw
                HideOtherPeople(slot);
                faulted = !GuardedPersonViewDraw(&draw);
                if (faulted) {
                    g_personViewDrawing = false;
                    g_item3DBox = g_personBox;
                }
                ready = g_person.measured && PersonStatusNow() == PersonStatus::Ready;
            }
            if (faulted) {
                TurnOwnViewsOff("a draw faulted");
                return;
            }
            const double cost = PersonViewsNowMs() - start;
            if (!draw.ok) {
                if (draw.fatal) {
                    TurnOwnViewsOff(draw.why);
                    return;
                }
                continue;
            }
            view.lastCostMs = cost;
            view.stats.Drew(cost);
            view.waited = 0;
            view.framesSinceDraw = 0;
            view.lastSignature = signatures[slot];
            view.drawnOnce = true;
            if (ready) ++view.drawsSinceReady;
            if (view.sentUrl != view.imageUrl) {
                view.sentUrl = view.imageUrl;
                SendPersonImage(view, true);
            }
        }
        // A face is drawn only in its own turn: the game's draw of the scene (with no person in a view) never shows it.
        HideOtherPeople(0);
        // DHUB-226: a portrait asked for is taken from the texture once the view has drawn the person.
        CapturePortraitIfAsked();
        for (auto& view : g_personViews) {
            PollPortraitRead(view);
        }
        LogPersonViewStats(PersonViewsNowMs());
    }

    // ---- DHUB-228: body copies let go safely ----
    struct CopyRelease
    {
        RE::NiPointer<RE::NiNode> node;
        DovahHub::SharedStorage shared;
        std::uint32_t formId = 0;
        double queuedMs = 0.0;
    };
    std::vector<CopyRelease> g_copyReleases;  // game thread
    std::uint32_t g_copiesReleased = 0;

    void QueueCopyRelease(RE::NiPointer<RE::NiNode> a_node, DovahHub::SharedStorage a_shared, std::uint32_t a_formId, std::string_view a_why)
    {
        if (!a_node) {
            return;
        }
        if (!g_freeBodyCopiesSetting.load() || !a_shared.recorded) {
            g_setAsideCopies->push_back(std::move(a_node));  // kept for the session, as before 0.99.41
            return;
        }
        logger::info("DovahHub: person {:08X}: a body copy queued to be let go ({})", a_formId, a_why);
        g_copyReleases.push_back({ std::move(a_node), std::move(a_shared), a_formId, PersonViewsNowMs() });
    }

    // On the game thread, at least kReleaseDelayMs after a copy left the screen and only while the queue is its last
    // holder; first the storage it shares with the live actor is cleared in it, so its teardown frees only its own.
    void ReleaseQueuedCopies()
    {
        if (g_copyReleases.empty()) {
            return;
        }
        const double now = PersonViewsNowMs();
        for (auto it = g_copyReleases.begin(); it != g_copyReleases.end();) {
            if (now - it->queuedMs < static_cast<double>(DovahHub::PreviewLifetime::kReleaseDelayMs)) {
                ++it;
                continue;
            }
            if (!it->node || it->node->GetRefCount() != 1) {
                // Something still holds it (the surface or another view): kept for the session.
                if (now - it->queuedMs > 60000.0) {
                    logger::info("DovahHub: person {:08X}: a body copy is still in use after a minute; kept for the session", it->formId);
                    g_setAsideCopies->push_back(std::move(it->node));
                    it = g_copyReleases.erase(it);
                } else {
                    ++it;
                }
                continue;
            }
            const int cleared = DovahHub::ForgetSharedStorage(it->node.get(), it->shared);
            // Logged first, so a crash in the teardown names the copy.
            logger::info("DovahHub: person {:08X}: letting a body copy go ({} pointer(s) to the live actor's storage cleared first, {} shared skin(s) left to it)",
                         it->formId, cleared, it->shared.skins.size());
            const auto formId = it->formId;
            it->node.reset();
            g_previewCopies.Released(formId);
            ++g_copiesReleased;
            it = g_copyReleases.erase(it);
        }
    }

    std::atomic<bool> g_copyReleaseAsked{ false };
    void RequestCopyReleases()
    {
        if (g_copyReleases.empty() || g_copyReleaseAsked.exchange(true)) {
            return;
        }
        DovahHub::GameThread::Defer([]() {
            g_copyReleaseAsked = false;
            ReleaseQueuedCopies();
        });
    }
