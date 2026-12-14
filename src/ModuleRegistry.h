#pragma once

// The modules other SKSE plugins register through DovahHub_API.h. Plain data under one mutex, held
// only to copy in or out: callbacks are always called by the caller after the copy, never under the
// lock. No game types, so tests/module-registry.cpp builds it on its own.

#define DOVAHHUB_API_NO_LOADER
#include "api/DovahHub_API.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <unordered_map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::Modules
{
    using DOVAHHUB_API::ModuleId;
    using DOVAHHUB_API::Result;

    inline constexpr std::size_t kMaxModules = 64;
    inline constexpr std::size_t kMaxIdLength = 32;
    inline constexpr std::size_t kMaxTextLength = 64;
    inline constexpr std::size_t kMaxPushBytes = 1024 * 1024;
    inline constexpr std::size_t kMaxSettingsBytes = 64 * 1024;
    inline constexpr std::size_t kMaxStatusLength = 200;
    // The tabs AddSection can put a module's block on.
    // "now" (DHUB-103): a phone's Now page, asked by the snapshot builder rather than by the page.
    // "ledger" (DHUB-107): rows of what a mod says the player holds, counted in the Ledger's Assets.
    // "familyGallery" (DHUB-110): a block under the Family page's tree about nobody in particular (DovahHeraldry's arms
    // of everyone else given arms): asked without an actor, answered with shields (CleanGallery).
    inline constexpr std::string_view kSectionTabs[] = { "companions", "character", "bestiary", "people", "family", "now", "ledger", "familyGallery" };
    inline constexpr std::size_t kMaxGalleryShields = 40;
    // "player", or an actor's key in the API's form ("Skyrim.esm|0xA2C94": 1..100 characters without '|', then "|0x" and
    // 1..8 uppercase hex digits), as DovahHub passes it to DovahHeraldry's GetArmsSvg.
    bool IsArmsKey(std::string_view key);
    // A "familyGallery" reply, cleaned: [{"key","name","caption","blazon"[,"action","actionLabel"]}], at most
    // kMaxGalleryShields, each key once, name required (cut to 80), caption 60, blazon 200, an action only with a label (40).
    // nullopt when the reply isn't a JSON array.
    std::optional<std::string> CleanGallery(std::string_view replyJson);
    inline constexpr std::size_t kMaxMapLayers = 8;  // per module (DHUB-97)

    // DHUB-102: what a module lets a phone or tablet ask of it (SetRemote, or "remote" in module.json). Reads may be
    // asked by any paired device; actions only by a device whose Actions are on, through the action queue, and a
    // "confirm" action only after the phone's confirm tap. Anything else from a browser is refused.
    inline constexpr std::size_t kMaxRemoteActions = 16;
    struct RemoteAction
    {
        std::string request, title, confirmText;
        std::string payload = "{}";  // JSON object sent with the request
        bool confirm = false;        // destructive: the phone asks first
        bool quick = true;           // shown on the Now page's quick actions
    };
    struct Remote
    {
        std::vector<std::string> reads;
        std::vector<RemoteAction> actions;
    };
    // nullopt for anything malformed: not an object, a name that isn't [A-Za-z0-9_.-]{1,64}, a write ("setting",
    // "action", "sectionAction") listed as a read, an action without a title, over 16 actions, a payload over 2 KiB.
    std::optional<Remote> ParseRemote(std::string_view json);
    enum class RemoteVerdict { Read, Action, Refused };
    // "settings" (the page's settings read) is always a read; the rest as the module listed it.
    RemoteVerdict JudgeRemote(const Remote& remote, std::string_view request);

    struct Module
    {
        ModuleId handle = 0;
        std::string id;        // lower-case slug
        std::string tab;       // empty: settings-only
        std::string pageDir;   // "modules/<id>/", always ending in '/'; empty when there is no tab
        std::string version;
        DOVAHHUB_API::ModuleRequestFn onRequest = nullptr;
        DOVAHHUB_API::EventFn onEvent = nullptr;
        void* user = nullptr;
        std::string settings;  // AddSettings's schema, checked JSON; empty when none
        bool fromManifest = false;  // a modules/<id>/module.json with no DLL behind it
        bool menuRow = false;       // gets a "DovahHub > tab" DovahMenu entry (page-only modules always do)
        // DHUB-240: the API minor version the module asked for (ModuleDesc::apiMinor; 0 when it didn't, or its desc is
        // older; or module.json's "apiMinor"). From 1 its captures go to the pictures folder (CapturesInPictures).
        std::uint64_t apiMinor = 0;
        std::map<std::string, std::string> sections;  // AddSection: tab id -> block title
        std::map<std::string, std::string> statuses;  // SetSettingStatus: "status" setting key -> text
        Remote remote;  // DHUB-102
        std::map<std::string, std::string> mapLayers;  // DHUB-97 AddMapLayer: layer id -> title
    };

    // DHUB-240: where a module's CapturePreview pictures go. DovahHub's own (its self-test asks as "dovahhub") and an
    // API 1.1 module's: the pictures folder (SKSE/Plugins/DovahHub/pictures/modules/<id>/). An API 1.0 module's (built
    // before 0.99.48, or with apiMinor 0, or a module.json without "apiMinor"): the page folder, so it keeps working.
    inline constexpr std::string_view kOwnCaptures = "dovahhub";
    inline bool CapturesInPictures(std::string_view a_id, const Module* a_module)
    {
        return a_id == kOwnCaptures || (a_module && a_module->apiMinor >= 1);
    }

    // [a-z0-9_-], 1..32.
    bool IsSlug(std::string_view text);
    // Relative, no "..", no drive or leading slash, [A-Za-z0-9_./-]; returned with a trailing '/'.
    std::optional<std::string> CleanPageDir(std::string_view text);
    bool IsJson(std::string_view text);

    class Registry
    {
    public:
        // Copies the desc, reading only the fields `size` covers. The desc's group is not kept: every
        // module tab goes under Integrations. a_fromManifest marks a page-only module DovahHub
        // registered itself from module.json.
        Result Register(const DOVAHHUB_API::ModuleDesc* a_desc, ModuleId* a_out, bool a_fromManifest = false);
        // DHUB-159: a_wait > 0 (a caller off the game thread): returns only once no call into the module is running
        // (Call below), or a_wait has passed; a_timedOut says which. With 0 (the game thread, where nothing else can be
        // inside the module's callbacks) it returns at once.
        Result Unregister(ModuleId a_module, std::chrono::milliseconds a_wait = std::chrono::milliseconds(0), bool* a_timedOut = nullptr);
        Result SetSettings(ModuleId a_module, std::string_view a_schema);
        // AddSection: InvalidArgument for a tab not in kSectionTabs or a title over 64 bytes; an empty
        // title removes the block.
        Result SetSection(ModuleId a_module, std::string_view a_tab, std::string_view a_title);
        // SetSettingStatus: NotFound unless the module's settings have a "status" setting with that key.
        // Not a registry change for Generation(): the page is told directly.
        Result SetStatus(ModuleId a_module, std::string_view a_key, std::string_view a_text, std::string* a_moduleId = nullptr);
        // DHUB-102: SetRemote. InvalidArgument for malformed JSON (ParseRemote); the last call wins.
        Result SetRemote(ModuleId a_module, std::string_view a_json);
        // DHUB-97: AddMapLayer. InvalidArgument for a layer id that isn't a slug or a title over 64 bytes; an empty title
        // removes the layer; at most 8 layers a module.
        Result SetMapLayer(ModuleId a_module, std::string_view a_layer, std::string_view a_title);

        // PushJson's checks, and the script that delivers it: InvalidArgument for nullptr, over 1 MiB
        // or not JSON; InvalidModule for an unknown module; NotReady before the view exists.
        Result PreparePush(ModuleId a_module, const char* a_json, bool a_viewReady, std::string& a_script) const;

        std::optional<Module> Get(ModuleId a_module) const;
        std::optional<Module> Find(std::string_view a_id) const;  // any case
        std::vector<Module> List() const;  // registration order
        // Bumped by every change, so a sender can tell the page's copy is out of date.
        std::uint64_t Generation() const;
        void Clear();  // tests

        // DHUB-159: a call into a module's callbacks (onRequest, onEvent), held for as long as the callback (and the
        // reading of what it returned) runs. False when the module isn't registered any more: don't call it.
        class Call
        {
        public:
            Call(const Registry& a_registry, ModuleId a_module) : registry_(&a_registry), module_(a_module), entered_(a_registry.Enter(a_module)) {}
            ~Call()
            {
                if (entered_) registry_->Leave(module_);
            }
            Call(const Call&) = delete;
            Call& operator=(const Call&) = delete;
            explicit operator bool() const { return entered_; }

        private:
            const Registry* registry_;
            ModuleId module_;
            bool entered_;
        };
        bool Enter(ModuleId a_module) const;
        void Leave(ModuleId a_module) const;
        std::size_t Running(ModuleId a_module) const;  // tests

    private:
        mutable std::mutex mutex_;
        mutable std::condition_variable left_;
        mutable std::unordered_map<ModuleId, std::size_t> running_;
        std::vector<Module> modules_;
        ModuleId next_ = 1;
        std::uint64_t generation_ = 1;
    };

    Registry& Modules();
}
