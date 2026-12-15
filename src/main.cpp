#include "pch.h"
#include "UiText.h"
#include "NativeText.h"
using DovahHub::Ui;

// The UI host is Magelight UI or PrismaUI (host/HostView.h). The Meridian preview headers stay; their APIs are
// never acquired, so those paths stay off.
#include "MeridianUIAPI/NifSceneDllLoader.h"
#include "MeridianUIAPI/NifViewDllLoader.h"
#include "MeridianUIAPI/RenderLayerDllLoader.h"
#include "host/HostView.h"
#include "BodyArmor.h"
#include "JsEscape.h"
#include "WorkQueue.h"
#include "BodySkin.h"
#include "PreviewAppearance.h"
#include "CreaturePreview.h"
#include "ModulePreviews.h"
#include "PreviewLifetime.h"
#include "Dismiss.h"
#include "Family.h"
#include "LibraryBookReturn.h"
#include "Biography.h"
#include "Together.h"
#include "Scrapbook.h"
#include "Talk.h"
#include "Homes.h"
#include "JourneyText.h"
#include "ApiKey.h"
#include "GameThread.h"
#include "CharacterChoices.h"
#include "MilestoneTable.h"
#include "PlayerOutfits.h"
#include "WardrobeRules.h"
#include "PersonPlace.h"
#include "PageLoads.h"
#include "PeopleRoles.h"
#include "CompanionHudModel.h"
#include "SettingsLog.h"
#include "api/DFC_API.h"
#include "LoadoutState.h"
#include "LedgerState.h"
#include "PreviewLight.h"
#include "PreviewViews.h"
#include "AtlasState.h"
#include "MapLayers.h"
#include "NowSections.h"
#include "IconKey.h"
#include "OStimInterface.h"
#include "RuntimeCompatibility.h"
#include "RuntimeGate.h"
#include "VanillaStats.h"
#include "WebAccess.h"
#include "ModuleHost.h"
#include "SelfTestHost.h"
#include "DebugSettings.h"
#include "api/DovahWheel_API.h"
#include "api/DovahHeraldry_API.h"
#include "api/DovahDamage_API.h"
#include "api/Chronicle_API.h"
#include "BestiaryRaces.h"
#include "WorldMap.h"
#include "plugin.h"
#include "third_party/miniz/miniz.h"
#include "third_party/nlohmann/json.hpp"
#include "JsonRead.h"
#include "PeopleFacts.h"
#include "PageFolders.h"
#include "InventoryRules.h"
#include "HubView.h"
#include "JsonText.h"
#include "TabSwitches.h"
#include "FeatureHost.h"
#include "Pictures.h"
#include "GameClock.h"
#include "ItemCategories.h"
#include "FormKeys.h"
#include "NowImpl.h"
#include "ItemIcons.h"
#include "QuestText.h"
#include "JourneyLog.h"
#include "Worlds.h"
#include "AtlasImpl.h"
#include "FreezeProbes.h"
#include "Mcm.h"
#include "LedgerImpl.h"
#include "GameText.h"
#include "Inventory.h"
#include "Character.h"
#include "Museum.h"
#include "Magic.h"
#include "PageBridge.h"
#include "SafeNumber.h"
#include "SaveLifecycle.h"
#include "TrackRecord.h"
#include "JsonField.h"

#include <d3d11_1.h>

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <atomic>
#include <cctype>
#include <cwctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <compare>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <shobjidl.h>

// shobjidl.h's Windows.h chain defines GetObject -> GetObjectA, which collides with
// RE::BGSDefaultObjectManager::GetObject<T>(). Undef it right after the include.
#undef GetObject

SKSE_PLUGIN_VERSION = Plugin::RuntimeCompatibility::MakePluginVersionData();

namespace
{
#include "hub/Common.inc"
#include "hub/InventoryRules.inc"
#include "hub/Museum.inc"
#include "hub/Magic.inc"
#include "hub/Portraits.inc"
#include "hub/TabSwitches.inc"
#include "hub/Pictures.inc"
#include "hub/Skills.inc"
#include "hub/Notes.inc"
#include "hub/ItemPreview.inc"
#include "hub/FaceGen.inc"
#include "hub/People.inc"
#include "hub/PeopleRoles.inc"
#include "hub/CompanionHud.inc"
#include "hub/Map.inc"
#include "hub/PeopleNearby.inc"
#include "hub/PersonSurface.inc"
#include "hub/PersonViews.inc"
#include "hub/ModulePreviews.inc"
#include "hub/ItemIcons.inc"
#include "hub/FreezeProbes.inc"
#include "hub/Loot.inc"
#include "hub/Character.inc"
#include "hub/Bestiary.inc"
#include "hub/Journey.inc"
#include "hub/Alchemy.inc"
#include "hub/Mcm.inc"
#include "hub/CoSave.inc"
#include "hub/SessionState.inc"
#include "hub/Actions.inc"
#include "hub/Library.inc"
#include "hub/Settings.inc"
#include "hub/Crafting.inc"
#include "hub/Containers.inc"
#include "hub/Trading.inc"
#include "hub/Smithing.inc"
#include "hub/Brewing.inc"
#include "hub/Enchanting.inc"
#include "hub/Gifts.inc"
#include "hub/Wardrobe.inc"
#include "hub/PageCalls.inc"
#include "hub/WardrobeCalls.inc"
#include "hub/Loadouts.inc"
#include "hub/Ledger.inc"
#include "hub/Atlas.inc"
#include "hub/Now.inc"
#include "hub/Remote.inc"
#include "hub/Wheels.inc"
    void OnDataLoaded()
    {
        if (!g_viewApi) {
            logger::warn("DovahHub: skipping view creation because PrismaUI is unavailable");
            return;
        }

        if (g_view != Host::View::INVALID_VIEW_HANDLE) {
            logger::warn("DovahHub: view creation skipped because a view already exists");
            return;
        }

        Host::View::ViewCreateInfo info{};
        info.page = "DovahHub/index.html";  // Data/PrismaUI/views/DovahHub/
        info.initiallyVisible = false;
        info.onDOMReady = OnDOMReady;

        g_view = g_viewApi->CreateView(&info);
        logger::info("DovahHub: view creation returned handle {}", g_view);
        if (g_view == Host::View::INVALID_VIEW_HANDLE) {
            logger::error("DovahHub: failed to create the PrismaUI view");
            return;
        }
        g_viewApi->SetFocusLostListener(OnHostFocusLost);
        logger::info("DovahHub: page console {}", g_viewApi->SetConsoleListener(g_view, OnPageConsole) ?
                                                      "goes to this log (warnings, errors and [wf] lines)" :
                                                      "unavailable (PrismaUI before 1.5)");

        logger::info("DovahHub: close listener registered ({})",
                     g_viewApi->RegisterListener(g_view, "dovahhubClose", OnWebClose) ? "true" : "false");

        logger::info("DovahHub: web ping listener registered ({})",
                     g_viewApi->RegisterListener(g_view, "dovahhubPingNative", OnWebPing) ? "true" : "false");

        const bool setPortraitListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubSetPortrait", OnWebSetPortrait);
        logger::info("DovahHub: set-portrait listener registered ({})",
                     setPortraitListenerRegistered ? "true" : "false");

        const bool removePortraitListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubRemovePortrait", OnWebRemovePortrait);
        logger::info("DovahHub: remove-portrait listener registered ({})",
                     removePortraitListenerRegistered ? "true" : "false");

        const bool setPreviewRectListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubSetPreviewRect", OnWebSetPreviewRect);
        logger::info("DovahHub: set-preview-rect listener registered ({})",
                     setPreviewRectListenerRegistered ? "true" : "false");

        const bool loadPreviewModelListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubLoadPreviewModel", OnWebLoadPreviewModel);
        logger::info("DovahHub: load-preview-model listener registered ({})",
                     loadPreviewModelListenerRegistered ? "true" : "false");

        const bool setPreviewCameraListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubSetPreviewCamera", OnWebSetPreviewCamera);
        logger::info("DovahHub: set-preview-camera listener registered ({})",
                     setPreviewCameraListenerRegistered ? "true" : "false");

        const bool getPreviewStatusListenerRegistered = g_viewApi->RegisterListener(
            g_view, "dovahhubGetPreviewStatus", OnWebGetPreviewStatus);
        logger::info("DovahHub: get-preview-status listener registered ({})",
                     getPreviewStatusListenerRegistered ? "true" : "false");

        if (g_renderLayerApi) {
            Meridian::UI::RenderLayer::SurfaceCreateInfo surfaceInfo{};
            surfaceInfo.ownerName = "DovahHub";
            surfaceInfo.surfaceName = "item-preview";
            surfaceInfo.x = 0;
            surfaceInfo.y = 0;
            surfaceInfo.width = 1;
            surfaceInfo.height = 1;
            surfaceInfo.zOrder = 0;
            surfaceInfo.initiallyVisible = false;
            g_previewSurface = g_renderLayerApi->CreateSurface(&surfaceInfo);
            logger::info("DovahHub: item-preview surface creation returned handle {}", g_previewSurface);

            surfaceInfo.surfaceName = "people-portrait";
            g_peopleSurface = g_renderLayerApi->CreateSurface(&surfaceInfo);
            logger::info("DovahHub: people-portrait surface creation returned handle {}", g_peopleSurface);
        }

        const std::pair<const char*, Host::View::ListenerCallback> pageListeners[] = {
            { "dovahhubImportLegacyChoices", OnWebImportLegacyChoices },
            { "dovahhubSetNote", OnWebSetNote },
            { "dovahhubSetPersonPrefs", OnWebSetPersonPrefs },
            { "dovahhubSetCustomRanks", OnWebSetCustomRanks },
            { "dovahhubFamilyGet", OnWebFamilyGet },
            { "dovahhubFamilySearch", OnWebFamilySearch },
            { "dovahhubFamilyChange", OnWebFamilyChange },
            { "dovahhubWardrobeGet", OnWebWardrobeGet },
            { "dovahhubPlayerOutfitsGet", OnWebPlayerOutfitsGet },
            { "dovahhubPlayerOutfitChange", OnWebPlayerOutfitChange },
            { "dovahhubLoadoutsGet", OnWebLoadoutsGet },
            { "dovahhubLoadoutChange", OnWebLoadoutChange },
            { "dovahhubLedgerGet", OnWebLedgerGet },
            { "dovahhubWebDevices", OnWebWebDevices },
            { "dovahhubRemoteAction", OnWebRemoteAction },
            { "dovahhubWebDeviceChange", OnWebWebDeviceChange },
            { "dovahhubLedgerChange", OnWebLedgerChange },
            { "dovahhubAtlasGet", OnWebAtlasGet },
            { "dovahhubAtlasChange", OnWebAtlasChange },
            { "dovahhubWardrobeSearch", OnWebWardrobeSearch },
            { "dovahhubWardrobeSave", OnWebWardrobeSave },
            { "dovahhubWardrobeDelete", OnWebWardrobeDelete },
            { "dovahhubWardrobePreview", OnWebWardrobePreview },
            { "dovahhubWardrobeCancel", OnWebWardrobeCancel },
            { "dovahhubWardrobeAssign", OnWebWardrobeAssign },
            { "dovahhubWardrobeSituation", OnWebWardrobeSituation },
            { "dovahhubWardrobeWig", OnWebWardrobeWig },
            { "dovahhubWardrobeHair", OnWebWardrobeHair },
            { "dovahhubWardrobeRandom", OnWebWardrobeRandom },
            { "dovahhubWardrobeReroll", OnWebWardrobeReroll },
            { "dovahhubWardrobeSettings", OnWebWardrobeSettings },
            { "dovahhubWardrobeSaveWorn", OnWebWardrobeSaveWorn },
            { "dovahhubWardrobeMovable", OnWebWardrobeMovable },
            { "dovahhubWardrobeMove", OnWebWardrobeMove },
            { "dovahhubWardrobeRestore", OnWebWardrobeRestore },
            // DHUB-125: a person's stock or inventory (look only), Find Item, Track on map, and the inventories setting.
            { "dovahhubGetPersonGoods", OnWebGetPersonGoods },
            { "dovahhubFindItem", OnWebFindItem },
            { "dovahhubTrackPerson", OnWebTrackPerson },
            { "dovahhubSetPeopleInventories", OnWebSetPeopleInventories },
            { "dovahhubSetFeature", OnWebSetFeature },  // DHUB-213: Settings > Features
            { "dovahhubDismissCompanion", OnWebDismissCompanion },
            { "dovahhubWheelGet", OnWebWheelGet },
            { "dovahhubItemDetail", OnWebItemDetail },
            { "dovahhubCharge", OnWebCharge },
            { "dovahhubModAction", OnWebModAction },
            { "dovahhubWheelEdit", OnWebWheelEdit },
            { "dovahhubLoadPersonPortrait", OnWebLoadPersonPortrait },
            { "dovahhubGetArms", OnWebGetArms },
            { "dovahhubSavePersonPortrait", OnWebSavePersonPortrait },
            { "dovahhubRequestModulePreview", OnWebRequestModulePreview },
            { "dovahhubLoadModulePreview", OnWebLoadModulePreview },
            { "dovahhubCaptureModulePreview", OnWebCaptureModulePreview },
            { "dovahhubSelfTestRun", OnWebSelfTestRun },
            { "dovahhubSelfTestPage", OnWebSelfTestPage },
            { "dovahhubItemIcon", OnWebItemIcon },
            { "dovahhubCardPicture", OnWebCardPicture },
            { "dovahhubSaveCard", OnWebSaveCard },
            { "dovahhubSetPeopleRect", OnWebSetPeopleRect },
            { "dovahhubSetPersonFace", OnWebSetPersonFace },  // DHUB-229
            { "dovahhubSetPersonBefore", OnWebSetPersonBefore },  // DHUB-230
            { "dovahhubSetCutout", OnWebSetCutout },
            { "dovahhubMuseumPage", OnWebMuseumPage },
            { "dovahhubSetPeopleCamera", OnWebSetPeopleCamera },
            { "dovahhubGetPeopleStatus", OnWebGetPeopleStatus },
            { "dovahhubGetOBodyPreset", OnWebGetOBodyPreset },
            { "dovahhubSaveSettings", OnWebSaveSettings },
            { "dovahhubSetTheme", OnWebSetTheme },
            { "dovahhubSetLanguage", OnWebSetLanguage },
            { "dovahhubSetRelationshipsLayout", OnWebSetRelationshipsLayout }, { "dovahhubSetWardrobeBeforeAfter", OnWebSetWardrobeBeforeAfter },  // DHUB-230: the second
            { "dovahhubSetCraftingTakeover", OnWebSetCraftingTakeover },
            { "dovahhubSetAlchemyProbe", OnWebSetAlchemyProbe },
            { "dovahhubSetMuseumMarkers", OnWebSetMuseumMarkers },
            { "dovahhubSetOStimEncounters", OnWebSetOStimEncounters },
            { "dovahhubSetHideEncounterCounts", OnWebSetHideEncounterCounts },
            { "dovahhubSetAutoPortraits", OnWebSetAutoPortraits },
            { "dovahhubSetCompanionHud", OnWebSetCompanionHud },
            { "dovahhubSetPartyCard", OnWebSetPartyCard },
            { "dovahhubPartyCardState", OnWebPartyCardState },
            { "dovahhubSetWebAccess", OnWebSetWebAccess },
            { "dovahhubMarkPortraitsKnown", OnWebMarkPortraitsKnown },
            { "dovahhubClearAutoPortraits", OnWebClearAutoPortraits },
            { "dovahhubSetMuseumTab", OnWebSetMuseumTab },
            { "dovahhubSetNativeItem3D", OnWebSetNativeItem3D },
            { "dovahhubSetContainerTest", OnWebSetContainerTest },
            { "dovahhubContainerAction", OnWebContainerAction },
            { "dovahhubSetBarterTest", OnWebSetBarterTest },
            { "dovahhubSetImproveTest", OnWebSetImproveTest },
            { "dovahhubImproveItem", OnWebImproveItem },
            { "dovahhubSetAlchemyScreen", OnWebSetAlchemyScreen },
            { "dovahhubAlchemyPick", OnWebAlchemyPick },
            { "dovahhubAlchemyBrew", OnWebAlchemyBrew },
            { "dovahhubAnswerGameQuestion", OnWebAnswerGameQuestion },
            { "dovahhubSetEnchantTest", OnWebSetEnchantTest },
            { "dovahhubEnchantPick", OnWebEnchantPick },
            { "dovahhubEnchantRename", OnWebEnchantRename },
            { "dovahhubEnchantStrength", OnWebEnchantStrength },
            { "dovahhubEnchantCraft", OnWebEnchantCraft },
            { "dovahhubSetGiftTest", OnWebSetGiftTest },
            { "dovahhubGiftAction", OnWebGiftAction },
            { "dovahhubBarterAction", OnWebBarterAction },
            { "dovahhubSetItem3DPose", OnWebSetItem3DPose },
            { "dovahhubSetItem3DBox", OnWebSetItem3DBox },
            { "dovahhubRotateItem3D", OnWebRotateItem3D },
            { "dovahhubCraftItem", OnWebCraftItem },
            { "dovahhubGetImage", OnWebGetImage },
            { "dovahhubSaveViewState", OnWebSaveViewState },
            { "dovahhubOpenWorldMap", OnWebOpenWorldMap },
            { "dovahhubGetMods", OnWebGetMods },
            { "dovahhubOpenMod", OnWebOpenMod },
            { "dovahhubOpenModPage", OnWebOpenModPage },
            { "dovahhubHighlightModOption", OnWebHighlightModOption },
            { "dovahhubCloseMod", OnWebCloseMod },
            { "dovahhubOpenGameMenu", OnWebOpenGameMenu },
            { "dovahhubInventoryAction", OnWebInventoryAction },
            { "dovahhubMagicAction", OnWebMagicAction },
            { "dovahhubLibraryAction", OnWebLibraryAction },
            { "dovahhubGetMuseum", OnWebGetMuseum },
            { "dovahhubGetStats", OnWebGetStats },
            { "dovahhubGetStory", [](const char* raw){ StoryRequest(raw,false); } },
            { "dovahhubGetHomes", [](const char*) {
                DovahHub::GameThread::Defer([]() {
                    if (!PageShowing() || !g_viewApi || !g_viewApi->IsValid(g_view)) return;
                    const auto data = DovahHub::Homes::Snapshot();
                    const auto script = "window.dovahhubSetHomes && window.dovahhubSetHomes(" +
                        data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
                    g_viewApi->ExecuteJavaScript(g_view, script.c_str());
                });
            } },
            { "dovahhubHomesAction", [](const char* raw) {
                const std::string request = raw ? raw : "";
                DovahHub::GameThread::Defer([request]() {
                    if (!PageShowing() || !g_viewApi || !g_viewApi->IsValid(g_view)) return;
                    const auto error = DovahHub::Homes::Change(request);
                    const auto submitted = nlohmann::json::parse(request, nullptr, false);
                    nlohmann::json result = { { "ok", error.empty() },
                        { "message", error.empty() ? "Homes list updated. Save your game to keep this choice." : error } };
                    if (submitted.is_object() && submitted.contains("epoch")) result["epoch"] = submitted["epoch"];
                    const auto resultScript = "window.dovahhubHomesResult && window.dovahhubHomesResult(" + result.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
                    g_viewApi->ExecuteJavaScript(g_view, resultScript.c_str());
                    if (error.empty()) {
                        const auto data = DovahHub::Homes::Snapshot();
                        const auto snapshotScript = "window.dovahhubSetHomes && window.dovahhubSetHomes(" +
                            data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
                        g_viewApi->ExecuteJavaScript(g_view, snapshotScript.c_str());
                    }
                });
            } },
            { "dovahhubGetTalk", [](const char* raw) {
                const std::string key = ExtractJsonStringField(raw, "id");
                DovahHub::GameThread::Defer([key]() {
                    if (!PageShowing() || !g_viewApi || !g_viewApi->IsValid(g_view)) return;
                    const auto data = DovahHub::Talk::Snapshot(key);
                    const auto script = "window.dovahhubSetTalk && window.dovahhubSetTalk(" +
                        data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
                    g_viewApi->ExecuteJavaScript(g_view, script.c_str());
                });
            } },
            { "dovahhubGetTogether", [](const char* raw) {
                const std::string key = ExtractJsonStringField(raw, "id");
                DovahHub::GameThread::Defer([key]() {
                    if (!PageShowing() || !g_viewApi || !g_viewApi->IsValid(g_view)) return;
                    const auto data = DovahHub::Together::Snapshot(key);
                    const auto script = "window.dovahhubSetTogether && window.dovahhubSetTogether(" +
                        data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
                    g_viewApi->ExecuteJavaScript(g_view, script.c_str());
                });
            } },
            { "dovahhubStoryAction", [](const char* raw){ StoryRequest(raw,true); } },
            { "dovahhubLog", OnWebLog },
            { "dovahhubModuleCall", DovahHub::ModuleHost::OnModuleCall },
            { "dovahhubModuleFiles", DovahHub::ModuleHost::OnModuleFiles },
            { "dovahhubModuleSections", DovahHub::ModuleHost::OnModuleSections },
            { "dovahhubKeyOwner", DovahHub::ModuleHost::OnKeyOwner },
            { "dovahhubMenuText", DovahHub::ModuleHost::OnMenuText }
        };
        for (const auto& [name, callback] : pageListeners) {
            const bool registered = g_viewApi->RegisterListener(g_view, name, callback);
            logger::info("DovahHub: {} listener registered ({})", name, registered ? "true" : "false");
        }

        g_leftHandSlot = RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x00013F43);
        logger::info("DovahHub: left-hand equip slot {}", g_leftHandSlot ? "resolved" : "not found; Equip Left disabled");
        g_rightHandSlot = RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x00013F42);
        logger::info("DovahHub: right-hand equip slot {}", g_rightHandSlot ? "resolved" : "not found; Equip Right (spells) disabled");

        DovahHub::ModuleHost::HostChosen();  // DHUB-175: add-ons that asked for the API earlier see the host too
        LoadSettings();
        DovahHub::ModuleHost::SetMenuHotkey(DovahHub::Core::OpenKeyName());  // DHUB-152
        ApplyControllerSettings();
        // Web access: the page files, and everything sent fresh when a browser connects.
        DovahHub::Web::Configure({ GetWritableWebDirectory, []() {
            DovahHub::GameThread::Defer([]() {
                if (!g_viewApi || !g_viewApi->IsValid(g_view)) {
                    return;
                }
                // The in-game page gets its own refresh when it opens.
                DovahHub::Web::BrowsersOnly(!g_isOpen);
                if (g_saveReady.load()) {
                    RefreshEverything(g_view);
                } else {
                    RefreshSettings(g_view, "");
                }
                DovahHub::Web::BrowsersOnly(false);
            });
        }, WebDevicesChanged, RemoteImpl::WebCall, RemoteImpl::RequestGeneration, DovahHub::ModuleHost::RejectPageCall, [](auto a_delay, auto a_work) { DovahHub::GameThread::After(a_delay, std::move(a_work)); } });
        NowImpl::g_quickActions = RemoteImpl::QuickActions;
        // HUD lines and the browser pairing page, in DovahHub's language, from the page's catalogue.
        DovahHub::NativeText::Configure({ GetWritableWebDirectory, []() { return std::string(DovahHub::Core::LanguageCode()); } });
        ApplyWebAccess();

        static InputSink inputSink;
        if (auto* inputManager = RE::BSInputDeviceManager::GetSingleton()) {
            inputManager->AddEventSink(&inputSink);
            logger::info("DovahHub: SKSE input sink registered");
            StartGamepadFeed();
        } else {
            logger::error("DovahHub: failed to register SKSE input sink");
        }

        static LootSink lootSink;
        if (auto* scriptEvents = RE::ScriptEventSourceHolder::GetSingleton()) {
            scriptEvents->AddEventSink<RE::TESContainerChangedEvent>(&lootSink);
            logger::info("DovahHub: loot (container-changed) sink registered");
            static ActivateSink activateSink;
            scriptEvents->AddEventSink<RE::TESActivateEvent>(&activateSink);
            logger::info("DovahHub: loot (activation) sink registered for world pickups");
            LedgerImpl::Register();
        } else {
            logger::error("DovahHub: failed to register loot sink; Loot history will stay empty");
        }

        static DeathSink deathSink;
        if (auto* scriptEvents = RE::ScriptEventSourceHolder::GetSingleton()) {
            scriptEvents->AddEventSink<RE::TESDeathEvent>(&deathSink);
            logger::info("DovahHub: bestiary (death) sink registered");
        } else {
            logger::error("DovahHub: failed to register death sink; the Bestiary will stay empty");
        }

        static JourneySink journeySink;
        if (auto* source = RE::LevelIncrease::GetEventSource()) {
            source->AddEventSink<RE::LevelIncrease::Event>(&journeySink);
        }
        if (auto* source = RE::LocationDiscovery::GetEventSource()) {
            source->AddEventSink<RE::LocationDiscovery::Event>(&journeySink);
        }
        if (auto* source = RE::DragonSoulsGained::GetEventSource()) {
            source->AddEventSink<RE::DragonSoulsGained::Event>(&journeySink);
        }
        if (auto* source = RE::SkillIncrease::GetEventSource()) {
            source->AddEventSink<RE::SkillIncrease::Event>(&journeySink);
        }
        if (auto* scriptEvents = RE::ScriptEventSourceHolder::GetSingleton()) {
            scriptEvents->AddEventSink<RE::TESQuestStageEvent>(&journeySink);
        }
        logger::info("DovahHub: journey sinks registered");

        static CraftingMenuSink craftingMenuSink;
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&craftingMenuSink);
            logger::info("DovahHub: crafting menu sink registered");
            WardrobeRegisterTradeSink();
        } else {
            logger::error("DovahHub: failed to register crafting menu sink; crafting stays vanilla");
        }
    }

#include "hub/Lifecycle.inc"

    void SKSEMessageHandler(SKSE::MessagingInterface::Message* message)
    {
        // DHUB-213: the save's name, for the step before a load that looks in its co-save for a feature's records from before
        // the merge (FeatureHost.h)
        if (message->type == SKSE::MessagingInterface::kPreLoadGame) DovahHub::FeatureHost::NotePreLoadSave(message->data, message->dataLen);
        switch (message->type) {
        case SKSE::MessagingInterface::kPostLoad:
            // DHUB-213: every plugin is loaded. The features' switches are read here, before kDataLoaded, where they install.
            DovahHub::FeatureHost::OnPostLoad();
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
            RunSavePhase(DovahHub::SaveLifecycle::Phase::PreLoad);  // DHUB-192: the steps are in hub/Lifecycle.inc
            break;
        case SKSE::MessagingInterface::kPostPostLoad:
            logger::info("DovahHub: received kPostPostLoad");
            ConnectOStim();
            // DHUB-215: Heraldry inside DovahHub tells the pictures in-process (FeatureHost::StartHeraldry); this listener is
            // for the old DovahHeraldry.dll, while that is what's installed
            if (::GetModuleHandleW(L"DovahHeraldry.dll") && DOVAHHERALDRY_API::RequestApi()) {
                const bool connected = SKSE::GetMessagingInterface()->RegisterListener("DovahHeraldry", [](SKSE::MessagingInterface::Message* message) {
                    if (message && message->type == DOVAHHERALDRY_API::kMsgArmsChanged) {
                        // The pictures, and the Family page's gallery (DHUB-110): someone just given arms appears.
                        DovahHub::Boundary::Run("a DovahHeraldry message", []() {  // DHUB-191
                            DovahHub::Core::RunScript("window.dovahhubRefreshArms && window.dovahhubRefreshArms(); window.dovahhubFamilyGalleryRefresh && window.dovahhubFamilyGalleryRefresh();");
                        });
                    }
                });
                logger::info("DovahHub: coat of arms updates from DovahHeraldry {}", connected ? "connected" : "unavailable");
            }
            // DHUB-221: DFC's party messages bring the party card's roster up to date at once
            CompanionHud::ListenToDfc();
            // DHUB-152: DovahHub joins DovahMenu at kDataLoaded, once its UI host is chosen and its settings (the hotkey)
            // are read at kInputLoaded; joining here registered it as "Other" with the default key.
            break;
        case SKSE::MessagingInterface::kInputLoaded:
            logger::info("DovahHub: received kInputLoaded");
            OnInputLoaded();
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            logger::info("DovahHub: received kDataLoaded");
            // The one AddTask left in DovahHub: it only logs, so DovahHub.log shows which thread SKSE's AddTask
            // ran on beside RE::Main's and the pump's. All game work goes through the pump.
            SKSE::GetTaskInterface()->AddTask([]() {
                logger::info("DovahHub: game thread is {} (RE::Main {}, pump {}); this AddTask task ran on {}", DovahHub::GameThread::Id(),
                             DovahHub::GameThread::MainId(), DovahGameThread::Id(), ::GetCurrentThreadId());
            });
            StartPlayerLockWatch();
            // API review L4: each startup step on its own, so one that throws (an add-on folder that can't be read) is
            // logged and the rest still run: DovahMenu's row, the suite list and Your Story's setup below.
            DovahHub::Boundary::Run("checking the page folder", []() { CheckServedWebDirectory(); });
            DovahHub::Boundary::Run("loading page-only add-ons", []() { DovahHub::ModuleHost::LoadManifests(); });
            DovahHub::Boundary::Run("finding the suite's mods", []() { DetectModules(); });
            DovahHub::Boundary::Run("listing the suite", []() { DovahHub::ModuleHost::LogSuite(); });
            DovahHub::Boundary::Run("connecting to DovahMenu", []() { DovahHub::ModuleHost::ConnectDovahMenu(); });
            DovahHub::Biography::Configure({FormKey,[](){
                const auto* calendar=RE::Calendar::GetSingleton();
                return calendar?FormatGameDate(*calendar)+", "+FormatGameClock(calendar->GetHour()):std::string{};
            },ResolveQuestText,SkillName,
            // What's true of the player's life now, from the other tabs.
            [](){
                std::vector<DovahHub::Biography::LifeFact> facts;
                const auto family=DovahHub::Family::Snapshot(true);
                for(const auto& member:DovahHub::JsonRead::Value(family, "members",nlohmann::json::array())) {
                    const auto role=DovahHub::JsonRead::Value(member, "role",std::string{}), name=DovahHub::JsonRead::Value(member, "name",std::string{});
                    if((role!="spouse" && role!="child") || name.empty()) continue;
                    auto* actor=DovahHub::JsonRead::Value(member, "actor",0u) ? RE::TESForm::LookupByID<RE::Actor>(DovahHub::JsonRead::Value(member, "actor",0u)) : nullptr;
                    const auto key=actor ? FormKey(actor) : "family:"+std::to_string(DovahHub::JsonRead::Value(member, "id",0u));
                    facts.push_back({(role=="spouse" ? "spouse:" : "child:")+key,role=="spouse" ? "marriage" : "adoption",name,key,DovahHub::JsonRead::Value(member, "adopted",false) ? "adopted" : ""});
                }
                for(const auto& [key,name]:DovahHub::Homes::Owned()) if(!name.empty()) facts.push_back({"home:"+key,"home",name,key});
                for(const auto& companion:DovahHub::Together::Joined()) {
                    DovahHub::Biography::LifeFact fact{"companion:"+DovahHub::JsonRead::Value(companion, "key",std::string{}),"companion",DovahHub::JsonRead::Value(companion, "name",std::string{}),DovahHub::JsonRead::Value(companion, "key",std::string{})};
                    if(fact.subject.empty() || fact.subjectId.empty()) continue;
                    fact.days=DovahHub::JsonRead::Value(companion, "days",-1.0); fact.date=DovahHub::JsonRead::Value(companion, "date",std::string{}); fact.place=DovahHub::JsonRead::Value(companion, "place",std::string{});
                    facts.push_back(std::move(fact));
                }
                const auto stats=DovahHub::VanillaStats::Read();
                if(stats.available) {
                    std::map<std::string,std::uint32_t> values;
                    for(const auto& entry:stats.entries) values[DovahHub::Milestones::Normal(entry.name)]=entry.value;
                    for(const auto& m:DovahHub::Milestones::kTable) {
                        const auto found=values.find(DovahHub::Milestones::Normal(m.counter));
                        if(found==values.end()) continue;
                        for(std::size_t tier=1;tier<=m.Reached(found->second);++tier) {
                            DovahHub::Biography::LifeFact fact{"milestone:"+std::string(m.title)+":"+std::to_string(tier),"milestone",
                                std::string(m.title)+" "+DovahHub::Milestones::kNumerals[tier-1],"",std::string(m.noun)};
                            fact.value=found->second; facts.push_back(std::move(fact));
                        }
                    }
                }
                return facts;
            },
            // The game's own totals, for the story cover.
            [](){
                nlohmann::json totals=nlohmann::json::object();
                const auto stats=DovahHub::VanillaStats::Read();
                for(const auto& entry:stats.entries) {
                    if(entry.name=="Quests Completed") totals["quests"]=entry.value;
                    else if(entry.name=="Dragon Souls Collected") totals["dragons"]=entry.value;
                    else if(entry.name=="Locations Discovered") totals["places"]=entry.value;
                }
                return totals;
            },[](std::string_view key) { return FormFromKey(key); }},ModuleOn(Module::Story));
            DovahHub::Together::Configure({ FormKey,
                []() {
                    const auto* calendar = RE::Calendar::GetSingleton();
                    return calendar ? FormatGameDate(*calendar) : std::string{};
                },
                [](const RE::Actor* actor) { return actor && IsSummonActor(actor, actor->GetActorBase()); }, [](RE::Actor* actor) { return InPlayerParty(actor); } });
            DovahHub::Scrapbook::Configure({ []() { return GetPictureDirectory(); }, []() { return g_isOpen || g_closePending; } });  // DHUB-239
            DovahHub::Biography::OnRecorded([](std::uint64_t id, const std::string& kind) { DovahHub::Scrapbook::Moment(id, kind); });
            DovahHub::Talk::Configure({ FormKey, []() {
                const auto* calendar = RE::Calendar::GetSingleton();
                return calendar ? FormatGameDate(*calendar) : std::string{};
            } });
            DovahHub::Homes::Configure({ FormKey,
                []() {
                    const auto* calendar = RE::Calendar::GetSingleton();
                    return calendar ? FormatGameDate(*calendar) : std::string{};
                },
                [](RE::Actor* actor) {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    return actor && player && (HasTalkedToPlayer(actor, player) || InPlayerParty(actor));  // DHUB-162
                },
                []() {
                    // Family's spouse and children, by actor.
                    std::map<std::uint32_t, std::string> roles;
                    const auto family = DovahHub::Family::Snapshot();
                    for (const auto& member : DovahHub::JsonRead::Value(family, "members", nlohmann::json::array())) {
                        const auto actor = DovahHub::JsonRead::Value(member, "actor", 0u);
                        const auto role = DovahHub::JsonRead::Value(member, "role", std::string{});
                        if (actor && (role == "spouse" || role == "child")) roles[actor] = role;
                    }
                    return roles;
                },
                [](RE::Actor* actor) { return InPlayerParty(actor); } });
            FoldPerSaveFolders(GetPortraitDirectory());
            FoldPerSaveFolders(GetPortraitStore());
            MigratePortraitFolder();
            CarryOverPortraits();
            LoadCustomSkills();
            OnDataLoaded();
            WardrobeOnDataLoaded();
            StartWorldMapBuild();
            if (auto* ui = RE::UI::GetSingleton()) {
                CompanionHud::RegisterMenuSink(ui);
                ui->Register(kItem3DMenuName, Item3DMenu::Create);
                logger::info("DovahHub: item 3D test menu registered");
            }
            // DHUB-213: the built-in features that are on this session (Damage), once DovahHub's own registry is ready
            DovahHub::Boundary::Run("starting the built-in features", []() { DovahHub::FeatureHost::OnDataLoaded(); });
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            // SKSE passes (void*)result (0 or 1), not the address of a bool. The steps after it read it.
            g_saveReady = message->data != nullptr && message->dataLen == sizeof(bool);
            RunSavePhase(DovahHub::SaveLifecycle::Phase::PostLoad);  // DHUB-192
            break;
        case SKSE::MessagingInterface::kNewGame:
            RunSavePhase(DovahHub::SaveLifecycle::Phase::NewGame);  // DHUB-192: no kPreLoadGame comes before a new game
            break;
        default:
            break;
        }
    }

}

SKSE_EXPORT bool SKSEPlugin_Query(SKSE::QueryInterface*, SKSE::PluginInfo* a_pluginInfo)
{
    a_pluginInfo->infoVersion = SKSE::PluginInfo::kVersion;
    a_pluginInfo->name = Plugin::NAME.data();
    a_pluginInfo->version = Plugin::VERSION.pack();
    return true;
}

#include "hub/Core.inc"
extern "C" DLLEXPORT bool SKSEAPI SKSEPlugin_Load(const SKSE::LoadInterface* a_skse)
{
    REL::Module::reset();
    if (!a_skse) return false;

    // SKSE::Init starts DovahHub.log afresh, so keep the last session's log beside it first.
    // (log_directory reads no game address: the Documents folder and the game's folder name only.)
    const auto directory = SKSE::log::log_directory();
    if (directory) {
        std::error_code error;
        const auto current = *directory / "DovahHub.log";
        if (std::filesystem::exists(current, error)) {
            std::filesystem::copy_file(current, *directory / "DovahHub.previous.log",
                                       std::filesystem::copy_options::overwrite_existing, error);
        }
    }

    // DHUB-205: before SKSE::Init and before any game address is read. SKSE's own runtime version needs no address
    // library. On a game version DovahHub isn't built for, one line in DovahHub.log and no load; the game goes on.
    if (const auto game = a_skse->RuntimeVersion(); !DovahHub::RuntimeGate::Supported(game.major(), game.minor(), game.patch())) {
        if (directory) {
            std::error_code error;
            std::filesystem::create_directories(*directory, error);
            std::ofstream log(*directory / "DovahHub.log", std::ios::trunc);
            log << DovahHub::RuntimeGate::UnsupportedLine(game.major(), game.minor(), game.patch(), game.build()) << '\n';
        }
        return false;
    }

    SKSE::Init(a_skse);
    DovahHub::ModuleHost::MarkGameThread();
    logger::info("DovahHub: plugin load");
    // The game-thread pump, before anything queues game work. The suite's other mods use it too.
    DovahGameThread::Install("DovahHub", true);
    // DHUB-191: what a callback from outside threw, and where, instead of the game ending.
    DovahHub::Boundary::SetLog([](const char* a_where, const char* a_what) noexcept {
        try {
            logger::error("DovahHub: {} failed and was skipped{}{}", a_where ? a_where : "a callback", a_what ? ": " : "", a_what ? a_what : "");
        } catch (...) {
        }
    });
    // DHUB-239: before anything reads or writes a picture (the Wayframe carry-over, the portraits at data load, the map).
    DovahHub::Boundary::Run("moving the pictures out of the page folder", []() { DovahHub::TabSwitches::MovePicturesOutOfPageFolder(); });
    RegisterSaveLifecycle();  // DHUB-192: before SKSE can send a save message or call the co-save
    CarryOverFromWayframe();
    logger::info("DovahHub: SKSE initialized");
    InstallLockTracer();

    const auto* messaging = SKSE::GetMessagingInterface();
    if (!messaging) {
        logger::critical("DovahHub: failed to acquire SKSE messaging interface");
        return false;
    }

    const bool listenerRegistered = messaging->RegisterListener("SKSE", [](SKSE::MessagingInterface::Message* a_message) {
        DovahHub::Boundary::Run("an SKSE message", [a_message]() { SKSEMessageHandler(a_message); });  // DHUB-191
    });
    logger::info("DovahHub: SKSE message listener registration ({})",
                 listenerRegistered ? "true" : "false");
    if (!listenerRegistered) {
        logger::critical("DovahHub: failed to register SKSE message listener");
        return false;
    }

    // Per-character history lives in the SKSE co-save.
    if (const auto* serialization = SKSE::GetSerializationInterface()) {
        serialization->SetUniqueID(kCosaveId);
        // DHUB-191: each through Boundary, so a throw while saving or loading is logged instead of ending the game.
        serialization->SetSaveCallback([](SKSE::SerializationInterface* a_intfc) {
            DovahHub::Boundary::Run("the co-save save", [a_intfc]() { OnCosaveSave(a_intfc); });
        });
        serialization->SetLoadCallback([](SKSE::SerializationInterface* a_intfc) {
            DovahHub::Boundary::Run("the co-save load", [a_intfc]() { OnCosaveLoad(a_intfc); });
        });
        serialization->SetRevertCallback([](SKSE::SerializationInterface* a_intfc) {
            DovahHub::Boundary::Run("the co-save revert", [a_intfc]() { OnCosaveRevert(a_intfc); });
        });
        logger::info("DovahHub: co-save callbacks registered");
    } else {
        logger::error("DovahHub: SKSE serialization unavailable; the Bestiary will not be saved");
    }

    return true;
}
