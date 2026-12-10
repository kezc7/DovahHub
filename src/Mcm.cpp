#include "pch.h"
#include "Mcm.h"
#include "GameThread.h"
#include "JsEscape.h"
#include "JsonRead.h"
#include "JsonText.h"
#include "HubView.h"
#include "SafeNumber.h"
#include "Boundary.h"
#include "GameText.h"
#include "UiText.h"
#include "ModuleHost.h"

#undef GetObject  // windows.h's, over BSScript::Variable::GetObject

// DHUB-195: moved from main.cpp's hub/Mcm.inc as it was, into a translation unit of its own. The Mods tab (SkyUI's own MCM functions run on each mod's menu script, and the page's calls).
namespace DovahHub::Mcm
{
    // The names this section used in main.cpp.
    using DovahHub::JsEscape::EscapeJavaScriptString;
    using DovahHub::JsEscape::AppendStringArray;
    using DovahHub::JsonText::ExtractJsonStringField;
    using DovahHub::JsonText::ExtractJsonNumberField;
    using DovahHub::JsonText::ExtractJsonBoolField;
    using DovahHub::HubView::g_viewApi;
    using DovahHub::HubView::g_view;
    using DovahHub::HubView::g_saveReady;
    using DovahHub::GameText::TranslateUiText;
    using DovahHub::Ui;

    // --- Mods tab (SkyUI's MCM). No script is shipped. We call SkyUI's own functions on the
    // scripts already there (SKI_ConfigManager's menu list and each mod's SKI_ConfigBase) and
    // read their variables in the script engine's reply. The results go to the game thread,
    // which owns the state below. With the Journal Menu closed, SkyUI's UI.Invoke calls do
    // nothing, but the option buffers stay readable. ---
    using ScriptObjectPtr = RE::BSTSmartPointer<RE::BSScript::Object>;

    // SKI_ConfigManager's _modConfigs size, and SKI_ConfigBase's buffer size.
    constexpr std::int32_t kMcmSlots = 128;
    // MCM super SEEDED keeps up to ten pages of 128; a mod's id is its place across all pages, so
    // it can exceed 128.
    constexpr std::int32_t kMcmMaxMenus = 10 * kMcmSlots;
    constexpr std::int32_t kMcmFlagHidden = 0x02;

    struct McmOption
    {
        std::int32_t index = 0;
        std::int32_t type = 0;
        std::int32_t flags = 0;
        std::string text;
        std::string value;
        float number = 0.0f;
    };

    struct McmPage
    {
        std::vector<std::string> pages;  // raw names, as the mod's OnPageReset compares them
        std::int32_t page = -1;          // -1 is the mod's start page
        std::vector<McmOption> options;
    };

    RE::FormID g_mcmManagerQuest = 0;           // found on first use
    std::vector<ScriptObjectPtr> g_mcmConfigs;  // by slot, from the last list read
    std::vector<std::string> g_mcmNames;        // by slot, raw
    ScriptObjectPtr g_mcmOpen;                  // the mod menu DovahHub opened
    std::int32_t g_mcmOpenSlot = -1;
    std::vector<std::string> g_mcmPages;        // the open mod's raw page names
    std::uint64_t g_mcmGeneration = 0;          // bumped by every open; older replies are dropped
    std::int32_t g_mcmCurrentPage = -1;  // the page last read
    void (*g_mcmNamesChanged)() = nullptr;  // DHUB-214: the built-in list, told when the names change

    // DHUB-165: a slot's name for the log; a slot from an older list reads "?" instead of past the end.
    std::string McmName(std::int32_t a_slot)
    {
        return a_slot >= 0 && static_cast<std::size_t>(a_slot) < g_mcmNames.size() ? g_mcmNames[a_slot] : std::string("?");
    }

    class McmCallback final : public RE::BSScript::IStackCallbackFunctor
    {
    public:
        explicit McmCallback(std::function<void()> a_done) :
            done(std::move(a_done))
        {}

        // DHUB-191: the script engine calls this; a throw is logged instead of reaching it.
        void operator()(RE::BSScript::Variable) override
        {
            if (done) {
                DovahHub::Boundary::Run("an MCM page's reply", [this]() { done(); });
            }
        }

        void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

    private:
        std::function<void()> done;
    };

    // Starts one function on a script. a_done runs in the script engine's
    // reply when the function has returned (also after a script error).
    template <class... Args>
    bool CallMcm(ScriptObjectPtr object, const char* function, std::function<void()> a_done, Args... a_args)
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm || !object) {
            return false;
        }
        std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ RE::MakeFunctionArguments(std::move(a_args)...) };
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new McmCallback(std::move(a_done)) };
        const bool started = vm->DispatchMethodCall(object, function, arguments.get(), callback);
        if (!started) {
            logger::warn("DovahHub: MCM call {} could not be started", function);
        }
        return started;
    }

    // Script variables, read only inside a reply.
    const RE::BSScript::Variable* McmVariable(const ScriptObjectPtr& object, const char* name)
    {
        return object ? object->GetVariable(RE::BSFixedString(name)) : nullptr;
    }

    RE::BSTSmartPointer<RE::BSScript::Array> McmArray(const RE::BSScript::Variable* variable)
    {
        return variable && variable->IsArray() ? variable->GetArray() : nullptr;
    }

    std::string McmString(const RE::BSScript::Variable& variable)
    {
        return variable.IsString() ? std::string(variable.GetString()) : std::string();
    }

    std::int32_t McmInt(const RE::BSScript::Variable& variable)
    {
        return variable.IsInt() ? variable.GetSInt() : 0;
    }

    float McmFloat(const RE::BSScript::Variable& variable)
    {
        return variable.IsFloat() ? variable.GetFloat() : static_cast<float>(McmInt(variable));
    }

    // Shortest exact form: colours (up to 0xFFFFFF) and fine slider steps
    // must survive the trip to the page.
    std::string McmNumber(float value)
    {
        if (!std::isfinite(value)) {
            return "null";
        }
        char buffer[32]{};
        const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value);
        return error == std::errc{} ? std::string(buffer, end) : std::string("0");
    }

    McmPage ReadMcmPage(const ScriptObjectPtr& object)
    {
        McmPage page;
        // Pages is an auto property; its value lives in the compiler's backing variable, which
        // GetVariable finds through the script's parents.
        if (const auto pages = McmArray(McmVariable(object, "::Pages_var"))) {
            for (std::uint32_t i = 0; i < pages->size(); ++i) {
                page.pages.push_back(McmString((*pages)[i]));
            }
        }
        if (const auto* number = McmVariable(object, "_currentPageNum")) {
            page.page = McmInt(*number) - 1;
        }

        const auto flags = McmArray(McmVariable(object, "_optionFlagsBuf"));
        const auto text = McmArray(McmVariable(object, "_textBuf"));
        const auto strValue = McmArray(McmVariable(object, "_strValueBuf"));
        const auto numValue = McmArray(McmVariable(object, "_numValueBuf"));
        if (!flags || !text || !strValue || !numValue) {
            return page;
        }
        const auto size = (std::min)({ flags->size(), text->size(), strValue->size(), numValue->size() });

        // Cut off trailing empty slots, as SkyUI's WriteOptionBuffers does.
        std::uint32_t count = 0;
        for (std::uint32_t i = 0; i < size; ++i) {
            if (McmInt((*flags)[i]) != 0) {
                count = i + 1;
            }
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto packed = McmInt((*flags)[i]);
            McmOption option;
            option.index = static_cast<std::int32_t>(i);
            option.type = packed % 0x100;
            option.flags = packed / 0x100;
            if (option.flags & kMcmFlagHidden) {
                continue;
            }
            option.text = McmString((*text)[i]);
            option.value = McmString((*strValue)[i]);
            option.number = McmFloat((*numValue)[i]);
            page.options.push_back(std::move(option));
        }
        return page;
    }

    void SendMcmScript(const std::string& script)
    {
        if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
            return;
        }
        if (!g_viewApi->ExecuteJavaScript(g_view, script.c_str())) {
            logger::error("DovahHub: MCM send failed because Meridian rejected the dispatch");
        }
    }

    void SendMcmResult(bool ok, const std::string& message)
    {
        std::string script = "window.dovahhubModResult({\"ok\":";
        script += ok ? "true" : "false";
        script += ",\"message\":";
        script += EscapeJavaScriptString(message);
        script += "});";
        SendMcmScript(script);
    }

    void SendMcmPage(std::int32_t slot, const McmPage& page)
    {
        std::string script = "window.dovahhubSetModPage({\"id\":";
        script += std::to_string(slot);
        script += ",\"name\":";
        script += EscapeJavaScriptString(TranslateUiText(slot < static_cast<std::int32_t>(g_mcmNames.size()) ? McmName(slot) : std::string()));
        script += ",\"pages\":";
        std::vector<std::string> pageNames;
        for (const auto& name : page.pages) {
            pageNames.push_back(TranslateUiText(name));
        }
        AppendStringArray(script, pageNames);
        script += ",\"page\":";
        script += std::to_string(page.page);
        script += ",\"options\":[";
        for (std::size_t i = 0; i < page.options.size(); ++i) {
            const auto& option = page.options[i];
            if (i) {
                script.push_back(',');
            }
            script += "{\"index\":";
            script += std::to_string(option.index);
            script += ",\"type\":";
            script += std::to_string(option.type);
            script += ",\"flags\":";
            script += std::to_string(option.flags);
            script += ",\"text\":";
            script += EscapeJavaScriptString(TranslateUiText(option.text));
            script += ",\"value\":";
            script += EscapeJavaScriptString(TranslateUiText(option.value));
            script += ",\"number\":";
            script += McmNumber(option.number);
            script.push_back('}');
        }
        script += "]});";
        SendMcmScript(script);
    }

    // SKI_ConfigManager sits on a quest in SkyUI's plugin. Its FormID isn't hard-coded: the first
    // use scans quests for the script and remembers the quest. The script object is looked up each
    // time, since a loaded save brings new ones.
    ScriptObjectPtr FindMcmManager()
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        if (!policy) {
            return {};
        }
        const auto boundTo = [&](RE::TESQuest* quest) {
            ScriptObjectPtr object;
            if (quest) {
                const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
                if (handle != policy->EmptyHandle()) {
                    vm->FindBoundObject(handle, "SKI_ConfigManager", object);
                }
            }
            return object;
        };

        if (g_mcmManagerQuest != 0) {
            if (auto object = boundTo(RE::TESForm::LookupByID<RE::TESQuest>(g_mcmManagerQuest))) {
                return object;
            }
        }
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) {
            return {};
        }
        for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
            if (auto object = boundTo(quest)) {
                g_mcmManagerQuest = quest->GetFormID();
                logger::info("DovahHub: SkyUI's MCM manager found on quest {:08X}", g_mcmManagerQuest);
                return object;
            }
        }
        return {};
    }

    // Game thread. Asks the manager for its version (a harmless call) and
    // reads the registered menus in the reply.
    void RequestMcmMods()
    {
        auto manager = FindMcmManager();
        if (!manager) {
            logger::info("DovahHub: Mods tab: SkyUI's MCM manager not found");
            SendMcmScript("window.dovahhubSetMods({\"available\":false,\"mods\":[]});");
            return;
        }

        const bool started = CallMcm(manager, "GetVersion", [manager]() {
            std::vector<ScriptObjectPtr> configs;
            std::vector<std::string> names;
            const auto readList = [&](const std::string& configName, const std::string& nameName, bool skipFirst) {
                const auto configArray = McmArray(McmVariable(manager, configName.c_str()));
                const auto nameArray = McmArray(McmVariable(manager, nameName.c_str()));
                if (!configArray || !nameArray) {
                    return false;
                }
                const auto size = (std::min)({ configArray->size(), nameArray->size(), static_cast<std::uint32_t>(kMcmSlots) });
                for (std::uint32_t i = 0; i < size; ++i) {
                    const auto& config = (*configArray)[i];
                    // Each MCM super SEEDED page starts with " [Main Menu]", its back button, not a mod. Kept as
                    // an empty slot so ids stay put.
                    const bool backButton = skipFirst && i == 0;
                    configs.push_back(config.IsObject() && !backButton ? config.GetObject() : nullptr);
                    names.push_back(backButton ? std::string() : McmString((*nameArray)[i]));
                }
                return true;
            };
            // MCM super SEEDED replaces SkyUI's manager: menus live in ten alphabetical pages
            // (_modConfigsP1..P10, _modNamesP1..P10) and SkyUI's _modConfigs holds leftovers. Read the
            // pages when present, SkyUI's list otherwise.
            bool paged = false;
            for (int page = 1; page <= 10; ++page) {
                paged = readList("_modConfigsP" + std::to_string(page), "_modNamesP" + std::to_string(page), true) || paged;
            }
            if (!paged) {
                readList("_modConfigs", "_modNames", false);
            }
            logger::info("DovahHub: Mods tab: reading {}", paged ? "MCM super SEEDED's ten pages" : "SkyUI's list");

            DovahHub::GameThread::Defer([configs = std::move(configs), names = std::move(names)]() mutable {
                g_mcmConfigs = std::move(configs);
                g_mcmNames = std::move(names);
                // DHUB-165: the open menu's slot in the new list (or none: it's closed), so a slot never points past it.
                if (g_mcmOpen) {
                    const auto at = std::find(g_mcmConfigs.begin(), g_mcmConfigs.end(), g_mcmOpen);
                    if (at == g_mcmConfigs.end()) {
                        g_mcmOpen.reset();
                        g_mcmOpenSlot = -1;
                        g_mcmPages.clear();
                        ++g_mcmGeneration;
                    } else {
                        g_mcmOpenSlot = static_cast<std::int32_t>(at - g_mcmConfigs.begin());
                    }
                }

                std::vector<std::pair<std::string, std::int32_t>> mods;
                for (std::int32_t slot = 0; slot < static_cast<std::int32_t>(g_mcmConfigs.size()); ++slot) {
                    if (g_mcmConfigs[slot]) {
                        mods.emplace_back(TranslateUiText(McmName(slot)), slot);
                    }
                }
                std::sort(mods.begin(), mods.end(), [](const auto& a, const auto& b) {
                    return std::lexicographical_compare(a.first.begin(), a.first.end(), b.first.begin(), b.first.end(),
                        [](unsigned char x, unsigned char y) { return std::tolower(x) < std::tolower(y); });
                });
                logger::info("DovahHub: Mods tab: {} mod menus registered", mods.size());
                if (g_mcmNamesChanged) {
                    g_mcmNamesChanged();
                }

                std::string script = "window.dovahhubSetMods({\"available\":true,\"mods\":[";
                for (std::size_t i = 0; i < mods.size(); ++i) {
                    if (i) {
                        script.push_back(',');
                    }
                    script += "{\"id\":";
                    script += std::to_string(mods[i].second);
                    script += ",\"name\":";
                    script += EscapeJavaScriptString(mods[i].first);
                    script.push_back('}');
                }
                script += "]});";
                SendMcmScript(script);
            });
        });
        if (!started) {
            SendMcmScript("window.dovahhubSetMods({\"available\":false,\"mods\":[]});");
        }
    }

    // Game thread. Reads the page in the reply to a call on the open mod,
    // then sends it, unless another open has started since.
    void ReadMcmPageAfter(const char* function, std::int32_t slot, std::function<bool(ScriptObjectPtr, std::function<void()>)> start)
    {
        const auto generation = ++g_mcmGeneration;
        auto object = g_mcmOpen;
        const bool started = start(object, [object, slot, generation]() {
            auto page = ReadMcmPage(object);
            DovahHub::GameThread::Defer([page = std::move(page), slot, generation]() {
                if (generation != g_mcmGeneration || slot != g_mcmOpenSlot) {
                    return;
                }
                g_mcmPages = page.pages;
                g_mcmCurrentPage = page.page;
                logger::info("DovahHub: MCM {} page {} read ({} options)", McmName(slot),
                             page.page < 0 ? std::string("(start)") : (page.page < static_cast<std::int32_t>(page.pages.size()) ? page.pages[page.page] : std::to_string(page.page)),
                             page.options.size());
                SendMcmPage(slot, page);
            });
        });
        if (!started) {
            SendMcmResult(false, Ui("This mod's menu didn't respond ({0}).", function));
        }
    }

    // Game thread. SkyUI's CloseConfig also releases a question the mod is
    // still waiting on (it clears _waitForMessage).
    void CloseMcmMod(const char* reason)
    {
        if (!g_mcmOpen) {
            return;
        }
        logger::info("DovahHub: MCM {} closed ({})", McmName(g_mcmOpenSlot), reason);
        CallMcm(g_mcmOpen, "CloseConfig", nullptr);
        g_mcmOpen.reset();
        g_mcmOpenSlot = -1;
        g_mcmPages.clear();
        ++g_mcmGeneration;
    }

    // Game thread. As SkyUI's own mod select: close the previous menu, then
    // open the chosen one (OpenConfig builds its start page).
    void OpenMcmMod(std::int32_t slot)
    {
        if (slot < 0 || slot >= static_cast<std::int32_t>(g_mcmConfigs.size()) || !g_mcmConfigs[slot]) {
            logger::warn("DovahHub: MCM open rejected because slot {} isn't a registered menu", slot);
            SendMcmResult(false, "That mod's menu is no longer registered.");
            return;
        }

        auto previous = g_mcmOpen;
        const auto previousSlot = g_mcmOpenSlot;
        g_mcmOpen = g_mcmConfigs[slot];
        g_mcmOpenSlot = slot;
        g_mcmPages.clear();
        logger::info("DovahHub: MCM {} opened", McmName(slot));

        ReadMcmPageAfter("OpenConfig", slot, [previous, previousSlot](ScriptObjectPtr object, std::function<void()> read) {
            if (!previous || previous == object) {
                return CallMcm(object, "OpenConfig", std::move(read));
            }
            logger::info("DovahHub: MCM {} closed (another mod chosen)", McmName(previousSlot));
            // Wait for the previous menu to close before opening the next,
            // as SkyUI's OnModSelect does in one script function.
            return CallMcm(previous, "CloseConfig", [object, read = std::move(read)]() {
                DovahHub::GameThread::Defer([object, read]() {
                    if (object == g_mcmOpen && !CallMcm(object, "OpenConfig", read)) {
                        SendMcmResult(false, "This mod's menu didn't respond (OpenConfig).");
                    }
                });
            });
        });
    }

    // Game thread. Page -1 with an empty name is the start page, as in SkyUI.
    void OpenMcmPage(std::int32_t slot, std::int32_t page)
    {
        if (!g_mcmOpen || slot != g_mcmOpenSlot || page < -1 || page >= static_cast<std::int32_t>(g_mcmPages.size())) {
            logger::warn("DovahHub: MCM page request rejected (mod {}, page {})", slot, page);
            return;
        }
        RE::BSFixedString name = page < 0 ? "" : g_mcmPages[page].c_str();
        ReadMcmPageAfter("SetPage", slot, [name, page](ScriptObjectPtr object, std::function<void()> read) {
            return CallMcm(object, "SetPage", std::move(read), RE::BSFixedString(name), static_cast<std::int32_t>(page));
        });
    }

    // Game thread. The mod's OnOptionHighlight sets _infoText.
    void HighlightMcmOption(std::int32_t slot, std::int32_t index)
    {
        if (!g_mcmOpen || slot != g_mcmOpenSlot || index < 0 || index >= kMcmSlots) {
            return;
        }
        auto object = g_mcmOpen;
        const auto generation = g_mcmGeneration;
        CallMcm(object, "HighlightOption", [object, slot, index, generation]() {
            const auto* info = McmVariable(object, "_infoText");
            std::string text = info ? McmString(*info) : std::string();
            DovahHub::GameThread::Defer([text = std::move(text), slot, index, generation]() {
                if (generation != g_mcmGeneration || slot != g_mcmOpenSlot) {
                    return;
                }
                std::string script = "window.dovahhubSetModInfo({\"id\":";
                script += std::to_string(slot);
                script += ",\"index\":";
                script += std::to_string(index);
                script += ",\"text\":";
                script += EscapeJavaScriptString(TranslateUiText(text));
                script += "});";
                SendMcmScript(script);
            });
        }, index);
    }

    std::vector<std::string> McmNames()
    {
        std::vector<std::string> names;
        for (std::int32_t slot = 0; slot < static_cast<std::int32_t>(g_mcmConfigs.size()); ++slot) {
            if (g_mcmConfigs[slot]) {
                names.push_back(TranslateUiText(McmName(slot)));
            }
        }
        return names;
    }

    void ReadMcmNames()
    {
        RequestMcmMods();
    }

    void OnMcmNamesChanged(void (*a_changed)())
    {
        g_mcmNamesChanged = a_changed;
    }

    bool OpenModSettings(const std::string& a_name)
    {
        // The page opens the mod once it is on the Mods tab with the list read (mods.js, dovahhubShowModNamed).
        SendMcmScript("window.dovahhubShowModNamed && window.dovahhubShowModNamed(" + EscapeJavaScriptString(a_name) + ");");
        const auto result = DovahHub::Core::OpenRoute("mods");
        if (result != DOVAHHUB_API::Result::Ok) {
            logger::info("DovahHub: Mods tab: {}'s settings not opened (DovahHub answered {})", a_name, static_cast<int>(result));
            return false;
        }
        return true;
    }

    // A loaded save brings new script objects; nothing from before is used.
    void ResetMcm()
    {
        g_mcmConfigs.clear();
        g_mcmNames.clear();
        g_mcmOpen.reset();
        g_mcmOpenSlot = -1;
        g_mcmPages.clear();
        ++g_mcmGeneration;
    }

    std::optional<std::int32_t> ExtractMcmInt(const char* payload, std::string_view field)
    {
        const auto value = ExtractJsonNumberField(payload, field);
        if (!value || !std::isfinite(*value) || *value != std::floor(*value) || *value < -1.0 || *value >= kMcmMaxMenus) {
            return std::nullopt;
        }
        return static_cast<std::int32_t>(*value);
    }

    // Page listeners (CEF callback thread): copy the payload, act on the
    // game thread.
    void OnWebGetMods(const char*)
    {
        DovahHub::GameThread::Defer([]() { RequestMcmMods(); });
    }

    void OnWebOpenMod(const char* a_payload)
    {
        const auto id = ExtractMcmInt(a_payload, "id");
        if (!id) {
            logger::warn("DovahHub: MCM open rejected because the payload was malformed");
            return;
        }
        DovahHub::GameThread::Defer([slot = *id]() { OpenMcmMod(slot); });
    }

    void OnWebOpenModPage(const char* a_payload)
    {
        const auto id = ExtractMcmInt(a_payload, "id");
        const auto page = ExtractMcmInt(a_payload, "page");
        if (!id || !page) {
            logger::warn("DovahHub: MCM page request rejected because the payload was malformed");
            return;
        }
        DovahHub::GameThread::Defer([slot = *id, page = *page]() { OpenMcmPage(slot, page); });
    }

    void OnWebHighlightModOption(const char* a_payload)
    {
        const auto id = ExtractMcmInt(a_payload, "id");
        const auto index = ExtractMcmInt(a_payload, "index");
        if (!id || !index) {
            return;
        }
        DovahHub::GameThread::Defer([slot = *id, index = *index]() { HighlightMcmOption(slot, index); });
    }

    void OnWebCloseMod(const char*)
    {
        DovahHub::GameThread::Defer([]() { CloseMcmMod("left the Mods tab"); });
    }

    // --- Changing MCM options. SkyUI's menu calls these on the mod's SKI_ConfigBase:
    //   SelectOption(index)                  toggles and text options
    //   ResetOption(index)                   back to default
    //   RequestSliderDialogData(i)           -> _sliderParams; then SetSliderValue(value)
    //   RequestMenuDialogData(i)             -> _menuParams; then SetMenuIndex(i)
    //   RequestColorDialogData(i)            -> _colorParams; then SetColorValue(rgb)
    //   RequestInputDialogData(i)            -> _inputStartText; then SetInputText(text)
    //   RemapKey(i, key, "", "")             key options
    // The page is then re-read through SetPage (the mod's OnPageReset), so options it enables or
    // hides follow. A mod that asks a question (ShowMessage) waits on SkyUI's dialog, which isn't
    // shown, so after 1.5 s we answer "cancel" (OnMessageDialogClose, 0) and say so. ---
    void RefreshMcmPage(std::int32_t slot)
    {
        OpenMcmPage(slot, g_mcmCurrentPage);
    }

    // After an action that may ask a question: if the mod is still waiting
    // for SkyUI's dialog, answer it "cancel".
    // DHUB-147: on the game thread after the wait, and only for the same menu in the same save (no script object is held
    // while it waits). The mod's variable is read in a script reply, like every other read: a short call (SkyUI's
    // GetVersion) is sent, and its reply reads _waitForMessage.
    void WatchMcmQuestion(std::shared_ptr<std::atomic<bool>> a_done)
    {
        const auto generation = g_mcmGeneration;
        const auto slot = g_mcmOpenSlot;
        const auto stillOpen = [generation, slot]() { return g_saveReady.load() && g_mcmOpen && generation == g_mcmGeneration && slot == g_mcmOpenSlot; };
        const auto cancel = [stillOpen]() {
            if (!stillOpen()) return;
            logger::info("DovahHub: MCM option asked a question; answered cancel");
            CallMcm(g_mcmOpen, "OnMessageDialogClose", nullptr, RE::BSFixedString(""), RE::BSFixedString(""), 0.0f,
                    static_cast<RE::TESForm*>(nullptr));
            SendMcmResult(false, "This option asks a question that only the game's menu can show; it was cancelled.");
        };
        DovahHub::GameThread::After(std::chrono::milliseconds(1500), [a_done, stillOpen, cancel]() {
            if (a_done->load() || !stillOpen()) {
                return;
            }
            auto object = g_mcmOpen;
            const auto asked = std::make_shared<std::atomic<bool>>(false);
            const bool started = CallMcm(object, "GetVersion", [object, asked, cancel]() {
                const auto* waiting = McmVariable(object, "_waitForMessage");
                if (waiting && waiting->IsBool() && waiting->GetBool()) {
                    DovahHub::GameThread::Defer(cancel);
                }
            });
            if (!started) {
                // A config script with no GetVersion: read it here, as before.
                const auto* waiting = McmVariable(object, "_waitForMessage");
                if (waiting && waiting->IsBool() && waiting->GetBool()) cancel();
            }
        });
    }

    void SendMcmDialog(std::int32_t slot, std::int32_t index, const nlohmann::json& a_dialog)
    {
        nlohmann::json payload = a_dialog;
        payload["id"] = slot;
        payload["index"] = index;
        SendMcmScript("window.dovahhubModDialog && window.dovahhubModDialog(" + payload.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");");
    }

    // Page: {id, index, action, value?, text?}. action is select, default,
    // open (with kind slider|menu|color|input), slider, menu, color, input, key.
    void OnWebModAction(const char* a_payload)
    {
        const auto request = nlohmann::json::parse(a_payload ? a_payload : "", nullptr, false);
        if (!request.is_object()) {
            return;
        }
        const auto slot = DovahHub::JsonRead::Value(request, "id", -1);
        const auto index = DovahHub::JsonRead::Value(request, "index", -1);
        const std::string action = DovahHub::JsonRead::Value(request, "action", std::string());
        const std::string kind = DovahHub::JsonRead::Value(request, "kind", std::string());
        const double value = DovahHub::JsonRead::Value(request, "value", 0.0);
        std::string text = DovahHub::JsonRead::Value(request, "text", std::string());
        if (text.size() > 1024) {
            text.resize(1024);
        }
        DovahHub::GameThread::Defer([slot, index, action, kind, value, text]() {
            if (!g_mcmOpen || slot != g_mcmOpenSlot || index < 0 || index >= kMcmSlots) {
                SendMcmResult(false, "That menu isn't open any more.");
                return;
            }
            auto object = g_mcmOpen;
            const auto generation = g_mcmGeneration;
            const auto done = std::make_shared<std::atomic<bool>>(false);
            const auto thenRefresh = [slot, generation, done]() {
                done->store(true);
                DovahHub::GameThread::Defer([slot, generation]() {
                    if (generation == g_mcmGeneration && slot == g_mcmOpenSlot) {
                        RefreshMcmPage(slot);
                    }
                });
            };
            logger::info("DovahHub: MCM {} option {}: {}{}", McmName(slot), index, action, kind.empty() ? "" : " " + kind);
            bool started = false;
            if (action == "select") {
                started = CallMcm(object, "SelectOption", thenRefresh, static_cast<std::int32_t>(index));
            } else if (action == "default") {
                started = CallMcm(object, "ResetOption", thenRefresh, static_cast<std::int32_t>(index));
            } else if (action == "slider") {
                started = CallMcm(object, "SetSliderValue", thenRefresh, static_cast<float>(value));
            } else if (action == "menu") {
                started = CallMcm(object, "SetMenuIndex", thenRefresh, DovahHub::SafeNumber::ToInt<std::int32_t>(value));
            } else if (action == "color") {
                started = CallMcm(object, "SetColorValue", thenRefresh, DovahHub::SafeNumber::ToInt<std::int32_t>(value));
            } else if (action == "input") {
                started = CallMcm(object, "SetInputText", thenRefresh, RE::BSFixedString(text));
            } else if (action == "key") {
                started = CallMcm(object, "RemapKey", thenRefresh, static_cast<std::int32_t>(index), DovahHub::SafeNumber::ToInt<std::int32_t>(value),
                                  RE::BSFixedString(""), RE::BSFixedString(""));
            } else if (action == "open") {
                const char* function = kind == "slider" ? "RequestSliderDialogData" : kind == "menu" ? "RequestMenuDialogData" :
                                       kind == "color"  ? "RequestColorDialogData" : kind == "input" ? "RequestInputDialogData" : nullptr;
                if (!function) {
                    return;
                }
                started = CallMcm(object, function, [object, slot, index, kind, generation, done]() {
                    done->store(true);
                    nlohmann::json dialog{ { "kind", kind } };
                    if (kind == "slider") {
                        if (const auto params = McmArray(McmVariable(object, "_sliderParams")); params && params->size() >= 5) {
                            dialog["value"] = McmFloat((*params)[0]);
                            dialog["default"] = McmFloat((*params)[1]);
                            dialog["min"] = McmFloat((*params)[2]);
                            dialog["max"] = McmFloat((*params)[3]);
                            dialog["step"] = McmFloat((*params)[4]);
                        }
                    } else if (kind == "menu") {
                        if (const auto params = McmArray(McmVariable(object, "_menuParams")); params && params->size() >= 2) {
                            dialog["start"] = McmInt((*params)[0]);
                            dialog["default"] = McmInt((*params)[1]);
                        }
                        std::vector<std::string> choices;
                        if (const auto options = McmArray(McmVariable(object, "::MostRecentlyConfiguredMenuDialogOptions_var"))) {
                            for (std::uint32_t i = 0; i < options->size() && i < 256; ++i) {
                                choices.push_back(McmString((*options)[i]));
                            }
                        }
                        dialog["choicesRaw"] = choices;
                    } else if (kind == "color") {
                        if (const auto params = McmArray(McmVariable(object, "_colorParams")); params && params->size() >= 2) {
                            dialog["value"] = McmInt((*params)[0]);
                            dialog["default"] = McmInt((*params)[1]);
                        }
                    } else if (kind == "input") {
                        const auto* start = McmVariable(object, "_inputStartText");
                        dialog["textRaw"] = start ? McmString(*start) : std::string();
                    }
                    DovahHub::GameThread::Defer([dialog, slot, index, generation]() mutable {
                        if (generation != g_mcmGeneration || slot != g_mcmOpenSlot) {
                            return;
                        }
                        // Translations on the game thread.
                        if (dialog.contains("choicesRaw")) {
                            std::vector<std::string> choices;
                            for (const auto& choice : dialog["choicesRaw"]) {
                                choices.push_back(TranslateUiText(choice.get<std::string>()));
                            }
                            dialog.erase("choicesRaw");
                            dialog["choices"] = choices;
                        }
                        if (dialog.contains("textRaw")) {
                            dialog["text"] = TranslateUiText(dialog["textRaw"].get<std::string>());
                            dialog.erase("textRaw");
                        }
                        SendMcmDialog(slot, index, dialog);
                    });
                }, static_cast<std::int32_t>(index));
            } else {
                return;
            }
            if (!started) {
                SendMcmResult(false, "This mod's menu didn't respond.");
                return;
            }
            WatchMcmQuestion(done);
        });
    }
}
