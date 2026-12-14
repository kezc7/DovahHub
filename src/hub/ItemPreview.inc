    // --- Inventory item native preview. Uses Meridian.RenderLayer/1 + Meridian.NifView/1 to
    // render the real mesh through the game's model loader and Meridian's D3D11 renderer. ---

    // Screen coordinates come from our own page, but this is still an exposed bridge and a
    // non-finite or out-of-range double is UB when cast to int32_t, so reject it.
    bool IsSaneScreenValue(double value)
    {
        return std::isfinite(value) && std::abs(value) <= 1'000'000.0;
    }

    // Shared by the Inventory item preview and the People portrait: both are
    // RenderLayer surfaces the page positions over one of its own boxes.
    void ApplySurfaceRect(Meridian::UI::RenderLayer::SurfaceHandle surface, const char* a_payload, const char* what)
    {
        if (!g_renderLayerApi || surface == Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            return;
        }

        const auto x = ExtractJsonNumberField(a_payload, "x");
        const auto y = ExtractJsonNumberField(a_payload, "y");
        const auto width = ExtractJsonNumberField(a_payload, "width");
        const auto height = ExtractJsonNumberField(a_payload, "height");
        bool visible = ExtractJsonBoolField(a_payload, "visible", false);
        if (visible && !g_surfacesAllowed.load()) {
            logger::info("DovahHub: {} kept hidden: DovahHub isn't open", what);
            visible = false;
        }

        if (visible) {
            if (!x || !y || !width || !height ||
                !IsSaneScreenValue(*x) || !IsSaneScreenValue(*y) ||
                !IsSaneScreenValue(*width) || !IsSaneScreenValue(*height) ||
                *width <= 0 || *height <= 0) {
                logger::warn("DovahHub: {} rect request rejected because the rect was incomplete or invalid", what);
                return;
            }
            g_renderLayerApi->SetRect(surface,
                static_cast<std::int32_t>(*x), static_cast<std::int32_t>(*y),
                static_cast<std::int32_t>(*width), static_cast<std::int32_t>(*height));
        }
        g_renderLayerApi->SetVisible(surface, visible);
    }

    // NifView::SetCamera drives any surface's preview renderer, including a NifScene actor scene.
    void ApplySurfaceCamera(Meridian::UI::RenderLayer::SurfaceHandle surface, const char* a_payload)
    {
        if (!g_nifViewApi || surface == Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            return;
        }

        Meridian::UI::NifView::CameraState camera{};
        if (const auto yaw = ExtractJsonNumberField(a_payload, "yawDegrees")) {
            camera.yawDegrees = static_cast<float>(*yaw);
        }
        if (const auto pitch = ExtractJsonNumberField(a_payload, "pitchDegrees")) {
            camera.pitchDegrees = static_cast<float>(*pitch);
        }
        // Zoom (the People full-body view) is clamped here too, so a bad
        // payload can never push the camera inside or far away from a model.
        if (const auto distance = ExtractJsonNumberField(a_payload, "distanceScale"); distance && std::isfinite(*distance)) {
            camera.distanceScale = static_cast<float>(std::clamp(*distance, 0.5, 2.0));
        }
        if (surface == g_previewSurface) {
            // Items read best brightly lit, closer to the vanilla inventory than Meridian's Neutral rig.
            camera.lightingPreset = Meridian::UI::NifView::LightingPreset::Bright;
            camera.exposureStops = 0.5f;
        }
        g_nifViewApi->SetCamera(surface, &camera);
    }

    const char* SurfaceStatusName(Meridian::UI::NifView::Status status)
    {
        switch (status) {
        case Meridian::UI::NifView::Status::Empty:
            return "Empty";
        case Meridian::UI::NifView::Status::Loading:
            return "Loading";
        case Meridian::UI::NifView::Status::Ready:
            return "Ready";
        case Meridian::UI::NifView::Status::Failed:
            return "Failed";
        case Meridian::UI::NifView::Status::Unsupported:
            return "Unsupported";
        case Meridian::UI::NifView::Status::InvalidSurface:
            return "InvalidSurface";
        case Meridian::UI::NifView::Status::ShuttingDown:
            return "ShuttingDown";
        }
        return "Unavailable";
    }

    // Loads are queued to the game's task thread and there's no completion event, so the page
    // polls. Each request carries a generation number so stale answers can be dropped.
    void SendSurfaceStatus(const char* callback, const char* a_payload, const char* statusName)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }

        const double generation = ExtractJsonNumberField(a_payload, "generation").value_or(0.0);
        std::string script = "window.";
        script += callback;
        script += "({\"generation\":";
        script += JsNumber(generation);  // DHUB-185
        script += ",\"status\":";
        script += EscapeJavaScriptString(statusName);
        script += "});";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    void OnWebSetPreviewRect(const char* a_payload)
    {
        ApplySurfaceRect(g_previewSurface, a_payload, "preview");
    }

    // --- Item preview drawn by the game itself. The vanilla item menus draw their 3D through
    // Inventory3DManager (real item, engine lighting and enchantment shaders). With the game
    // renderer setting on, an invisible menu of ours calls Inventory3DManager to render from its
    // PostDisplay, the selected entry is loaded into it, and the page cuts a see-through hole
    // over the preview box. Calls used: Begin3D 51754, End3D 51755, LoadInventoryItem 51757,
    // Render 51758, UnloadInventoryItem 51760, singleton 403559. ---
    std::atomic_bool g_nativeItem3D{ false };
    std::atomic_bool g_containerTest{ false };  // experimental
    std::atomic_bool g_barterTest{ false };  // experimental
    std::atomic_bool g_improveTest{ false };  // experimental
    std::atomic_bool g_alchemyScreen{ false };  // experimental
    std::atomic_bool g_enchantTest{ false };  // experimental
    std::atomic_bool g_giftTest{ false };  // experimental
    std::atomic_bool g_giftHidden{ false };     // the game's gift screen is hidden behind DovahHub
    std::atomic_bool g_improveHidden{ false };  // the game's smithing screen is hidden behind DovahHub
    std::atomic_bool g_improveVisit{ false };   // this crafting menu visit is the improve test's
    std::atomic_bool g_item3DActive{ false };
    // DHUB-165: set when DovahHub closes because a load screen (or a load) has begun. The load screen draws its own model
    // with the same Inventory3DManager, so the next stop leaves the manager to it: DovahHub's state goes, the manager's
    // item and 3D session are the game's to replace.
    std::atomic_bool g_item3DYieldToLoad{ false };
    std::atomic<std::uint32_t> g_item3DPostDisplays{ 0 };
    constexpr const char* kItem3DMenuName = "DovahHubItem3DMenu";

    // Where the item's middle should be (menu-camera space) and how wide it
    // should look; set by PlaceNativeItem3D from the preview box.
    struct Item3DTarget
    {
        RE::NiPoint3 centre{};
        float pxPerUnit = 0.0f;
        float diameterPx = 0.0f;
        float scale = 1.4f;
        bool valid = false;
    };
    Item3DTarget g_item3DTarget;
    constexpr float kItem3DRadiusPerScale = 13.8f / 1.4f;

    struct Item3DSavedPose
    {
        RE::NiPoint3 posCopy{};
        RE::NiPoint3 pos{};
        float scaleCopy = 1.0f;
        float scale = 1.0f;
        bool valid = false;
    };
    Item3DSavedPose g_item3DSavedPose;  // game thread

    // Every frame before the game draws. The model follows itemPosCopy / itemScaleCopy (0x14 /
    // 0x2C); writing itemPos / itemScale does nothing. The game already centres the bounding
    // sphere on that position, so place it on the box centre and scale until the sphere fills
    // the target (a sphere covers the item at any rotation).
    void FitNativeItem3D(RE::Inventory3DManager& a_manager)
    {
        if (!g_item3DTarget.valid) {
            return;
        }
        // The game normalises items to the same bounding radius per unit of scale (about 9.86), so
        // one fixed scale fits any item. Correcting from each frame's bounds ran away, because many
        // items don't refresh their bounds every frame.
        a_manager.itemPosCopy = g_item3DTarget.centre;
        a_manager.itemPos = g_item3DTarget.centre;
        a_manager.itemScaleCopy = g_item3DTarget.scale;
        a_manager.itemScale = g_item3DTarget.scale;
    }

    void PaintItem3DBackdrop();
    bool PortraitCapturePending();

    // The game draws every 3D view (items and people) through this menu; see the game-3D section below.
    void Game3DBeforeRender(RE::Inventory3DManager& a_manager);
    void Game3DAfterRender(RE::Inventory3DManager& a_manager);
    void RemovePerson(bool a_reloadItem);
    bool PersonShown();
    // DHUB-225: the person drawn into DovahHub's own texture instead of under the page (hub/PersonViews.inc).
    bool PersonViewsOwnFrame();
    void DrawPersonViews(RE::Inventory3DManager& a_manager);
    void RequestCopyReleases();
    void ClearPersonFaces(std::string_view a_why);  // DHUB-229
    void LetPersonBeforeGo(std::string_view a_why);  // DHUB-230
    void TendPersonBefore();                         // DHUB-230
    void ResetItemFit();
    std::uint32_t g_lastItemRequest = 0;  // the item the page last asked to show

    class Item3DMenu final : public RE::IMenu
    {
    public:
        Item3DMenu()
        {
            // Drawn after the HUD, widgets and minimap, just under the UI host's focus menu, which is
            // where the host draws its pages: PrismaUI's is 13, Magelight's 10. Over the page, the box's
            // shading and backdrop washed out the portrait frame. At 0 a later menu painted over it.
            // Magelight draws its pages in the game's UI pass through its overlay menu (depth 9 in 1.7.1),
            // under its focus menu (10); a menu at the overlay's depth opened after it draws on top.
            const std::string_view host = g_viewApi ? g_viewApi->Name() : std::string_view();
            depthPriority = host.starts_with("Magelight") ? 8 : 12;
            auto* ui = RE::UI::GetSingleton();
            for (const char* name : { g_viewApi ? g_viewApi->FocusMenuName() : "", "MagelightOverlay" }) {
                if (const auto menu = ui && *name ? ui->GetMenu(name) : RE::GPtr<RE::IMenu>{}; menu && menu->depthPriority > 1) {
                    depthPriority = (std::min)(depthPriority, static_cast<std::int8_t>(menu->depthPriority - 1));
                }
            }
            logger::info("DovahHub: game 3D menu at depth {} (under {}'s pages)", depthPriority, host);
            // UI3DSceneManager's render (52727) only draws while some open menu has kDisablePauseMenu
            // (UI counter at +0x168); the vanilla item menus carry it. kUsesBlurredBackground gives the
            // box the same soft blurred backdrop as the game's own item menus.
            menuFlags.set(RE::UI_MENU_FLAGS::kAllowSaving, RE::UI_MENU_FLAGS::kDisablePauseMenu,
                          RE::UI_MENU_FLAGS::kUsesBlurredBackground);
            inputContext = Context::kNone;
        }

        static RE::IMenu* Create() { return new Item3DMenu(); }

        RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& a_message) override
        {
            switch (*a_message.type) {
            case RE::UI_MESSAGE_TYPE::kShow:
            case RE::UI_MESSAGE_TYPE::kHide:
                return RE::UI_MESSAGE_RESULTS::kHandled;
            default:
                return RE::UI_MESSAGE_RESULTS::kPassOn;
            }
        }

        void AdvanceMovie(float, std::uint32_t) override {}

        void PostDisplay() override
        {
            const auto calls = ++g_item3DPostDisplays;
            if (calls == 1 || calls % 600 == 0) {
                logger::info("DovahHub: item 3D menu PostDisplay call {}", calls);
            }
            if (g_item3DActive.load()) {
                if (auto* manager = RE::Inventory3DManager::GetSingleton()) {
                    TendPersonBefore();  // DHUB-230
                    if (PersonViewsOwnFrame()) {
                        DrawPersonViews(*manager);  // DHUB-225: nothing is drawn under the page
                    } else {
                        FitNativeItem3D(*manager);
                        Game3DBeforeRender(*manager);
                        PaintItem3DBackdrop();
                        manager->Render();
                        Game3DAfterRender(*manager);
                    }
                }
                RequestCopyReleases();  // DHUB-228: let go on the game thread, outside this render phase
            }
        }
    };

    // Placement. The menu camera (UI3DSceneManager, singleton 403560) sits at the origin;
    // itemPos is (x = screen left, y = -depth, z = up), and the frustum's fTop is tan(half the
    // vertical view). At depth D a world unit spans (H / 2) / (fTop * D) pixels. At scale 1.4 and
    // D = 500 items stand about 360 px tall: about 13.5 units per unit of scale.
    struct Item3DBox
    {
        double x = 0, y = 0, w = 0, h = 0, viewW = 0, viewH = 0;
        float backdrop[4]{ 0.078f, 0.059f, 0.063f, 1.0f };
        bool paintBackdrop = true;  // off at stations: the world shows, as vanilla
        float shade = 0.0f;  // with no backdrop, how much to darken the world in the box
        bool valid = false;
    };
    Item3DBox g_item3DBox;  // game thread only
    constexpr float kItem3DDepth = 500.0f;
    constexpr float kItem3DUnitsPerScale = 13.5f;
    constexpr float kItem3DFill = 0.82f;

    void PlaceNativeItem3D()
    {
        auto* manager = RE::Inventory3DManager::GetSingleton();
        auto* scene = RE::UI3DSceneManager::GetSingleton();
        if (!g_item3DActive.load() || !manager || !scene || !g_item3DBox.valid) {
            return;
        }
        const float top = std::abs(scene->viewFrustum.fTop);
        if (!(top > 0.001f) || g_item3DBox.viewH <= 0 || g_item3DBox.viewW <= 0) {
            return;
        }
        const double pxPerUnit = (g_item3DBox.viewH / 2.0) / (top * kItem3DDepth);
        const double cx = g_item3DBox.x + g_item3DBox.w / 2.0;
        const double cy = g_item3DBox.y + g_item3DBox.h / 2.0;
        manager->itemPos = RE::NiPoint3{
            static_cast<float>(-(cx - g_item3DBox.viewW / 2.0) / pxPerUnit),
            -kItem3DDepth,
            static_cast<float>((g_item3DBox.viewH / 2.0 - cy) / pxPerUnit) };
        g_item3DTarget.centre = manager->itemPos;
        g_item3DTarget.pxPerUnit = static_cast<float>(pxPerUnit);
        g_item3DTarget.diameterPx = static_cast<float>(0.9 * (std::min)(g_item3DBox.w, g_item3DBox.h));
        g_item3DTarget.scale = std::clamp(
            g_item3DTarget.diameterPx / (2.0f * kItem3DRadiusPerScale * g_item3DTarget.pxPerUnit), 0.05f, 20.0f);
        g_item3DTarget.valid = true;
        manager->itemScale = static_cast<float>(std::clamp(
            kItem3DFill * (std::min)(g_item3DBox.w, g_item3DBox.h) / (kItem3DUnitsPerScale * pxPerUnit), 0.05, 20.0));
        manager->itemPosCopy = manager->itemPos;
        manager->itemScaleCopy = manager->itemScale;
    }

    // The page shades the world around the menu but cuts a hole where the game draws its 3D, so
    // without a backdrop the world showed at full brightness inside the frame. Before the game
    // draws, darken that rectangle by the page's shade value: a full-screen triangle scissored
    // to the box, blended to keep (1 - shade). Shaders are compiled once with d3dcompiler_47;
    // the context state is saved and restored around the draw. Render thread only.
    struct ShadePass
    {
        bool tried = false;
        ID3D11VertexShader* vs = nullptr;
        ID3D11PixelShader* ps = nullptr;
        ID3D11BlendState* blend = nullptr;
        ID3D11RasterizerState* raster = nullptr;
        ID3D11DepthStencilState* depth = nullptr;
        bool Ready() const { return vs && ps && blend && raster && depth; }
    };
    ShadePass g_shadePass;

    bool EnsureShadePass(ID3D11Device* a_device)
    {
        if (g_shadePass.tried) {
            return g_shadePass.Ready();
        }
        g_shadePass.tried = true;
        using D3DCompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
        const HMODULE compiler = LoadLibraryW(L"d3dcompiler_47.dll");
        const auto compile = compiler ? reinterpret_cast<D3DCompileFn>(GetProcAddress(compiler, "D3DCompile")) : nullptr;
        if (!a_device || !compile) {
            logger::warn("DovahHub: 3D frame shading unavailable (no device or d3dcompiler_47.dll)");
            return false;
        }
        static constexpr char kSource[] =
            "float4 vs_main(uint id : SV_VertexID) : SV_Position {\n"
            "  float2 uv = float2((id << 1) & 2, id & 2);\n"
            "  return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);\n"
            "}\n"
            "float4 ps_main() : SV_Target { return float4(0, 0, 0, 1); }\n";
        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        // DHUB-177: a blob of messages each: one compile's warnings were lost (and leaked) under the next one's.
        ID3DBlob* vsErrors = nullptr;
        ID3DBlob* psErrors = nullptr;
        const bool compiled =
            SUCCEEDED(compile(kSource, sizeof(kSource) - 1, "dovahhub-shade", nullptr, nullptr, "vs_main", "vs_4_0", 0, 0, &vsBlob, &vsErrors)) &&
            SUCCEEDED(compile(kSource, sizeof(kSource) - 1, "dovahhub-shade", nullptr, nullptr, "ps_main", "ps_4_0", 0, 0, &psBlob, &psErrors));
        if (!compiled) {
            auto* errors = psErrors ? psErrors : vsErrors;
            logger::warn("DovahHub: 3D frame shading shaders did not compile ({})",
                errors ? std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize()) : std::string("no message"));
        } else {
            a_device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_shadePass.vs);
            a_device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_shadePass.ps);
            D3D11_BLEND_DESC blend{};
            auto& target = blend.RenderTarget[0];
            target.BlendEnable = TRUE;
            target.SrcBlend = D3D11_BLEND_ZERO;
            target.DestBlend = D3D11_BLEND_BLEND_FACTOR;  // keep (1 - shade) of the colour
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = D3D11_BLEND_ONE;  // alpha unchanged
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            a_device->CreateBlendState(&blend, &g_shadePass.blend);
            D3D11_RASTERIZER_DESC raster{};
            raster.FillMode = D3D11_FILL_SOLID;
            raster.CullMode = D3D11_CULL_NONE;
            raster.DepthClipEnable = TRUE;
            raster.ScissorEnable = TRUE;
            a_device->CreateRasterizerState(&raster, &g_shadePass.raster);
            D3D11_DEPTH_STENCIL_DESC depth{};
            depth.DepthEnable = FALSE;
            depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
            depth.StencilEnable = FALSE;
            a_device->CreateDepthStencilState(&depth, &g_shadePass.depth);
        }
        if (vsBlob) vsBlob->Release();
        if (psBlob) psBlob->Release();
        if (vsErrors) vsErrors->Release();
        if (psErrors) psErrors->Release();
        logger::info("DovahHub: 3D frame shading {}", g_shadePass.Ready() ? "ready" : "unavailable");
        return g_shadePass.Ready();
    }

    void ShadeItem3DBox()
    {
        const float shade = g_item3DBox.shade;
        if (!g_item3DBox.valid || !(shade > 0.0f) || g_item3DBox.viewW <= 0 || g_item3DBox.viewH <= 0) {
            return;
        }
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        auto* device = renderer ? reinterpret_cast<ID3D11Device*>(renderer->GetRuntimeData().forwarder) : nullptr;
        auto* context = renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context) : nullptr;
        if (!device || !context || !EnsureShadePass(device)) {
            return;
        }
        ID3D11RenderTargetView* target = nullptr;
        context->OMGetRenderTargets(1, &target, nullptr);
        if (!target) {
            return;
        }
        D3D11_TEXTURE2D_DESC desc{};
        {
            ID3D11Resource* resource = nullptr;
            target->GetResource(&resource);
            ID3D11Texture2D* texture = nullptr;
            if (resource && SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) && texture) {
                texture->GetDesc(&desc);
                texture->Release();
            }
            if (resource) {
                resource->Release();
            }
        }
        target->Release();
        if (!desc.Width || !desc.Height) {
            return;
        }
        const double sx = desc.Width / g_item3DBox.viewW;
        const double sy = desc.Height / g_item3DBox.viewH;
        const D3D11_RECT rect{
            static_cast<LONG>(std::floor(g_item3DBox.x * sx)),
            static_cast<LONG>(std::floor(g_item3DBox.y * sy)),
            static_cast<LONG>(std::ceil((g_item3DBox.x + g_item3DBox.w) * sx)),
            static_cast<LONG>(std::ceil((g_item3DBox.y + g_item3DBox.h) * sy)) };

        // Save what the draw changes.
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
        D3D11_VIEWPORT oldViewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
        UINT viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        D3D11_RECT oldScissors[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
        UINT scissorCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        context->IAGetInputLayout(&oldLayout);
        context->IAGetPrimitiveTopology(&oldTopology);
        context->VSGetShader(&oldVs, nullptr, nullptr);
        context->PSGetShader(&oldPs, nullptr, nullptr);
        context->GSGetShader(&oldGs, nullptr, nullptr);
        context->HSGetShader(&oldHs, nullptr, nullptr);
        context->DSGetShader(&oldDs, nullptr, nullptr);
        context->RSGetState(&oldRaster);
        context->RSGetViewports(&viewportCount, oldViewports);
        context->RSGetScissorRects(&scissorCount, oldScissors);
        context->OMGetBlendState(&oldBlend, oldFactor, &oldMask);
        context->OMGetDepthStencilState(&oldDepth, &oldStencilRef);

        const D3D11_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(desc.Width), static_cast<float>(desc.Height), 0.0f, 1.0f };
        const float keep = 1.0f - std::clamp(shade, 0.0f, 0.95f);
        const FLOAT factor[4]{ keep, keep, keep, 1.0f };
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(g_shadePass.vs, nullptr, 0);
        context->PSSetShader(g_shadePass.ps, nullptr, 0);
        context->GSSetShader(nullptr, nullptr, 0);
        context->HSSetShader(nullptr, nullptr, 0);
        context->DSSetShader(nullptr, nullptr, 0);
        context->RSSetState(g_shadePass.raster);
        context->RSSetViewports(1, &viewport);
        context->RSSetScissorRects(1, &rect);
        context->OMSetBlendState(g_shadePass.blend, factor, 0xFFFFFFFF);
        context->OMSetDepthStencilState(g_shadePass.depth, 0);
        context->Draw(3, 0);

        // Put it all back.
        context->IASetInputLayout(oldLayout);
        context->IASetPrimitiveTopology(oldTopology);
        context->VSSetShader(oldVs, nullptr, 0);
        context->PSSetShader(oldPs, nullptr, 0);
        context->GSSetShader(oldGs, nullptr, 0);
        context->HSSetShader(oldHs, nullptr, 0);
        context->DSSetShader(oldDs, nullptr, 0);
        context->RSSetState(oldRaster);
        context->RSSetViewports(viewportCount, oldViewports);
        context->RSSetScissorRects(scissorCount, oldScissors);
        context->OMSetBlendState(oldBlend, oldFactor, oldMask);
        context->OMSetDepthStencilState(oldDepth, oldStencilRef);
        for (IUnknown* held : std::initializer_list<IUnknown*>{ oldLayout, oldVs, oldPs, oldGs, oldHs, oldDs, oldRaster, oldBlend, oldDepth }) {
            if (held) {
                held->Release();
            }
        }
    }

    // Solid backdrop under the game's item: just before it draws, ClearView the preview box with
    // the panel colour so the page's hole shows the item on that instead of the world. A portrait
    // being saved always gets it, so the picture doesn't carry whatever the world or another menu
    // drew under the head.
    void ShadeItem3DBox();

    void PaintItem3DBackdrop()
    {
        if (g_item3DBox.valid && !g_item3DBox.paintBackdrop && !PortraitCapturePending()) {
            ShadeItem3DBox();
            return;
        }
        if (!g_item3DBox.valid) {
            return;
        }
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        auto* context = renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context) : nullptr;
        if (!context) {
            return;
        }
        ID3D11DeviceContext1* context1 = nullptr;
        if (FAILED(context->QueryInterface(__uuidof(ID3D11DeviceContext1), reinterpret_cast<void**>(&context1))) || !context1) {
            return;
        }
        ID3D11RenderTargetView* target = nullptr;
        context->OMGetRenderTargets(1, &target, nullptr);
        if (target) {
            ID3D11Resource* resource = nullptr;
            target->GetResource(&resource);
            ID3D11Texture2D* texture = nullptr;
            if (resource && SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) && texture) {
                D3D11_TEXTURE2D_DESC desc{};
                texture->GetDesc(&desc);
                const double sx = desc.Width / g_item3DBox.viewW;
                const double sy = desc.Height / g_item3DBox.viewH;
                const D3D11_RECT rect{
                    static_cast<LONG>(std::floor(g_item3DBox.x * sx)),
                    static_cast<LONG>(std::floor(g_item3DBox.y * sy)),
                    static_cast<LONG>(std::ceil((g_item3DBox.x + g_item3DBox.w) * sx)),
                    static_cast<LONG>(std::ceil((g_item3DBox.y + g_item3DBox.h) * sy)) };
                context1->ClearView(target, g_item3DBox.backdrop, &rect, 1);
                texture->Release();
            }
            if (resource) {
                resource->Release();
            }
            target->Release();
        }
        context1->Release();
    }

    void StartNativeItem3D()
    {
        if (!g_nativeItem3D.load() || g_item3DActive.load()) {
            return;
        }
        auto* manager = RE::Inventory3DManager::GetSingleton();
        auto* queue = RE::UIMessageQueue::GetSingleton();
        if (!manager || !queue) {
            logger::warn("DovahHub: item 3D test: Inventory3DManager or the UI message queue is unavailable");
            return;
        }
        // The pose fields are shared with the game's own item menus: keep the
        // originals and put them back on stop.
        g_item3DSavedPose = { manager->itemPosCopy, manager->itemPos, manager->itemScaleCopy, manager->itemScale, true };
        queue->AddMessage(kItem3DMenuName, RE::UI_MESSAGE_TYPE::kShow, nullptr);
        manager->Begin3D(RE::INTERFACE_LIGHT_SCHEME::kInventory);
        g_item3DActive.store(true);
        logger::info("DovahHub: item 3D test: started (light scheme Inventory)");
    }

    // The item the game's renderer holds now, so asking for it again (list refresh, focus back)
    // keeps the loaded model instead of reloading the same mesh.
    std::uint32_t g_item3DLoadedForm = 0;

    // a_endSession false: a game menu sharing the item 3D stays open after we close, so its 3D
    // session must keep running. Ending it under the open menu crashed the game the next time
    // that menu showed an item.
    void StopNativeItem3D(bool a_endSession = true)
    {
        if (!g_item3DActive.exchange(false)) {
            g_item3DYieldToLoad = false;
            return;
        }
        ClearPersonFaces("the game 3D stopped");  // DHUB-229
        LetPersonBeforeGo("the game 3D stopped");  // DHUB-230
        RemovePerson(false);
        if (g_item3DYieldToLoad.exchange(false)) {
            g_item3DLoadedForm = 0;
            g_item3DSavedPose.valid = false;
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(kItem3DMenuName, RE::UI_MESSAGE_TYPE::kHide, nullptr);
            }
            logger::info("DovahHub: item 3D test: stopped for a load; the game's 3D manager is left to the load screen");
            return;
        }
        if (auto* manager = RE::Inventory3DManager::GetSingleton()) {
            manager->UnloadInventoryItem();
            g_item3DLoadedForm = 0;
            if (a_endSession) {
                manager->End3D();
            } else {
                logger::info("DovahHub: item 3D test: the game's menu stays open, so its 3D session is left running");
            }
            if (g_item3DSavedPose.valid) {
                manager->itemPosCopy = g_item3DSavedPose.posCopy;
                manager->itemPos = g_item3DSavedPose.pos;
                manager->itemScaleCopy = g_item3DSavedPose.scaleCopy;
                manager->itemScale = g_item3DSavedPose.scale;
                g_item3DSavedPose.valid = false;
            }
        }
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(kItem3DMenuName, RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }
        logger::info("DovahHub: item 3D test: stopped after {} PostDisplay calls", g_item3DPostDisplays.load());
    }

    // Game thread. The real inventory entry is used, so its extra data (enchantments, tempering)
    // reaches the renderer. Only items with a model file the inventory 3D would load are passed;
    // books with inventory art (INAM) use that model. Unrolled leveled lists (LVLI) in a body's
    // inventory are skipped: previewing one crashed inside the game's loader.
    bool IsNonPlayableItem(RE::TESBoundObject* a_object);

    bool IsCarriableItemType(const RE::TESBoundObject* a_object)
    {
        switch (a_object->GetFormType()) {
        case RE::FormType::Weapon:
        case RE::FormType::Armor:
        case RE::FormType::Ammo:
        case RE::FormType::Book:
        case RE::FormType::Ingredient:
        case RE::FormType::AlchemyItem:
        case RE::FormType::Misc:
        case RE::FormType::KeyMaster:
        case RE::FormType::Scroll:
        case RE::FormType::SoulGem:
        case RE::FormType::Light:
            return true;
        default:
            return false;
        }
    }

    std::string ItemModelFileFor(RE::TESBoundObject* a_object)
    {
        std::string path;
        if (const auto* book = a_object->As<RE::TESObjectBOOK>(); book && book->inventoryModel) {
            if (const char* p = book->inventoryModel->GetModel(); p && p[0]) {
                path = p;
            }
        } else if (const auto* model = a_object->As<RE::TESModel>(); model && model->GetModel() && model->GetModel()[0]) {
            path = model->GetModel();
        } else if (const auto* biped = a_object->As<RE::TESBipedModelForm>()) {
            for (const int sex : { 0, 1 }) {
                if (const char* p = biped->worldModels[sex].GetModel(); p && p[0]) {
                    path = p;
                    break;
                }
            }
        }
        if (path.empty()) {
            return path;
        }
        std::string full = path;
        if (_strnicmp(full.c_str(), "meshes\\", 7) != 0 && _strnicmp(full.c_str(), "meshes/", 7) != 0) {
            full = "meshes\\" + full;
        }
        RE::BSResourceNiBinaryStream stream(full);
        return stream.good() ? path : std::string{};
    }

    void LoadNativeItem3D(std::uint32_t a_formId)
    {
        auto* manager = RE::Inventory3DManager::GetSingleton();
        if (!g_item3DActive.load() || !manager) {
            return;
        }
        g_lastItemRequest = a_formId;
        // A late/background item request cannot evict a visible person.
        // Retain it for the normal item-box handoff when that view returns.
        if (PersonShown() && g_personBoxVisible.load()) {
            logger::info("DovahHub: item preview {:08X} deferred while the person preview owns the scene", a_formId);
            return;
        }
        if (PersonShown()) {
            RemovePerson(false);  // an item replaces a person
        }
        if (a_formId != 0 && a_formId == g_item3DLoadedForm && !manager->GetRuntimeData().loadedModels.empty()) {
            return;
        }
        LetPersonBeforeGo("an item preview replaces it");  // DHUB-230
        ClearPersonFaces("an item preview replaces them");  // DHUB-229: they hang from the carrier this unloads
        manager->UnloadInventoryItem();
        g_item3DLoadedForm = 0;
        if (a_formId == 0) {
            return;
        }
        RE::TESBoundObject* object = nullptr;
        RE::ExtraDataList* extra = nullptr;
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            if (auto* changes = player->GetInventoryChanges(); changes && changes->entryList) {
                for (auto* entry : *changes->entryList) {
                    if (entry && entry->object && entry->object->GetFormID() == a_formId) {
                        object = entry->object;
                        if (entry->extraLists && !entry->extraLists->empty()) {
                            extra = entry->extraLists->front();
                        }
                        break;
                    }
                }
            }
        }
        // An item in the open container: its own entry's extra data, as the game's menu would pass.
        if (!object) {
            RE::TESObjectREFRPtr target;
            if (RE::UI::GetSingleton() && RE::UI::GetSingleton()->IsMenuOpen(RE::ContainerMenu::MENU_NAME)) {
                RE::LookupReferenceByHandle(RE::ContainerMenu::GetTargetRefHandle(), target);
            }
            if (auto* changes = target ? target->GetInventoryChanges() : nullptr; changes && changes->entryList) {
                for (auto* entry : *changes->entryList) {
                    if (entry && entry->object && entry->object->GetFormID() == a_formId) {
                        object = entry->object;
                        if (entry->extraLists && !entry->extraLists->empty()) {
                            extra = entry->extraLists->front();
                        }
                        break;
                    }
                }
            }
        }
        if (!object) {
            object = RE::TESForm::LookupByID<RE::TESBoundObject>(a_formId);
        }
        if (!object || !IsCarriableItemType(object)) {
            logger::warn("DovahHub: item 3D test: form {:08X} is not an item", a_formId);
            return;
        }
        const char* objectName = object->GetName();
        // A book with inventory art held in a chest, passed with no extra data, made the game read a
        // null while loading it (51758 -> 51794). Such books aren't handed over without extra data.
        if (const auto* book = object->As<RE::TESObjectBOOK>(); book && book->inventoryModel && !extra) {
            logger::info("DovahHub: item 3D test: {:08X} ({}) is a book with inventory art and no extra data; no preview",
                         a_formId, objectName && objectName[0] ? objectName : "no name");
            return;
        }
        const std::string modelFile = ItemModelFileFor(object);
        if (modelFile.empty()) {
            logger::warn("DovahHub: item 3D test: {:08X} ({}) has no model file; no preview", a_formId,
                         objectName && objectName[0] ? objectName : "no name");
            return;
        }
        // Logged before the game loads it, so a crash in its loader names the item.
        logger::info("DovahHub: item 3D test: loading {:08X} ({}) model {}, extra data {}", a_formId,
                     objectName && objectName[0] ? objectName : "no name", modelFile, extra ? "yes" : "no");
        manager->LoadInventoryItem(object, extra);
        g_item3DLoadedForm = a_formId;
        ResetItemFit();
        PlaceNativeItem3D();
        logger::info("DovahHub: item 3D test: loaded {:08X} ({}) extra {}, itemPos ({:.1f}, {:.1f}, {:.1f}) scale {:.2f}, models held {}",
                     a_formId, object->GetName(), extra ? "yes" : "no",
                     manager->itemPos.x, manager->itemPos.y, manager->itemPos.z, manager->itemScale,
                     manager->GetRuntimeData().loadedModels.size());
        // DHUB-191: through EmitToPage, so a broken pose arrives as null instead of nan breaking the script.
        using DovahHub::SafeNumber::Rounded;
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const auto pose = [&](float a_value, int a_places) {
            return std::isfinite(a_value) ? nlohmann::json(Rounded(a_value, a_places)) : nlohmann::json(nan);
        };
        EmitToPage("dovahhubItem3DPose", { nlohmann::json{ { "x", pose(manager->itemPos.x, 2) }, { "y", pose(manager->itemPos.y, 2) },
                                                           { "z", pose(manager->itemPos.z, 2) }, { "scale", pose(manager->itemScale, 3) } } });
    }

    // The page's panel colour for the backdrop, as r, g, b out of 255.
    void ReadBackdropColour(const char* a_payload, Item3DBox& a_box)
    {
        static constexpr const char* kNames[] = { "r", "g", "b" };
        for (int channel = 0; channel < 3; ++channel) {
            if (const auto value = ExtractJsonNumberField(a_payload, kNames[channel]); value && std::isfinite(*value)) {
                a_box.backdrop[channel] = static_cast<float>(std::clamp(*value / 255.0, 0.0, 1.0));
            }
        }
    }

    void OnWebSetItem3DBox(const char* a_payload)
    {
        // No 3D view on screen. The game's 3D session keeps running while DovahHub is open, so
        // without this the last box stayed shaded on every other tab. A person on screen keeps theirs.
        if (ExtractJsonBoolField(a_payload, "hide", false)) {
            DovahHub::GameThread::Defer([]() {
                if (!(PersonShown() && g_personBoxVisible.load())) {
                    g_item3DBox.valid = false;
                }
            });
            return;
        }
        Item3DBox box;
        box.x = ExtractJsonNumberField(a_payload, "x").value_or(0.0);
        box.y = ExtractJsonNumberField(a_payload, "y").value_or(0.0);
        box.w = ExtractJsonNumberField(a_payload, "w").value_or(0.0);
        box.h = ExtractJsonNumberField(a_payload, "h").value_or(0.0);
        box.viewW = ExtractJsonNumberField(a_payload, "viewW").value_or(0.0);
        box.viewH = ExtractJsonNumberField(a_payload, "viewH").value_or(0.0);
        // DHUB-177: the sizes too: an infinite one passed > 4 and was then cast to LONG.
        box.valid = box.w > 4 && box.h > 4 && box.viewW > 0 && box.viewH > 0 &&
                    IsSaneScreenValue(box.x) && IsSaneScreenValue(box.y) && IsSaneScreenValue(box.w) && IsSaneScreenValue(box.h) &&
                    IsSaneScreenValue(box.viewW) && IsSaneScreenValue(box.viewH);
        box.paintBackdrop = ExtractJsonBoolField(a_payload, "backdrop", true);
        if (const auto shade = ExtractJsonNumberField(a_payload, "shade"); shade && std::isfinite(*shade)) {
            box.shade = static_cast<float>(std::clamp(*shade, 0.0, 0.95));
        }
        ReadBackdropColour(a_payload, box);
        DovahHub::GameThread::Defer([box]() {
            // The page sends the item box only while an item view shows, so a person still shown gives way.
            if (PersonShown()) {
                RemovePerson(true);
            }
            g_item3DBox = box;
            PlaceNativeItem3D();
            logger::info("DovahHub: item 3D box ({:.0f}, {:.0f}, {:.0f} x {:.0f}) in {:.0f} x {:.0f}", box.x, box.y, box.w, box.h,
                         box.viewW, box.viewH);
        });
    }

    // Turns the game's item: yaw about the camera's up axis, pitch about its
    // horizontal axis, in degrees (stick or drag deltas from the page).
    void OnWebRotateItem3D(const char* a_payload)
    {
        const float yaw = static_cast<float>(ExtractJsonNumberField(a_payload, "yaw").value_or(0.0));
        const float pitch = static_cast<float>(ExtractJsonNumberField(a_payload, "pitch").value_or(0.0));
        if (!std::isfinite(yaw) || !std::isfinite(pitch) || (yaw == 0.0f && pitch == 0.0f)) {
            return;
        }
        DovahHub::GameThread::Defer([yaw, pitch]() {
            auto* manager = RE::Inventory3DManager::GetSingleton();
            if (!g_item3DActive.load() || !manager) {
                return;
            }
            auto& models = manager->GetRuntimeData().loadedModels;
            if (models.empty() || !models.back().spModel) {
                return;
            }
            constexpr float toRadians = 3.14159265f / 180.0f;
            const RE::NiMatrix3 turn(pitch * toRadians, 0.0f, yaw * toRadians);
            auto& model = *models.back().spModel;
            model.local.rotate = turn * model.local.rotate;
        });
    }

    // Test tool: move and size the game's item. The page sends the box and
    // viewport so each log line is a calibration sample.
    void OnWebSetItem3DPose(const char* a_payload)
    {
        const auto x = ExtractJsonNumberField(a_payload, "x");
        const auto y = ExtractJsonNumberField(a_payload, "y");
        const auto z = ExtractJsonNumberField(a_payload, "z");
        const auto scale = ExtractJsonNumberField(a_payload, "scale");
        if (!x || !y || !z || !scale || !std::isfinite(*x) || !std::isfinite(*y) || !std::isfinite(*z) || !std::isfinite(*scale)) {
            return;
        }
        const auto box = std::format("box ({:.0f}, {:.0f}, {:.0f} x {:.0f}) in view {:.0f} x {:.0f}",
            ExtractJsonNumberField(a_payload, "boxX").value_or(0.0), ExtractJsonNumberField(a_payload, "boxY").value_or(0.0),
            ExtractJsonNumberField(a_payload, "boxW").value_or(0.0), ExtractJsonNumberField(a_payload, "boxH").value_or(0.0),
            ExtractJsonNumberField(a_payload, "viewW").value_or(0.0), ExtractJsonNumberField(a_payload, "viewH").value_or(0.0));
        const RE::NiPoint3 position{ static_cast<float>(*x), static_cast<float>(*y), static_cast<float>(*z) };
        const float size = static_cast<float>(std::clamp(*scale, 0.05, 20.0));
        DovahHub::GameThread::Defer([position, size, box]() {
            auto* manager = RE::Inventory3DManager::GetSingleton();
            if (!g_item3DActive.load() || !manager) {
                return;
            }
            manager->itemPos = position;
            manager->itemScale = size;
            logger::info("DovahHub: item 3D test: pose ({:.1f}, {:.1f}, {:.1f}) scale {:.2f}; {}",
                         position.x, position.y, position.z, size, box);
        });
    }

    void OnWebLoadPreviewModel(const char* a_payload)
    {
        if (g_nativeItem3D.load()) {
            const auto formId = ExtractJsonStringField(a_payload, "formId");
            std::uint32_t formValue = 0;
            const auto [end, error] = std::from_chars(formId.data(), formId.data() + formId.size(), formValue);
            const std::uint32_t id = error == std::errc{} && end == formId.data() + formId.size() ? formValue : 0;
            DovahHub::GameThread::Defer([id]() { LoadNativeItem3D(id); });
            return;
        }
        if (!g_nifViewApi || g_previewSurface == Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            return;
        }

        const std::string modelPath = ExtractJsonStringField(a_payload, "modelPath");
        if (modelPath.empty()) {
            g_nifViewApi->ClearModel(g_previewSurface);
            return;
        }

        if (g_nifSceneApi5) {
            const auto formId = ExtractJsonStringField(a_payload, "formId");
            std::uint32_t formValue = 0;
            const auto [end, error] = std::from_chars(formId.data(), formId.data() + formId.size(), formValue);
            if (error == std::errc{} && end == formId.data() + formId.size() && formValue != 0) {
                const auto* player = RE::PlayerCharacter::GetSingleton();
                const auto* base = player ? player->GetActorBase() : nullptr;
                Meridian::UI::NifScene::FormModelSceneLoadInfo scene{};
                scene.surface = g_previewSurface;
                scene.formID = formValue;
                scene.sex = base && base->GetSex() == RE::SEXES::kFemale ?
                    Meridian::UI::NifScene::Sex::Female : Meridian::UI::NifScene::Sex::Male;
                scene.frameOnLoad = true;
                if (g_nifSceneApi5->ReplaceFormModelScene(&scene)) {
                    return;
                }
                logger::warn("DovahHub: form preview rejected for {:08X}; loading the bare model", formValue);
            }
        }

        const std::string virtualPath = "meshes\\" + modelPath;
        Meridian::UI::NifView::NifLoadInfo load{};
        load.surface = g_previewSurface;
        load.modelPath = virtualPath.c_str();
        load.frameOnLoad = true;
        if (!g_nifViewApi->LoadModel(&load)) {
            logger::warn("DovahHub: preview model load rejected for {}", modelPath);
        }
    }

    void OnWebSetPreviewCamera(const char* a_payload)
    {
        ApplySurfaceCamera(g_previewSurface, a_payload);
    }

    void OnWebGetPreviewStatus(const char* a_payload)
    {
        const char* statusName = "Unavailable";
        if (g_nifViewApi && g_previewSurface != Meridian::UI::RenderLayer::INVALID_SURFACE_HANDLE) {
            statusName = SurfaceStatusName(g_nifViewApi->GetStatus(g_previewSurface));
        }
        SendSurfaceStatus("dovahhubPreviewStatus", a_payload, statusName);
    }

    struct CompanionStat
    {
        float current;
        float max;
    };

