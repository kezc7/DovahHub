    // ---- DHUB-51: module creature previews (DovahHub_API.h RequestPreview to ReleasePreview) ------------------
    // A module asks for a preview (a handle), shows it in an element of its tab on the person surface, captures it,
    // and lets it go. Copies of live 3D are never freed (LoadPersonBody's retained copies). From 0.98.2 (DHUB-77)
    // copies built from records live in g_moduleRecordCopies, one per module and look: the 8 most recently used per
    // module are kept, and older private ones are let go once nothing uses them (PreviewLifetime.h says why that's
    // safe and the live ones aren't). Handles are dropped on load and when DovahHub closes.
    DovahHub::ModulePreviews::Registry g_modulePreviews;  // game thread
    std::uint64_t g_modulePreviewsGeneration = 0;        // game thread
    DovahHub::PreviewLifetime::Cache<RE::NiPointer<RE::NiNode>>* g_moduleRecordCopies =
        new DovahHub::PreviewLifetime::Cache<RE::NiPointer<RE::NiNode>>();
    bool g_recordCopyDrainSet = false;  // game thread

    std::int64_t SteadyMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // The cache's key: the module's id (a slug, never with '|'), then the look.
    std::string RecordCopyKey(const std::string& a_module, const DovahHub::ModulePreviews::Spec& a_spec)
    {
        return a_module + "|" + a_spec.Key();
    }

    // A handle still names that module's look (shown or not).
    bool RecordCopyInUse(const std::string& a_key)
    {
        const auto bar = a_key.find('|');
        return bar != std::string::npos && g_modulePreviews.UsesLook(a_key.substr(0, bar), a_key.substr(bar + 1));
    }

    void ScheduleRecordCopyDrain();

    // Lets go of queued copies whose only holder is the queue (the surface, the scene and handles all hold their own).
    void DrainRecordCopies()
    {
        g_recordCopyDrainSet = false;
        const auto gone = g_moduleRecordCopies->Drain(SteadyMs(), [](const RE::NiPointer<RE::NiNode>& a_copy) { return a_copy ? a_copy->GetRefCount() : 1u; });
        for (const auto& key : gone) logger::info("DovahHub: module previews: let go of the copy built from records for {} (unused, nothing else held it)", key);
        if (g_moduleRecordCopies->Waiting()) ScheduleRecordCopyDrain();
    }

    // On the game thread, from a timer: never in the frame the copy left the screen.
    void ScheduleRecordCopyDrain()
    {
        if (g_recordCopyDrainSet) return;
        g_recordCopyDrainSet = true;
        DovahHub::GameThread::After(std::chrono::milliseconds(DovahHub::PreviewLifetime::kReleaseDelayMs + 100), []() { DrainRecordCopies(); });
    }

    // a_module empty: every module (a load, or DovahHub closing).
    void TrimRecordCopies(const std::string& a_module)
    {
        const auto now = SteadyMs();
        const auto moved = a_module.empty() ? g_moduleRecordCopies->TrimAll(RecordCopyInUse, now) : g_moduleRecordCopies->Trim(a_module, RecordCopyInUse, now);
        if (moved) {
            logger::info("DovahHub: module previews: {} unused copy(ies) built from records queued to be let go ({} kept for reuse)", moved,
                         a_module.empty() ? std::string("each module's 8 most recent") : std::format("{}'s 8 most recent", a_module));
        }
        if (g_moduleRecordCopies->Waiting()) ScheduleRecordCopyDrain();
    }

    void SyncModulePreviews()
    {
        const auto generation = g_characterGeneration.load();
        if (generation == g_modulePreviewsGeneration) return;
        g_modulePreviewsGeneration = generation;
        if (const auto dropped = g_modulePreviews.Clear()) logger::info("DovahHub: module previews: {} handle(s) dropped (a save was loaded)", dropped);
        TrimRecordCopies({});
    }

    void DropModulePreviews(std::string_view a_why)
    {
        if (const auto dropped = g_modulePreviews.Clear()) logger::info("DovahHub: module previews: {} handle(s) dropped ({})", dropped, a_why);
        TrimRecordCopies({});
    }

    template <class T>
    T* PreviewRecord(const std::string& a_key)
    {
        if (a_key.empty()) return nullptr;
        const auto id = ResolveFormRef(nlohmann::json(a_key));
        return id ? RE::TESForm::LookupByID<T>(id) : nullptr;
    }

    struct PreviewRecords
    {
        RE::TESNPC* base = nullptr;
        RE::TESRace* race = nullptr;
        RE::TESObjectARMO* skin = nullptr;
        std::vector<RE::TESObjectARMO*> armor;
        std::string missing;  // the first key that isn't a record of the right kind
    };

    PreviewRecords ResolvePreviewRecords(const DovahHub::ModulePreviews::Spec& a_spec)
    {
        PreviewRecords out;
        out.base = PreviewRecord<RE::TESNPC>(a_spec.base);
        if (!out.base) {
            out.missing = a_spec.base;
            return out;
        }
        out.race = a_spec.race.empty() ? out.base->race : PreviewRecord<RE::TESRace>(a_spec.race);
        if (!out.race) {
            out.missing = a_spec.race.empty() ? a_spec.base + " (its race)" : a_spec.race;
            return out;
        }
        out.skin = !a_spec.skin.empty() ? PreviewRecord<RE::TESObjectARMO>(a_spec.skin) : out.base->skin ? out.base->skin : out.race->skin;
        if (!out.skin) {
            out.missing = a_spec.skin.empty() ? a_spec.base + " (its skin)" : a_spec.skin;
            return out;
        }
        for (const auto& key : a_spec.armor) {
            auto* armor = PreviewRecord<RE::TESObjectARMO>(key);
            if (!armor) {
                out.missing = key;
                return out;
            }
            out.armor.push_back(armor);
        }
        return out;
    }

    DOVAHHUB_API::Result RequestModulePreview(const std::string& a_module, std::string_view a_json, std::uint32_t& a_out)
    {
        using DOVAHHUB_API::Result;
        a_out = 0;
        SyncModulePreviews();
        if (!g_saveReady.load()) return Result::NoSave;
        std::string why;
        const auto spec = DovahHub::ModulePreviews::ParseSpec(a_json, why);
        if (!spec) {
            logger::warn("DovahHub: module {}: preview refused (InvalidArgument): {}", a_module, why);
            return Result::InvalidArgument;
        }
        bool live = false;
        if (spec->kind == DovahHub::ModulePreviews::Spec::Kind::Actor) {
            auto* actor = PreviewRecord<RE::Actor>(spec->actor);
            if (!actor) {
                logger::warn("DovahHub: module {}: preview refused (NotFound): {} isn't a placed actor", a_module, spec->actor);
                return Result::NotFound;
            }
            live = g_liveBodyPreviews.load() && actor->Is3DLoaded() && actor->Get3D(false);
        } else {
            const auto records = ResolvePreviewRecords(*spec);
            if (!records.missing.empty()) {
                logger::warn("DovahHub: module {}: preview refused (NotFound): {} isn't in the load order, or isn't the right kind of record",
                             a_module, records.missing);
                return Result::NotFound;
            }
            if (records.race->data.flags.any(RE::RACE_DATA::Flag::kFaceGenHead)) {
                logger::warn("DovahHub: module {}: preview refused (InvalidArgument): race {:08X} has a FaceGen head; copies built from records "
                             "are for creatures", a_module, records.race->GetFormID());
                return Result::InvalidArgument;
            }
        }
        using Added = DovahHub::ModulePreviews::Registry::Added;
        const auto added = g_modulePreviews.Add(a_module, *spec, live, a_out);
        if (added != Added::Ok) {
            logger::warn("DovahHub: module {}: preview refused (Refused): {}", a_module,
                         added == Added::LiveLimit ? std::format("{} loaded actors copied already this session (the most per module); ask with \"base\"",
                                                                 DovahHub::ModulePreviews::kLiveActorsPerModule)
                                                   : std::format("{} looks built from records already this session (the most per module)",
                                                                 DovahHub::ModulePreviews::kFileCopiesPerModule));
            return Result::Refused;
        }
        logger::info("DovahHub: module {}: preview {} requested: {} ({})", a_module, a_out, spec->Key(),
                     live ? "loaded: a copy of its live 3D" : spec->kind == DovahHub::ModulePreviews::Spec::Kind::Actor ? "not loaded: built from its records" : "built from records");
        return Result::Ok;
    }

    DOVAHHUB_API::Result ShowModulePreview(std::uint32_t a_handle, std::string_view a_element)
    {
        using DOVAHHUB_API::Result;
        SyncModulePreviews();
        const auto* entry = g_modulePreviews.Find(a_handle);
        if (!entry) return Result::NotFound;
        if (!DovahHub::ModulePreviews::IsElementId(a_element)) return Result::InvalidArgument;
        if (!g_isOpen || !g_viewApi || !g_viewApi->IsValid(g_view)) return Result::NotReady;
        logger::info("DovahHub: module {}: preview {} shown in #{}", entry->module, a_handle, a_element);
        DovahHub::Core::RunScript(std::format("window.dovahhubModulePreviewShow && window.dovahhubModulePreviewShow({},{},{},{});",
                                              EscapeJavaScriptString(entry->module), a_handle, EscapeJavaScriptString(std::string(a_element)),
                                              entry->spec.head ? "true" : "false"));
        return Result::Ok;
    }

    DOVAHHUB_API::Result HideModulePreview(std::uint32_t a_handle)
    {
        using DOVAHHUB_API::Result;
        SyncModulePreviews();
        const auto* entry = g_modulePreviews.Find(a_handle);
        if (!entry) return Result::NotFound;
        DovahHub::Core::RunScript(std::format("window.dovahhubModulePreviewHide && window.dovahhubModulePreviewHide({},{});",
                                              EscapeJavaScriptString(entry->module), a_handle));
        return Result::Ok;
    }

    DOVAHHUB_API::Result ReleaseModulePreview(std::uint32_t a_handle)
    {
        using DOVAHHUB_API::Result;
        SyncModulePreviews();
        const auto* entry = g_modulePreviews.Find(a_handle);
        if (!entry) return Result::NotFound;
        HideModulePreview(a_handle);
        const auto module = entry->module;
        const bool fromRecords = entry->spec.kind == DovahHub::ModulePreviews::Spec::Kind::Files;
        logger::info("DovahHub: module {}: preview {} released ({})", module, a_handle,
                     fromRecords ? "its copy is kept for reuse until it's one of the module's older looks" : "a copy of live 3D is kept for the session");
        g_modulePreviews.Remove(a_handle);
        if (fromRecords) TrimRecordCopies(module);
        return Result::Ok;
    }

    DOVAHHUB_API::Result CaptureModulePreview(std::uint32_t a_handle, std::uint32_t a_width, std::uint32_t a_height, std::uint64_t& a_ticket,
                                              const std::string& a_token)
    {
        using DOVAHHUB_API::Result;
        using namespace DovahHub::ModulePreviews;
        a_ticket = 0;
        SyncModulePreviews();
        const auto* entry = g_modulePreviews.Find(a_handle);
        if (!entry) return Result::NotFound;
        if ((a_width == 0) != (a_height == 0) ||
            (a_width && (a_width < kMinCaptureSide || a_height < kMinCaptureSide || a_width > kMaxCaptureSide || a_height > kMaxCaptureSide))) {
            logger::warn("DovahHub: module {}: capture {} x {} refused (InvalidArgument): sides are {} to {}, or both 0", entry->module, a_width,
                         a_height, kMinCaptureSide, kMaxCaptureSide);
            return Result::InvalidArgument;
        }
        if (g_modulePreviewShown != a_handle || !PersonShown()) return Result::NotReady;
        if (g_portraitRequest.pending) return Result::Busy;
        PortraitRequest request;
        request.pending = true;
        request.generation = g_characterGeneration.load();
        request.moduleTicket = g_moduleCaptures.Begin(entry->module, DovahHub::ModuleHost::CapturesInPictures(entry->module));  // DHUB-240
        request.moduleHandle = a_handle;
        request.outW = a_width;
        request.outH = a_height;
        request.module = entry->module;
        request.moduleToken = a_token;
        g_portraitRequest = request;
        a_ticket = request.moduleTicket;
        logger::info("DovahHub: module {}: preview {} capture {} asked ({} x {})", entry->module, a_handle, a_ticket, a_width, a_height);
        return Result::Ok;
    }

    const char* PreviewResultName(DOVAHHUB_API::Result a_result)
    {
        switch (a_result) {
        case DOVAHHUB_API::Result::InvalidArgument: return "InvalidArgument";
        case DOVAHHUB_API::Result::NotReady: return "NotReady";
        case DOVAHHUB_API::Result::Busy: return "Busy";
        case DOVAHHUB_API::Result::NotFound: return "NotFound";
        default: return "Refused";
        }
    }

    // A copy built from records for the person surface, made once per look.
    void LoadModuleRecordCopy(const DovahHub::ModulePreviews::Entry& a_entry)
    {
        RemovePerson(false);
        g_personStatus.store(static_cast<int>(PersonStatus::Loading));
        const auto key = RecordCopyKey(a_entry.module, a_entry.spec);
        const auto records = ResolvePreviewRecords(a_entry.spec);
        const std::uint32_t logId = records.base ? records.base->GetFormID() : 0;
        RE::NiPointer<RE::NiNode> copy;
        if (const auto* found = g_moduleRecordCopies->Find(key)) {
            copy = *found;
            logger::info("DovahHub: module {}: preview {}: reusing the copy built from records for the same look", a_entry.module, a_entry.handle);
        } else if (records.missing.empty()) {
            logger::info("DovahHub: module {}: preview {}: building a copy from records ({})", a_entry.module, a_entry.handle, key);
            int sharedLinks = 0;
            copy = DovahHub::LoadCreatureFromRecords(records.race, a_entry.spec.sex == 1, records.skin, records.armor, logId, &sharedLinks);
            if (copy && !a_entry.spec.overrides.empty()) {
                std::vector<std::pair<std::string, std::string>> overrides;
                for (const auto& item : a_entry.spec.overrides) overrides.emplace_back(item.match, item.diffuse);
                DovahHub::ApplyDiffuseOverrides(copy.get(), overrides, logId);
            }
            if (copy) {
                // DHUB-77: a copy sharing any skin link with the model database is kept for the session, as before.
                g_moduleRecordCopies->Put(key, a_entry.module, copy, sharedLinks == 0, SteadyMs());
                logger::info("DovahHub: module {}: preview {}: {}", a_entry.module, a_entry.handle,
                             sharedLinks == 0 ? std::string("the copy is its own, so it can be let go once it's unused")
                                              : std::format("the copy shares {} skin link(s) with the model database, so it's kept for the session", sharedLinks));
                TrimRecordCopies(a_entry.module);
            }
        }
        if (!copy) {
            logger::warn("DovahHub: module {}: preview {}: no copy could be built from records", a_entry.module, a_entry.handle);
            g_personStatus.store(static_cast<int>(PersonStatus::Failed));
            return;
        }
        BeginPerson(std::move(copy), true, logId);
        g_person.creature = true;
    }

    // Page: {handle}. The page's half of ShowPreview / mod.showPreview: put the preview on the person surface.
    void OnWebLoadModulePreview(const char* a_payload)
    {
        const double raw = ExtractJsonNumberField(a_payload, "handle").value_or(0.0);
        const auto handle = raw >= 1.0 && raw <= 4294967295.0 && raw == std::floor(raw) ? static_cast<std::uint32_t>(raw) : 0u;
        g_peopleNoHead = false;
        g_personStatus.store(static_cast<int>(PersonStatus::Loading));
        const auto generation = g_characterGeneration.load();
        DovahHub::GameThread::Defer([handle, generation]() {
            SyncModulePreviews();
            const auto* found = handle ? g_modulePreviews.Find(handle) : nullptr;
            if (!found || !g_saveReady.load() || generation != g_characterGeneration.load() || !g_item3DActive.load()) {
                logger::info("DovahHub: module preview {} not drawn: {}", handle, !found ? "no such handle (dropped on load or close, or released)" : "no game 3D now");
                g_personStatus.store(static_cast<int>(PersonStatus::Failed));
                return;
            }
            const auto entry = *found;  // a copy: loading can't change the registry, but stay safe
            if (entry.spec.kind == DovahHub::ModulePreviews::Spec::Kind::Actor) {
                const auto formId = static_cast<std::uint32_t>(ResolveFormRef(nlohmann::json(entry.spec.actor)));
                logger::info("DovahHub: module {}: preview {}: drawing actor {:08X}", entry.module, handle, formId);
                if (!(g_liveBodyPreviews.load() && LoadPersonBody(formId))) LoadPersonHead(formId);
            } else {
                LoadModuleRecordCopy(entry);
            }
            if (PersonShown()) g_modulePreviewShown = handle;
        });
    }

    // Page: {module, spec, token}: mod.requestPreview. Answers window.dovahhubModulePreviewReply(token, {handle, result}).
    void OnWebRequestModulePreview(const char* a_payload)
    {
        const auto root = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (root.is_discarded() || !root.is_object()) return;
        const auto token = DovahHub::JsonRead::Value(root, "token", std::string{});
        const auto module = DovahHub::JsonRead::Value(root, "module", std::string{});
        if (token.empty() || token.size() > 80) return;
        const auto spec = root.contains("spec") ? root["spec"].dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) : std::string("{}");
        DovahHub::GameThread::Defer([token, module, spec]() {
            std::uint32_t handle = 0;
            DOVAHHUB_API::Result result = DOVAHHUB_API::Result::InvalidModule;
            if (DovahHub::ModuleHost::HasModule(module)) result = RequestModulePreview(module, spec, handle);
            const nlohmann::json reply = { { "handle", handle }, { "result", static_cast<int>(result) } };
            DovahHub::Core::RunScript("window.dovahhubModulePreviewReply && window.dovahhubModulePreviewReply(" + EscapeJavaScriptString(token) + "," +
                                      reply.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");");
        });
    }

    // Page: {handle, width, height, token}: mod.capturePreview. Answered by FinishModuleCapture, or at once on a refusal.
    void OnWebCaptureModulePreview(const char* a_payload)
    {
        const auto root = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (root.is_discarded() || !root.is_object()) return;
        const auto token = DovahHub::JsonRead::Value(root, "token", std::string{});
        if (token.empty() || token.size() > 80) return;
        const auto number = [&](const char* a_key) {
            const auto it = root.find(a_key);
            return it != root.end() && it->is_number_unsigned() && it->get<std::uint64_t>() <= 0xFFFFFFFFull ? static_cast<std::uint32_t>(it->get<std::uint64_t>()) : 0u;
        };
        const auto handle = number("handle"), width = number("width"), height = number("height");
        DovahHub::GameThread::Defer([token, handle, width, height]() {
            std::uint64_t ticket = 0;
            const auto result = CaptureModulePreview(handle, width, height, ticket, token);
            if (result != DOVAHHUB_API::Result::Ok) {
                const nlohmann::json reply = { { "status", "failed" }, { "reason", PreviewResultName(result) } };
                DovahHub::Core::RunScript("window.dovahhubModuleCaptureReply && window.dovahhubModuleCaptureReply(" + EscapeJavaScriptString(token) +
                                          "," + reply.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");");
            }
        });
    }

    // DHUB-74: Settings > Diagnostics > Run self-test, after the page's question was answered. Answered with the run's
    // state, or why it didn't start ("off", "running").
    void OnWebSelfTestRun(const char*)
    {
        DovahHub::GameThread::Defer([]() {
            const auto why = DovahHub::SelfTestHost::Start();
            if (!why.empty()) {
                logger::info("DovahHub: self-test not started: {}", why);
                DovahHub::Core::RunScript("window.dovahhubSelfTestRefused && window.dovahhubSelfTestRefused(" + EscapeJavaScriptString(why) + ");");
            }
        });
    }
    // {token, steps}: the page's answer to one of DovahHub's own checks.
    void OnWebSelfTestPage(const char* a_payload) { DovahHub::SelfTestChecks::OnPage(a_payload); }

    // The page's 3D hole on hosts that cut it themselves: {x, y, w, h, scale}, CSS px.
    void OnWebSetCutout(const char* a_payload)
    {
        const double scale = (std::max)(1.0, ExtractJsonNumberField(a_payload, "scale").value_or(1.0));
        const auto at = [&](const char* a_field) {
            return static_cast<int>(std::lround(ExtractJsonNumberField(a_payload, a_field).value_or(0.0) * scale));
        };
        const int x = at("x"), y = at("y"), w = at("w"), h = at("h");
        if (g_viewApi && !g_viewApi->SetCutout(g_view, x, y, w, h)) {
            logger::warn("DovahHub: the UI host didn't take the 3D cutout {},{} {}x{}", x, y, w, h);
        }
    }

    void OnWebSetPeopleRect(const char* a_payload)
    {
        Item3DBox box;
        box.x = ExtractJsonNumberField(a_payload, "x").value_or(0.0);
        box.y = ExtractJsonNumberField(a_payload, "y").value_or(0.0);
        box.w = ExtractJsonNumberField(a_payload, "width").value_or(0.0);
        box.h = ExtractJsonNumberField(a_payload, "height").value_or(0.0);
        box.viewW = ExtractJsonNumberField(a_payload, "viewW").value_or(0.0);
        box.viewH = ExtractJsonNumberField(a_payload, "viewH").value_or(0.0);
        const bool visible = ExtractJsonBoolField(a_payload, "visible", false);
        // API review I6: the sizes too, as the item box checks them (DHUB-177): an infinite one passed > 4.
        box.valid = box.w > 4 && box.h > 4 && box.viewW > 0 && box.viewH > 0 &&
                    IsSaneScreenValue(box.x) && IsSaneScreenValue(box.y) && IsSaneScreenValue(box.w) && IsSaneScreenValue(box.h) &&
                    IsSaneScreenValue(box.viewW) && IsSaneScreenValue(box.viewH);
        // The page asks for no backdrop so the person stands over the (blurred) world like the item
        // does; older pages still get one. The colour is for saving a portrait.
        box.paintBackdrop = ExtractJsonBoolField(a_payload, "backdrop", true);
        if (const auto shade = ExtractJsonNumberField(a_payload, "shade"); shade && std::isfinite(*shade)) {
            box.shade = static_cast<float>(std::clamp(*shade, 0.0, 0.95));
        }
        ReadBackdropColour(a_payload, box);
        if (visible && box.valid) {
            g_peopleSurfaceSize.store((std::min)(box.w, box.h));
        }
        DovahHub::GameThread::Defer([box, visible]() {
            g_personBox = box;
            g_personBoxVisible.store(visible && box.valid);
            if (PersonShown() && visible && box.valid) {
                g_item3DBox = box;
                PlaceNativeItem3D();
            }
        });
    }

    void OnWebSetPeopleCamera(const char* a_payload)
    {
        const auto yaw = ExtractJsonNumberField(a_payload, "yawDegrees");
        const auto pitch = ExtractJsonNumberField(a_payload, "pitchDegrees");
        const auto distance = ExtractJsonNumberField(a_payload, "distanceScale");
        if (yaw && std::isfinite(*yaw)) {
            g_personYaw.store(static_cast<float>(*yaw));
        }
        if (pitch && std::isfinite(*pitch)) {
            g_personPitch.store(static_cast<float>(std::clamp(*pitch, -80.0, 80.0)));
        }
        if (distance && std::isfinite(*distance) && *distance > 0.0) {
            g_personZoom.store(static_cast<float>(1.0 / std::clamp(*distance, 0.5, 2.0)));
        }
    }

    void OnWebGetPeopleStatus(const char* a_payload)
    {
        const char* statusName = "Loading";
        if (g_peopleNoHead.load()) {
            statusName = "NoHead";
        } else {
            switch (static_cast<PersonStatus>(g_personStatus.load())) {
            case PersonStatus::Ready: statusName = "Ready"; break;
            case PersonStatus::Failed: statusName = "Failed"; break;
            case PersonStatus::Empty: statusName = "Empty"; break;
            default: statusName = "Loading"; break;
            }
        }
        SendSurfaceStatus("dovahhubPeopleStatus", a_payload, statusName);
    }

