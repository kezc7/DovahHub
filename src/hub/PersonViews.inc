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
        }
    };
    std::array<PersonView, PV::kMaxViews> g_personViews;  // game thread; slot 0 is the people surface
    double g_personViewsStatsStart = 0.0;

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
        auto& view = g_personViews[0];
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
        logger::info("DovahHub: person {:08X} drawn into DovahHub's own texture (GPU image)", a_formId);
        SendPersonImage(view, true);
    }

    // Called by RemovePerson.
    void PersonViewEnd()
    {
        ClosePersonView(g_personViews[0], "the preview was removed");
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
        return PersonViewOpen() && PersonShown();
    }

    std::uint64_t PersonViewSignature(PersonView& a_view)
    {
        std::uint64_t hash = FollowLiveBones(a_view);
        const auto& box = g_personBox;
        hash = PV::MixValue(hash, g_personYaw.load());
        hash = PV::MixValue(hash, g_personPitch.load());
        hash = PV::MixValue(hash, g_personZoom.load());
        hash = PV::MixValue(hash, box.w);
        hash = PV::MixValue(hash, box.h);
        hash = PV::MixValue(hash, box.viewW);
        hash = PV::MixValue(hash, box.viewH);
        hash = PV::Mix(hash, box.backdrop, sizeof(box.backdrop));
        hash = PV::MixValue(hash, reinterpret_cast<std::uintptr_t>(g_person.node.get()));
        hash = PV::MixValue(hash, g_personStatus.load());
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
            view.stats = PV::Stats{};
        }
        g_personViewsStatsStart = a_now;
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
            const bool ready = g_person.measured && g_personStatus.load() == static_cast<int>(PersonStatus::Ready);
            PV::DrawNeed need;
            need.open = g_personBox.valid && (g_personBoxVisible.load() || g_portraitRequest.pending);
            need.ready = ready;
            need.forced = g_portraitRequest.pending;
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
            if (!GuardedPersonViewDraw(&draw)) {
                g_personViewDrawing = false;
                g_item3DBox = g_personBox;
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
            if (g_person.measured && g_personStatus.load() == static_cast<int>(PersonStatus::Ready)) ++view.drawsSinceReady;
            if (view.sentUrl != view.imageUrl) {
                view.sentUrl = view.imageUrl;
                SendPersonImage(view, true);
            }
        }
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
