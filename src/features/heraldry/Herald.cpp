#include "pch.h"
#include "Plugin.h"

#include "Herald.h"
#include "HeraldParts.h"

#include <chrono>
#include <iterator>
#include <thread>

#include "Feature.h"
#include "GameThread.h"
#include "HomeBanners.h"
#include "SelfTest.h"
#include "Worn.h"
#include "StandingBanners.h"
#include "Textures.h"

#include "api/DovahHeraldry_API.h"
#include "core/Homes.h"
#include "core/Json.h"
#include "core/Localization.h"
#include "core/Settings.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/Requests.h"
#include "api/DovahHub_API.h"

extern "C" __declspec(dllexport) const void* DovahHub_RequestApi(std::uint32_t a_version);

namespace dovah::Herald
{
    namespace detail
    {
        const DOVAHHUB_API::DovahHubApi1* g_hub = nullptr;
        DOVAHHUB_API::ModuleId            g_module = 0;
        std::uint32_t                     g_game = 0;           // SAVE-LEAK: counts the games loaded or started (each Revert), for the page
        RE::FormID                        g_testActor = 0;      // DHR-47: the self-test's spawned actor, keyed Testing::kActorKey
        std::uint32_t                     g_stateRequests = 0;  // DHR-47: the page's "state" requests, so the self-test sees the tab open
        std::map<RE::FormID, std::string> g_horseArms;          // game thread
        bool                              g_familyOnHub = false;  // DHR-23: DovahHub's Family page took our section
        std::string                       g_focus;              // DHR-23: whom the Herald tab was opened on from it
        bool                              g_galleryOnHub = false;  // DHR-53: DovahHub's Family page took our gallery
        bool                              g_hubNoticeAsked = false;  // DHR-63: the notice that DovahHub is missing is on its way
        bool                              g_hubNoticeShown = false;  // DHR-63: and was shown, this session
        std::string                       g_reply;              // module replies: game thread only

        // ---- the player, for seeded first arms -------------------------------------------------------------------------

        std::string FormKey(const RE::TESForm* a_form)
        {
            const auto* file = a_form ? a_form->GetFile(0) : nullptr;
            if (!a_form || !file) return {};
            return std::format("{}|0x{:X}", file->GetFilename(), a_form->GetLocalFormID());
        }

        // The standing stone the player has taken: the stone's ability among the spells added to them. None before
        // Helgen, and the race picks the charge family then (DESIGN.md §6).
        std::string StoneOf(RE::PlayerCharacter* a_player)
        {
            if (!a_player) return {};
            for (auto* spell : a_player->GetActorRuntimeData().addedSpells)
                if (const auto stone = StoneOfSpell(FormKey(spell)); !stone.empty()) return std::string(stone);
            return {};
        }

        // DHR-41: a follower's charge family from their class, as the player's comes from their stone: the class's
        // heaviest skills are magic (mage), stealth (thief) or anything else (warrior)
        std::string FamilyOfClass(const RE::TESClass* a_class)
        {
            if (!a_class) return "warrior";
            const auto& w = a_class->data.skillWeights;
            const int   magic = w.alteration + w.conjuration + w.destruction + w.illusion + w.restoration + w.enchanting;
            const int   stealth = w.sneak + w.lockpicking + w.pickpocket + w.archery + w.lightArmor + w.speech;
            const int   combat = w.oneHanded + w.twoHanded + w.block + w.heavyArmor + w.smithing + w.alchemy;
            if (magic >= stealth && magic >= combat) return "mage";
            if (stealth >= combat) return "thief";
            return "warrior";
        }

        Character PlayerCharacter()
        {
            auto*     player = RE::PlayerCharacter::GetSingleton();
            Character who;
            if (!player) return who;
            who.name = player->GetDisplayFullName() ? player->GetDisplayFullName() : "";
            who.race = FormKey(player->GetRace());
            who.stone = StoneOf(player);
            // DESIGN.md §6 seeds from the save's own id; SKSE gives a plugin none, so name, race and stone stand in. The
            // arms are stored at once, so a reload keeps them either way.
            return who;
        }

        // ---- DHR-41: followers' textures -------------------------------------------------------------------------------

        Character FollowerCharacter(std::string_view a_key)
        {
            Character who;
            who.seed = std::string(a_key);
            auto* actor = ActorOf(a_key);
            if (!actor) return who;
            who.name = actor->GetDisplayFullName() ? actor->GetDisplayFullName() : "";
            who.race = FormKey(actor->GetRace());
            const auto* base = actor->GetActorBase();
            who.stone = FamilyOfClass(base ? base->npcClass : nullptr);
            return who;
        }

        // the player and their party now: vanilla followers (the current follower faction) and anyone else who is the
        // player's teammate (DFC's members are)
        std::vector<PartyMember> Party()
        {
            std::vector<PartyMember> out;
            auto*                    lists = RE::ProcessLists::GetSingleton();
            auto*                    data = RE::TESDataHandler::GetSingleton();
            auto*                    followers = data ? data->LookupForm<RE::TESFaction>(0x5C84E, "Skyrim.esm") : nullptr;  // CurrentFollowerFaction
            if (!lists) return out;
            for (const auto& handle : lists->highActorHandles) {
                const auto actor = handle.get();
                if (!actor || actor->IsDead()) continue;
                const bool following = followers && actor->IsInFaction(followers) && actor->GetFactionRank(followers, false) >= 0;
                if (!following && !actor->IsPlayerTeammate()) continue;
                const auto key = KeyOf(actor.get());
                if (key.empty() || std::ranges::any_of(out, [&](const PartyMember& m) { return m.key == key; })) continue;
                out.push_back({ key, actor->GetDisplayFullName() ? actor->GetDisplayFullName() : key });
            }
            return out;
        }

        void Dispatch(std::uint32_t a_type, const std::string& a_json)
        {
            // DHUB-215: SKSE names DovahHub as the sender now (DovahHeraldry_API.h); DovahHub's own pictures hear it in-process
            if (auto* messaging = SKSE::GetMessagingInterface()) messaging->Dispatch(a_type, const_cast<char*>(a_json.c_str()), static_cast<std::uint32_t>(a_json.size() + 1), nullptr);
            if (a_type == DOVAHHERALDRY_API::kMsgArmsChanged) Feature::ArmsChanged();
        }

        const RequestContext& Context()
        {
            static std::random_device   device;
            static const RequestContext context{
                Store(),
                [] { return PlayerCharacter(); },
                [](std::string_view a_actor) {
                    Dispatch(DOVAHHERALDRY_API::kMsgArmsChanged, std::format(R"({{"actor":"{}"}})", JsonEscape(a_actor)));
                    if (a_actor == "player") {
                        // DHR-21: each child who bears the family arms with their mark changes with them: say so for each
                        for (const auto& child : g_family.children)
                            if (!child.key.empty() && !Store().Get(child.key) && Store().DifferenceOf(child.key) == Difference::None)
                                Dispatch(DOVAHHERALDRY_API::kMsgArmsChanged, std::format(R"({{"actor":"{}"}})", JsonEscape(child.key)));
                        // and each follower who bears them with a difference (DHR-41)
                        for (const auto& key : Store().Differenced()) Dispatch(DOVAHHERALDRY_API::kMsgArmsChanged, std::format(R"({{"actor":"{}"}})", JsonEscape(key)));
                        // and each who bears the house livery (DHR-100)
                        for (const auto& m : Party())
                            if (BearsLivery(Context(), m.key)) Dispatch(DOVAHHERALDRY_API::kMsgArmsChanged, std::format(R"({{"actor":"{}"}})", JsonEscape(m.key)));
                        RefreshTexture();
                        // followers who bear the player's arms with a difference change with them
                        for (const auto& key : g_texActors) RefreshFollower(key);
                    } else if (std::ranges::find(g_texActors, a_actor) != g_texActors.end()) {
                        RefreshFollower(std::string(a_actor));
                    }
                },
                [](std::string_view a_line) { logger::info("{}", a_line); },
                [] { return static_cast<std::uint32_t>(device()); },
                [] { return g_settings; },
                [](const Settings& a_settings) { SaveSettings(a_settings); },
                Banners(),
                [](std::string_view a_key) { return FollowerCharacter(a_key); },
                [] { return Party(); },
                [] { return g_game; },
                [] { return ReadArmoryFile(); },
                [](const std::string& a_text) { return WriteArmoryFile(a_text); },
                {},  // DHR-49: the spouse comes from the family below, not from the game's marriage
                [] { return g_earned; },
                [] { return g_family; },
                [](Grant a_grant) { g_earned.Answer(a_grant); },  // DHR-20, augmentations: kept in the save's earned record
                [](std::string_view a_actor, bool a_horse) { return Worn::PreviewSpec(a_actor, a_horse); },  // DHR-23: the 3D preview
                [] { return g_familyOnHub; },  // DHR-23: the family on DovahHub's Family page
                [](std::string_view a_actor) {
                    g_focus = a_actor;
                    if (g_hub && DOVAHHUB_API::Has095(g_hub)) g_hub->OpenTab("heraldry");
                },
                [] { return std::exchange(g_focus, std::string()); },
                [] { return g_galleryOnHub; },  // DHR-53: the gallery on DovahHub's Family page
                [] { return g_thaneUnread; },   // DHR-68: the holds whose Thane the game couldn't say
                [](std::string_view a_actor) { return Worn::WornBy(a_actor); },  // DHR-100: the party's summary
            };
            return context;
        }

        const char* OnModuleRequest(const char* a_request, const char* a_json, void*)
        {
            GameThread::Note("a DovahHub request");
            if (a_request && std::string_view(a_request) == "state") ++g_stateRequests;
            // DHR-49: the family read again whenever the page shows it
            if (a_request && (std::string_view(a_request) == "family" || std::string_view(a_request) == "party")) ReadFamily();
            auto reply = HandleRequest(a_request ? a_request : "", a_json ? a_json : "{}", Context());
            if (!reply) return nullptr;
            g_reply = std::move(*reply);
            return g_reply.c_str();
        }

        void OnModuleEvent(const char*, void*) {}

    }

    using namespace detail;

    ArmsStore& Store()
    {
        static ArmsStore store;
        return store;
    }

    BannerStore& Banners()
    {
        static BannerStore store;
        return store;
    }


    std::string KeyOf(const RE::Actor* a_actor)
    {
        if (!a_actor) return {};
        if (a_actor->IsPlayerRef()) return "player";
        if (g_testActor && a_actor->GetFormID() == g_testActor) return std::string(Testing::kActorKey);
        return FormKey(a_actor);
    }

    RE::Actor* ActorOf(std::string_view a_key)
    {
        if (a_key == "player") return RE::PlayerCharacter::GetSingleton();
        if (a_key == Testing::kActorKey) return g_testActor ? RE::TESForm::LookupByID<RE::Actor>(g_testActor) : nullptr;
        const auto key = homes::ParseFormKey(a_key);
        auto*      data = RE::TESDataHandler::GetSingleton();
        if (!key || !data) return nullptr;
        // only ever the actor whose key it is
        const auto theirs = [&](RE::TESObjectREFR* a_ref) -> RE::Actor* {
            auto* actor = a_ref ? a_ref->As<RE::Actor>() : nullptr;
            return actor && KeyOf(actor) == a_key ? actor : nullptr;
        };
        if (auto* actor = theirs(data->LookupForm<RE::TESObjectREFR>(key->id, key->file))) return actor;
        // DHR-81: a key names the first file the game lists for the reference, which for one a later plugin overrides is
        // that plugin, not the one that made it: Lydia is "Update.esm|0xA2C94", Skyrim.esm's 000A2C94, and Update.esm's
        // own 0xA2C94 is nobody. So the id is tried in each of that file's masters too.
        if (const auto* file = data->LookupModByName(key->file); file && file->masterPtrs) {
            for (std::uint32_t i = 0; i < file->masterCount; ++i) {
                const auto* master = file->masterPtrs[i];
                if (auto* actor = master ? theirs(data->LookupForm<RE::TESObjectREFR>(key->id, master->GetFilename())) : nullptr) return actor;
            }
        }
        // and, failing that, anyone near the player whose key it is
        if (auto* lists = RE::ProcessLists::GetSingleton()) {
            for (const auto& handle : lists->highActorHandles) {
                const auto actor = handle.get();
                if (actor && KeyOf(actor.get()) == a_key) return actor.get();
            }
        }
        return nullptr;
    }

    bool SetHorseArms(RE::FormID a_horse, std::string_view a_key)
    {
        GameThread::Note("SetHorseArms (API)");
        if (!a_horse) return false;
        if (!a_key.empty() && a_key != "player" && !homes::ParseFormKey(a_key)) return false;
        g_horseArms[a_horse] = std::string(a_key);
        logger::info("barding: horse {:08X} shows {}", a_horse, a_key.empty() ? std::string("no arms") : std::string(a_key) + "'s arms");
        // dressed now if it is wearing it; Worn asks for the texture
        if (auto* horse = RE::TESForm::LookupByID<RE::Actor>(a_horse)) Worn::DressSoon(horse, "arms set");
        return true;
    }

    std::string GetHorseArms(RE::FormID a_horse)
    {
        const auto it = g_horseArms.find(a_horse);
        return it == g_horseArms.end() ? std::string("player") : it->second;
    }

    std::string BardingKey(RE::FormID a_horse)
    {
        const auto key = GetHorseArms(a_horse);
        if (key.empty() || key == "player") return key;
        // a follower whose arms the player never set: the player's livery
        if (!Store().Get(key) && Store().DifferenceOf(key) == Difference::None) return "player";
        return key;
    }

    void Install()
    {
        Textures::Init();
        InstallStones();
        InstallGrants();  // DHR-20
        InstallFamily();  // DHR-49
        InstallPacks();   // DHR-51
        HomeBanners::Install();
        StandingBanners::Install();
        Worn::Install();
        // DHR-63: the ini (language, finish, home banners) and the item names are DovahHeraldry's own, so they apply
        // with or without DovahHub
        LoadSettings();
        NameItems();
        // DHUB-215: DovahHub's table, in-process
        g_hub = static_cast<const DOVAHHUB_API::DovahHubApi1*>(DovahHub_RequestApi(DOVAHHUB_API::kApiVersion1));
        if (!g_hub) {
            // DHR-63: DovahHeraldry is a DovahHub add-on. Without it there is no editor, but what is worn, placed or
            // already drawn keeps working; the player is told once in game too (SayHubMissing)
            logger::warn("suite: DovahHub not found. DovahHeraldry is a DovahHub add-on: its editor (the Herald tab) and its "
                         "settings need DovahHub. Worn shields, capes, tabards and barding, banners and drawn textures keep working");
            return;
        }
        DOVAHHUB_API::ModuleDesc desc{};
        desc.size = sizeof(desc);
        desc.id = "heraldry";
        desc.tab = "Herald";  // DHUB-215: a built-in tab, last on Character (web/modules.js BUILT_IN)
        desc.pageDir = "modules/heraldry/";
        desc.version = Table()->hostVersion;
        desc.onRequest = OnModuleRequest;
        desc.onEvent = OnModuleEvent;
        desc.menuRow = true;  // no DovahMenu entry of our own
        if (g_hub->RegisterModule(&desc, &g_module) != DOVAHHUB_API::Result::Ok) g_module = 0;
        logger::info("suite: DovahHub {} -> Herald tab {}", g_hub->hostVersion, g_module ? "registered" : "refused");
        ShowSettings();
        logger::info("suite: settings and the Character section {}", DOVAHHUB_API::Has095(g_hub) ? "added" : "added (no Character section before DovahHub 0.95)");
    }

    // DHR-63: once a session, a few seconds after the first game loaded or started, the word in game that the editor
    // needs DovahHub (kDataLoaded's log line says it at once)
    void SayHubMissing()
    {
        const auto text = HubMissingNotice(g_hub != nullptr, g_hubNoticeAsked, g_settings.Effective());
        if (!text) return;
        g_hubNoticeAsked = true;
        // after the load's own messages; DHR-94: on the pump
        GameThread::After("the DovahHub notice", std::chrono::seconds(3), [text = *text] {
            port::DebugNotification(text.c_str());
            g_hubNoticeShown = true;
            logger::info("suite: told the player in game, once, that the editor needs DovahHub");
        }, GameThread::Saves::Any);  // DHR-95: once a session, whichever save is loaded by then
    }

    void OnGameLoaded()
    {
        SayHubMissing();  // DHR-63
        ReadFamily();  // DHR-49: the spouse and children from DovahHub's Family, for the page and the API's impaled view
        CheckDragonSouls();  // DHR-20
        CheckSovngarde();
        CheckThanes();
        CheckOffices();
        CheckDeedsSoon();
        // DHR-38: an older save's untouched no-stone arms are provisional too; a stone taken meanwhile reseeds them now
        MarkOlderSave();
        CheckStone();
        const auto svg = PlayerClothSvg();
        logger::info("textures: {} after load", svg ? "the player's design" : "no arms yet, nothing to draw");
        Textures::Refresh(Textures::Kind::Cloth, svg);
        Textures::Refresh(Textures::Kind::Painted, PlayerShieldSvg());
        Textures::Refresh(Textures::Kind::Cape, PlayerCapeSvg());
        Textures::Refresh(Textures::Kind::Tabard, PlayerTabardSvg());
        HomeBanners::Refresh();
        Worn::Refresh();
        StandingBanners::Refresh();  // DHR-114
    }

}
