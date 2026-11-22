    // --- Wheeler wheel editor. Wheeler (Refined and dTry's original) exports GetWheelerAPI from
    // wheeler.dll: functions that read the player's wheels and add or remove items, which Wheeler
    // saves with its own data. The wheels are shown in our own panel instead of Wheeler's edit
    // mode. Only the leading part of the table we use is copied here, in Wheeler's order
    // (src/bin/API/WheelerAPI.h, API_VERSION 2); every call happens on the game thread. Wheels
    // managed by other plugins (transform, OStim, bridge) are shown but left alone. ---
    namespace WheelerApi
    {
        enum class Result : std::int32_t
        {
            OK = 0,
            InvalidWheelIndex = -1,
            InvalidEntryIndex = -2,
            InvalidItemIndex = -3,
            InvalidFormID = -4,
            FormNotFound = -5,
            UnsupportedFormType = -6,
            WheelNotEmpty = -7,
            LastWheel = -8,
            NotInitialized = -9,
            NotManagedWheel = -10,
            InEditMode = -11,
            EntryNotEmpty = -12,
            InvalidArgument = -13,
            InternalError = -100
        };

        struct WheelConfig;

        struct IWheelerAPI
        {
            std::uint32_t version;
            bool (*IsInitialized)();
            bool (*IsInEditMode)();
            bool (*IsWheelOpen)();
            std::int32_t (*CreateManagedWheel)(const WheelConfig* config);
            Result (*DeleteManagedWheel)(std::int32_t wheelIndex);
            bool (*IsManagedWheel)(std::int32_t wheelIndex);
            std::int32_t (*GetWheelCount)();
            std::int32_t (*GetActiveWheelIndex)();
            Result (*SetActiveWheelIndex)(std::int32_t index);
            bool (*IsWheelEmpty)(std::int32_t wheelIndex);
            std::int32_t (*GetEntryCount)(std::int32_t wheelIndex);
            std::int32_t (*AddEntry)(std::int32_t wheelIndex);
            Result (*DeleteEntry)(std::int32_t wheelIndex, std::int32_t entryIndex);
            bool (*IsEntryEmpty)(std::int32_t wheelIndex, std::int32_t entryIndex);
            std::int32_t (*GetItemCount)(std::int32_t wheelIndex, std::int32_t entryIndex);
            std::int32_t (*AddItemByFormID)(std::int32_t wheelIndex, std::int32_t entryIndex, std::uint32_t formID, std::uint16_t uniqueID);
            Result (*RemoveItem)(std::int32_t wheelIndex, std::int32_t entryIndex, std::int32_t itemIndex);
            Result (*ClearEntry)(std::int32_t wheelIndex, std::int32_t entryIndex);
            std::uint32_t (*GetItemFormID)(std::int32_t wheelIndex, std::int32_t entryIndex, std::int32_t itemIndex);
        };

        using GetApiFn = IWheelerAPI* (*)();

        // Which one answered last: DovahWheel's result codes are its own.
        bool g_dovahWheel = false;

        // DovahWheel's table starts with its own version fields, then Wheeler's leading functions with
        // Wheeler's signatures, so a Wheeler-shaped copy of its pointers serves both.
        IWheelerAPI* FromDovahWheel(const DOVAHWHEEL_API::DovahWheelApi1* a_api)
        {
            static IWheelerAPI adapter{};
            static const DOVAHWHEEL_API::DovahWheelApi1* filled = nullptr;
            if (filled != a_api) {
                const auto copy = [](auto& a_to, auto a_from) { a_to = reinterpret_cast<std::remove_reference_t<decltype(a_to)>>(a_from); };
                adapter.version = 2;
                copy(adapter.IsInitialized, a_api->IsInitialized);
                copy(adapter.IsInEditMode, a_api->IsInEditMode);
                copy(adapter.IsWheelOpen, a_api->IsWheelOpen);
                copy(adapter.CreateManagedWheel, a_api->CreateManagedWheel);
                copy(adapter.DeleteManagedWheel, a_api->DeleteManagedWheel);
                copy(adapter.IsManagedWheel, a_api->IsManagedWheel);
                copy(adapter.GetWheelCount, a_api->GetWheelCount);
                copy(adapter.GetActiveWheelIndex, a_api->GetActiveWheelIndex);
                copy(adapter.SetActiveWheelIndex, a_api->SetActiveWheelIndex);
                copy(adapter.IsWheelEmpty, a_api->IsWheelEmpty);
                copy(adapter.GetEntryCount, a_api->GetEntryCount);
                copy(adapter.AddEntry, a_api->AddEntry);
                copy(adapter.DeleteEntry, a_api->DeleteEntry);
                copy(adapter.IsEntryEmpty, a_api->IsEntryEmpty);
                copy(adapter.GetItemCount, a_api->GetItemCount);
                copy(adapter.AddItemByFormID, a_api->AddItemByFormID);
                copy(adapter.RemoveItem, a_api->RemoveItem);
                copy(adapter.ClearEntry, a_api->ClearEntry);
                copy(adapter.GetItemFormID, a_api->GetItemFormID);
                filled = a_api;
            }
            return &adapter;
        }

        // The table, or null with why not. Looked up each time: cheap, and
        // never holds on to a module that isn't there. DovahWheel first, then Wheeler.
        IWheelerAPI* Get(std::string* a_why)
        {
            if (const auto* dovahWheel = DOVAHWHEEL_API::RequestApi()) {
                if (!g_dovahWheel) {
                    logger::info("DovahHub: wheel editor uses DovahWheel {}", dovahWheel->hostVersion ? dovahWheel->hostVersion : "");
                }
                g_dovahWheel = true;
                auto* api = FromDovahWheel(dovahWheel);
                if (!api->IsInitialized()) {
                    *a_why = "DovahWheel isn't ready yet.";
                    return nullptr;
                }
                return api;
            }
            g_dovahWheel = false;
            auto* module = ::GetModuleHandleW(L"wheeler.dll");
            if (!module) {
                *a_why = "Wheeler isn't installed.";
                return nullptr;
            }
            auto get = reinterpret_cast<GetApiFn>(::GetProcAddress(module, "GetWheelerAPI"));
            auto* api = get ? get() : nullptr;
            if (!api || api->version < 2) {
                *a_why = "This Wheeler version has no wheel API (Wheeler Refined has it).";
                return nullptr;
            }
            if (!api->IsInitialized()) {
                *a_why = "Wheeler isn't ready yet.";
                return nullptr;
            }
            return api;
        }

        const char* ResultText(std::int32_t a_result)
        {
            if (g_dovahWheel) {
                switch (static_cast<DOVAHWHEEL_API::Result>(a_result)) {
                case DOVAHWHEEL_API::Result::Busy: return "Close the wheel first.";
                case DOVAHWHEEL_API::Result::NotFound: return "That slot or wheel is gone.";
                case DOVAHWHEEL_API::Result::Full: return "That wheel is full.";
                case DOVAHWHEEL_API::Result::ReadOnly: return "Another mod looks after that wheel.";
                case DOVAHWHEEL_API::Result::NotReady: return "DovahWheel isn't ready yet.";
                default: return "DovahWheel said no.";
                }
            }
            switch (static_cast<Result>(a_result)) {
            case Result::InvalidWheelIndex: return "That wheel is gone.";
            case Result::InvalidEntryIndex: return "That slot is gone.";
            case Result::InvalidItemIndex: return "That item is no longer in the slot.";
            case Result::FormNotFound: return "That isn't in this game.";
            case Result::UnsupportedFormType: return "Wheeler can't hold that kind of thing.";
            case Result::InEditMode: return "Close Wheeler's edit mode first.";
            case Result::NotInitialized: return "Wheeler isn't ready yet.";
            default: return "Wheeler said no.";
            }
        }
    }

    void SendWheelState(const std::string& a_message = {}, bool a_ok = true)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        nlohmann::json state;
        std::string why;
        auto* api = WheelerApi::Get(&why);
        if (api && WheelerApi::g_dovahWheel && DovahHub::ModuleHost::HasModuleTab("wheel")) {
            api = nullptr;
            why = "DovahWheel's own tab, under Integrations, edits its wheels.";
        }
        state["available"] = api != nullptr;
        state["why"] = why;
        state["wheels"] = nlohmann::json::array();
        state["host"] = api ? (WheelerApi::g_dovahWheel ? "DovahWheel" : "Wheeler") : "";
        const auto* dovahWheel = api && WheelerApi::g_dovahWheel ? DOVAHWHEEL_API::RequestApi() : nullptr;
        // DHUB-165: the text it returns may be null (not only the function).
        const char* modelText = dovahWheel && dovahWheel->GetModelJson ? dovahWheel->GetModelJson() : nullptr;
        auto model = modelText ? nlohmann::json::parse(modelText, nullptr, false) : nlohmann::json();
        if (model.is_object() && model["wheels"].is_array()) {
            // DovahWheel: names, layouts, owners and action slots too, and the actions other mods
            // offer (0.1.6 lists them; before that only the registered ones already on a wheel).
            state["busy"] = api->IsInEditMode() || api->IsWheelOpen();
            state["active"] = DovahHub::JsonRead::Value(model, "active", 0);
            nlohmann::json actions = nlohmann::json::object();
            std::int32_t w = 0;
            for (const auto& wheel : model["wheels"]) {
                nlohmann::json out{ { "index", w++ }, { "managed", DovahHub::JsonRead::Value(wheel, "managed", false) }, { "name", DovahHub::JsonRead::Value(wheel, "name", std::string()) },
                                    { "layout", DovahHub::JsonRead::Value(wheel, "layout", std::string()) }, { "owner", DovahHub::JsonRead::Value(wheel, "owner", std::string()) },
                                    { "entries", nlohmann::json::array() } };
                for (const auto& slot : DovahHub::JsonRead::Value(wheel, "slots", nlohmann::json::array())) {
                    nlohmann::json entry{ { "items", nlohmann::json::array() } };
                    if (slot.is_object() && slot.contains("action")) {
                        const auto id = DovahHub::JsonRead::Value(slot, "action", std::string());
                        const bool registered = DovahHub::JsonRead::Value(slot, "registered", false);
                        entry["action"] = { { "id", id }, { "name", DovahHub::JsonRead::Value(slot, "name", id) }, { "registered", registered } };
                        if (registered) {
                            actions[id] = DovahHub::JsonRead::Value(slot, "name", id);
                        }
                    } else if (slot.is_object() && slot.contains("formId")) {
                        const auto formId = slot["formId"].is_number() ? slot["formId"].get<std::uint32_t>() : 0u;
                        entry["items"].push_back({ { "formId", std::to_string(formId) }, { "name", DovahHub::JsonRead::Value(slot, "name", std::format("{:08X}", formId)) } });
                    }
                    out["entries"].push_back(std::move(entry));
                }
                state["wheels"].push_back(std::move(out));
            }
            state["actions"] = nlohmann::json::array();
            const char* listed = DOVAHWHEEL_API::ActionsJson(dovahWheel);  // nullptr before 0.1.6
            auto offered = listed ? nlohmann::json::parse(listed, nullptr, false) : model["actions"];
            if (offered.is_array()) {
                for (const auto& action : offered) {
                    if (action.is_object() && DovahHub::JsonRead::Value(action, "id", std::string()).size()) {
                        state["actions"].push_back({ { "id", DovahHub::JsonRead::Value(action, "id", std::string()) }, { "name", DovahHub::JsonRead::Value(action, "name", DovahHub::JsonRead::Value(action, "id", std::string())) },
                                                     { "mod", DovahHub::JsonRead::Value(action, "mod", std::string()) }, { "description", DovahHub::JsonRead::Value(action, "description", std::string()) } });
                    }
                }
            } else {
                for (const auto& [id, name] : actions.items()) {
                    state["actions"].push_back({ { "id", id }, { "name", name } });
                }
            }
        } else if (api) {
            state["busy"] = api->IsInEditMode() || api->IsWheelOpen();
            state["active"] = api->GetActiveWheelIndex();
            const auto wheels = api->GetWheelCount();
            for (std::int32_t w = 0; w < wheels && w < 64; ++w) {
                nlohmann::json wheel{ { "index", w }, { "managed", api->IsManagedWheel(w) }, { "name", Ui("Wheel {0}", w + 1) }, { "entries", nlohmann::json::array() } };
                const auto entries = api->GetEntryCount(w);
                for (std::int32_t e = 0; e < entries && e < 64; ++e) {
                    nlohmann::json items = nlohmann::json::array();
                    const auto count = api->GetItemCount(w, e);
                    for (std::int32_t i = 0; i < count && i < 64; ++i) {
                        const auto formId = api->GetItemFormID(w, e, i);
                        auto* form = formId ? RE::TESForm::LookupByID(formId) : nullptr;
                        const char* name = form ? form->GetName() : nullptr;
                        items.push_back({ { "formId", std::to_string(formId) }, { "name", name && *name ? std::string(name) : std::format("{:08X}", formId) } });
                    }
                    wheel["entries"].push_back({ { "items", items } });
                }
                state["wheels"].push_back(wheel);
            }
        }
        if (!a_message.empty()) {
            state["message"] = a_message;
            state["ok"] = a_ok;
        }
        const std::string script = "window.dovahhubSetWheels && window.dovahhubSetWheels(" + state.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
        g_viewApi->ExecuteJavaScript(g_view, script.c_str());
    }

    void OnWebWheelGet(const char*)
    {
        DovahHub::GameThread::Defer([]() { SendWheelState(); });
    }

    // The ExtraUniqueID Wheeler tags a carried weapon or armour with, so the
    // wheel slot holds that very piece (the worn one first); 0 = any copy.
    std::uint16_t WheelUniqueIdFor(RE::TESBoundObject* a_object)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* changes = player ? player->GetInventoryChanges() : nullptr;
        if (!a_object || !changes || !changes->entryList || !(a_object->IsWeapon() || a_object->IsArmor())) {
            return 0;
        }
        std::uint16_t first = 0;
        for (auto* entry : *changes->entryList) {
            if (!entry || entry->object != a_object || !entry->extraLists) {
                continue;
            }
            for (auto* extra : *entry->extraLists) {
                auto* unique = extra ? extra->GetByType<RE::ExtraUniqueID>() : nullptr;
                if (!unique) {
                    continue;
                }
                if (extra->HasType(RE::ExtraDataType::kWorn) || extra->HasType(RE::ExtraDataType::kWornLeft)) {
                    return unique->uniqueID;
                }
                if (!first) {
                    first = unique->uniqueID;
                }
            }
        }
        return first;
    }

    // Page: {op, wheel, entry, item, formId, name, layout, action}. op: "add" (formId, decimal; entry
    // -1 = a new slot), "remove" (item), "removeSlot", "addSlot", "clear"; DovahWheel only: "rename"
    // (name), "layout" ("square" | "circle"), "action" (a registered action's id), "try" (open it).
    void OnWebWheelEdit(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        const std::string op = DovahHub::JsonRead::Value(request, "op", std::string());
        const auto wheel = DovahHub::JsonRead::Value(request, "wheel", -1);
        const auto entry = DovahHub::JsonRead::Value(request, "entry", -1);
        const auto item = DovahHub::JsonRead::Value(request, "item", -1);
        RE::FormID formId = 0;
        if (const auto text = DovahHub::JsonRead::Value(request, "formId", std::string()); !text.empty()) {
            std::from_chars(text.data(), text.data() + text.size(), formId);
        }
        const std::string text = DovahHub::JsonRead::Value(request, "name", std::string()).substr(0, 48);
        const std::string layout = DovahHub::JsonRead::Value(request, "layout", std::string());
        const std::string action = DovahHub::JsonRead::Value(request, "action", std::string());
        DovahHub::GameThread::Defer([op, wheel, entry, item, formId, text, layout, action]() {
            std::string why;
            auto* api = WheelerApi::Get(&why);
            if (api && WheelerApi::g_dovahWheel && DovahHub::ModuleHost::HasModuleTab("wheel")) {
                api = nullptr;
                why = "DovahWheel's own tab, under Integrations, edits its wheels.";
            }
            if (!api) {
                SendWheelState(why, false);
                return;
            }
            const auto* dovahWheel = WheelerApi::g_dovahWheel ? DOVAHWHEEL_API::RequestApi() : nullptr;
            if (op == "try") {
                if (!dovahWheel || !dovahWheel->Open) {
                    SendWheelState("Only DovahWheel can be tried from here.", false);
                    return;
                }
                // DovahHub closes first: the wheel won't open over a menu.
                CloseView();
                std::thread([]() {
                    std::this_thread::sleep_for(std::chrono::milliseconds(400));
                    DovahHub::GameThread::Defer([]() {
                        const auto* wheelApi = DOVAHWHEEL_API::RequestApi();
                        const auto result = wheelApi && wheelApi->Open ? wheelApi->Open() : DOVAHWHEEL_API::Result::HostAbsent;
                        logger::info("DovahHub: wheel: try it -> {}", static_cast<int>(result));
                    });
                }).detach();
                return;
            }
            if (api->IsInEditMode() || api->IsWheelOpen()) {
                SendWheelState("Close Wheeler first.", false);
                return;
            }
            if (wheel < 0 || wheel >= api->GetWheelCount()) {
                SendWheelState("That wheel is gone.", false);
                return;
            }
            if (api->IsManagedWheel(wheel)) {
                SendWheelState("Another mod manages that wheel.", false);
                return;
            }
            std::int32_t result = 0;
            bool statusCode = false;
            std::string done;
            if (op == "add") {
                auto* form = formId ? RE::TESForm::LookupByID(formId) : nullptr;
                if (!form) {
                    SendWheelState("That isn't in this game.", false);
                    return;
                }
                std::int32_t slot = entry;
                bool made = false;
                if (slot < 0) {
                    slot = api->AddEntry(wheel);
                    made = slot >= 0;
                }
                if (slot < 0) {
                    result = slot;
                } else {
                    const auto unique = WheelUniqueIdFor(form->As<RE::TESBoundObject>());
                    result = api->AddItemByFormID(wheel, slot, formId, unique);
                    if (result < 0 && made) {
                        api->DeleteEntry(wheel, slot);  // don't leave an empty slot behind
                    }
                    const char* name = form->GetName();
                    done = Ui("Added {0} to wheel {1}, slot {2}.", name && *name ? name : "it", wheel + 1, slot + 1);
                    logger::info("DovahHub: wheel: added {:08X} (unique {}) to wheel {} slot {} -> {}", formId, unique, wheel, slot, result);
                }
            } else if (op == "remove") {
                statusCode = true;
                result = static_cast<std::int32_t>(api->RemoveItem(wheel, entry, item));
                done = "Removed.";
                logger::info("DovahHub: wheel: removed item {} from wheel {} slot {} -> {}", item, wheel, entry, result);
            } else if (op == "addSlot") {
                result = api->AddEntry(wheel);
                done = result >= 0 ? Ui("Slot {0} added.", result + 1) : std::string();
                logger::info("DovahHub: wheel: added a slot to wheel {} -> {}", wheel, result);
            } else if (op == "clear") {
                statusCode = true;
                result = static_cast<std::int32_t>(api->ClearEntry(wheel, entry));
                done = "Slot cleared.";
                logger::info("DovahHub: wheel: cleared wheel {} slot {} -> {}", wheel, entry, result);
            } else if (op == "rename" || op == "layout" || op == "action") {
                if (!dovahWheel) {
                    SendWheelState("Only DovahWheel's wheels can do that.", false);
                    return;
                }
                statusCode = true;
                if (op == "rename") {
                    result = text.empty() ? static_cast<std::int32_t>(DOVAHWHEEL_API::Result::InvalidArgument) :
                                            static_cast<std::int32_t>(dovahWheel->SetWheelText(wheel, text.c_str(), nullptr));
                    done = "Renamed.";
                } else if (op == "layout") {
                    result = layout != "square" && layout != "circle" ? static_cast<std::int32_t>(DOVAHWHEEL_API::Result::InvalidArgument) :
                                                                         static_cast<std::int32_t>(dovahWheel->SetWheelText(wheel, nullptr, layout.c_str()));
                    done = layout == "circle" ? "Drawn as a circle." : "Drawn as a square.";
                } else {
                    result = static_cast<std::int32_t>(dovahWheel->SetEntryAction(wheel, entry, action.c_str()));
                    done = Ui("Put in slot {0}.", entry + 1);
                }
                logger::info("DovahHub: wheel: {} wheel {} slot {} ({}{}{}) -> {}", op, wheel, entry, text, layout, action, result);
            } else if (op == "removeSlot") {
                if (api->GetItemCount(wheel, entry) > 0) {
                    SendWheelState("Empty the slot first.", false);
                    return;
                }
                statusCode = true;
                result = static_cast<std::int32_t>(api->DeleteEntry(wheel, entry));
                done = "Slot removed.";
                logger::info("DovahHub: wheel: removed slot {} from wheel {} -> {}", entry, wheel, result);
            } else {
                return;
            }
            // A status code fails on anything but 0 (DovahWheel's are positive, Wheeler's negative); an
            // index fails below 0 in both.
            const bool failed = statusCode ? result != 0 : result < 0;
            SendWheelState(failed ? WheelerApi::ResultText(result) : done, !failed);
        });
    }

